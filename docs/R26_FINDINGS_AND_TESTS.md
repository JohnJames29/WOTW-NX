# r26 final polish: evidence, retained changes and limits

## Status

r25 is the current best-known hardware-tested baseline, preserved read-only with
its ELF, public/private source, INI and the complete supplied hardware log.
r26 / 0.76.0-rc1 is one consolidated candidate. It has no physical Switch result.

Candidate NRO SHA-256:
e37156e3ff9f2f99120af6ab5b1299ff550ab9589dcdcc08ce10ff93ec854217

Tested ELF SHA-256:
84b0a060daee2bb3a8b6f2382fee256c5f3d1b862b78757e3a081684f2ca872f

## Complete hardware-session analysis

The full r25 log SHA-256 is
35b604591e5602a6e63d3c8fbbfa6a6c4df38d45a18e3029f822b17d312c0263.
All 103 complete timing windows are retained in polish_r25_hardware.json and
polish_r25_all_windows.csv. Match ranges below are analytical selections inferred
from resource loads and sustained geometry/CPU work, not exact match markers.
Lighter end-of-match periods remain included; transitions/menus are retained
separately. These are frames divided by summed wall time, not averaged FPS.

| Analytical interval | Swaps | Windows | Mean ms | Aggregate FPS |
| --- | --- | ---: | ---: | ---: |
| Kitchen 4P | 2550–6450 | 27 | 19.938 | 50.15 |
| Snow 4P | 7650–11250 | 25 | 25.707 | 38.90 |
| Snow 1v1 | 12600–15150 | 18 | 19.969 | 50.08 |

The remaining 33 windows include menus, loading and transitions. The full rows
make every selection inspectable. Individual demanding Kitchen windows reach
23.024 ms; Snow 4P reaches 31.262 ms / 31.99 FPS at swap 9150, with 19.005 ms JIT,
4.977 prep, 3.195 GL, 1.789 audio, 0.054 reads and 29.605 scheduled main CPU.
Snow 1v1 at swap 14100 reaches 22.820 ms / 43.82 FPS, with 11.659 JIT, 3.576 prep,
3.333 GL and 1.449 audio. No selected sustained gameplay window exceeds 50 ms
in the logged latency counters; this does not mean every frame was evenly paced.

Snow 4P selected means are 15.326 ms JIT, 4.211 prep, 2.708 GL, 1.061 textures,
1.577 audio and 0.056 reads. Snow 1v1 means are 11.036 JIT, 3.159 prep, 2.458 GL,
1.456 textures and 1.251 audio. The x87 estimate at swap 9150 is 1.804 ms/8,881 calls
per frame; at swap 14100 it is 0.448 ms/1,590 calls. SSE helper calls are zero.
These estimates overlap JIT and must not be added.

At 9150/14100, texture hashing reads 2.57/4.19 MiB per frame while almost every
request is already a texture-cache hit. This justifies reducing repeated raw
texture resolution inside an immutable host callback. Cold bytes are still
checked across callback boundaries. The full log contains 25 reads over 5 ms,
mainly loading/transition work. These and the 8 >50 ms frames in unassigned
windows are separate from the sustained combat bottleneck.

Snow's resource sequence loads SNOW sound, GFX/CABIN graphics and LOGCABIN music.
CABIN world data has 653 parsed mesh parts / 54,085 index references / 33,708
vertex windows; Kitchen has 339 / 28,541 / 17,186. This is whole-asset complexity,
not a captured visibility list. The log similarly shows more non-skinned work:
at swap 14100 roughly 43,339 decoded vertices and 4,426 skinned, versus 33,668 and 14,172
in the Kitchen swap 3750 window. Different events/cameras are not identical workloads.

The final log records 15,139 emitted blocks, zero emission failures/stale blocks/
side exits, one initial code/block flush, no M1 fallback, 658 texture uploads,
zero audio failures, clean exit and no lost RAM-log bytes. Changing JIT cache
architecture, asynchronous loading, pacing/game speed or renderer backend is
not supported by evidence of a problem there. GL call regions can include
driver waits; the log does not measure asynchronous GPU busy time.
The observed r25 clock window reports 1785 MHz CPU, 614.4 GPU, 1600 memory; the
existing policy remains unchanged. No new clock request is introduced.

## Changes retained after internal cycles

**CPU/JIT.** Register-only packed-SSE sequences share up to seven native XMM
registers (v24..v30, v31 shuffle scratch) within one run. Dirty XMM values are
published before any memory/non-SSE/helper/block boundary; eight-register
cases retain the per-operation path. Live x87 v0..v23 and host FPCR/FPSR behavior
are preserved. Guest instruction accounting and stop budgets are unchanged.

Integer RAM loads/stores use native UXTW register addressing after the same
bounds check. This removes one address-add instruction per applicable access,
retaining alias/fault fallback and first/last live 64-byte SMC checks.
IMUL32 uses a signed 64-bit product and the same CF/OF rule; SETcc reads exactly
the existing condition bits and preserves other flags/register bytes.

x87 bridges reuse only statically proven empty tags while their resident context
is valid. Register permutations are scheduled at compile time, including cycles.
C1 clearing uses one bitfield instruction. A guarded single FNSTSW AX reads
status without unrelated stack/shadow setup; disabled-fast/nondefault conditions
retain the helper. No rounding, value, memory or control-word proof is relaxed.
x87_fast.cpp and the exact core are unchanged.

**Geometry.** Unskinned non-particle draws select index/UV/color paths once per
draw. Character position/normal skinning and all particle/UI paths stay intact.
Pushbuffer static vertices use the equivalent selected decoder. Packed/single/
range index packets expand with bounded resize/copy rather than repeated
push_back checks. No geometry survives a draw; no full-buffer cache comparison,
new vertex layout, shader change or reduced visible content is introduced.

**Texture work.** A 16-byte stack memo reuses only consecutive identical
offset/format/palette requests within one synchronous runPushBuffer callback.
Fixups complete first; guest execution cannot interleave and the parser/render
functions do not write guest texture bytes. Failure is never cached. The memo
dies at callback exit, so in-place changes between callbacks are hashed again.
Hash function, decoding, upload barriers, cache budget and persistent mutation
policy are unchanged. Request/cache-hit statistics still include these hits.

**Stability.** A guarded first load can fault before anything retires. r25 treated
this as an impossible empty block and called _Exit(0xe7). Twenty-one test cases
reproduce that exit. r26 returns the ordinary guest-memory fault and removes
the provisional instruction before adding retirement, avoiding uint32 underflow.
This is a defensive defect found by tests, not a hardware-observed Snow crash.

## Before/after development evidence

These are ARM64 instruction counts or host CPU replays. They do not model
Switch cycles, real instruction frequencies, GPU execution or match FPS.

| Workload | r25 | r26 | Scope |
| --- | ---: | ---: | --- |
| 32 IMUL operations | 1,014 | 791 | Warm ARM64, includes dispatch |
| 32 SETcc operations | 1,078 | 583 | Warm ARM64, includes dispatch |
| Separated x87 operations, 256 loops | 102,029 | 95,885 | ARM64 synthetic |
| Original cross-product routine | 51,512 | 50,588 | ARM64 controlled inputs |
| Original matrix/vector routine | 72,883 | 71,728 | ARM64 controlled inputs |
| Largest tested CABIN static part | 78,795 | 68,855 | Compiled ARM64 draw, controlled matrices |
| Largest tested Kitchen static part | 98,119 | 83,162 | Same method |
| CABIN entire-world host replay ms | 0.393806 | 0.349196 | CPU only; constructed workload |
| Kitchen entire-world host replay ms | 0.214432 | 0.187346 | CPU only; constructed workload |
| Repeated raw-texture resolver calls | 48,000 | 3,000 | 3,000 callbacks×16 equal requests |
| Texture bytes hashed in that test | 3,145,728,000 | 196,608,000 | All bytes checked each callback |
| Packed index host stress ms | 90.175 | 2.814 | 20,000 constructed packets |

Other rows, including unchanged cases, are in JSON. Real executable SSE runs show
smaller reductions (roughly 1.5–3% including dispatch); the 32-bit integer snippets
from the existing shift suite remain unchanged. Audio has identical 3,231,688
instructions/98,304 PCM samples in its production ARM64 comparison.

Across 40 compiled geometry cases, character draw instruction counts decrease
about 1–2.5%; static cases vary by layout, including about 1.3% more instructions
for one path and reductions up to 32%. Whole-world host replays improve, while
the four-copy Tom host result varies by less than 1%. These are not uniform
speedups and do not predict gameplay. No claim is made that every possible
instruction layout is faster.

Static code census:40,957 potential .text entries, 32,094 emitted blocks, 8,863
classifier declines on both versions. Zero emission failures/flushes; peak
resident native code falls from 28,480,908 to 27,941,140 bytes within the unchanged
32 MiB cache, largest block5,205 words below 8,192. This includes unreachable
padding/data and overlaps, omits some indirect-only/library targets and cannot
predict dynamic cache churn. No new cache-size requirement.

## Correctness and stability coverage

Final reports are bound to the delivered ELF/runtime or exact extracted source.
The source audit allows only six modified runtime files and three new helpers;
101 runtime files remain byte-identical to r25. Input, shaders, audio, file cache,
configuration, logging and C++ FP semantics are protected.

- 91,168 production JIT self-tests, zero mismatches.
- 37,424 IMUL/SETcc differential cases, 2,324 new SSE-run cases and 1,634 integer
 memory cases. Includes aliasing, bounds, unaligned accesses, signed loads,
 all condition-bit combinations, byte destinations and stop/block boundaries.
- 28,236 existing integer/SMC/retirement cases; 9,475 isolated SSE comparisons.
- 1,508 FP edges; 2,048 bridge permutations/helper invalidations; 2,218 FNSTSW
 cases across 123 status patterns and 9 control words; 990 original math-routine
 cases; 343 FUCOMPP cases; 18 FP and 20 mixed workloads; five dense island cases.
 Counter-off/on and timing modes preserve checked state/retirement.
- 9,385 real mesh parts, 234,806 differential cases, 178,439,760 referenced vertices,
 plus 40 source-extracted devkitA64 ARM64 geometry comparisons. Includes full
 Tom/costume/other-character meshes and XMF1/2/3 world meshes, bounds failures,
 render targets, skinning weights, particles, UI and long buffer/merge segments.
 Controlled matrices/constructed packets are not a captured animation/match.
- 36,000 index-packet cases; 64,002 texture memo cases; a three-callback actual
 parser replay verifies unchanged draw/texture choices, rechecking at callback
 boundaries and failed-request retries. Native sanitizer suites check geometry,
 index expansion and memo helpers with no diagnostics.
- 524,288 button states over four slots and both layouts, plus 8 disconnect/
 reconnect cycles. OS polling is stubbed; physical pairing remains a hardware check.
- Actual ARM64 audio APIs/mixer produce identical 98,304 PCM samples and guest
 status/cursors. No new audible synchronization result is claimed.
- Logger tests execute r25/r26 first-swap activation and 4,096 chunks, with zero
 gameplay writes/flushes and checked clean-exit overflow saving. Failed r22
 reproduces4,096 writes plus 4,096 flushes. A million ledger iterations pass.
- Python/native Windows layout-upgrade checks pass with r20/r23/r24/r25 backups,
 preserving assets, settings and saves and rejecting modified runtimes.
- Clean public-source rebuild regenerates private code from the owned XBE and
 compares the complete program, allowing only GNU build-ID metadata differences.
 Packaging checks tie tested ELF sections to the delivered NRO and verify all
 archive CRC/checksum manifests. No game assets/private fixtures are distributed.

## Feature audit and remaining limits

User hardware feedback establishes r25 Kitchen 4P, Snow 4P and Snow 1v1 playability
and improved responsiveness. It does not establish every character combination,
all maps, all game modes, pause/resume/save cycles or hours-long stability.
Mesh and slot tests are not complete match simulations. r26 needs the one
consolidated physical evaluation in INSTALL.md.

Existing limitations found in source are retained and disclosed:

- The semantic renderer already omits color-mask-zero shadow/resolve passes and
  implements a subset of original Xbox shader behavior; original-graphics fidelity
  is not fully established. No such pass is newly removed by r26.
- XInputSetState is a successful no-op: controller vibration is not implemented.
- The audio compatibility layer includes no-op APIs and a file-length query
  returning zero. Played/tested audio paths work in r25, but complete DirectSound
  API coverage is not claimed. Kernel stub counts alone do not prove a broken
  feature, and unexercised calls remain unverified.
- The known x87 store-into-translated-code fallback does not invalidate SMC
  generations. r26 preserves that pre-existing behavior; its guard test is not
  proof of general x87 self-modifying-code correctness.
- GLES pixel/interpolation equivalence, GPU waits, audible sync, wireless pairing
  and extended Horizon crashes/leaks cannot be established with these replays.

Cold first reads/opens remain synchronous. The existing bounded cache is retained;
no speculative asynchronous lifetime/memory change was justified by sustained
Snow I/O. Menus can spend VSync time inside GL calls; that is not evidence that
active Snow simulation is GPU-bound. No deko3d/Vulkan, game-speed/frame skipping,
physics/AI/animation reduction, player removal, resolution cut or new clock policy
was used. The 60 FPS target is unverified; no hardware limit or impossibility is
demonstrated. After these bounded changes, reliable prioritization of further
work needs the consolidated physical comparison and a gameplay-weighted hot-PC
trace if substantial JIT time remains. Unweighted ISA tests cannot supply it.
