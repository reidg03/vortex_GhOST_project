# GhOST Test Scripts and Recorded Results

This document summarizes the scripts in [`test_scripts/`](../test_scripts/),
what each one measures, and the results currently recorded for it. It
complements the [implementation guide](./01_ghost_simx_implementation.md).

Results below come from different test revisions and runs. Each table labels
whether the values are a recent run, a previously completed sweep, or an
example copied from [`user_notes.txt`](../user_notes.txt). Do not combine
values from different tables into one performance comparison.

## 1. `simple_ooo_demo.sh`

Runs the `ghost` regression in `simple-ooo` mode with SIMX debug level 3, then
prints accepted issue events with a simple OoO tag. It runs GhOST only; the
baseline trace below is the corresponding reference from
[`user_notes.txt`](../user_notes.txt). Both traces are recorded examples from
that file, rather than a new paired run.

The tag marks the older instruction issued late, while the two younger
independent instructions that bypass it are the OoO instructions in this
example. This is a visual demonstration, not the authoritative OoO percentage
calculator. The `cyc=` values are per-instruction issue timestamps; this
section omits whole-run cycle and IPC comparisons.

The test's instruction sequence is:

```asm
  "lw   t0, 0(%1)\n\t"     // #0: load (stalls dependent t2)
  "addi t2, t0, 5\n\t"     // #1: depends on t0 (RAW)
  "addi t1, zero, 7\n\t"   // #2: independent
  "addi t3, zero, 11\n\t"  // #3: independent
  "addi t4, zero, 13\n\t"  // #4: independent
  "addi t5, zero, 17\n\t"  // #5: independent
  "add  t2, t2, t1\n\t"    // #6: uses t2 + t1
  "add  t3, t3, t4\n\t"    // #7: uses t3 + t4
  "add  t2, t2, t3\n\t"    // #8: combines chains
  "add  %0, t2, t5\n\t"    // #9: final result
```

Baseline issue trace:

```text
cyc=330  wid=0 #18  LW x5, x10, 0x0
cyc=388  wid=0 #19  ADDI x7, x5, 0x5
cyc=389  wid=0 #20  ADDI x6, x0, 0x7
cyc=390  wid=0 #21  ADDI x28, x0, 0xb
cyc=395  wid=0 #22  ADDI x29, x0, 0xd
cyc=403  wid=0 #23  ADDI x30, x0, 0x11
cyc=412  wid=0 #24  ADD x7, x7, x6
cyc=421  wid=0 #25  ADD x28, x28, x29
cyc=430  wid=0 #26  ADD x7, x7, x28
cyc=439  wid=0 #27  ADD x10, x7, x30
```

GhOST issue trace:

```text
cyc=337  wid=0 #18  LW x5, x10, 0x0
cyc=354  wid=0 #20  ADDI x6, x0, 0x7
cyc=393  wid=0 #21  ADDI x28, x0, 0xb
[OoO] cyc=395  wid=0 #19  ADDI x7, x5, 0x5
cyc=402  wid=0 #22  ADDI x29, x0, 0xd
cyc=411  wid=0 #23  ADDI x30, x0, 0x11
cyc=420  wid=0 #24  ADD x7, x7, x6
cyc=429  wid=0 #25  ADD x28, x28, x29
cyc=438  wid=0 #26  ADD x7, x7, x28
cyc=447  wid=0 #27  ADD x10, x7, x30
```

In the baseline, the load-dependent instruction `#19` issues before `#20` and
`#21`. GhOST instead issues those two independent instructions first, then
issues `#19` once its load dependency is ready. This is the reordering the
example is intended to show.

## 2. `ghost_simple_results.sh`

Runs the regression's `simple-ooo` mode once without GhOST and once with
IsB=8/ITab=2. It reports correctness, total instructions, total cycles, IPC,
and scheduler high-water diagnostics if that workload emits them. These are
whole-run counters, including kernel setup and exit.

Measured for this document:

| Configuration | Correctness | Instructions | Cycles | IPC |
|---|---:|---:|---:|---:|
| Baseline | Passed | 46 | 760 | 0.061 |
| GhOST IsB=8, ITab=2 | Passed | 46 | 771 | 0.060 |

## 3. `ghost_capacity_sweep.sh`

Runs the synthetic capacity-pressure kernel at pressure levels 4, 8, and 16.
It sweeps IsB sizes 4/8/16/32 and legal ITab sizes 1/2/4/8, checks output
correctness, and reports region instructions/cycles/IPC and occupancy,
readiness, and ITAB-candidate high-water marks.

This is a controlled stress test: the script sets
`VX_CFG_PLATFORM_MEMORY_LATENCY=160` cycles. Its `REGION` counters isolate the
synthetic kernel sequence; they are not whole-application totals. In the
completed sweep, every case passed and ITAB choices did not change cycles for
the same pressure and IsB size. The table groups those ITAB-identical rows:

| Pressure | Region instructions | Baseline region cycles | IsB=4 cycles | IsB=8 cycles | IsB=16 cycles | IsB=32 cycles |
|---:|---:|---:|---:|---:|---:|---:|
| 4 | 56 | 2050 | 2022 | 1880 | 1880 | 1880 |
| 8 | 58 | 2264 | 2236 | 2200 | 2094 | 2094 |
| 16 | 59 | 2653 | 2625 | 2589 | 2483 | 2483 |

These are region-cycle measurements, not SGEMM results. They show IsB
sensitivity in this deliberately delayed-memory workload, with diminishing
returns as capacity increases.

The maximum observed IsB occupancy and ready count also grew with capacity:

| Pressure | IsB sizes | Max occupancy | Max ready |
|---:|---|---|---|
| 4 | 4 / 8 / 16 / 32 | 4 / 5 / 5 / 5 | 4 / 4 / 4 / 4 |
| 8 | 4 / 8 / 16 / 32 | 4 / 8 / 13 / 13 | 4 / 8 / 8 / 8 |
| 16 | 4 / 8 / 16 / 32 | 4 / 8 / 15 / 15 | 4 / 8 / 15 / 15 |

## 4. `ghost_sgemm_sweep.sh`

Sweeps SGEMM matrix sizes 64/128/256, IsB sizes 2/4/8, and ITab sizes 2/4,
recording correctness, instructions, cycles, IPC, and cycle deltas against
the baseline. It skips configurations where ITab exceeds IsB. The full
configured sweep was run; all 18 baseline/configuration cases passed:

| Matrix (-n) | Configuration | Instructions | Cycles | IPC | vs. baseline |
|---:|---|---:|---:|---:|---:|
| 64 | Baseline | 336,904 | 1,579,083 | 0.213 | — |
| 64 | GhOST IsB=2, ITab=2 | 336,904 | 1,590,470 | 0.212 | +11,387 |
| 64 | GhOST IsB=4, ITab=2 | 336,904 | 1,590,470 | 0.212 | +11,387 |
| 64 | GhOST IsB=4, ITab=4 | 336,904 | 1,590,470 | 0.212 | +11,387 |
| 64 | GhOST IsB=8, ITab=2 | 336,904 | 1,590,470 | 0.212 | +11,387 |
| 64 | GhOST IsB=8, ITab=4 | 336,904 | 1,590,470 | 0.212 | +11,387 |
| 128 | Baseline | 2,494,472 | 11,646,408 | 0.214 | — |
| 128 | GhOST IsB=2, ITab=2 | 2,494,472 | 11,672,792 | 0.214 | +26,384 |
| 128 | GhOST IsB=4, ITab=2 | 2,494,472 | 11,672,792 | 0.214 | +26,384 |
| 128 | GhOST IsB=4, ITab=4 | 2,494,472 | 11,672,792 | 0.214 | +26,384 |
| 128 | GhOST IsB=8, ITab=2 | 2,494,472 | 11,672,792 | 0.214 | +26,384 |
| 128 | GhOST IsB=8, ITab=4 | 2,494,472 | 11,672,792 | 0.214 | +26,384 |
| 256 | Baseline | 19,152,904 | 89,312,866 | 0.214 | — |
| 256 | GhOST IsB=2, ITab=2 | 19,152,904 | 89,238,510 | 0.215 | -74,356 |
| 256 | GhOST IsB=4, ITab=2 | 19,152,904 | 89,238,510 | 0.215 | -74,356 |
| 256 | GhOST IsB=4, ITab=4 | 19,152,904 | 89,238,510 | 0.215 | -74,356 |
| 256 | GhOST IsB=8, ITab=2 | 19,152,904 | 89,238,510 | 0.215 | -74,356 |
| 256 | GhOST IsB=8, ITab=4 | 19,152,904 | 89,238,510 | 0.215 | -74,356 |

Within each matrix size, all tested IsB/ITab combinations had identical total
cycles. Compared with baseline, GhOST added 11,387 cycles at `n=64` and 26,384
cycles at `n=128`, but saved 74,356 cycles at `n=256`. The measured
performance difference is workload-size dependent, with no cycle sensitivity
to the tested buffer capacities.

### `ghost_cycle_reduction_example.sh`

Runs SGEMM `-n256` in three configurations: baseline, GhOST with IsB=16 and
ITab=4, and GhOST forced in-order with those same capacities. This focused
comparison helps distinguish the effect of GhOST scheduling from the
overhead of enabling the scheduler. This is a separate previously recorded
comparison; IsB=16 is not included in the sweep above. The table below is
the output recorded for this test:

| Configuration | Correctness | Instructions | Cycles | IPC |
|---|---:|---:|---:|---:|
| Baseline | Passed | 19,152,904 | 89,312,866 | 0.214 |
| GhOST IsB=16, ITab=4 | Passed | 19,152,904 | 89,238,510 | 0.215 |
| GhOST forced in-order, IsB=16, ITab=4 | Passed | 19,152,904 | 89,595,281 | 0.214 |

GhOST with scheduling enabled used 74,356 fewer cycles than baseline;
forced in-order used 282,415 more cycles than baseline. This separate
three-way comparison includes the forced-in-order reference, which is not
part of the capacity sweep.

## 5. `ghost_ooo_percentage.sh` and `ghost_ooo_percentage.py`

The shell runner executes baseline and GhOST SIMX runs for `demo`, `vecadd`,
and `sgemm -n64`, saving debug logs in `build/ghost_ooo_logs/`. The Python
analyzer reads accepted `pipeline issue` events from both logs, matches
per-warp dynamic instructions by UUID and PC, and counts each GhOST issue event
that occurs while an earlier baseline event from that warp remains unissued.
It excludes issue-candidate events. The percentage is:

```text
OoO issue events / accepted GhOST issue events * 100
```

The metric covers the full SIMX log, including setup and exit events; it is
not kernel-region-only.

| Application | Correctness | OoO issue events | Accepted GhOST issue events | OoO percentage |
|---|---:|---:|---:|---:|
| `demo` | Passed | 2 | 358 | 0.56% |
| `vecadd` | Passed | 0 | 124 | 0.00% |
| `sgemm -n64` | Passed | 13,654 | 336,904 | 4.05% |

These are completed SIMX runs with one core and two warps, using GhOST
IsB=8/ITab=2. The per-app logs are retained under the build directory for
inspection.

## 6. `test_ghost_ooo_percentage.py`

This unit-test file checks the analyzer without running the simulator:

| Check | Result |
|---|---:|
| Counts 3 OoO events for baseline order `1,2,3,4,5` and issue order `1,3,4,5,2` | Passed |
| Counts zero for an in-order stream | Passed |
| Keeps separate warps independent | Passed |
| Matches repeated PCs by dynamic UUID | Passed |
| Rejects baseline/GhOST event-stream mismatches | Passed |
| Ignores issue-candidate events and parses accepted issues | Passed |

Run these checks from the scripts directory with:

```bash
python3 -m unittest -v test_ghost_ooo_percentage.py
```

## 7. Reading the results

- Total application cycles and region cycles measure different scopes. The
  capacity test reports region counters; the other performance tables report
  full-run counters.
- The capacity sweep's artificial memory latency is useful for exposing IsB
  sensitivity, but should not be presented as a natural SGEMM latency result.
- The SGEMM results include a bounded `n=64` comparison and one recorded
  `n=256` comparison, not the complete capacity sweep.
- The simple-OOO trace demonstrates reordering; OoO counts and whole-run
  performance are separate metrics.
