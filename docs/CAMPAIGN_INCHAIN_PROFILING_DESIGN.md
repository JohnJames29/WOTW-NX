# Measuring execution inside linked native chains

This records the implemented optional sampler and its evidence limits.
The r26 hardware log has `profile=0` and explicitly reports
the r4 sampler OFF. It contains no dynamic block or instruction frequency trace.

## Why the current profile cannot identify a hot guest function

`source/engine/x86_interp.cpp::R4ProfileScope` starts at a Run-loop entry and
times a complete dispatch. `jit::JitStep` can run a directly linked chain up to
the 327,680 guest-instruction slice limit before returning. The scope attributes
the whole chain, including nested host callbacks, to its first 64-byte EIP
bucket. Enabling this profile could identify expensive chain entry contexts;
it cannot identify the actual costly blocks inside those chains. The existing
`jit-trace` diagnostic likewise prints the dispatcher entry and first ten ops,
not every linked block. Its per-record formatting/flush behavior also makes it
unsuitable as a sustained gameplay workload capture.

`[jit] final` entries and `[phases] entriesPerFrame` are dispatcher entries, not
the number of linked native block executions. Emitted-word category percentages
are static code size. Neither establishes dynamic block-tail or x87 cost.
Heartbeat PCs are sampled where the outer Run loop regains control and have
the same chain-boundary bias. Do not rank game simulation functions from them.

## Correct sampling seam

Use `EmitBlock` in `source/engine/jit/jit_emit.cpp`, after the body landing pad
and the `ADDS X_ACC` / `B.GT lSlice` budget check and before the first guest op.
Both dispatcher entry (`b.body`) and linked entry (`b.code`, after stale/fault
guards) reach this seam. Sampling here records a block that will actually run.
Do not start a sample before the budget check or on a stale prologue exit.

Choose sampling at compilation/startup. When profiling is OFF, emit no sampler
instructions, literals, per-block counter writes or callbacks. A changed profile
setting requires a cache reset/restart; precompiled blocks cannot be silently
treated as instrumented. Preserve the existing fast production path.

The diagnostic-only inline gate uses a fixed global signed countdown:
load address, load count, decrement, store, branch while positive. When zero,
start a sample for this actual guest block and set count to -1. On the next
executed block boundary, close the pending sample and reset to a pseudorandom
positive interval. A fixed 1/N schedule risks aliasing periodic combat loops;
the seeded PRNG interval is bounded to 1,024..3,071 block boundaries and
allows reproducibility and avoids a single periodic phase. Log the seed and
interval policy. Never claim a fixed countdown's systematic samples are random.

The ordinary gate costs approximately six emitted instructions per block, even
when it does not time a sample. Its performance cost is unknown until measured.
The diagnostic must report this overhead and must not be used to claim matched
unprofiled FPS. A very short bounded profile phase may be preferable to an
entire match if gate overhead is material.

## What to record

Use fixed bounded storage, with the guest block entry, static op count, completed
sample count, wall ticks, exclusive-JIT estimate, nested host/graphics/audio/IO
ticks, min/max duration, cancellations and overflow/drop counters. Keep the
addresses as guest VAs; do not record process pointers, personal paths or guest
asset bytes. Use a bounded histogram or RAM ring and format only at infrequent
window snapshots/clean exit. Never flush to SD on individual block samples.

The two timestamps must surround adjacent *actually executed* block seams.
Take the start timestamp as late as possible after sample metadata is prepared;
take the close timestamp before hashing/aggregation. A full zero-work seam
calibration has not been implemented. Startup reports 64 clock-pair
measurements and `fullBoundaryCalibration=0`; those pairs do not include the
complete seam. Durations remain raw: no guessed constant is subtracted.
Long block wall time
includes OS descheduling, so it is not a CPU cycle count.

To separate nested host time, use differences of the existing exclusive timing
ledger. `BasicLedger::Checkpoint()` charges the active phase and returns all
phase totals, so start/end snapshots can separate `NativeJit` from Host,
RenderPrep, Texture, Graphics, Present, Audio, FileIO, Wait, HostPoll and
Diagnostics. A full Snapshot copy costs time. A dedicated read-only scalar
view/sum of already accumulated non-NativeJit counters avoids copying every
call counter. Since both boundaries run in NativeJit, nested phases have
completed and their tick deltas are available without charging current native
time. Record timer/aggregation overhead separately where possible. Do not add
x87/SSE sampled helper estimates to the exclusive phase totals.

If a sample begins in a block that executes a host callback, a swap and timing
window checkpoint may occur before the next block. Attribute the eventual
completed sample explicitly to its start or close window and log that policy.
Do not clear pending state on a mid-chain swap. A profile snapshot should not
silently reassign half of a block to the next window.

## Exit and ABI correctness

In the profile-enabled `g_enterThunk` epilogue, cancel any pending sample before the Run loop
performs unrelated dispatch, allocation or compilation. An unlinked exit,
budget/stale/fault exit, guest stop, host escape or code flush must not cause the
next chain to close an old sample. Report cancellations by reason if known;
frequent cancelled last blocks are selection bias, not zero-cost blocks. The
disabled entry thunk contains no cancellation call or enabled check. An
optional explicit end boundary could time those blocks, but it must execute
before chain teardown and preserve identical exit semantics.

The helper must preserve x19..x28 (all pinned guest registers, CpuState pointer
and instruction budget), x29 (resident x87 bookkeeping), x30 and SP. Preserve
all live vector registers, including resident x87 values and packed SSE values.
A plain C++ callback can clobber v0..v7/v16..v31 under AAPCS64, even if its source
looks integer-only. Compile/inspect a leaf helper with `general-regs-only`, or
emit the clock/counter logic without calling C++. Verify its final disassembly
contains no SIMD/FP instructions or calls into code that can clobber them.
Preserve FPCR/FPSR. At this seam integer scratch registers are dead, but verify
the guard-hoisting state is initialized after it; do not inject callbacks into
the middle of a guarded load, x87 island, SSE register run or guest instruction.
ARM NZCV is scratch after the budget branch and before guest code emission;
guest EFLAGS remains in CpuState. Test this assumption against all emit paths.

## Required validation before hardware use

- OFF compilation emits the same generated block bodies as the uninstrumented
  engine for the same addresses/op corpus; no timer reads or counter writes.
- ON/OFF differential execution compares complete guest CPU/FP state, all mapped
  guest RAM, exception/fault outcomes, budget retirement and SMC behavior.
- A deterministic fake clock and phase ledger test exact adjacent-block
  attribution, random interval distribution, overflow handling and calibration.
- Known linked A/B/C loops, direct/indirect branches and call/return paths verify
  that the hottest internal block is sampled even if it is never a dispatcher
  entry. Compare sample ratios with an exact bounded test-only block trace.
- Test first-load faults, stale successors, exact-fit/short budgets, chain
  returns, helper faults, host callbacks, swaps within callbacks and cache flush.
- Seed all resident x87/SSE registers, x29, guest pinned registers and FPCR/FPSR
  with sentinels and verify no clobber. Inspect actual helper machine code.
- Measure production workload instruction/clock-read overhead at OFF and ON,
  with the same workload and both default/helper-heavy paths. Native instruction
  counts show overhead shape; physical Switch timing establishes its real cost.
- Assert no per-sample SD writes/flushes and bounded RAM use/log drops. Distinguish
  wall sampled percentages, sample frequency and estimated exclusive cost.

## Remaining uncertainty

The implementation improves block attribution but still does not capture a
complete deterministic match. Recovering animation/collision/physics subsystem
names requires correlating sampled VAs with the original executable's call
graph and data access patterns. The existing native region inventory is a
verified static subset, not a measured hotspot list. Frame-total comparisons
still require matched four-player arenas/characters/configuration and a
repeatable input sequence. Profiling alone cannot establish an achieved FPS.
