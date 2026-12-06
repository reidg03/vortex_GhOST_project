# GhOST in Vortex SIMX: Implementation Guide

This document describes the GhOST prototype currently implemented in Vortex
SIMX. It follows the execution path in [`core.cpp`](../../sim/simx/core.cpp)
and documents the helpers, state records, and methods in
[`ghost.h`](../../sim/simx/ghost.h). It also compares this prototype with the
design in the full paper text at
[`GhOST_paper_text.txt`](../paper/GhOST_paper_text.txt), especially Sections
III, IV, V, and VI-C.

The implementation is a SIMX software timing model, not an RTL implementation
or a claim of full paper equivalence. The existing
[`SIMX foundation guide`](../simx_foundation/GHOST_SIMX_GUIDE.md) remains the
reference for build and test commands.

## 1. Where GhOST fits in the Vortex pipeline

SIMX models the core cycle-by-cycle in C++. The normal pipeline fetches and
decodes instructions into one FIFO I-buffer per warp. GhOST is inserted at the
boundary between that I-buffer and the existing issue logic:

```text
Fetch Scheduler
    -> fetch latch
    -> I-cache request/response
    -> decode latch
    -> Decoder
    -> per-warp I-buffer
    -> GhOST admission / Dependence Checker
    -> per-warp Issue Buffer (IsB)
    -> GhOST Scheduler / Instruction Table (ITAB)
    -> existing Sequencer and issue eligibility checks
    -> existing issue arbiter
    -> Operands -> Dispatcher -> functional unit
    -> Commit / writeback
```

The `Scheduler` in the first line chooses a warp for **fetch**. It is not the
GhOST scheduler. GhOST changes which already-decoded instruction from a warp
is offered to the existing issue path; it does not replace warp selection for
fetch.

### Per-cycle ordering

`Core::Impl::tick()` calls the relevant stages in this order:

1. `commit()` handles completed instructions and writebacks.
2. `return_dispatch_credits()` returns functional-unit queue credits.
3. `issue()` presents and issues instructions already available to the core.
4. `update_queue_full()` updates functional-unit backpressure.
5. `decode()` decodes a returned instruction and appends it to its warp's
   I-buffer.
6. With `SIMX_GHOST_ENABLE`, `ghost_admit_one()` tries to move one I-buffer
   head into GhOST.
7. `fetch()` handles I-cache responses and requests.
8. `schedule()` chooses a warp for a future fetch.

Because `issue()` runs before `decode()` and GhOST admission, an instruction
decoded or admitted during a tick cannot issue in that same tick. The SIMX
admission function scans warps round-robin and accepts at most one instruction
per core tick. The normal issue-width, sequencer, and warp-arbitration limits
still apply.

### Admission and issue

When an I-buffer head is eligible for GhOST, `ghost_admit_one()` copies its
decoded metadata into a `GhostInstructionEntry`, obtains current source-use
information from the existing scoreboard, and calls `GhostPipeline::admit()`.
Only after admission succeeds does the core pop the I-buffer and decrement its
fetch-inflight count. A full IsB or an instruction using the ordered fallback
leaves the instruction in the I-buffer.

On each issue pass, the core snapshots a warp's IsB, refreshes scoreboard
readiness for its entries, and requests an ITAB from `GhostPipeline::schedule()`.
It examines ITAB candidates oldest-first. A candidate must pass the existing
scoreboard, sequencer-start timing, issue-lock ownership, and functional-unit
queue checks before it is offered to the existing warp arbiter. The arbiter
still grants at most one warp per issue slice per cycle.

An ITAB candidate is an alternative instruction to consider, not another
issue lane. GhOST does not bypass the existing scoreboard or structural
checks. A larger IsB can help only when it exposes independent instructions
that are ready and eligible while an older instruction cannot issue.

## 2. Configuration and dependency representation

GhOST is enabled for SIMX with `SIMX_GHOST_ENABLE`. The default capacities in
`ghost.h` are:

| Define | Default | Meaning |
|---|---:|---|
| `SIMX_GHOST_ISB_SIZE` | 8 | Entries per warp in the IsB |
| `SIMX_GHOST_ITAB_SIZE` | 2 | Ready candidates per warp in the ITAB |

Both must be positive, and ITAB capacity cannot exceed IsB capacity. The
dependencies are stored in a bitset of `ISB_SIZE + NUM_SRC_REGS` bits:

- Bits `[0, ISB_SIZE)` identify older IsB entries that must issue first.
- The remaining bits identify source operands currently blocked by the
  existing scoreboard.

This is a dependency bit-vector, not a dependency counter. The separate
completion records in the IsB track accepted instructions through commit.

## 3. Instruction classification and helper functions

`GhostInstructionClass` records whether an instruction is a load, store,
atomic, barrier, branch, ordered operation, or macro-op. The classification
determines which instructions may enter the IsB and which older entries must
remain dependencies.

| Function | Purpose |
|---|---|
| `ghost_is_read_only_cycle_read(instr)` | Recognizes only non-writing `MCYCLE` reads using `CSRRS`/`CSRRC` with zero as the source or immediate. This is the one CSR exception allowed to pass older memory operations. |
| `ghost_classify(instr)` | Classifies the decoded operation. ALU/MDV/Vote/Shfl and FPU operations are not globally ordered; loads, stores, atomics, branches, warp control, CSRs, and unknown types receive the rules described below. Macro-ops are always marked ordered. |
| `ghost_classify(trace)` | Asserts that the trace has a decoded instruction, then classifies that instruction. |
| `ghost_make_entry(trace)` | Copies the trace identity, PC, bits, thread mask, register operands, destination/writeback metadata, FCSR masks, and instruction class into a valid IsB entry. The entry also retains the trace pointer used by the core. |
| `ghost_same_reg(lhs, rhs)` | Checks whether two operands name the same non-`None` register file and register index. |
| `ghost_has_memory_dependency(newer, older)` | Returns a dependency for two memory operations except load-load pairs. Thus a load may pass an older load; pairs involving a store or atomic remain ordered. |

The classifier's main policy is:

- Loads and stores are memory operations; FENCE is also a barrier and ordered.
- Atomics are ordered.
- `BR`, `JAL`, and `JALR` are branches. They are handled with branch-pending
  state rather than as generic ordered instructions.
- `BAR` and `WSYNC` are ordered barriers.
- ALU, MDV, Vote, Shfl, and FPU operations may enter the IsB. FPU conflicts
  are checked by the existing scoreboard, including FCSR reservations.
- All CSRs other than the recognized non-writing `MCYCLE` reads are ordered.
- Unknown operation classes and macro-ops use the ordered fallback.

## 4. Dependence Checker (DC)

`GhostDependenceChecker::check()` receives an incoming entry, an IsB snapshot,
and per-source scoreboard dependency bits. It rejects invalid entries and a
full IsB. Otherwise it clears and rebuilds the entry's dependency bitset:

1. It copies current scoreboard source hazards into the source bits.
2. It compares the new instruction with each valid older IsB entry.
3. It sets that older entry's bank bit for a register dependence, a forbidden
   memory reordering, either instruction being a branch, or either instruction
   being ordered.

The private `has_register_dependency(newer, older)` detects:

- RAW: a newer source uses an older instruction's destination.
- WAR: a newer destination overwrites a register read by an older instruction.
- WAW: both instructions write the same register.

The check is per warp; entries from different warps do not depend on one
another in this DC. In-flight register hazards are supplied by the existing
scoreboard rather than discovered by scanning the IsB.

The core refreshes scoreboard source dependencies during issue processing as
well as at admission. This matters because a scoreboard reservation may be
created or released after the instruction entered the IsB.

## 5. Issue Buffer (IsB)

`GhostIssueBuffer` owns one fixed-size entry vector per warp, a FIFO of free
bank locations, increasing age values, branch/ordered state, and a completion
map keyed by issue ID.

### Admission, state, and queries

| Method | Purpose |
|---|---|
| Constructor / `reset()` | Allocates the per-warp state, marks every bank free, clears completion and ordering state, and marks scheduler state dirty. |
| `can_accept(wid, entry)` | Rejects ordered-fallback instructions, a full IsB, or admission while a branch or ordered operation is pending. |
| `insert(input)` | Rechecks admission, takes the next free bank, assigns the next age, and marks branch-pending for a branch. Returns acceptance and the bank ID. |
| `snapshot(wid)` | Returns a copy of entries plus the warp ID, full flag, and free bank locations. |
| `oldest_pc(wid)` | Returns the PC of the oldest valid entry, or no value if empty. Used when a trap flush chooses a restart PC. |
| `empty(wid)` / `has_unissued(wid)` | Report whether the IsB has no valid entries / has any valid entries. |
| `set_source_dependencies(wid, bank, dependencies)` | Updates the scoreboard source-hazard bits for one entry; reports whether anything changed. |
| `scheduler_dirty(wid)` / `clear_scheduler_dirty(wid)` | Expose and clear the IsB's dirty flag. The current scheduler uses its own dirty cache; these accessors are not the core's main scheduling interface. |

`can_issue_ordered()` gates instructions that remain at the I-buffer head.
It rejects non-ordered instructions and normally waits for older IsB entries to
be issued. An already-pending ordered sequence may continue through its
sequencer. Barriers may issue once the IsB has no unissued entries; the
existing functional unit/synchronization machinery handles draining outstanding
work. Other ordered instructions also require no in-flight instructions.

### Issue, writeback, and completion

| Method | Purpose |
|---|---|
| `issue(update)` | Processes an accepted IsB candidate. If the sequencer has more micro-ops, pins the bank. When the instruction's issue sequence is complete, clears that bank's dependency bit in younger entries and releases the bank. If the issued older instruction writes a register that a younger entry reads, it transfers that source hazard to scoreboard tracking. |
| `writeback(update)` | Clears matching source scoreboard-dependency bits in valid entries when a destination register writes back, then marks scheduler state dirty. FCSR reservation/release is handled by the core's existing scoreboard. |
| `issue_accepted(wid, trace, ordered_fallback, sequence_complete)` | Assigns a unique issue ID and creates a completion record for every accepted instruction. Ordered-fallback instructions also increment ordered-inflight state. |
| `commit_nonwriteback_packet(wid, trace)` | Counts committed packets for a non-writeback instruction and returns true when all expected packets have arrived. |
| `complete_instruction(wid, issue_id)` | Removes a completion record, decrements in-flight counts, and releases ordered-pending state once its sequence is complete and no ordered operations remain. |
| `pin(wid, bank)` / `pinned_bank(wid)` | Keep a partially issued sequenced instruction selected until its remaining micro-ops issue. |
| `can_issue_ordered(...)` | Implements the ordered I-buffer fallback rules above. |
| `resolve_branch(wid)` / `has_branch_pending(wid)` | Clears or queries the branch-pending admission gate. |
| `flush(wid)` | Removes unissued IsB entries and returns their trace pointers so `Core` can remove/deallocate them. It clears branch and pin state and marks the scheduler dirty. Already-issued completion records are tracked separately. |
| Private `release_entry(wid, bank)` | Invalidates a bank, returns it to the free queue, compacts younger age values, clears their dependency bit for that bank, and releases a matching pin. |
| Private `reset_warp(wid)` | Reinitializes one warp's entries, completion/order state, and pin. The pipeline-level trap path uses `flush()` rather than exposing this method directly. |

**Issue versus execution completion:** `Core::Impl::issue()` passes the
sequencer's `sequence_complete` flag to `GhostIssueBuffer::issue()`. Therefore,
an IsB slot is released after the instruction's issue sequence is issued, not
after its functional unit finishes. Execution/commit completion is tracked
separately by the completion map and `complete_instruction()`. This is the
behavior in the call path; do not interpret a comment in `insert()` as
describing the exact release callback.

## 6. Scheduler and ITAB

`GhostScheduler` owns a cached `GhostInstructionTable` per warp. Its
`schedule(input)` method:

1. Reuses the table if neither IsB state nor scoreboard readiness changed.
2. If a valid sequencer bank is pinned, returns that instruction as the sole
   candidate.
3. Otherwise finds valid entries with no IsB/source dependency bits and a
   ready scoreboard state.
4. Sorts those entries by age and copies up to `SIMX_GHOST_ITAB_SIZE` into the
   ITAB.

With `SIMX_GHOST_FORCE_INORDER`, step 3 also requires age zero. This provides an
in-order control mode while retaining the rest of the SIMX path.

The main scheduler methods are:

| Method | Purpose |
|---|---|
| Constructor / `reset()` | Creates or clears per-warp cached tables and readiness state. |
| `reset_warp(wid)` | Clears one warp's cached table and marks it dirty. |
| `mark_dirty(wid)` | Forces candidate recomputation after a relevant IsB change. |
| `schedule(input)` | Builds or returns the oldest-ready ITAB candidates and updates cached readiness. |

When `SIMX_GHOST_ENABLE` is set, `schedule()` also prints `[GHOST_DBG]` high
water marks when observed occupancy or ready count grows. `occupied` is the
number of valid IsB entries; `ready` is the number of entries passing
dependency/scoreboard readiness before the ITAB-size limit; `chosen` is the
number placed in the ITAB. These values are not the same metric.

## 7. `GhostPipeline` coordinator

`GhostPipeline` owns one dependence checker, issue buffer, and scheduler. It
provides the interface used by `Core::Impl`:

| Method | Purpose |
|---|---|
| Constructor / `reset()` | Constructs or resets the IsB and scheduler for the configured warp count. |
| `can_admit(wid, entry)` | Delegates admission eligibility to the IsB. |
| `admit(input)` | Replaces the passed IsB snapshot with its current internal snapshot, runs the DC, inserts the annotated entry, and dirties the scheduler after successful insertion. |
| `snapshot(wid)` | Returns the IsB snapshot. |
| `set_source_dependencies(...)` | Updates IsB source hazards and dirties the scheduler if they changed. |
| `schedule(wid, scoreboard_ready)` | Builds the scheduler input from current IsB state, scoreboard readiness, and any pinned bank; returns the ITAB. |
| `flush(wid)` | Resets the scheduler's warp table and flushes queued IsB entries. |
| `oldest_pc`, `empty`, `has_unissued` | Forward the corresponding IsB queries. |
| `can_issue_ordered(...)` | Forwards the ordered-fallback issue test. |
| `issue_accepted(...)`, `issue(...)`, `writeback(...)`, `commit_nonwriteback_packet(...)`, `complete_instruction(...)`, `pin(...)`, `resolve_branch(...)` | Forward issue/commit/branch lifecycle events and mark the scheduler dirty where its candidate view may have changed. |

`GhostPipelinePorts` and several related records (`GhostScoreboardState`,
`GhostWarpControl`, `GhostDecodeSchedulerPort`, `GhostSchedulerState`, and
`GhostLocationPointer`) retain paper-shaped fields. In the current SIMX path,
the core populates some of these for admission, but the DC's actual decision
uses the incoming entry, IsB snapshot, and explicit source-dependency array.
These records should not be mistaken for independent hardware ports or fully
implemented control state.

## 8. Differences from the paper

The paper describes a hardware design evaluated in Accel-Sim against NVIDIA
GPU traces. This repository implements GhOST as a C++ timing-model experiment
inside Vortex SIMX. The algorithmic idea is similar, but the implementation
details and evaluation context are not interchangeable.

| Topic | Paper design | Vortex SIMX implementation |
|---|---|---|
| Placement and implementation | Hardware blocks added primarily around decode: DC, IsB, and GhOST scheduler/ITAB. | Plain C++ logic and state in `ghost.h`, called by `Core::Impl`; no GhOST RTL, new SIMX `SimObject`, or `SimChannel`. |
| Admission throughput | Paper describes time-shared DC scheduling across warps, with four DCs per scheduler in its evaluated design, matching decode throughput. | `ghost_admit_one()` scans warps round-robin and admits at most one I-buffer head per core tick. |
| Scheduler organization | Paper describes a time-shared GhOST scheduler, selecting a warp on writeback or ITAB space and selecting up to two oldest-ready instructions. | SIMX stores a cached table per warp and computes up to the compile-time ITAB capacity from a per-warp snapshot when dirty/readiness changes. |
| Baseline buffering and capacities | The paper's evaluation uses a two-instruction-per-warp instruction buffer and studies IsB sizes including 4, 8, 16, and 32; its selected configuration is IsB=8. | Vortex has its own existing I-buffer and compile-time configurable IsB/ITAB. Defaults are 8 and 2, respectively; changing these is not equivalent to changing all paper parameters. |
| Dependencies | The paper specifies an IsB dependence vector with per-IsB-entry bits and in-flight source-dependence bits, plus hardware compare logic. | A `std::bitset` has `ISB_SIZE + NUM_SRC_REGS` bits. Vortex's existing scoreboard supplies in-flight hazards; the DC compares decoded `RegOpd`s against same-warp IsB entries. |
| Issue and arbitration | GhOST supplies ready instructions to an otherwise unmodified warp scheduler, which performs issue selection and structural checks. | SIMX checks candidates oldest-first against its existing sequencer, scoreboard, issue lock, FU credits, and other structural constraints, then uses its existing arbiter. |
| Branches and control | The paper avoids branch prediction/speculation; its design manages branch masks and prevents younger instructions from issuing before resolution. | Branches are buffered with dependencies on older IsB entries; branch-pending state blocks younger admission until SIMX reports resolution. Fences, atomics, warp-control operations, most CSRs, macro-ops, and unknown types use a conservative ordered I-buffer fallback. |
| FPU state | The paper's general dependence discussion focuses on register and memory hazards. | FCSR hazards use the existing Vortex scoreboard. FPU operations are not globally ordered solely because they are FPU operations. |
| Completion and freeing | The paper invalidates an issued IsB entry and releases its location as issue proceeds; it does not require holding the entry until writeback. | The IsB entry is released after its issue sequence completes. A separate completion map tracks accepted instructions through commit and ordered-fallback draining. |
| Evaluation | The paper reports results from Accel-Sim models of RTX 2060S/3070 and SASS traces, including an IsB-size sensitivity study. | Vortex SIMX runs Vortex applications and its own timing model. A SIMX cycle result is not directly comparable to the paper's speedups, area, power, or optimal capacities. |

The paper reports that increasing IsB capacity can improve its benchmark
geometric-mean speedup, while selecting IsB=8 as a performance/area trade-off
(Section VI-C). That result does not guarantee that every Vortex SIMX workload
will change cycles with IsB size. A larger buffer matters only if it admits
useful independent instructions that the scheduler and existing issue path can
actually issue.

## 9. Interpreting experiments

Cycle counts alone do not reveal whether the IsB filled. Use occupancy,
ready-candidate, and ITAB-chosen traces from the same exact workload/configuration
to diagnose why capacities do or do not matter. In particular:

- High occupancy with one ready candidate suggests dependencies or scoreboard
  hazards, not a lack of buffer capacity.
- Several ready candidates but one ITAB candidate points to the ITAB limit.
- A larger ITAB/IsB may still not improve cycles if the oldest candidate is
  issueable, issue width is saturated, or the candidates share dependencies.
- A synthetic capacity-pressure test that explicitly sets
  `VX_CFG_PLATFORM_MEMORY_LATENCY=160` is a controlled stress test, not a
  measurement of natural SGEMM memory latency.

The SIMX foundation guide and the paper text linked above document further
test procedures and the original evaluation methodology.
