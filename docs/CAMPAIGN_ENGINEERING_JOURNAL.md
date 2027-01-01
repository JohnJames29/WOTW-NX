# WOTW-NX performance engineering campaign

## Baseline and policy

2026-10-16. r25 and r26 hardware-tested playable; no substantial r26 subjective gain. r25 protected under polish-work/preserved; r26 protected under preserved. Active source WOTW-NX. No new public NRO planned at the first milestone. Preserve game semantics, input/audio/settings/assets and RAM logging. No extra clock or resolution reduction. Development ARM64/host results are not Switch FPS.

## Cycle 0: new physical evidence

User reports two FOUR-player PvP matches: Snow/Ice first, Desert second. Confirm resource boundaries before attribution. At4350:28.570ms wall,16.623 JIT,4.858 prep,3.490GL,27.031 mainCPU. At8850:28.088ms wall,19.014JIT,3.606prep,2.508GL,26.507mainCPU. Helpers overlap JIT. Exact hot guest blocks/frequencies are not present in emitted-code percentages; do not treat sizes as runtime evidence.

Next: whole-session analysis and workload mapping; JIT chain/state/address/register cost investigation; independent FP/geometry cycles with differential validation; better production workload replay. Each retained or rejected experiment must be recorded below.

## Cycle 1: shared canonical MOV-load proof

Evidence: 741 consecutive register-load runs / 1,642 MOVs in the owned executable; static occurrences, not measured gameplay frequencies. Guard the complete canonical range once; otherwise retain ordered load/fault path. Destinations cannot modify the shared base/index. Full CPU/FPU/memory/fault/retirement/FPCR/FPSR equivalence: 6,967 cases including alias/end/wrap/dependency/budget tests. 91,168 JIT selftests pass. Warm execution across 741 real-code sequences: 292,553 to 286,161 instructions (2.18% in this replay, not match FPS). Root-cycle1-source and build-isolated preserved. Initial simultaneous renderer snapshot excluded by byte-exact renderer restore/rebuild.

## Cycle 2: stack epilogues and indirect calls (in progress)

Consecutive non-ESP POPs share a complete range proof; canonical runs use paired loads and advance ESP once; faults/aliases retain original sequential semantics. Indirect CALL target spills only when return-address store invokes its cold helper. Removes four unconditional host-stack instructions from canonical indirect calls. No ABI, SMC, guest budget or destination ordering change. Differential and forced-cold-path tests required before retention.

## Cycles 2 and 3 results

Cycle2:633 full-RAM/CPU/FPU/retirement/fault checks pass, including224 legal helper-return w11 clobbers on each side. Four-POP407 to385 instructions;256 chained indirect calls32,122 to31,098. Cold/invalid cases can be slightly slower (POP ESP then invalid POPs737 to742); canonical fast paths improve, faults remain identical. Original28,236 shift/SMC/retirement tests pass unchanged instruction totals. Harness initially left forced guard bytes set, contaminating canonical timing; fixed to restore the prior byte and reran.

Cycle3:39,608 exact word/byte RMW cases pass. Native16-bit ALU/TEST/INC/DEC replaces helper calls with original carry/borrow/AF/PF/SF/ZF/OF rules, preserves upper halves, and retains old helper with optimize=0. Redundant byte-RMW EA spill removed because the load already preserves it. Thirty-two word ADDs3,642 to2,106 instructions; ADC3,610 to2,202. Frequencies not established from hardware.

## Independent floating-point cycles

fp/JOURNAL.md and stage1..4 checkpoints/results preserve four successive cycles: arithmetic operand-copy elimination, call-free island frame removal, same-base transactional read-range proof, and live x29 context environment-proof reuse across blocks without assuming a native FP register layout. Stage4 passes540 context cases/8,712 budget slices,1,656 read-range/lifetime cases,1,508 edges,2,048 bridges,990 original math and504 additional original kernels. Stage3 also passed status/counter/FUCOMPP/dense cases; integrated reruns still required. Expanded205-op original full4x4 multiplication improved216,435 to193,155 instructions at stage3; no claimed gameplay frequency or FPS.

## Independent geometry cycles and rejection

Bulk queue-index rebasing and a one-based touched-slot map have targeted differential and actual ARM64 evidence. Scratch map footprint393,272 to131,128 bytes, no retained guest vertices/bytes. Skin-weight lookup preserves exact RN float values and sticky IXC, with original division for nonnearest/trapping modes;6,656 ARM64 FP cases and all-mesh replay pass. A transposed NEON palette changed actual ARM64 output and is rejected. Root also rejects the parser max-index scan elimination: it moves a full reuse-map build before the original color-mask-zero rejection, plausibly adding work to skipped passes. Final integrated runPushBuffer is exactly r26; original validation/fault ordering retained. New geometry replay must bind final renderer functions, not the earlier private stage.

## Workload/profiler improvement in progress

All78 r26 windows retained; confirmed Snow/CABIN first and Desert/WILDWEST second. Both use4 players, not8. Expanded original-game seven-kernel suite covers full matrix/object-list loops with complete2MiB state comparison; static frequencies remain unknown. Existing r4 tags whole JIT chains by entry EIP, so it cannot identify hot guest blocks. New optional adjacent-native-block sampler uses fixed RAM, jittered selection, selected-edge timestamps, scalar nested-host ledger separation, pending cancellation on chain exits, and a disassembled leaf general-regs-only helper. Profile0 emits no block gate. Host unit passed1Mboundaries; production ON/OFF and ABI/overhead validation remains before acceptance. No public build prepared.

Parallel agents reached their service usage limit; their source/build/results are preserved. Root continues available validation and integration.

## Cycle 4: native variable-count 32-bit shifts and rotates

Integrated after 63,638 differential cases, all 256 CL values, all guest
destinations, exact budgets, helper fallbacks, FP bridges and 45 original
executable sites (static occurrences, not gameplay frequencies). LSLV/LSRV/ASRV
encodings independently checked with the installed assembler. Thirty-two SHL
operations take 2,525 to 1,223 emulated ARM64 instructions. RCL/RCR, narrow
operations and memory destinations retain their old helpers.

## Integrated freeze and profiler refinement

Active source includes all four root cycles, FP stage4 and selected geometry
changes. Removed the profiler-OFF chain-return enabled check: only a
profile-enabled generated entry thunk calls the GPR-only cancellation helper.
OFF emits neither per-block gates nor an exit callback. Added an empty-input
guard to bulk index append. Source audit permits exactly nine modified runtime
files and two new helpers, with 101 runtime files unchanged from r26. Main code
outside drawBatch/draw3D, one include and the banner is unchanged. The complete
pushbuffer parser, input, shaders, audio, IO, settings and RAM logger are protected.

Internal r27 / 0.77.0-rc1, not yet a published recommendation. Frozen build NRO
aca54b5fc1a346af5508f7e9d3a75660b323d24275807cfdf992270216328a90,
ELF 3a58b2fce67d9d508e0bbf25347bca855f10aa9611215d76ec91615a8e6f2e09.
Registered/reviewed all four reversible controller patch sites for this exact
runtime. Final validation runs against this ELF; private stage reports are
historical, not substitutes for final gates.

## Additional audio investigation: no speculative change retained

The audio pump queries audout on every initialized enabled host poll; demanding
windows have more than 40 polls/frame. This is a code-implied service call count,
not a measured decomposition of the 1.6 ms audio phase. Inspected installed
libnx and primary v4.12.0 audout source. audoutWaitPlayFinish(timeout=0) still
clears its event and makes the same release-list IPC before waiting, so the
simple replacement offers no reduction. A separate copy of command4's event
could gate calls, but its zero-time kernel wait versus empty IPC cost and full
Horizon event/race behavior are not measured here. No guessed timer throttle,
new synchronization path or audio change integrated. Preserve playable audio.
Reference: https://raw.githubusercontent.com/switchbrew/libnx/v4.12.0/nx/source/services/audout.c

## Final validation in progress

validate_campaign_cpu.py runs 24 production-ARM64 suites with explicit ELF
bindings. The first fault test invocation incorrectly expected the historical
r25 fatal on the r26 baseline. Corrected the harness to compare both graceful
fault states and optionally reproduce r25 separately; no runtime defect found
by that failure. Retain this attempt in the runner's retry record.
Source audit, 524,288 button states/eight reconnect cycles, first-swap RAM
logger/4,096 chunks, million-iteration timing ledger and sampler sanitizer pass.
Geometry sanitizer: 9,385 mesh parts, 234,806 checks, 178,439,760 reference
vertices, zero ASan/UBSan diagnostics. This is workload replay, not a complete
game or physical Switch stability test. Remaining gates continue before packaging.

## 2026-10-17: consolidated runtime validation completed

All 24 final production ARM64 suites pass on ELF3a58b2fc..., including the
corrected graceful-fault comparison. Actual original full4x4 kernel216435 to
190305 instructions; basis45682 to43122; distance16486 to15636; object flag loops
unchanged31070. Final CL SHL microcase2521 to1219 (earlier isolated figures include
four extra common instructions on both sides). Every result is development
instruction count, not physical cycles/FPS. Test retry history retains the
initial r25/r26 fault-expectation mistake.

Final all-arena geometry9385parts/234806checks/178439760references and63 actual
ARM64 source-extracted cases pass. Scratchmap9790cases and11 ARM64 cases include
65536-unique/reversed repeat/reset behavior. Geometry, rebase and map ASan/UBSan
report zero diagnostics. Skinweights6656 FPCR/FPSR cases pass. Isolated host run:
constructed Snow4Tom1.20995->1.01013ms, Desert4Tom.887295->.882149, Kitchen4Tom
.936541->.870869, Snow2Tom.844563->.684404. Earlier concurrent-job timings are
retained separately, including slower cases. No gameplay frequency or Switch
FPS inferred from constructed scenes.

Final code census OFF/ON:40957 potentialentries,32094emitted/8863declines, zero
emission failures/resets. Native peak27781116 OFF/29835164 ON vsr2627941140,
under33554432 cap. Largest5017/5033 words below8192. Profiler294+64 ABI cases pass;
helpers leaf GPR-only, OFF no emitted work, ON controlledloopinstructionoverhead
~2.7-3.2%, physical cost unknown. All five11-case legacy installer upgrade tests
r20/r23/r24/r25/r26 pass. Input524288/eightreconnect, RAMlogging4096, audio98304PCM,
ledger/samplermillion pass. Sourceauditninechanged/twoadded/101unchanged.

Next release gate: clean source ZIP export, local owned-XBE regeneration and73TU
build, full program comparison allowing only GNU build-ID metadata, then archive
and NRO identity verification. No further runtime code changes planned before
this gate. Future performance ranking requires actual internal hotblock samples;
existing r4/heartbeats/static code sizes cannot supply those frequencies. One
matched physical comparison plus short profile capture on the same NRO is the
consolidated next engineering test. This is not mission completion/verified60FPS.
