# r24 hardware evidence, changes and validation

The r23 baseline is preserved. Supplied four-player log SHA-256:
b79310c84af5f0f44900ede75054c418ce3b97f6d57433ad73831bc34dc773d3.
Its r16/0.68.0 banner is expected: r23 intentionally retained that engine core.

## Actual Switch measurements

At swap 3000 the 150-frame window measured 36.07 FPS / 27.73 ms/frame:

| Existing timer | ms/frame |
|---|---:|
| Unattributed otherMs | 18.15 |
| Render preparation | 4.62 |
| GL draw submission | 2.07 |
| Audio | 1.74 |
| Texture work | 0.71 |
| EGL presentation | 0.23 |
| Upscale call wall time | 0.21 |

These are the old overlapping timers, not a complete CPU/GPU partition. Reads
were 0.070 ms/frame, with no file opens or stale JIT blocks in that window.
Nearby sustained windows have about 0.048–0.113 ms of reads/frame. The full log
retired 1,784,055,394 JIT instructions out of 1,784,071,669 guest instructions;
13,010 compiles were first-time, 65 conflicts, zero stale, no M1 fallback. The
single initial cache flush is not ongoing cache thrash. RAM logging was active
and the clean-exit footer reported no lost bytes.

Loading is separate: swap 5 took 141.26 ms (136.083 ms reads); swap 2576 took
187.22 ms (118.139 ms reads and 32.112 ms opens). These stalls deserve a separate
I/O comparison; buffering changes cannot establish a sustained-four-player fix.

## Attribution limits

Repeated file reads/uploads, interpreter execution and JIT invalidation storms
are not the main explanation in these measured steady windows. The old otherMs
includes JIT, dispatcher, platform callbacks, file work, sleeps and untimed GL
calls. Clears and target switches were outside the render timers. Linked native
chains also execute host callbacks before returning; timing the entire chain
would incorrectly classify its rendering/audio as JIT computation.

Low EGL/draw CPU time does not prove low GPU execution time. Long menu upscale
calls may include presentation-related waiting; they do not establish an expensive
copy. No GPU busy/timer data or cycle samples exist in this log. GLES2 is not
established as the limit, so no deko3d/Vulkan conversion is included. Four active
characters are not assumed to imply four separate camera renders.

## Bounded optimization grounded in the actual workload

The slow window recorded 38,637.5 FP publications and 14,980.3 register-reuse
bridges/frame. r23 emits two four-instruction diagnostic counter updates per
publication and one per bridge. Default r24 omits these sequences: an inferred
369,021.2 diagnostic ARM64 instructions and 92,255.3 global counter stores/frame,
plus their corresponding loads. Counts come from real execution and reviewed
emission, not a synthetic FPS projection. They do not explain the full 18 ms.

Register publication, dirty-state writes, rounding, exception fallback, FP
calculations and retirement are unchanged. math_counters=1 restores the old
statistics at JIT compilation time for a same-NRO comparison. Old math lines
say counters=0 when disabled; zeros then mean uncollected statistics, not no FP
work. No new vector translation, geometry cache, streaming, gameplay or timing
policy change is included.

## New measurements and interpretation

[exclusive] partitions main-thread WALL time. Its ownership buckets sum to
accountedMs=wallMs, including checkpoints inside a still-active JIT -> host ->
Swap call. jitMs excludes measured host callbacks but includes instruction
helpers/guards; compileMs covers translation, dispatchMs cache/link dispatch,
and interpreterMs fallback interpretation. hostMs includes kernel/platform
bridge work. GL upload/draw/clear/target/copy regions are glMs; CPU geometry and
texture work are prepMs/textureMs. presentMs covers EGL swap. Reads/opens,
explicit kernel sleeps, audio, polling, diagnostics and outer runtime work have
separate buckets. glMs includes CPU setup inside those regions: it is not GPU
busy time or pure driver cycles.

[thread-time] reads scheduled main-thread CPU ticks once per reporting window,
when supported. offCpuMs includes scheduling, blocking and synchronization, not
exclusively GPU waits. Failure is available=0, not zero CPU use. Process memory
availability is reported separately.

[helper-sample] times one in 64 x87-batch/SSE helper calls. Estimates overlap
jitMs: do not add them to the partition. Systematic sampling can be biased by
periodic workloads, so this screens helpers rather than measuring exact per-op
cost. Timer overhead is not assumed zero; clock reads/frame are reported and
phase_timing=0 isolates it in the same binary.

The next hardware trace distinguishes native execution/helper cost from host
polling, compilation, sleeps or graphics call-region waits. A high jitMs still
does not identify individual game simulation functions; targeted follow-up would
be required. High glMs/offCpuMs needs GPU/driver correlation before choosing a
backend. Exact attribution of all 18 ms is not yet complete.

## Completed validation

- Candidate ARM64 JIT differential suite: 91,168 cases, zero mismatches.
- 20 FP/SSE workloads compared with r23 in three modes: counters off, counters on,
  and timing on. CPU state, flushed FP image, memory and retired guest steps
  match. Register-reuse bridges, cross-block paths and masked divide-by-zero
  are covered. With counters on, generated instruction counts match r23; off,
  the diagnostic stores disappear. These are ISA tests, not multiplayer simulation.
- Both input layouts/four slots: 524,288 button states, axes, packets, stack and
  disconnect behavior. OS pad polling is stubbed; wireless pairing is untested.
- Real ARM64 first-swap/log callbacks: 4,096 chunks, zero gameplay diagnostic
  file writes/flushes; overflow and clean-exit saving checked. Failed r22 makes
  4,096 writes/flushes in the comparison.
- Ledger: nested scopes spanning frame checkpoints, exact wall sum, disabled
  mode without clock reads, one million iterations and configuration parsing.
- Python/native Windows patch core: upgrades from r23 and original working NROs,
  both layouts, unchanged prepared assets, preserved settings/saves and damaged
  NRO rejection. Fingerprints retain r23 and select matching patch tables.
- Source-change audit, ELF/NRO code/data equivalence, archive CRCs and hashes.
- Clean rebuild from the exported source ZIP: all 73 translation units rebuilt;
  private source regenerated from the owned XBE matches. The rebuilt runtime
  program matches the tested NRO except GNU build-ID metadata; launcher assets
  also match. No game assets are included in the exported source.

No Switch GPU/SD/scheduling, sound output, complete multiplayer match, all-map or
extended hardware test is simulated here. Synthetic tests are correctness gates.
There is NO measured r24 Switch FPS result or established improvement yet. One
conservative candidate is supplied; the slowdown is not declared fixed. See
INSTALL.md for the exact next capture and isolation settings.
