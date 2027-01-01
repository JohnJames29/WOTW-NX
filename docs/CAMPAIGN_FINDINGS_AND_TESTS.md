# WOTW-NX performance campaign — one consolidated hardware candidate

Candidate: r27 / 0.77.0-rc1. Baseline: the exact hardware-tested r26, with r25
also preserved. This package follows multiple isolated implementation and
comparison cycles. It is not a claim that Snow/Desert are fixed or that 60 FPS
has been achieved. Further gameplay-weighted prioritization now needs actual
hot-block samples and matched Switch timing.

## Physical evidence used

All 78 complete r26 windows (11,699 retained frames) were analyzed, together
with 153 file events, 25 slow reads and 18 hitch records. Asset boundaries
confirm Snow/Ice uses CABIN graphics and SNOW/LOGCABIN audio; the later match
uses WILDWEST graphics. Each match has four simultaneous players.

| r26 hardware window | Snow, swap 4350 | Desert, swap 8850 |
|---|---:|---:|
| FPS | 35.00 | 35.60 |
| Wall frame, ms | 28.570 | 28.088 |
| Native JIT, ms | 16.623 | 19.014 |
| Geometry preparation, ms | 4.858 | 3.606 |
| OpenGL calls, ms | 3.490 | 2.508 |
| Main CPU, ms | 27.031 | 26.507 |
| Sampled x87 helper estimate, ms | 1.597 | 1.492 |

Helper estimates overlap JIT; they are not additional frame costs. Across
selected sustained gameplay groups, 34 Snow windows average 24.788 ms and 21
Desert windows average 24.303 ms. Transition/menu windows remain in the exported
data and are not mislabeled as combat. These groups are inferred from resource
boundaries, not a captured deterministic input sequence. Existing clocks (1785/614.4/1600 MHz),
640×360 internal resolution, GLES2 and all game simulation are retained.

Translated execution is the largest measured phase. There is no direct GPU busy
measurement, nor evidence supporting a backend rewrite. The log has no actual
hot-block execution trace: emitted-word percentages are static size, and the
older r4 profiler assigns entire linked chains to their first EIP. This limits
any claim about which animation/collision/physics routine dominates gameplay.

## Changes retained after separate cycles

1. Consecutive 32-bit register loads share one complete canonical RAM range
   proof when the address base/index cannot change. Alias, wrap and fault cases
   use the original ordered operations with exact retirement and fault EIP.
2. Consecutive non-ESP POPs share validation and use paired native loads where
   safe. Indirect CALL targets spill only on the cold memory-helper path.
3. 16-bit ALU/TEST/INC/DEC and register 32-bit CL shifts/rotates execute directly
   in ARM64, preserving upper halves, guest flags and zero-count behavior.
   Unsupported widths, memory forms and RCL/RCR retain their helpers.
4. Four floating-point cycles remove operand copies and call-free island frames,
   share guarded transactional reads and reuse a proven live x87 environment
   across blocks. Tags, classes, rounding, exception/fault fallback, status,
   aliases and instruction accounting retain differential coverage. No assumed
   persistent native FP register layout is used across arbitrary blocks.
5. Bulk index rebasing avoids per-element vector growth checks. A one-based
   scratch map clears only previously touched indices and shrinks from 393,272
   to 131,128 bytes. It retains no guest geometry/animation values between draws.
   Exact guarded skin-weight values avoid repeated division while preserving
   rounding/trap fallback and sticky FPSR flags.
6. An optional bounded RAM sampler measures selected adjacent executed block
   boundaries inside linked native chains. With profile=0 the emitter adds no
   gate or exit callback. With profile=1 it reports raw wall/nested/own time,
   cancellations, drops and sampling policy; three helpers are verified leaf
   GPR-only and preserve resident NEON and pinned guest registers.

Rejected: transposed NEON skinning changed actual ARM64 output; parser scan
removal moved work before masked-draw rejection; historical FILD64 specialization
slowed fallback cases. The working pushbuffer parser remains byte-identical to
r26. No full-buffer comparison cache was introduced. Audio event gating was
investigated but not integrated without reliable service-cost/race evidence;
the SDK's zero-time wait still performs the empty release IPC. Audio, loading,
clock policy, resolution, controllers and gameplay timing remain unchanged.

## Matched development measurements

These are executed ARM64 instruction counts under Unicorn, not cycles, Switch
frame times or FPS. Baseline and candidate execute the same guest work and
checked state. Compilation is excluded from the warm comparisons. No runtime
gameplay frequency or weighted whole-frame gain is invented.

| Workload | r26 | Candidate | Scope |
|---|---:|---:|---|
| Original full 4×4 matrix multiplication | 216,435 | 190,305 | Normal-CW cases in seven-kernel suite; 12.1% fewer instructions |
| Original basis normalization | 45,682 | 43,122 | Same inputs/results; 5.6% fewer |
| Original vector distance | 16,486 | 15,636 | Same inputs/results; 5.2% fewer |
| Original object-list flag loops | 31,070 | 31,070 | Unchanged; not a universal speedup |
| 741 real-code consecutive-load runs | 292,553 | 286,161 | 2.2% fewer in these static sequences |
| Four-register POP epilogue | 407 | 385 | Constructed canonical stack case |
| 256 indirect calls | 32,122 | 31,098 | Constructed canonical call chain |
| 32 word ADD operations | 3,642 | 2,106 | Controlled ISA case |
| 32 CL SHL operations | 2,521 | 1,219 | Controlled ISA case |
| Tom mesh part0 draw call | 34,102 | 29,301 | Source-extracted production geometry, controlled matrices |
| Tom mesh part1 draw call | 904,097 | 712,379 | Same source replay, larger mesh |
| Reuse-map reset/build, 4,967 references | 125,623 | 97,473 | Includes previous-draw reset |

All 63 compiled geometry comparisons reduce the measured draw-call instruction
count by about 12–43%; complete replay counts include setup/serialization and
have much smaller changes, including one slightly slower case. They are not
the complete rendering/frame cost. Host scene-series timings, including
unchanged/slower cases, are retained separately; those constructed Snow/Desert/
Kitchen draw lists are not captured visibility, animation or match simulations.

A separate isolated host run, after other benchmark jobs finished, measured
the constructed Snow four-Tom series at 1.20995→1.01013 ms, Desert four-Tom at
0.887295→0.882149 ms, Kitchen four-Tom at 0.936541→0.870869 ms and Snow two-Tom at
0.844563→0.684404 ms. Desert barely changes in this host workload. The earlier
concurrent-job timings, including slower world-only results, remain in the
original report; they are not silently replaced. Neither run measures Switch
frame time, simulation or GPU rendering.

Some cold invalid stack cases gain five instructions for the extra proof, while
retaining identical faults. Skin-weight scalar microtests can use more integer
instructions; full geometry acceptance uses the complete draw path, not that
single-operation count. No claim is made that every layout is faster.

Static compilation census: 40,957 potential .text entries, 32,094 emitted blocks,
8,863 classifier declines in both versions. Zero emission failures or cache
resets. Peak native code: r26 27,941,140 bytes; candidate OFF 27,781,116; candidate
ON 29,835,164, within the unchanged 33,554,432-byte cap. Largest blocks are
5,205/5,017/5,033 words respectively, below 8,192. This unweighted census includes
padding/data and does not establish dynamic reachability or actual cache churn.

## Correctness, stability and provenance

The 24 final production ARM64 suites pass against r26. They include 91,168 JIT
selftests; 28,236 existing ISA/SMC/budget cases; 37,424 integer; 2,324 SSE; 1,634
memory; 6,967 load-run; 633 stack; 39,608 word; 63,638 variable-shift; and 21
graceful first-load fault cases. The initial fault harness expected the old r25
fatal on r26; it was corrected and retried, with the failed attempt recorded.
This was a test expectation error, not a newly discovered candidate crash.

FP coverage: 1,508 edges, 990 original math cases, 504 additional original-kernel
cases, 2,048 bridges, 2,218 status cases, 1,656 read-range cases, 540 resident
context cases over 8,712 budget slices, 343 FUCOMPP cases, dense islands,
counter/timing modes and mixed helper workloads. Full checked CPU/FPU state,
2 MiB guest memory where supported, FPCR/FPSR, faults and retirement agree.

Geometry: 9,385 real mesh parts, 234,806 differential checks, 178,439,760
referenced vertices, 63 compiled ARM64 cases, all available arena/character mesh
fixtures, repeated draws and constructed scene lists. The scratch-map suite
checks 9,790 cases, including all 65,536 indices and reversed repeated draws;
6,656 ARM64 skin-weight cases check rounding/traps/FPSR. Geometry and rebase
ASan/UBSan tests report zero diagnostics. Test fixtures remain private.

524,288 button states over four slots/two layouts and eight disconnect/reconnect
cycles pass; OS polling is stubbed. Actual ARM64 mixer/APIs produce identical
98,304 PCM samples/status/cursors; audio service playback is not emulated.
First-swap RAM activation and 4,096 logger chunks preserve zero gameplay
writes/flushes and checked clean-exit saving; failed r22 reproduces its SD writes.
Million-iteration ledger/sampler tests pass, including sampler sanitizers.
Profiler execution passes 294 cases plus 64 complete NEON/pinned-GPR/FPCR/FPSR
ABI cases. ON costs roughly 2.7–3.2% extra ARM64 instructions in its two long
controlled loops; physical instrumentation overhead remains unmeasured.

Current Python/native Windows patch-core upgrade tests cover r20/r23/r24/r25/r26
backups, both mappings, original asset outputs, settings/saves and corrupted-NRO
rejection (11 cases each). Source audit allows nine modified runtime files/two
helpers; 101 files are unchanged. Input, shaders, audio, IO, settings, logging,
guest FP C++ semantics and the executable dispatcher code are protected.
The release gate additionally requires a fresh 73-unit rebuild from the exported
public source, local private-code regeneration, program equivalence except GNU
build-ID metadata, and NRO/ELF section plus archive checksum verification.

## Remaining limits and next useful measurement

No physical Switch improvement, 60 FPS, GPU bottleneck or hardware ceiling has
been established for this candidate. A 28.57 ms baseline needs about 11.90 ms
removed for 60 FPS; these limited replays do not prove that reduction. New
optimizations must now be ranked using actual costly guest blocks rather than
more guessed instruction frequencies. INSTALL.md groups the matched performance
comparison and optional short in-chain capture into one hardware evaluation.

Existing limitations remain: some shader/shadow resolve paths are incomplete;
controller vibration is a successful no-op; the DirectSound layer has no-op
APIs and a zero-length file query; x87 stores into translated code retain the
pre-existing SMC-generation limitation. The full legacy feature audit is in
R26_FINDINGS_AND_TESTS.md. No unsupported claim of complete game compatibility
or every character/map/mode working is made.

Actual pixels, audible sync, wireless pairing, complete matches, pause/save
cycles, resource trends and extended Horizon stability still require hardware.
Host sanitizer operation is not an hours-long Switch stability run. Cold asset
opens/first reads remain synchronous; sustained combat IO was much smaller than
JIT time, and speculative asynchronous resource-lifetime changes were avoided.
