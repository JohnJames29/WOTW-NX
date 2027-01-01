# Locked60 engineering evidence — r28 hardware candidate

## What the hardware evidence established

The supplied r27 capture used four Tom characters in Snow, Wild West and Ship.
Translated CPU execution was the largest measured cost. Earlier demanding
windows reported JIT times of 16.252, 16.927 and 14.427 ms respectively, with
roughly 4 ms geometry preparation and 3–4 ms graphics-call wall time.
The analyzed complete profiling capture is identified by SHA-256
`1bf4f52a2ef9d89dbc4b36ac5dade47710a7d896569ca9393175e64fcecdcc34`.

Recurring blocks map to plane/line and triangle queries, interpolation and dot
calculations. Dispatch buckets also contain graphics wrappers. Bucket84FC0 begins
in jump-table data; wrapper84FD0 reaches submission/Swap. Rare long dispatches
there are not evidence of expensive arithmetic at the bucket base. Native-boundary
samples are partial and cannot be summed to account for the complete JIT budget.
The capture's approximately1% dropped native samples are biased by table/probe
limits; recurring ranks across arenas are more useful than isolated time shares.

## Changes retained

- Pinned materialized flags, direct flag publication, precise partial-flag
  liveness, direct adjacent conditions and native bit-test branches.
- Shared canonical memory-range proofs, two independent x87 read ranges, and
  folded load offsets with conservative ordinary-access fallbacks.
- Verified native floating-point facts, exact dyadic arithmetic, adjacent
  store forwarding, same-block register bridges and conservative empty-tag facts.
- Safe generation-proof sharing for pure integer native links.
- Original x87 fallback preparation moved outside hot bodies; helpers and fault,
  partial-instruction and budget semantics are retained. A forced-helper control
  pays one extra return branch per fallback; the normal-CW hot path removes it.
- Reuse of the renderer's already validated maximum vertex index, plus bounded
  frame-time histograms using existing timestamps. GLES2, visuals, game simulation,
  audio and clock/resolution policy retain their established implementation.

Two numerical defects were found in stress testing and repaired before delivery.
Unchecked compiler proof exponents could overflow on long squaring islands;
checked wide intermediates now forget facts outside their storage range. An
inherited r27 error applied DE register-pop semantics to 16-bit memory arithmetic.
Eight erroneous pops could wrap the head check and emit a wrong result. The
repair agrees with the original helpers and independent integer-add results.
Neither defect is claimed to have caused an observed physical gameplay failure.

## Matched development-side measurements

These are warmed production ARM64 instruction counts through the actual decoder,
JIT, helpers and chaining in ARM64 emulation, using controlled original-code
fixtures. They are not captured complete matches, elapsed time or Switch FPS.

| Workload | r27 | Integrated implementation |
|---|---:|---:|
| Plane/line query |70950|62330|
| Triangle containment |25868|21557|
| Interpolation fragment |66450|63366|
| Candidate dot fragment |12756|11866|
| Grouped-record caller/callees |1020441|888578|
| Matrix multiply with temporary result |190305|143118|

The grouped and matrix fixtures use about13% and25% fewer instructions. Their
gameplay frequencies and physical execution-time gains are unknown. Six isolated
original-code traces also touch fewer generated64-byte lines after outlining;
that is a footprint proxy, not measured hardware cache misses or a speedup.

## Validation and rejected approaches

The integrated checkpoint passes24 production ARM64 suites and23 targeted suites
with production engine constructors and an independently checked parity table.
Coverage includes full guest RAM/CPU/FPU, flags, NaNs/rounding/exceptions, aliases,
bounds, faults, host FP state, helper clobbers, code invalidation and budgets.
The inherited FI16 repair passes754 cases, correcting65 old-native mismatches;
the exponent repair passes654 permanent dense/partial-budget cases.

The full static code census emits32094 blocks with zero failures or cache resets,
both with profiling off and on. Profile-on peak is30200596 of33554432 bytes.
This is an unweighted compilation census, not a measured match working set.
RAM logging is exercised through actual compiled callbacks:4096 chunks, no file
writes/flushes during gameplay, verified bounded overflow and shutdown flushing.
Audio and geometry validation are included or carried forward only through exact
unchanged-source bindings. The package's validation reports identify release
control-mapping, installation and clean-rebuild results separately.

Dynamic F32 exponent guards were rejected when their admission/refusal overhead
erased relevant gains. Deferred logical flags, cross-block FP normalization and
an integer load-bias cache lacked sufficient original-workload benefit. General
geometry comparison caches were not reintroduced. Multi-store FP grouping remains
unimplemented: real rounding dependencies, alias/fault state, cold fallback layouts
and code-cache cost need stronger justification. The engineering journal records
the individual cycles, failures, corrected test assumptions and decisions.

## Remaining limits

No new Switch FPS, JIT milliseconds, stable60 result or complete-game compatibility
has been measured for r28.6ms remains the primary target;8/10ms fallbacks have not
been selected or justified as hardware limits. The old profile predates substantial
code/layout changes. Timing the Switch CPU/cache and complete four-player matches
is now necessary before choosing a higher-risk subsystem redesign.

Physical controller pairing, every character/arena combination, real GPU behavior,
long-duration play and save progression are not established by emulation or source
integrity checks. Reuse existing assets/saves and perform the single consolidated
evaluation described in LOCKED60_HARDWARE_EVALUATION.md.
