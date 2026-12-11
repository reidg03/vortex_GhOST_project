# Vortex GhOST Project Report

**Reid Graham** — CSE 254A

## 1. Introduction and Motivation

Long-latency instructions and dependencies can stall otherwise independent
instructions on a GPU. Traditional CPU out-of-order (OoO) techniques can be
costly to implement in a GPU, in part because of the size and access demands
of the register file. GhOST is a GPU OoO scheduling technique intended to
enable instruction reordering with relatively low hardware cost.

For this project, I implemented a SIMX prototype of GhOST on Vortex 3.0. I
chose the project because I am interested in computer architecture and
implementing out-of-order and superscalar processor designs.

## 2. Implementation

The GhOST SIMX implementation adds a dependence checker (DC), issue buffer
(IsB), and GhOST scheduler between decode and issue. The DC annotates decoded
instructions with dependencies on older IsB entries and instructions still
in flight. Each warp has its own IsB, configured by default for 8 entries.
The time-shared GhOST scheduler selects ready instructions and places them in
that warp's instruction table (ITab), which holds up to 2 ready instructions
by default for consideration by the existing issue pipeline.

### Dependence Checker (DC)

The DC examines the I-Buffer head and adds dependency information. IsB
dependency bits indicate older-instruction RAW, WAR, or WAW conflicts.
Additional source-operand bits reflect scoreboard readiness and conflicts
with in-flight instructions. An instruction is ready when its dependency
bits have cleared.

### Issue Buffer (IsB)

The IsB stores dependency-annotated instructions separately per warp and
tracks their age. Instructions that GhOST does not handle, such as branches
and barriers, remain in the I-Buffer.

### GhOST Scheduler and ITab

The time-shared scheduler selects the oldest ready IsB instruction and
places it in the warp's ITab. The issue pipeline then considers ITab
candidates. More implementation details are in
[01_ghost_simx_implementation.md](z_ghost_project_notes/documentation/01_ghost_simx_implementation.md).

### Key Added and Modified Files

| File or directory | Purpose |
|---|---|
| `sim/simx/ghost.h` | Implements the GhOST dependency checker, per-warp IsB, scheduler/ITab, and pipeline coordination. |
| `sim/simx/core.cpp` | Connects GhOST admission and scheduling to decode, the existing issue path, and completion/hazard updates. |
| `sim/simx/instr_trace.h` | Adds GhOST-related instruction trace metadata used by SIMX. |
| `sim/simx/sequencer.cpp` and `sim/simx/sequencer.h` | Preserve sequencer behavior when GhOST selects instructions out of order. |
| `tests/regression/ghost/` | Standalone regression sources (`common.h`, `kernel.cpp`, and `main.cpp`) test dependency handling, independent-instruction overtaking, and correctness. |
| `z_ghost_project_notes/test_scripts/` | Shell and Python tests for OoO examples and percentages, SGEMM comparisons, and IsB/ITab capacity pressure. |
| `z_ghost_project_notes/documentation/` | GhOST SIMX implementation and test-results documentation. |
| `CSE254A GhOST Project Slides.pdf` | Project presentation. |
| `VORTEX_README.md` | Preserved original Vortex README. |

To see the full changes from the Vortex 3.0 baseline:

```bash
git diff --name-status 4984e61..HEAD
git diff 4984e61..HEAD
```

## 3. Evaluation and Results

The tests show that GhOST can issue independent instructions out of order
while preserving the tested programs' correctness. In the SGEMM sweep,
changing the tested IsB and ITab capacities did not change cycle counts.
The synthetic capacity-pressure test, which deliberately configures a
160-cycle memory latency, does show cycle reductions as IsB capacity grows,
with diminishing returns. Results from that artificial-latency test should
not be interpreted as normal SGEMM performance.

### Out-of-Order Execution: `simple_ooo_demo.sh`

This script prints a GhOST issue trace for a small test containing a load, a
load-dependent instruction, and independent instructions. The baseline trace
below is a recorded reference from `user_notes.txt`; the script itself runs
GhOST only. Issue cycles are per-instruction timestamps, not whole-program
cycle totals. GhOST issues independent instructions `#20` and `#21` before
the older load-dependent instruction `#19` is ready.

| Dynamic ID | Instruction | Baseline cycle | GhOST cycle | GhOST ordering |
|---:|---|---:|---:|---|
| 18 | `LW x5, x10, 0x0` | 330 | 337 | — |
| 19 | `ADDI x7, x5, 0x5` | 388 | 395 | Issued after `#20` and `#21` |
| 20 | `ADDI x6, x0, 0x7` | 389 | 354 | Issued ahead of `#19` |
| 21 | `ADDI x28, x0, 0xb` | 390 | 393 | Issued ahead of `#19` |
| 22 | `ADDI x29, x0, 0xd` | 395 | 402 | — |
| 23 | `ADDI x30, x0, 0x11` | 403 | 411 | — |
| 24 | `ADD x7, x7, x6` | 412 | 420 | — |
| 25 | `ADD x28, x28, x29` | 421 | 429 | — |
| 26 | `ADD x7, x7, x28` | 430 | 438 | — |
| 27 | `ADD x10, x7, x30` | 439 | 447 | — |

### OoO Issue Percentage: `ghost_ooo_percentage.sh`

The runner executes baseline and GhOST SIMX runs for `demo`, `vecadd`, and
`sgemm -n64`. Its analyzer matches per-warp dynamic instructions by UUID and
PC, then counts a GhOST issue event when an earlier instruction in the
baseline order has not yet issued. It excludes issue-candidate events and
measures the full run, including setup and exit instructions.

| Application | Correctness | OoO issue events | Accepted GhOST issue events | OoO percentage |
|---|---|---:|---:|---:|
| `demo` | Passed | 2 | 358 | 0.56% |
| `vecadd` | Passed | 0 | 124 | 0.00% |
| `sgemm -n64` | Passed | 13,654 | 336,904 | 4.05% |

The recorded SGEMM run had about 4% OoO issue events, while `vecadd` had
none. This metric describes issue order, not performance improvement.

### SGEMM Sweep: `ghost_sgemm_sweep.sh`

This sweep runs SGEMM at matrix sizes 64, 128, and 256 with IsB sizes 2/4/8
and ITab sizes 2/4. It skips configurations where ITab is larger than IsB.
All 18 baseline/configuration cases passed.

| Matrix (-n) | Configuration | Instructions | Cycles | IPC | Cycle delta vs. baseline |
|---:|---|---:|---:|---:|---:|
| 64 | Baseline | 336,904 | 1,579,083 | 0.213 | — |
| 64 | GhOST IsB=(2,4,8), ITab=(2,4) | 336,904 | 1,590,470 | 0.212 | +11,387 |
| 128 | Baseline | 2,494,472 | 11,646,408 | 0.214 | — |
| 128 | GhOST IsB=(2,4,8), ITab=(2,4) | 2,494,472 | 11,672,792 | 0.214 | +26,384 |
| 256 | Baseline | 19,152,904 | 89,312,866 | 0.214 | — |
| 256 | GhOST IsB=(2,4,8), ITab=(2,4) | 19,152,904 | 89,238,510 | 0.215 | -74,356 |

All tested capacities produced the same total cycles for a given matrix size.
GhOST was slower than baseline at `n=64` and `n=128`, and 74,356 cycles
faster at `n=256` (about 0.08%). The full results are also in
[02_ghost_tests_results.md](z_ghost_project_notes/documentation/02_ghost_tests_results.md).

### IsB and ITab Capacity Pressure: `ghost_capacity_sweep.sh`

This synthetic test uses pressure levels 4/8/16 and sweeps IsB sizes 4/8/16/32
with legal ITab sizes 1/2/4/8. It sets
`VX_CFG_PLATFORM_MEMORY_LATENCY=160` cycles. The counters below cover the
test's marked region, not the whole application. Every case passed; ITab
choices had identical cycle counts at each pressure and IsB size.

| Pressure | Region instructions | Baseline region cycles | IsB=4 cycles | IsB=8 cycles | IsB=16 cycles | IsB=32 cycles |
|---:|---:|---:|---:|---:|---:|---:|
| 4 | 56 | 2,050 | 2,022 | 1,880 | 1,880 | 1,880 |
| 8 | 58 | 2,264 | 2,236 | 2,200 | 2,094 | 2,094 |
| 16 | 59 | 2,653 | 2,625 | 2,589 | 2,483 | 2,483 |

Maximum observed IsB occupancy and ready count:

| Pressure | IsB sizes | Max occupancy | Max ready |
|---:|---|---|---|
| 4 | 4 / 8 / 16 / 32 | 4 / 5 / 5 / 5 | 4 / 4 / 4 / 4 |
| 8 | 4 / 8 / 16 / 32 | 4 / 8 / 13 / 13 | 4 / 8 / 8 / 8 |
| 16 | 4 / 8 / 16 / 32 | 4 / 8 / 15 / 15 | 4 / 8 / 15 / 15 |

The test demonstrates that IsB capacity can affect region cycles under
artificially long memory latency, with diminishing returns once the buffer
is large enough for the workload. These results should not be read as natural
SGEMM performance.

### SGEMM `-n256` Cycle Reduction: `ghost_cycle_reduction_example.sh`

This focused comparison runs baseline, GhOST, and GhOST forced in-order to
separate the observed scheduling benefit from the cost of enabling GhOST.
All runs passed.

| Configuration | Correctness | Instructions | Cycles | IPC |
|---|---|---:|---:|---:|
| Baseline | Passed | 19,152,904 | 89,312,866 | 0.214 |
| GhOST IsB=16, ITab=4 | Passed | 19,152,904 | 89,238,510 | 0.215 |
| GhOST forced in-order, IsB=16, ITab=4 | Passed | 19,152,904 | 89,595,281 | 0.214 |

GhOST used 74,356 fewer cycles than baseline; forced in-order used 282,415
more. Both differences are less than 1% of the baseline total.

## 4. Artifacts and Reproduction

Project repository: [reidg03/vortex_GhOST_project](https://github.com/reidg03/vortex_GhOST_project).

### Build from a New Clone

Clone this project repository with its submodules, install the system
dependencies, configure an XLEN=32 build, install the prebuilt toolchain, and
build Vortex. See [docs/install_vortex.md](docs/install_vortex.md) for
platform-specific dependencies.

```bash
git clone --recursive https://github.com/reidg03/vortex_GhOST_project.git
cd vortex_GhOST_project
sudo ./ci/install_dependencies.sh

mkdir -p build
cd build
../configure --xlen=32 --tooldir="$HOME/tools"
./ci/toolchain_install.sh
make -s
```

### Run the Listed Tests

From the repository root:

```bash
./z_ghost_project_notes/test_scripts/simple_ooo_demo.sh
./z_ghost_project_notes/test_scripts/ghost_ooo_percentage.sh
./z_ghost_project_notes/test_scripts/ghost_sgemm_sweep.sh
./z_ghost_project_notes/test_scripts/ghost_capacity_sweep.sh
./z_ghost_project_notes/test_scripts/ghost_cycle_reduction_example.sh
```

The scripts locate the checkout and its `build/` directory, then use the
generated `ci/blackbox.sh` and GhOST configuration flags. The SGEMM sweep and
cycle-reduction test include `-n256` runs and can take a long time.

### Run Another Regression with GhOST

From the build directory, pass GhOST and capacity definitions through
`CONFIGS`:

```bash
CONFIGS="-DSIMX_GHOST_ENABLE -DSIMX_GHOST_ISB_SIZE=8 -DSIMX_GHOST_ITAB_SIZE=2" \
  ./ci/blackbox.sh --driver=simx --cores=1 --warps=2 --app=APP
```
