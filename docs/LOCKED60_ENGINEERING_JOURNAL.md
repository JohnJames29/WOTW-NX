# Project Locked 60 engineering journal

Primary: <=6.0 ms JIT in representative demanding gameplay, correct locked60FPS.
No fallback to8 or10ms accepted. None of these targets currently established.
Baseline: user-tested r27 /0.77.0-rc1; protected source/public/private/NRO/ELF/INI/log
and SHA256 manifest in preserved/. Previous campaign source and all releases stay
unchanged. Active work is locked60-work/WOTW-NX; no release planned at first win.

2026-10-17 cycle0: audit complete r27 log; actual in-chain profiler was OFF.
Do not infer dynamic hotspots from emitted code-size percentages, heartbeats or
static kernel counts. Preserve RAM logging, all simulation, controls/audio/IO,
GLES2, resolution and clock policy. No Switch or measured GPU busy time available
locally. Development work must record exact evidence scope and matched inputs.

## Cycle0 complete: actual r27 evidence retained

105 complete windows/15749frames retained in validation/locked60_r27_hardware.json
and all-windowsCSV. Resource epochs Snow/CABIN1650..6300 (32windows), WildWest
6750..11550 (33), Ship12450..15750 (23); frontend17windows. Epoch averages include
transitions, not declared pure combat. All file/hitch/read events retained.
Actual hotblockprofileOFF, no PCs/frequencies or per-frame P95/P99. No cross-session
A/B speedup inferred. User confirmed four Tom characters in ALL three arenas
(2026-10-17). Analyzer records that confirmation separately from log contents.
Exact player input sequences and active-match boundaries remain absent.
Window3450 JIT16.252/total27.351 ->6ms requires63.08% JIT reduction and another
.432ms nonJIT for16.667ms.8700 16.927->6 requires64.55%;14100 14.427->6 requires
58.41% plus.614ms nonJIT. Budget arithmetic, not optimized measurements. Clocks,
resolution,GLES2 retained. Primary6ms unchanged;8/10fallback NOT selected.

## Cycle1: pin eager EFLAGS in w30 across native chains

Thunk saves callerLR; guest CALL/RET uses guest stack and native branch links,
so w30 can hold fully materialized guestflags. Publish before EVERY helper,
reload after it; publish on every chain exit including slice/stale/fault.
Optional profiler callbacks already save/restorex30. Merge loses two memory
instructions; ADC/SBB/JCC/SETcc read the pinned value. All24 production ARM64
suites against r27 PASS, including91168selftests, flags, fault/budget/SMC, x87,
SSE, original kernels, audio and profilerABI. ELF777589cd155aa5615d3b6b07a57df34367acaecd121c0ce93fd07f7d3516cd04.
Additional768cases compare all2MiBRAM and helper-entryflags; actualhelpers execute,
legal x7/x30 returnclobbers422perengine pass. Warm linked workloads improve
149880->142714,139640->132474,170360->159098 instructions. Original object kernels
47664->45926 and31070->30024; fullmatrix slightly slower190305->190425 duehelper
synchronization. No Switch timing claim; helper-heavy cold cases can be slower.

## Cycle2: shared canonical range predicate through integer work

At least3 memory ops, common unchangedbase/index/scale, span<=4096, bounded32ops.
One complete range predicate in volatilew7; CBNZ skips subsequent redundantbounds
proofs. False predicate keeps EACH original check/fault/orderedstore; SMC guards
always execute. No duplicatedALU/store or full-buffer comparisons. Tail remembers
proof context and each helper clearsw7 to prevent legal volatileclobbers from
creating a false proof. Address-register writes/end/helper-ineligibleops terminate
the run; existing deadflag analysis retained. Source review corrected no-dest-1
alias matching and ensured out-of-line helper tails clear the proof.
768fullRAM/helperflag/fault/alias/SMC/budget tests +422clobbers each pass. Warm
linked149880->123258,139640->117114,170360->139642 instructions (~16-18%). Controlled
loops, not frame/FPS. Full24suite PASS. ELF6dac730e7510004caf1845f4c13cae52ce0d3b53daa56c98b78b627bb5c0d012.

## Cycle3: partial x87 register reuse and frame-distribution instrumentation

When some incoming normal slots are proven resident in preceding island, permute
those first then load/check unknown slots. Runtime x29 validity still required;
no cross-block layout assumption or helper-survival assumption. Empty/tag/class/
rounding/fault checks preserved. All24suite PASS. Counter-path test initially
set mathCounters after compilation, which cannot enable already-emitted counters;
fix uses fresh engines before compilation. A second coverage issue was that
the original FNCLEX helper batch absorbed all following consecutive x87 ops;
a NOP after FNCLEX actually reaches the intended new island. With both test
corrections the new bridge executes twice versus zero on r27, with equal state.
These were coverage failures in the test, not observed guest-state mismatches.

Existing swap-to-swap timestamps feed a bounded2104-byte histogram, .25ms bins at
19.2MHz, conservative P50/P95/P99 upperbounds and over60Budget intervalcount.
No extra clockreads, allocations or per-frameIO. This is not actual display-vsync
misscount. Million samples/4000quantilebounds and exactdeadlineboundary pass
ASan+UBSan. No game timing/presentation changes. Main rendering funcs unchanged.

## Cycle4: exact finite binary32-product specialization

Facts only within this transactional island: FLDm32/FLD0/1/FILD16 and exactcopies/
sign changes. Unknown incoming/m64/32bitintegers/math results never assumedF32.
Two finiteF32 operands' product needs<=48significantbits; finite nonzeroexponents
fit normalF64. Under existing CW027f proof it is exact, so nativeFMUL plus required
C1clear replaces redundant range/residual checks. All operand/tag/bounds/environment
and original exceptional fallback remain. No reassociation/FMA replacement of
actualguestarithmetic. Tests all fourproductforms, IEEEedge/randompairs/controlwords/
FPCR/FPSR PASS:2248 dedicated cases, both bridge hits confirmed. Twelve affected
FP/kernel/profiler suites PASS. Complete24suite PASS. Latest integer
range/ABI tests PASS:768 full-RAM cases and422 legal scratch-register clobbers per
engine including real helpers. OFF capacity PASS:32094 emitted blocks, no emit
failures/cache resets, peak28406724/33554432 bytes, largest5141/8192words. Includes
unreachable static entries, not gameplay cache churn. ON capacity also PASS:
32094 emitted blocks, zero emission failures/cache resets, peak30460756/33554432
bytes and largest5157/8192words. No performance claim from compilation duration.
ELF2d73fe8f75854ee44b4237683372aba51c5096be5f99c76c0f55918a3d86aad4.
Snapshots cycle1..4source/build preserved. No new public/recommended NRO.

Original-kernel controlled ARM64 counts at identical guest steps, r27 ->cycle4:
matrix190305->166062; basis43122->42048; distance15636->15234;
expansion22830->22320; object-mask47664->45926; both flag loops31070->30024.
All504 full-state/full2MiBRAM comparisons pass including aliases and alternate
control words. Frequencies and actual execution times remain unknown. These
counts cannot be weighted into a gameplay speedup. Static code grew modestly;
instruction-cache behavior is not measured.

## Other approaches under evaluation

Existing optional pretranslated C++ regions/native=1 are being compared on actual
owned game kernels in r27 ELF, without changing installed/runtime settings.
Initial probe sought a standalone accessor optimized away bycompiler; corrected
by reading the bound entry table. Not a runtime regression. Generator stillcalls
x87helpers perinstruction and checks perop budgets. Probe completed:all13 checked
CPU/FPU/RAM/retirement outputs equal, but existing pretranslated routines execute
more instructions:matrix JIT6814 vs C++52051; basis4310 vs18430; distance1586
vs6867; large object-mask32792 vs103197. Reject enabling native=1 on this evidence;
runtime settings unchanged. Counts are not measured CPU cycles.
A flagslookup/MRS packing variant was not integrated merely to lower instruction
counts: lookupcache/criticalpath effects need A57timing. Whole-function matrix
replacement remains an opportunity, but exact guest scratch/FPU/budgets must be
preserved and dynamic relevance is currently absent. Do not call6ms impossible.

## Cycle4 safeguards (historical checkpoint)

Source audit verifies all six preserved r27 items by SHA-256. Of112 original
runtime source files,109 remain byte-identical. Only jit_emit, jit_x87_inline,
main's histogram diagnostic and its new header changed. All nine render functions
are byte-identical and bound to the source-extracted replay. Controls/audio/assets/
config/dispatcher/FP compatibility helpers remain unchanged. This is source
protection, not a claim that every game feature was playtested.

Owned-asset replay passes9385parts/234806checks/178439760 vertex comparisons on
host;63 production ARM64 geometry cases also PASS. Host timing differences for byte-identical renderer
functions are noise, not an optimization result. Evidence tests retain all105
hardware windows/15749frames, verify arena anchors, explicit roster provenance,
absent percentiles and absent hot-block samples. Block-profile analysis now
retains resource epochs separately. Top16 truncation, cross-window attribution,
cancellations, drops and calibration limits remain explicit.

## New physical profile received and fully analyzed

The requested capture is complete; no repeat capture is pending. Original local
file: log/Pasted text(20261017-081537).txt. Protected copy:
hotspot-capture/r27-profile1-switch.log, 515345 bytes /3960 lines, SHA-256
1bf4f52a2ef9d89dbc4b36ac5dade47710a7d896569ca9393175e64fcecdcc34.
All110 complete timing windows/16499 frames and28 block snapshots were analyzed.
User confirms four Tom in Snow, Wild West and Ship. PASS1/audio failures0/RAM
droppedBytes0 describe this run only. Source/tool reports retain every window.
Analysis: WOTW-NX/docs/LOCKED60_PROFILE_FINDINGS.md and hotspot-evidence/.

Sustained selected window means (profile ON, not matched against prior profile OFF):
Snow wall23.620/JIT13.967/prep3.864ms; West24.775/15.672/3.585ms;
Ship24.876/14.063/3.970ms. Resource boundaries rather than exact match start
events define epochs. Main-thread CPU remains dominant; sustained I/O is small.
Native block sampler has1278120 completed samples;12807 table drops (1.0020%),
19081 cancellations (1.4709%). Drop rates Snow.2835%,West.5751%,Ship2.5376%.
Lifetime4096-slot/32-probe retention biases dropped newer PCs, so rankings are
partial. Printed top16 count coverage is18.3/38.7/26.3%; own-time coverage unknown.
Calibration only measures clock pairs, not complete instrumentation overhead.
Do not sum partial own times into JIT/frame or infer routine invocation counts.

Repeated PCs map to actual original routines, not inferred labels:
6EFE0/6F01F plane/line intersection;6F101/124/19B record traversal calling it;
122D1/1230C/1236F three-edge2D triangle test;12A04 inner plane/dot work within
12920..1324F;862ED stride-based XYZ interpolation. The latter preserves mixed
F64/F32 rounding (X product remains wide, Y/Z stored/reloaded F32); a uniform
SIMD lerp would change semantics and is not substituted.
84FC0 dispatch bucket contains84FD0 wrapper reaching presentation/Swap. Its69
samples out of152358 take27.3% of sampled dispatch wall time; these are whole
chains including nested host work, not arithmetic cost at84FC0. Other dispatch
contexts map to texture/palette and pushbuffer wrappers as well as geometry.
No P95/P99 frame series or direct GPU busy measurement exists in the capture.
Parser correction: normalize Xbox D:\ prefixes before arena-resource matching;
synthetic epoch regression now includes a real drive-prefixed path and passes.

## Cycle5: immediate stack-spill / x87 load forwarding

Only immediately adjacent same-EA MOV32 store followed by first FLDm32 in the
same block may forward source GPR bits. Original store, fault/SMC checks remain;
the load's numeric/tag/CW/fallback semantics remain. No intervening observer or
alias analysis beyond exact EA equality. m64/op16/narrow paths excluded.
Dedicated differential1408 cases PASS against cycle4, including full2MiB RAM,
CPU/FPU/FPCR/FPSR, aliasing, code-watched stores, invalid/boundary addresses,
NaNs/subnormals and budgets. Original-hotspot704 cases PASS. Counts vs cycle4:
plane39992 unchanged;triangle25194->24834;vertex65124->65088;
plane-dot12254->12134. Small instruction reduction, not Switch timing evidence.

## Cycle6: local dyadic bounds remove redundant result-range tests

Within one transactional x87 island track v in 2^q Z, abs(v)<=2^m. Finite F32
starts(-149,128), FILD16(0,15), FILD32(0,31); sign/copy preserve, add/sub use
q=min and m=max+1, multiply sums bounds. Rounded results preserve this lattice
and inclusive power-of-two magnitude bound. Only ranges mathematically inside
the ORIGINAL result guard remove that guard; residual/PE/C1/rounding remain.
Unknown incoming/m64/div/sqrt/round drop facts. No reassociation or FMA change.
Dedicated4149 production ARM64 differential cases PASS against cycle4 including
315 CW/status cases and81 m64 extremes; independent bound reference67738 cases.
Original-hotspot704 PASS: cycle4->6 plane39992->39488;triangle25194->24665;
vertex65124->64518;plane-dot12254->12134.
ELF fa85dad1b59682f137f430826a75ac6a246c3f12df7a501259066f5c000d65f0.

## Cycle7: preserve only carry immediately before pure INC/DEC

An adjacent nonfaulting32bit register INC/DEC replaces five arithmetic flags
while preserving carry. Eligible register ALU producer emits only required carry;
there is no memory/helper/observer between the pair. Short-budget paths retain
original per-instruction semantics. All14404 differential cases PASS against6:
ALU families, aliases, immediates, flags, boundaries, budgets and excluded observers.
Additional conservative next-op narrow exclusion staged with cycle8.
Integrated7 vs ORIGINAL r27 actual hotspot704 full-state/full-RAM cases PASS:
plane42268->39488;triangle25868->24161;vertex66450->64518;
plane-dot12844->12134 production ARM64 instructions for controlled warm fixtures.
These reductions are NOT measured A57 cycles, Switch ms or FPS. Invocation
frequencies and candidate hardware performance remain unknown.
ELF7ad8cbdcfe423d183537a24d7b842ebe0e51481536e58d7b39580c4a15a68099;
internal NROf4a3dd73d0089b7151acc08e0ce11009ffac278b1fff1cf8322f4081d87cd1df.

## Current continuation and limits

Isolated cycle8 tests sharing immutable source code-page generation proofs into
eligible direct linked targets, retaining target budget/profiler seams. No helper,
guest memory, dynamic target or uncovered page is admitted. Must independently
review source-eviction, stale-generation, code mutation and late-helper veto before
integration; isolated tests are not integration approval. Geometry experiment
reuses an already-computed validated maximum index without moving any rejection,
texture, fault or resource ordering. No cross-draw geometry cache is introduced.
Both experiments remain isolated until correctness and cost checks complete.

Cycles5..7 source/build snapshots are preserved internally. Full24-suite broad
validation remains required on the next integrated checkpoint; cycle4's full pass
is not asserted to cover later changes. No new public/recommended NRO is prepared.
Next: review isolated cycle8 and geometry results, integrate or reject separately,
run full production ARM64 suite plus targeted new tests and cache-capacity stress,
update source audit and preserve a new bound checkpoint. Continue productive
hotspot work rather than interpreting this milestone as campaign completion.

6ms remains primary, unmet/unmeasured for these changes;8/10ms fallback NOT selected.
No evidence establishes6ms impossible. No physical ARM64 timing environment or
deterministic complete match replay is available locally. The supplied log identifies
hot code but lacks captured CPU/RAM states and invocation census. All new fixtures
are controlled original-code replays; never report their counts as gameplay speedup.

## Cycle8: carry page-generation proofs over pure direct links

Integrated only after independent review and isolated tests. Immutable RX records
belong to the emitted image, not evictable Block metadata. A source containing
only pure32bit register operations and no generated helper may prove all target
pages/versions. Such a constant link enters target body after the redundant
generation/fault prologue; budget/profiler boundaries remain. Dynamic targets,
memory operations, FP, narrow/FS operations, unmatched pages/versions retain the
original checked prologue. The full emission pass can veto an earlier exit's
proof if a later branch/tail emits a helper. Separate proof records are zeroed
on veto; store/SMC generation metadata is untouched. Profiler leaf was separately
audited to mutate only diagnostic state, not guest memory/generations/faults.

39 dedicated cases PASS: actual shared links, one/two-page coverage, pending
old-generation request, canonical/alias SMC writes, source-record eviction through
four real hash conflicts, late-helper veto, dynamic/helper/memory exclusions,
short/exact budgets and40K-loop slice. An initial extra clearing store in every
ineligible cold link request added1 ARM instruction per iteration to a mixed
replay. Corrected by tagging eligible requests in the64bit target's spare bit32;
untagged requests ignore stale proof payload and retain original emitted writes.
All20 mixed workloads then equal or reduce ARM instruction counts against7.
The first variant is retained privately, not integrated. Cold proof counters are
printed only with existing JIT stats. No new gameplay clock or I/O added.

## Cycle9: eliminate a repeated index maximum comparison

runPushBuffer already computes maxVi to validate vertex spans before color-mask
rejection/texture resolution. Its later reuse-map build now receives that exact
maximum; original2argument Build and direct draw3D path unchanged. The new overload
only omits repeated max comparisons; no retained vertex/animation cache or new
cross-draw lifetime. All prior span/color/texture/resource ordering remains.

Real asset9385 parts,234806 comparisons and178439760 vertex comparisons PASS;
index-map9790 cases include all65536unique values/overflow sentinel and repeats.
Instrumented full callback3280 cases/47273 access words PASS,1640 masked and2866
fault cases. A deliberate early-Build mutant is rejected by that test.
Complete ARM64 pushbuffer24 cases (Tom plus largest-reference Snow,West,Ship,
Kitchen parts, reuse on/off and render modes) produce identical captured output.
Reuse-on callback instruction counts drop approximately4-7% for these fixtures;
reuse-off effectively unchanged. Isolated Build counts drop further, but are not
whole-frame savings. Matched31-pair host distributions are mixed/noisy, including
slower Snow medians and shifts in byte-identical masked controls. No host-time
or Switch-time benefit is claimed. This is deterministic redundant work removal,
with complete ARM64 callback count evidence, not evidence that SnowFPS improved.

## Replay startup correction and cycle10 (still isolated)

The attempted constant TEST-mask flag optimization exposed a TEST AL,0 mismatch:
the candidate correctly produced PF=1, but baseline replay's PF was0. Root cause
is TEST HARNESS startup, not Switch code: loading ELF segments never ran the
production parity-table constructor. Both older interpreter/JIT paths read the
same zero table, so old self-differentials did not detect it. CPU initialization
also contains emitter static-data defaults. ArmElf now executes the two actual
production engine data constructors before setting the guest window and verifies
all256 parity entries independently. UI/GLES/audio/OS constructors remain outside
this CPU harness. No runtime initializer or port gameplay code was changed.

Historical count/correctness artifacts remain for audit but parity-sensitive
paths/counts are superseded by a fresh complete24-suite rerun under corrected
startup. Full reports now bind harness hashes as well as both ELFs; resume refuses
a changed harness. Never use historical no-constructor metrics for final claims.

Isolated10 specializes constant TEST masks: omit a proven-zero sign bit; a zero
mask has constant arithmetic flags; a single low-byte bit has PF=ZF; a mask with
no low-byte bits has PF=1. Reads/faults still occur even for zero masks, and all
unrelated EFLAGS bits remain. Word TEST and nonconstant masks use original paths.
The first batched oracle incorrectly expected PUSHFD to copy all upper EFLAGS;
the existing port deliberately publishes arithmetic/DF plus0x202. Corrected the
oracle to check that projection for every value and unprojected CPU flags at
each batch boundary. No runtime change was made for that test-oracle issue.
Full65536 AL value/mask pairs plus26624 byte-ModRM pairs, wide/high-register,
fault/budget and unrelated-flag coverage are running. Do not integrate10 until
these pass and original-hotspot/full-suite evidence passes corrected startup.
The grouped-record6F070 caller now has a full original-code replay through both
6EFE0 and12390/122C0 callees, with independently checked nearest-plane fixtures.
This is a constructed representative workload, not captured gameplay state.

## Cycles10 and11 accepted: initialized validation checkpoint

Cycle10 was subsequently integrated after all24 production suites and8 targeted
suites passed with production engine constructors/parity initialization. The
protected cycle10 checkpoint includes exact source/build bindings and those
reports. Its copied journal predates this acceptance entry; its manifest and
bound reports record the completed result. Historical uninitialized results
remain superseded, not averaged into current evidence.

Cycle11 borrows native NZCV only for an immediately adjacent admitted register
producer/JCC pair. Full guest EFLAGS are still materialized before branching.
N/Z/V and signed conditions are admitted; carry/parity use the guest flags.
Memory, helper, word, omitted-producer-flags and incoming-block cases decline.
Byte TEST borrows only Z and excludes immediate zero. An independent source
review found no defect.11360 dedicated differential/oracle cases pass, including
short/exact budgets, all16 branch conditions, aliases and excluded producers.
Warm1024-iteration DEC and status fixtures reduce40929->39912 and54906->53888
executed ARM64 instructions against cycle10. These are counts, not timings.

Integrated11 passed all24 production suites plus all10 extension suites using
the initialized harness. Reports bind candidate ELF
1b21814508a287cfb1d0efeaf51f57e6282a9c41142bbf3333275e3d2ea99522,
the preserved r27 ELF and harness hashes.704 hotspot cases and494 grouped-record
cases compare full2MiB RAM, CPU/FPU, FPCR/FPSR, faults and retired instructions.
Original grouped-record work falls1020441->936363 ARM64 instructions (8.24%);
matrix190305->160098 (15.87%); masked-object list47664->45234 (5.10%). All are
controlled original-code replay counts, without measured gameplay frequencies,
elapsed Switch time or a valid whole-frame weighted estimate.

Retail code-cache census:32094 blocks emit,8863 decode declines, zero emitter
failures/resets. Profiler-off peak28347428/33554432 bytes; profiler-on30401460.
Largest blocks5141/5157 words fit8192. This compile census does not execute a
match or prove dynamic cache behavior. RAM-log callback regression executes
4096 chunks on each actual ARM64 baseline/candidate: zero gameplay fwrite/flush
calls, identical overflow-tail behavior and successful shutdown flush.

Source audit passes:107 existing runtime files remain byte-identical to r27.
Six changed/added runtime files are confined to JIT, histogram diagnostics and
the previously validated maximum-index reuse. Controls, audio, asset loaders,
save handling and rendering functions retain source equivalence; full physical
gameplay/controller/GPU regression remains unverified.

Static dispatch mapping is now complete for the supplied seven buckets.84FC0
itself begins in jump-table data;84FD0 is the executable frame wrapper reaching
Swap and graphics submission.12C40/43B40 reach geometric-query callees;7DA80
belongs to a stream helper called by86220. Do not attribute long whole-chain
dispatch observations to arithmetic at a bucket base.

The next isolated cycle12 tests rematerializing logical flags only on a single
load's cold fallback when a following ALU overwrites them. No runtime lazy-flag
state or active integration is authorized by this experiment alone. It must
preserve helper-entry flags, fault order, aliasing and budget boundaries and
demonstrate reduced work before retention. Active11 remains the validated base.

6ms is still primary. No8/10ms fallback selected; no Switch FPS/JIT-time gain
claimed; no new recommended release or repeat profiling request prepared.

## Cycle12 rejected; cycles13/14 combined validation in progress

Cycle12 guarded logical/load/overwriter flags is preserved privately but rejected
for integration.6335 full-state/full2MiB differential cases,1808 real legal helper
clobbers on each engine and91168 JIT selftests pass. Controlled canonical sites
save11-12 instructions, but1702 original-code hotspot/grouped-record/retail-kernel
cases show exactly unchanged counts. Only17 static candidate sites exist, none
in supplied hot routine ranges; actual frequencies unknown. A cold AND helper
path costs one extra instruction. Added complexity and toy-loop savings do not
justify retention. See hotspot-deferred-private/ENGINEERING.md and provenance.

Cycle13 publishes complete arithmetic flags directly into their pinned EFLAGS
bits with BFI, removing three final clear/merge instructions. All unrelated bits,
INC/DEC carry, AF/PF and native NZCV survive. Carry-only, byte/word and logical
paths stay unchanged.18346 differential cases include17566 independent arithmetic
oracles. Private24 production suites and strict r27-to-candidate10 extensions
pass. Alias/fault/helper/budget cases and C11 adjacent-branch correctness pass.

Cycle14 uses native TBZ/TBNZ for materialized EFLAGS conditions and five x87
sticky-precision-bit checks. Composite branches pack only their required bits:
CF|ZF in bit0, SF^OF in bit7, and adding shifted ZF for LE/G. No NZCV mutation or
new runtime state.28672 encodings exactly match independent GNU assembler;
896 relocation cases plus invalid-bit/unbound-label rejection pass.262144 native
execution cases cover all64 bits,32 registers,polarities,outcomes and16 NZCV
values.2336 x86 condition-truth/unrelated-flag/budget cases pass. Independent
source review found no defect. Private24 production suites plus10 extensions
pass, including full floating-point/FPCR/FPSR state and original-code replays.

Benchmark-label correction: C11 adjacent-branch suite's final two loop rows
mistakenly counted their first invocation after code invalidation, including
compilation. Their differential correctness remains valid; those specific rows
are not warm-execution evidence and the earlier warm label is superseded. New
test variants prime both blocks and links without counting. Original hotspot,
grouped-record and matrix replay totals already explicitly prime and remain
valid. Partial-flags, mask and FP-facts count paths were also audited for priming.
The corrected priming test is included in combined validation. The cycle11
readonly checkpoint is retained as recorded; do not rewrite historical evidence.

The combined13+14 build is staged separately, with24 production and13 extension
gates running under constructor-initialized startup. Source11 remains active and
protected until combined correctness, code-capacity and source audit pass.
Cycle15 is a read-only, original-hotspot transition census for cross-block FP
register reuse: quantify useful transitions and normalization cost before any
implementation. It must not recreate r22's unproven cache assumptions.

No new hardware measurement exists, no target/fallback is claimed, and6ms
remains the primary unmet target. No user input or repeat profiling capture is
pending. Further consolidation is an internal engineering step, not a release.

## Cycle14 integrated and validated (cycles13+14 together)

The combined ELF7be970161a84e72c2c1ca7812a8018bc36959c7d1a80e8975706871e8cf6cc0f
passes all24 production and13 targeted suites, with initialized engine startup
and exact test/ELF bindings. Active runtime source is byte-identical to its
compiled private input; no isolated12/15/16 changes are included. A separate
source audit confirms106 existing runtime files unchanged from r27; only the
previous six files plus the native instruction encoder differ. Controller,
audio, asset-loader, saves and renderer scope restrictions continue to pass.

Matched warm original-code ARM64 instruction counts relative to r27:

| Controlled workload | r27 | Combined14 |
|---|---:|---:|
| Plane/line query |70950|64826|
| Triangle containment |25868|22335|
| Vertex interpolation fragment |66450|64014|
| Candidate dot fragment |12756|11938|
| Full grouped-record caller/callees |1020441|922474|
| Matrix multiplication |190305|158478|

The grouped query reduction is9.60%, matrix16.73%, in constructed fixtures.
These are not timing percentages, measured gameplay frequencies or SwitchFPS.
Corrected adjacent-loop tests now prime actual blocks/links before counting;
the prior cold-included rows are superseded, not used to estimate improvement.

Code census32,094 emitted/8,863 classifier declines, zero failures/resets.
Peak native bytes28,154,948 (profile off) or30,208,980 (on), below33,554,432;
largest images5141/5157 words. These are compilation-capacity measurements only.
Actual ARM64 RAM-log callback regression still has zero gameplay file calls and
verified overflow-tail/shutdown flushing. No additional runtime clocks or disk
logging were added. r27 and all prior readonly milestones remain untouched.

Cycle15 census rejects normalization of native FP value registers: few useful
cross-block values would not repay normalization/guard costs. A narrower
known-empty logical tag proof is isolated instead, using spare x29 payload bits
and the existing one-instruction publication. It must pass independent logical
TOP/tag rotation, helper invalidation and original-code tests before retention.
Cycle16 separately experiments with proven-exact F32 addition guards; guard cost
may erase benefits in C1-dead paths, so refinement/rejection is expected if
relevant costs worsen. Neither experiment is part of validated14.

Primary6ms remains unmet/unmeasured; fallback not selected. No recommended NRO
or public package prepared. Next: finish15/16 review, retain only relevant correct
improvements, run consolidated gates and preserve the next checkpoint.

## Cycles15/16: reviewed integration and numerical repair (2026-10-18)

The final15 refinement consumes a known-empty logical x87 tag bit only at the
first island in a native block, with no incoming normal values and one required
empty slot. x29 bit0 still carries context validity; bits8..15 contain only the
current committed island's rotated empty-tag facts. The existing MOVZ publishes
both at unchanged cost. Helpers and dispatcher clear all bits; no values or
uncommitted FPU state are cached across blocks. Normal owner/environment/head,
numeric, address, fault and store guards remain. Isolated15 passes5226 dedicated
cases/17426 slices,1018 independent physical tag checks,3999 real helper entries
with volatile-register/NZCV clobbers,1280 additional same-block cases, production
FP/context/retail checks and91168 JIT selftests. Grouped replay922474→908532 and
triangle22335→21808 native instructions. Cold-only vertex and dot fixtures cost
one extra branch per invocation (+36/+12 in their normal-CW totals). This limited
tradeoff is explicit; no gameplay hit-rate or time benefit has been measured.

Cycle16 rejects both dynamic exponent guards. The general guard passed its
numerical proof/tests but worsened triangle/grouped counts; the C1-only variant
passed10286 differential cases yet saved only141 instructions in the vertex
fixture and added8 on refusal. Preserved fullguard/c1guard snapshots are excluded.
The retained experiment is compiler-only: if a normal-range dyadic result lies
on a2^q grid with |v|<=2^m and m-q<=53, emit the exact native arithmetic and clear
observed C1 without a residual. Existing input/control-word/address guards remain.
An independent rational proof passed28930 admitted values; seven static original
integer-difference scaling fragments pass1540 comparisons and improve17028→16776
instructions across36 normal-CW inputs each. These fragments are not established
sampled hotspots and their gameplay frequencies/subsystems are unknown.

**Numerical defect found and corrected before release:** stress testing the
exactness proof exposed unchecked signed Bound exponent arithmetic introduced in
cycle6. Repeated squaring can exceed int32 within a legal64-op island. Wrapped
descriptors could falsely omit a range guard in14, and the unchecked16 variant
also falsely cleared C1. The extended14 audit differs from preserved r27 in61/62
probes; the permanent dense/partial-budget matrix contains120 mismatches. Neither
is an observed physical gameplay failure; r27 is unaffected. Do not recommend the
old14 checkpoint simply because its earlier narrower tests passed.

Both defensive-only and optimized checked16 compute propagation in int64, store
only int32-range facts, and forget wider facts. Every next operand is therefore
bounded at int32, preventing overflow of the int64 intermediate too. The exactness
subtraction is int64. Both pass all654 permanent r27-reference cases, correcting
those120 mismatches. Checked16 also passes2770 environment/transactional cases and
all11 refreshed production FP suites. The unsafe exactness snapshot is rejected.

The reviewed15 and checked16 changes touch disjoint input/publication versus
arithmetic/proof regions. integrate_checked_cycles15_16.py verifies both isolated
source fingerprints and nonoverlap before merging into hotspot-combined16-private.
Its ELF8cdc7884e4b631d0bf63062caf8d39a6c8cfb0af25f12eabd1bbcd5a88527253
passes full24+19 combined gates against r27. Source audit passes106
unchanged runtime files, exactly seven approved changed/added files. Capacity
off/on passes32094 emitted blocks, zero failures/resets; profile-on peak30215764
of33554432 bytes. RAM logger4096-chunk test retains zero gameplay file calls.
The first combined overflow-gate invocation omitted required --reference and
exited at argument parsing. The runner was corrected; an exact-ELF/test-bound
resume reran that gate successfully and retained the other18 passing reports.
The argument-error log is retained separately. All24+19 are now passing;
checked16 replaces active14, and all historical checkpoints remain unchanged.

## Read-only17/18 decisions and isolated19

Strict singleton stale-shadow-store deferral is rejected: almost no eligible
sites in the controlled hot routines. The initial broader multi-store census
mistakenly discarded completed-store prefixes when a final non-store island
ended at a block-size boundary. Corrected multistore17_census_prefix.json is
authoritative: it finds two-store plane/grouped prefixes (20 publication words
per visit), five interpolation stores (132 words), and four matrix groups with
4/6/3/2 stores (304 publication words total). Triangle/dot have none. The
interpolation group has conservative static input/output overlap; the proposed
cheap whole-interval disjointness gate would reject it. Final publication,
output staging, bounds/SMC/numeric proofs and alias guards remain even in the
other groups. The240 grouped publication instructions per controlled traversal
are an upper bound, not removable work. Duplicating original native islands for
refusal also consumes limited code-cache headroom. No17 optimization is
implemented or accepted; it remains a lower-priority feasibility opportunity,
not proof of a gain or proof that useful grouping is impossible.

Cycle18 pure integer load-bias reuse is rejected for this scope: the read-only
production census finds only76 optimistically removable materializations across
14 controlled fixtures, mainly two small eligible blocks in grouped traversal.
Most major blocks contain x87/stores and are excluded; existing MOV/POP sharing
already removes many apparent repetitions. Cold restoration costs are not in
that optimistic figure. This does not justify a new register-lifetime contract.

Cycle19 instead expands the existing intra-island canonical read proof from one
to at most two repeated address expressions. It reserves private x3 after input
proofs through the last read; publication can then reuse x3 normally. x1 keeps
the existing first range. No helper runs during the proven interval, no state
crosses islands/blocks, no values are retained, and refusal executes the same
original batch before any guest/FPU/RAM side effect. Census finds this in actual
6EFE8/6F023/12342 and17 matrix islands. Initial1500 full-state/full-RAM/host-FP
differentials pass, including alias, bounds/fault-order, overlapping/SMC stores,
budgets, integer/wide/indexed/FS and exception data. Actual original-code replay
passes704 cases: plane64826→63242, triangle21808→21745, vertex64050 unchanged,
dot11950 unchanged versus checked combined16. Full grouped replay passes494
cases and improves908532→898758 instructions. All11 refreshed FP gates and
profile-off/on capacity pass with zero failures/resets, as does RAM logging.
The full remaining CPU and20 targeted gates are still required before19 can
replace the now-validated16. No19 public/recommended build is prepared.

Cycle20 is a further isolated refinement of19: use already-proved host bases
directly in scaled-immediate loads, removing the temporary address ADD. Only
representable, size-aligned displacements qualify; others retain original
address preparation. Range proofs, numeric stencils and guest access order
are unchanged. Dedicated signed-offset/unaligned/edge-width and full-state tests
are being prepared; no20 acceptance or performance claim yet.

All counts here are warmed production ARM64 instructions in emulated controlled
fixtures. They are not measured execution-time ratios, full matches or Switch
FPS/JIT milliseconds.6ms remains the primary unverified objective; no8/10ms
fallback has been selected. No recommended release or repeat capture requested.

## Cycles19/20/21 and isolated22, continued2026-10-18

Checked16 is now sealed read-only:103 files/321 source members,24+19 suites.
Cycle19's11 refreshed FP gates,1500 dedicated comparisons,704 original hotspots,
494 grouped traversals, profile-off/on capacity and RAM logging all pass. Matrix
in identically bound original-kernel reports falls158508→147438 instructions;
the source/harness/default-CW inputs and guest steps agree. No complete19 release
is prepared: final consolidated validation includes subsequent20/21 instead.

20 folds already-proven range pointers and aligned/encodable byte offsets into
the existing native loads. Other offsets retain the original ADD+load path.
704 original-code comparisons pass versus19: plane63242→62674, triangle21745→
21689, vertex64050→63834, dot11950→11926. The dedicated offset test passed every
state/memory check but initially required all four count fixtures to improve.
Actual controls were f32:982→976, f64:1003→997, i32:897→891, i16:2882 unchanged.
The final performance assertion now requires no regressions and some benefit;
an unchanged helper-refused case is not claimed as accelerated. Its initial log
is retained. Investigating that refusal found the separate correctness issue21.

**21 inherited r27 x87 defect:** opcodeDE memory FI arithmetic must not pop,
while DE register arithmetic does. MakeInlineX87Plan distinguishes them, but
the arithmetic emitter incorrectly popped for everyDE. Most cases failed its
final head/dirty checks and reverted to helpers. Eight erroneous pops can wrap
back to the expected head, however, and preloaded dirty slots can mask that
check too. Read-only audit reproduces eight stacked ones plus eight FIADDm16(1):
r27 native output2, original interpreter9. Sixteen adds produce3 versus17.
This is a legal stress sequence; no physical gameplay failure is asserted.

The one-line repair pops only for !mem && opcodeDE, matching the existing plan.
The permanent754-case gate passes all eight memory forms, depths1/2/4/8, repeated
arithmetic, signed/extreme/zero integer operands, allTOP rotations, sticky flags,
guest environments, partial budgets and memory faults.65 cases differ from old
r27 native but match its original helpers and independent integer-add results.
Warm two-operation FI controls fall from2038..2122 to883..938 instructions by
remaining native. These are not identified gameplay invocation frequencies.

Reference-quality note: an initial JIT-disabled interpreter reference disagreed
only at deliberately invalid memory because its outer loop has a different
fault-stopping policy. The final reference retains r27 JIT/batch boundaries and
disables direct FP islands via g_r10Optimize, using the unchanged original x87
helpers. A separate six-address audit confirms21 matches that helper reference
and old native fault behavior, while canonical deep-stack arithmetic matches the
independent interpreter result. The failed reference attempt/log is preserved;
it is not concealed or counted as a runtime repair. Final test doc/report state
the precise reference mode.

Consolidated19+20+21 ELF53736f95da210dbe40175e6dc1397bda202d63449879f772ab05c7a034914752
is running full24 production and22 targeted gates against r27. Source audit
passes106 unchanged files and the same seven approved changes. Capacity off/on
and RAM logging pass without failures/resets/gameplay file calls. It remains
isolated until those complete gates pass;16 and r27 remain protected.

22 moves only original x87 fallback-batch preparation to the existing cold tail
area. Successful inline islands, including isolated FNSTSW AX, fall through
without branching over cold code; a refusal runs the same original batch with
the same guest registers, stack, EAs, fail-EIP and retirement calculation, then
branches back. No speculative commit, lazy FPU state or new numerical shortcut.
Compile-time guard invalidation remains conservative. New TK_X87_BATCH records
first/count/spill and the existing fixed tail/assembler limits still apply.

The isolated22 ELFf279190bb75cfcc754243b69dd3290b4c3e6f91aedfbd06cabbc00754213c269
passes the initial four FP edge/range/dense/context gates. Six matched original
fixtures have identical full state, RAM, host FP and retired instructions. Their
executed generated64-byte-line footprints fall97→88,106→100,129→110,58→51,
461→436 and305→291 (plane, triangle, vertex, dot, grouped, matrix). Generated
immediate branches fall17→9,33→20,27→14,11→6,910→537,49→27. These proxies
exclude host helpers and do not measure cache misses, cycles or Switch speed.
Dedicated dense-tail, cold environment, status/flag, alias/store/fault and budget
validation is running. No22 acceptance yet; any cold return-branch penalty must
be recorded and code-capacity/full regression gates are required before adoption.

The campaign remains active. No hardware target, stable60, fallback priority,
full feature coverage or final recommended NRO has been claimed or prepared.

## Consolidated21 accepted and sealed

All24 production and22 targeted suites pass on exactly ELF53736f95da210dbe40175e6dc1397bda202d63449879f772ab05c7a034914752
against preserved r27. The special FI16 suite uses its declared original-helper
reference to correct, rather than preserve, the old dense-stack numerical defect.
The same ELF passes source audit, profile-off/on capacity (32094 emissions,
zero failures/resets; profile-on peak30200596/33554432 bytes), and RAM logging.
Checked21 becomes active; the full16 checkpoint and original r27 stay read-only.
Source fingerprints match the exact compiled input; no22 outline changes enter21.

| Matched original-code workload | r27 ARM64 instructions | Consolidated21 |
|---|---:|---:|
| Plane/line query |70950|62674|
| Triangle containment |25868|21689|
| Interpolation fragment |66450|63834|
| Candidate dot fragment |12756|11926|
| Grouped-record caller/callees |1020441|893880|
| Matrix multiply with temporary result |190305|143778|

No time or FPS conversion is made. Native word-FI throughput gains are correct
controlled fixtures, not established hot gameplay frequencies. The source audit
still confirms106 files byte-identical, seven approved runtime changes only.

Isolated22 passes670 dedicated cases and four initial FP suites plus capacity,
source audit and RAM logging. Its default-CW fast control improves2927→2903;
forced-helper CW067F costs68726→68752, explicitly retained for evaluation. Full
24+23 suites are running;22 remains outside active21 until all pass.

Read-only23 integer range-predicate census finds only3 executed checks in the
interpolation fixture and39/56681 generated instructions in grouped traversal;
plane/triangle/dot/matrix and three original object-list fixtures have zero.
Actual removable checks are fewer because initial admission must remain. Extra
duplicated fast/cold integer-run code and helper/SMC proof are not justified by
this measured scope. No23 runtime implementation is retained. This does not
establish a whole-game limit or prove6ms impossible.

## Cycle22 accepted after complete consolidation

Exactly ELFf279190bb75cfcc754243b69dd3290b4c3e6f91aedfbd06cabbc00754213c269
passes all24 production and23 targeted suites against r27, with actual static
constructors/parity and exact test fingerprints. It also passes source audit,
both full code-capacity modes (32094 emissions, zero failures/resets, profile-on
peak30200596/33554432 bytes) and RAM logger callbacks. Active22 is promoted only
from this compiled input;21/16/r27 checkpoints remain recoverable/read-only.

| Matched original-code workload | r27 instructions | Consolidated22 |
|---|---:|---:|
| Plane/line query |70950|62330|
| Triangle containment |25868|21557|
| Interpolation fragment |66450|63366|
| Candidate dot fragment |12756|11866|
| Grouped-record caller/callees |1020441|888578|
| Matrix multiply with temporary result |190305|143118|

These are production ARM64 counts in controlled warm fixtures, never measured
Switch execution-time percentages. The reduced generated-code-line footprint
is a proxy only; real A57 cache/branch behavior remains unknown. A forced-helper
control pays26 extra branches across its26 fallbacks. No numerical, flags,
memory, guest instruction accounting, host FP or helper invalidation difference
is accepted except the independently verified inherited FI16 numerical repair.

Read-only24 ordered dependency analysis refines17: interpolation includes real
FSTm32→later FLDm32 dependencies at86371→86385 (offset28) and8637B→86390
(offset32), both exact4-byte intervals. They are required explicit F32 rounding,
not redundant numerical conversions. Matrix candidate prefixes have no same-
expression write/read overlaps, but need two unknown-base guard pairs each.
No24 runtime implementation. A multi-store transactional design must preserve
these forwarded raw bits, partial/fault/helper state, stale popped cache bytes,
native register layouts after refusal and32MiB code headroom. Standalone cached
loads would require validity publication/invalidation across intervening helpers;
their bookkeeping can erase the few saved instructions. Do not adopt by count
alone or assume actual gameplay alias hit rates from these fixtures.

The original hardware profile now predates several changes to CPU work and hot
layout. This environment cannot time the Switch A57/cache, GPU/driver or complete
multiplayer matches. Updated physical timing is required to rank higher-risk
whole-routine/transactional redesign against remaining costs; it is not evidence
that6ms is impossible and no8/10ms fallback is selected. A future consolidated
hardware candidate must first have a deliberate release label, reversible input
registration, complete public-source rebuild and installation/rollback checks.
No internal checkpoint NRO is recommended as-is or labelled a verified60FPS build.

## Consolidated r28 hardware candidate — release QA

The separate hardware-candidate source carries the explicit r28/0.78.0-rc1 label.
The only runtime-source difference from accepted22 is its startup label and main
file line endings. ELF42782b02358e06e24d47bed5a84003ec21739b075fbaea9e4d85cba3b21206fb,
NROe558995a0a5984d1eb4ec3bbf3d4b43674f523bf7e5b4c4497e2f15d11f9d813.
Fresh24 production+23 targeted suites pass on this exact labelled ELF, with exact
test fingerprints, along with source audit, both code-capacity modes and RAM logs.
The same original-code count totals as22 are retained; no time/FPS inference.

All524288 input states and8 simulated disconnect/reconnect cycles pass through
the actual compiled input hook, both reversible mappings and four slots. Reviewed
face instructions are at1B8AC/1B8B0/1B8C4/1B8D4; hashes and current+legacy profiles
are registered. This tests software input translation, not physical radio pairing.

The native Windows EXE is8673792 bytes, SHA02e140b046202e890ba72d1d8c6668bb16f6edea8a5c275e09c2a265338c81fc.
Full native-core installations validate all453 assets plus audio directories,
both layouts, launcher titles/icon, Unicode/space/nested source paths, preserved
saves/settings/extras, injected-copy failure rollback and rejection of missing,
damaged, invalid payload/style and overlapping targets. Actual EXE resources
match its runtime/INI/guide. A separate11-case Python/native prepared-folder gate
passes with the exact r27 rollback and preserved old backups. Actual EXE CLI
verify-only succeeds, creates no install directory, and exports diagnostics without
the absolute source path. GUI interaction and Switch execution are not claimed.

Build/test environment corrections are retained privately: restricted mapped OS
temp was unwritable, so Windows build scratch now uses the explicit output parent.
Hard-link fixture creation was denied; independent copies replace it. A deeply
nested fixture left native cleanup staging behind; a short explicit scratch root
passes rollback/cleanup, including Unicode/space names. Arbitrarily long Windows
paths are not established as supported. The first prepared-folder attempt used
the full-installer driver by mistake; the correct dedicated patch driver passes.
No game/installer runtime validation was bypassed to resolve these attempts.

Geometry evidence is carried with verified component bindings: the accepted main
SHA47e3c96e6ca9a16ba07c198bd7f44e305b701f64b4238929c744910ce91fc893
matches the full9385-part replay,234806 differential checks and178439760 reference
vertex comparisons. Current main differs only by label/line endings; all nine
replayed renderer function fingerprints agree. The current vertex-reuse header
matches9790 index checks, and24 compiled complete-pushbuffer callback cases are
bound to their replay source and ELF. No stale r27 header proof is substituted.

The public source export/independent rebuild and final package-integrity gate are
the remaining release checks. It will contain one current NRO, complete public
source, exact r27 rollback, native setup and one consolidated hardware procedure.
Generated owned-game code/assets are excluded from public source and regenerated
locally.6ms and60FPS remain unmeasured on the candidate; no fallback selected.
