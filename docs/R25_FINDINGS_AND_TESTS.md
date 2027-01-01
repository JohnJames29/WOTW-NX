# r25: evidence, implementation and validation

## Status and preserved baseline

One consolidated recommended hardware candidate: r25 / 0.75.0-rc1.
No r25 Switch FPS, GPU rendering or long-match stability result exists.
r23 and r24 source, settings and NROs remain preserved outside this source tree.

Candidate NRO SHA-256:
34e226a87ba7470eefb7328074540f3de3682b01cf0479891b916a1d20209244

Tested ARM64 ELF SHA-256:
50e0128601b720d5ba050cb03003559ed1258e4fe0f89ecfec2e746d61985f2e

The package checks compare ELF .text/.rodata/.data against the delivered NRO.
The source rebuild check separately regenerates private code from the owned
Xbox XBE and allows only GNU build-ID metadata differences in the NRO program.

## What the actual Switch evidence establishes

The user identified the r24 scenario as Kitchen, four Tom characters, original
Nintendo Switch. The supplied swap-3750 excerpt spans 150 frames:

| Measurement | ms/frame |
| --- | ---: |
| Total wall time (34.10 FPS) | 29.329 |
| JIT execution | 18.610 |
| Geometry preparation | 5.104 |
| OpenGL call regions | 2.537 |
| Audio | 1.575 |
| Textures | 0.595 |
| Dispatcher | 0.305 |
| Other host hooks | 0.240 |
| Present | 0.177 |
| Input polling | 0.097 |
| Reads | 0.066 |
| Compilation | 0.007 |
| Interpreter | 0.011 |

Main-thread scheduled CPU time was 27.860 ms and off-CPU time 1.469 ms.
The sampled x87 estimate was 5.622 ms (26,138.3 helper calls/frame); SSE was
0.815 ms (44,374.7 calls/frame). **These overlap JIT and are not added to it.**
Clock reads were 11,176.1/frame; diagnostics themselves measured 0.004 ms.

The final log reported zero stale blocks, zero side exits, zero emission
failures, no M1 fallback and one initial flush. Reads/opening/cache evictions
do not explain this sustained window. JIT/guest execution is the largest
measured target. GLES2 is not established as the dominant limitation.
GL call wall time is not a measurement of asynchronous GPU busy time.

The hardware excerpt does not include a complete hot-PC/frequency trace.
The original math routines below prove reductions in relevant real code, but
their frequency in this match is not known. The remaining 18.610 ms cannot be
predicted from unweighted instruction counts. No whole-match FPS estimate is
derived from them.

## Retained implementation

1. **x87:** allow guarded one/two-operation native islands, signed FILD16/32 and
   FI arithmetic/compare. Emit normal/zero FUCOMPP through the verified double
   compare/pop path. Remove redundant stack/tag/head publications when the
   compile-time plan proves them unnecessary. Original opcodes/descriptors,
   rounding/control-word checks, exceptional values, bounds checks, transactional
   terminal stores and fallback remain authoritative. The C++ x87 semantics
   implementation is byte-identical to r24. FILD64 retains its original path.
2. **Packed SSE:** emit MOVAPS, ADDPS, MULPS and SHUFPS directly using the same
   NEON arithmetic as the existing helper. Keep memory bounds/alignment/alias
   and watched-store fallback. Use caller-volatile v24..v26, outside live x87
   registers; use direct XMM byte-offset addressing and reuse identical operands.
   Mixed x87/SSE/block-boundary tests check register liveness and retirement.
3. **Integer JIT:** emit immediate shifts/rotates and CDQ/CWD directly. Preserve
   zero counts, flags and undefined-flag behavior of the existing engine.
   Constant-address scalar stores use proven bounds while checking live first
   and last SMC guard lines on every store. No instruction accounting is skipped.
4. **Geometry:** stage 28-byte vertices instead of 40-byte vertices, retaining
   packed RGBA8 with normalized GLES attributes at all three binding sites.
   Decode directly into the final frame span after texture/flush barriers.
   Combine maximum-index/remapping work and write triangles directly in unique
   space. Hoist lighting decisions and skip normals that cannot affect output.
   Position skinning, order, weights, transforms, depth/alpha and shaders remain.
   No guest geometry is retained across draws or compared in full to validate
   a cache hit. Vertex staging/upload bytes decrease 30%.
5. **Audio:** hoist invariant channel/gain/type/loop calculations outside the
   inner sample loop. Sample arithmetic and order, queues, completion, rates,
   pumping, synchronization and audio output APIs remain unchanged.
6. **Reads:** retain partial immutable-file cache spans, read only missing
   requested bytes, coalesce adjacent misses and skip a seek when the per-handle
   physical cursor is known. Cache hits do not change that cursor. External
   seeks/flushes/writes invalidate it, including an early guest-memory fault on
   the write path. Writable/unbound handles retain the old single seek/read.
   Cache budget remains 64 MiB; metadata is bounded. No read-ahead/threading.
   Add seek/partial-hit counts and the first 64 reads exceeding 5 ms, with relative
   game asset names, offsets and sizes rather than personal source paths.

No simulation, physics, AI, player-count, game-speed, shader, renderer backend,
clock-policy, save format or asset-conversion change is used to obtain the gains.
The r24 exclusive ledger and first-swap RAM logging remain.

## Development measurements — not Switch FPS

All ARM64 numbers below count executed instructions, including helper work
where stated, with cold compilation excluded. Unicorn models instruction
execution, not Cortex-A57 cache/memory latency or Switch scheduling.

| Original Xbox routine / controlled normal inputs | r24 instructions | r25 instructions | Reduction |
| --- | ---: | ---: | ---: |
| Vector length, 0x111f0 | 70,538 | 70,538 | 0% |
| Normalize, 0x11220 | 105,782 | 83,903 | 20.7% |
| Normalize, 0x11260 | 110,831 | 84,134 | 24.1% |
| Cross product, 0x112b0 | 51,908 | 51,512 | 0.8% |
| Matrix/vector, 0x112f0 | 89,119 | 72,883 | 18.2% |

These original instruction streams execute in both production ARM64 engines.
The 990 differential cases cover controlled vectors/matrices and six x87 control
words; complete checked CPU/FPU/memory/retirement results match.

Other controlled results:

- Mixed x87/SSE workload, 4,096 iterations: 8,142,095 -> 2,862,735 ARM64
  instructions; packed-only loop: 4,296,812 -> 3,493,996. These are synthetic
  instruction mixes, not four-player simulation or gameplay frequency weights.
- Short separated x87 operations, 256 iterations: 277,647 -> 102,029.
  FILD32 sequence: 164,475 -> 49,269. FILD64 and exceptional divide workloads
  retain identical counts. Small wins and unchanged cases are retained in JSON.
- 185 real XBE integer snippets in four seeded states: 83,866 -> 75,782
  aggregate warm ARM64 instructions. No dynamic frequency weighting.
- Compiled geometry draw for the largest tested Tom part: lit 456,823 ->
  347,974; unlit 412,779 -> 234,684. These are source-extracted devkitA64/GCC
  draw paths, excluding output capture from the reported draw count.
- Four-copy Tom geometry host CPU replay: 0.493181 -> 0.391656 ms per constructed
  frame in the recorded run. Controlled matrices; no GLES, game simulation or
  asset streaming. Host timing is noisy and is not a Switch frame-time estimate.
- Actual production ARM64 audio APIs/mixer: 6,607,516 -> 3,231,688 instructions
  across 48 blocks, with 98,304 identical PCM samples and checked guest status.
  Host replay separately compares 12,288,000 PCM samples across 6,000 blocks.
- Asset-read stress: 206,640 -> 30 seeks (206,610 avoided). A partial-hit request
  reads 32,768 disk bytes instead of 65,536. These are controlled access patterns
  against an owned asset, not measured Switch SD latency or match savings.

Translation-size tradeoff: a static census requested 40,957 potential .text
entries, including unreachable padding/data and overlapping entries. Both
engines emitted 32,094 blocks, declined 8,863 at classification and had zero
emission failures/flushes. Peak code residence increased from 25,503,532 to
28,480,908 bytes within the unchanged 33,554,432-byte cache. Largest block:
5,377 words, below the 8,192-word assembler cap. This is a capacity check,
not real cache churn: indirect-only targets, bundled library sections, actual
reachability and dynamic ordering are not fully represented.

## Regression checks

Machine-readable results in validation/ are the release gates.

- 91,168 production JIT self-test cases, zero mismatches.
- 28,236 integer/retail-stream differential cases, including flags, count edges,
  CDQ/CWD, bounds, watched stores, self-modifying scalar stores and step limits.
- 9,475 packed-SSE emitter/helper comparisons: register combinations, shuffle
  controls, bounds/alignment/store guards, NaNs, subnormals, FPCR/FPSR modes and
  x87-register sentinels. Production mixed-JIT checks supplement this isolated
  emitter test.
- 1,508 x87 edge cases, 343 FUCOMPP cases, 990 original math-routine cases,
  18 FP workloads and 20 mixed JIT workloads. Exceptional values, control words,
  raw extended state, memory faults, tags and guard fallbacks are included.
- Five dense 96-island stress cases, zero emitter failures. Counter-off/on and
  phase-timing modes preserve checked state/memory/guest retirement in 20
  workloads per mode. Counter-off makes no optional generated counter stores.
- 4,236 real character/arena mesh parts, 106,069 CPU comparisons and 83,490,615
  referenced vertex comparisons. UI, particles, lighting, skinning, render
  targets, malformed spans, primitive order and long flush/merge segments.
  Twenty source-extracted ARM64 geometry comparisons supplement host coverage.
  Replay constructs pushbuffers using real mesh bytes; it is not a captured
  complete world pushbuffer or animation trace.
- 1,007,716 index/color checks, including the full 65,536-index range.
- Geometry and asset differential suites pass AddressSanitizer and UBSan with
  no diagnostics; the asset suite checks 533,289 cases, EOF, eviction, sparse
  valid spans, invalidation, cursor changes and uncached writable behavior.
- 524,288 input button states across four slots and both layouts, including
  axes, packets, guest stack and disconnects. Only OS pad polling is stubbed.
- Python and native Windows patch-core upgrades pass with r20, r23 and r24
  backups, preserving settings, saves and prepared assets and rejecting a
  modified NRO before changing game files.
- Actual ARM64 logger/first-swap check: 4,096 writes remain in RAM with zero
  gameplay file writes/flushes; overflow and clean-exit tail saving pass. The
  failed r22 binary demonstrates 4,096 writes plus 4,096 flushes in this test.
- One million nested ledger iterations conserve exclusive time across frame
  boundaries; disabled phases perform no clock reads. Source audit protects
  the RAM activation, input function, GLSL, x87 C++ core, ledger and audio
  outside the mixer. All other runtime files remain unchanged.
- Clean public-source rebuild and delivered-NRO/ELF identity checks are required
  by the packaging gate. Public archives exclude owned assets, game-derived
  generated routines, development fixtures, host binaries and private logs.

## Discarded changes and limits

A lazy-operand-load x87 C++ batch experiment increased controlled ARM64 work by
about 0.8–13.8% and was reverted. An FILD64 fast path improved normal cases but
increased refused/fallback cases by about 17.7–30%; it was removed. Their
checkpoints remain private development history, not runtime deliverables.
The failed r22 world cache and its full-buffer comparisons are absent.
No Vulkan/deko3d rewrite was justified by the available measurements.

The existing engine has a known limitation: x87 stores into translated code take
its old guarded helper path, which does not invalidate SMC generations. This
pass preserves that behavior; the corresponding test verifies fallback
selection, not general x87 self-modifying-code correctness. No supplied gameplay
evidence establishes that this path occurs in the match. Scalar/SSE watched
stores are checked separately.

CPU-expanded colors match the checked channel ratios, but normalized GLES
attribute conversion/interpolation can round differently on a physical driver.
Pixel equivalence cannot be established without the Switch. No GPU timing,
wireless pairing, audible playback/sync, all-arena gameplay or long-running
Horizon leak/crash test is claimed by these host/ARM64 replays.

Cold first reads and synchronous opens remain SD-bound; the retained cache
cannot eliminate all loading stalls. Actual code-cache behavior and sustained
four-player speed require the consolidated hardware comparison in INSTALL.md.
There is no demonstrated hardware limit or claim that 60 FPS is attainable.
