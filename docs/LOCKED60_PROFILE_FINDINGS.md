# Complete physical profile capture: 17 October 2026, 08:15:37

The complete supplied file was read: **515,345 bytes, 3,960 lines**.
SHA-256: `1bf4f52a2ef9d89dbc4b36ac5dade47710a7d896569ca9393175e64fcecdcc34`.
It is the already tested r27 / 0.77.0-rc1 runtime with **profile=1**,
phase timing enabled, 640×360 internal rendering and 1785/614.4/1600 MHz clocks.
These are profiled gameplay measurements, not an unprofiled before/after test.

All **110 complete frame windows / 16,499 measured frames**, all **28 block
snapshots**, both dispatcher profile forms, all 36 slow reads and 28 hitch
records are retained in the accompanying JSON/CSV. Final swap count is 16,573;
the first initialization frame and final partial 73-frame timing interval are
not a complete exclusive frame window. The final profile snapshot does cover
that tail. `PASS=1`, audio failures=0 and RAM droppedBytes=0 describe this session
and do not establish every gameplay condition or long-run stability.

## Resource boundaries and sustained frame costs

CABIN graphics / LOGCABIN music load at approximately swap 1427; front-end music
returns at 6450. WILDWEST/WEST graphics / EXTRAIN music load at approximately
7150, returning to front-end music at 11909. SHIP graphics load at approximately
12440, returning to front-end music at 16400. These are ordered resource
observations, not exact match-start/end events.

The following selections exclude load/introduction intervals and retain lighter
end-match windows. The full resource epochs and every excluded window remain
available. They are analytical gameplay-compatible selections, not deterministic
matched workloads.

| Arena / selected swaps | Frames | Wall ms | JIT ms | Geometry ms | GL ms | Audio ms | I/O ms | Main CPU ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Snow 1950–6450 | 4650 | 23.620 | 13.967 | 3.864 | 2.776 | 1.414 | 0.049 | 22.214 |
| Wild West 7650–11850 | 4350 | 24.775 | 15.672 | 3.585 | 2.740 | 1.481 | 0.040 | 23.383 |
| Ship 13050–16350 | 3450 | 24.876 | 14.063 | 3.970 | 3.435 | 1.540 | 0.054 | 23.404 |

The corresponding frame-count/elapsed-wall averages are 42.34, 40.36 and
40.20 FPS **with profiling enabled**. No selected frame exceeded 50 ms; individual
recorded peaks are 32.51, 40.78 and 35.16 ms. Fourteen >50 ms frames occur outside
these selections, during loading/initial uploads. There is no per-frame series
from which to calculate P95/P99 or 16.67-ms deadline misses.

Sampled x87 helper estimates average approximately 1.10, 1.01 and 1.14 ms and
already overlap JIT. SSE helper counts are zero; this does not mean no SSE
instructions executed. Main-thread off-CPU time averages 1.39–1.47 ms. Measured
CPU execution remains the main sustained cost; asynchronous GPU busy time is
not measured. Sustained I/O is small and does not explain 14–16 ms of JIT work.

## Sample quality

All block headers report phaseTiming=1, invalidLedger=0 and crossedWindows=0.
Every clock-read identity and pending-start balance checks out. Overall there
are 1,278,120 completed samples, 12,807 table drops (1.0020%), 19,081 cancellations
(1.4709% of closed/cancelled attempts) and 1,265,313 retained histogram samples.

| Resource epoch | Completed | Table drops | Drop rate | Cancellation rate | Printed top-16 count coverage |
|---|---:|---:|---:|---:|---:|
| Snow | 393636 | 1116 | 0.2835% | 1.4363% | 18.3354% |
| Wild West | 463049 | 2663 | 0.5751% | 1.1907% | 38.7258% |
| Ship | 318258 | 8076 | 2.5376% | 1.8991% | 26.2533% |

Those epoch assignments follow the resource active at the snapshot's close.
Stricter complete gameplay sampling intervals also preserve the same leading
PC families: Snow headers 2400–6000, West 8400–11400, Ship 13800–16200. Their
drop rates are 0.2970%, 0.5830%, 2.4826%, respectively. Ship's initial load
snapshot at 12600 has a 4.2728% drop rate. Lifetime table occupancy and probe
collisions can bias new PCs, so missing costs must not be uniformly rescaled.

Printed count coverage is not time coverage. The full histogram own-time sum is
not exported, so the fraction of CPU or JIT time represented by top 16 is unknown.
The top rows contain no nested-phase ticks in this capture; they identify direct
native execution intervals rather than the long nested host callbacks sampled
by the dispatcher profiler.

## Repeated native block PCs

These are aggregates of **printed retained rows**, including front-end and
transition windows. A missing row is censored, not zero execution. Totals are
sampled milliseconds, not milliseconds per frame.

| Exact block VA | Printed windows / 28 | Samples | Retained own ms | Mean retained own µs | Guest ops per sampled block |
|---|---:|---:|---:|---:|---:|
| 862ED | 25 | 7965 | 8.029531 | 1.0081 | 52 |
| 6EFE0 | 25 | 32738 | 5.076614 | 0.1551 | 15 |
| 6F01F | 26 | 16512 | 4.870677 | 0.2950 | 29 |
| 12A04 | 25 | 12869 | 3.674169 | 0.2855 | 25 |
| 122D1 | 23 | 25532 | 2.571510 | 0.1007 | 15 |
| 6F101 | 25 | 32416 | 2.243852 | 0.0692 | 13 |
| 1236F | 21 | 35899 | 2.094272 | 0.0583 | 3 |
| 6F124 | 23 | 31664 | 1.901198 | 0.0600 | 3 |
| 1230C | 16 | 24544 | 1.694112 | 0.0690 | 5 |
| 6F19B | 21 | 30520 | 1.691927 | 0.0554 | 9 |

862ED, 6EFE0, 6F01F, 12A04 and 122D1 recur in every strictly selected gameplay
sampling window in each arena. Snow additionally repeatedly reports 7BE1B,
7BDE8 and 8C13C; Ship also reports 8C13C. Wild West especially emphasizes
122C0, 1230C, 12324, 1236F, 12390 and 123D3. This is stronger relevance evidence
than the original static code-size percentages or isolated math examples.
It justifies examining the original instructions and faithful inputs at these
PCs. It does not identify all original subsystems without further reverse
engineering, or prove that replacing an entire function is safe.

The 3–5-op blocks have many retained observations. Their outgoing/next-entry
seams may be a meaningful part of measured cost; improving their guest opcode
alone may have limited benefit. Any block combining must preserve control flow,
SMC, bounds/fault behavior and exact instruction budgeting. No such runtime
change was made during this analysis.

## Why dispatcher 84FC0 is not an established computational bottleneck

84FC0 is a **64-byte dispatcher bucket**, covering 84FC0–84FFF. At the final
snapshot it has only **69 of 152,358 accepted dispatch samples (0.04529%)**, yet
27.3% of retained sampled dispatcher wall time. Its mean whole-dispatch duration
is 5.78719 ms, totaling approximately 399.316 ms across those 69 retained samples.
That time can contain an entire native chain plus nested host work; it cannot
be assigned to instructions at 84FC0.

The 600–1200 front-end interval illustrates the problem: two observations average
15.10388 ms and account for 87.8% of retained dispatch sampled wall time. There
are **no slow reads** in that interval. Its mean I/O is 0.0545 ms/frame, while GL
wall time is 14.388 ms and main-thread off-CPU time is 14.8055 ms/frame. This is
consistent with the context spanning rendering/pacing waits, not evidence that
this bucket's guest arithmetic takes 15 ms.

Load intervals ending 1800, 7200 and 12600 also have long bucket observations
and coincide with actual resource reads and the explicit approximately 40-ms
waits. Gameplay intervals still report only one to six bucket observations per
600-frame snapshot, typically 2.1–4.1 ms each, with average I/O approximately
0.04–0.065 ms/frame and no slow reads. Thus asset I/O contributes to particular
loading spikes but is not the sole explanation for long 84FC0 dispatch contexts.
There are no printed top-16 exact block rows at 84FC0; absence is censored and
does not prove zero execution. Prioritize the repeated native block PCs above
over a speculative rewrite of the rare dispatcher bucket.

## Profiling limits and next engineering use

Clock-pair calibration is min=0, max=1, sum=5 ticks across 64 pairs. The timer
granularity is approximately 52.083 ns. Full seam overhead remains uncalibrated;
do not subtract the pair minimum or call a mean block interval a CPU cycle count.
Profile gates execute at every native body seam, so this capture cannot serve
as an unprofiled r27/r25 or candidate performance comparison.

Use the actual repeated PCs to build differential kernel/block replays with
identified live inputs and ownership. Keep the three arena profiles separate,
retain fallback/fault/budget paths, and measure matched real execution before
claiming the 6-ms JIT target. This capture supplies the needed dynamic direction;
it does not demonstrate achieved 60 FPS or an immutable hardware limit.

Artifacts: `physical-profile-quality.json`, `physical-block-profile.json`,
`physical-profile-summary.json` and `profile-phases/locked60_r27_all_windows.csv`.
No runtime or release files were changed.
