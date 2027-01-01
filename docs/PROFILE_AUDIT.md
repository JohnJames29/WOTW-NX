# Pending physical profile: evidence and interpretation audit

**Update:** The user subsequently supplied the accessible path
`log/Pasted text(20261017-081537).txt`. The complete file is now analyzed in
`PHYSICAL_PROFILE_FINDINGS.md` and the accompanying physical-profile JSON files.
The availability observations below describe the initial attachment-only audit.

Read-only audit of `locked60-work/WOTW-NX`, 17 October 2026. No runtime,
checkpoint, release or attachment was modified. The new capture described as
`Pasted text(20261017-081537).txt` is not available in the inspected attachment
inventory or accessible workspace log paths. The attachment metadata contains
only the five earlier performance logs, ending at the existing r27 profile-OFF
session. There is no basis to assign measured drop/cancellation rates yet.

## What the profiler actually measures

The block sampler keys by full guest block-entry VA. It records one chosen block
body up to the next executed native-body seam, using a seeded 1,024..3,071
countdown and one closing boundary. Its histogram has 4,096 lifetime slots and
at most 32 probes per insertion. The hash uses `eip >> 4`, but equality compares
the full EIP: it does **not** merge 16-byte regions. Nearby block entries may
share an initial hash slot and increase collision pressure. The table never
evicts or clears at window snapshots, so early resource/menu blocks can occupy
space needed by later arenas. A high drop rate would be biased, not a random
loss that can be corrected by multiplying all costs by a common factor.

Completed block samples include the prior block body, outgoing tail, successor
entry guards/budget/gate and the close helper up to its timestamp. They can also
include descheduling. `ownMs` subtracts completed non-native exclusive ledger
time only when `phaseTiming=1`; x87 helper time within NativeJit remains included.
The clock-pair test measures two back-to-back timer reads, not full seam
overhead (`fullBoundaryCalibration=0`). Keep raw counts/times. Do not subtract
the clock-pair minimum as if it were the cost of the complete sampler boundary.
At 19.2 MHz a timer tick is approximately 52.083 ns, regardless of the six
decimal places used when sampled milliseconds are printed.

Only top 16 retained blocks per snapshot are printed. A PC missing from a
window is unreported, not unexecuted. A block's min/max ticks are lifetime
extrema, not that window's percentiles. Full retained histogram time is not
printed, so the fraction of *time* represented by the top 16 cannot be computed
from the supplied fields. Their fraction of retained sample *counts* can.

The r4 dispatcher sampler is a separate mechanism: one in 256 Run-loop dispatch
contexts, with the whole chained dispatch charged to a **64-byte bucket**.
Thus `82740` represents `82740..8277F`, `12C40` represents `12C40..12C7F`, and
likewise for the other listed aligned dispatcher buckets. These are entry
contexts, not exact sampled block entries or verified function starts. Do not
disassemble an arbitrary rounded bucket address and assume it begins a valid
instruction. Do not add dispatcher time to block time or to exclusive frame
totals; they overlap.

## Exact arithmetic when the log arrives

Let S = block header `samples` (completed), I = `invalidLedger`, D = `drops`,
C = `cancelled`, A = `starts`, R = `clockReads`.

- Valid completed observations = S − I; retained histogram observations = S − I − D.
- Table drop fraction among valid observations = D / (S − I), if denominator > 0.
- Invalid-ledger fraction = I / S; cancellation fraction among closed/cancelled
  attempts = C / (S + C). Also preserve the raw counters.
- Pending-sample change across a window = A − S − C, normally −1, 0 or 1.
  Across the complete capture, verify the start/end pending state.
- Expected sample clock reads = A + S; R − A − S should be zero. The bounded
  128 startup calibration reads are reported separately, outside this total.
- Printed top-16 count coverage = sum(top-row samples) / (S − I − D).
- A row's average retained raw duration is rawWallMs / row samples; average
  retained exclusive estimate is ownMs / row samples. Always show sample N.

The r4 header uses a different definition: its `samples` are already accepted
histogram observations. Its drop fraction is D / (S + D). Its printed time shares
are shares of retained sampled dispatch time. Never sum cumulative `[profile]`
snapshots together, and never sum `[profile]` with `[profile-window]` deltas.
`[block-profile]` counters are already deltas between snapshots.

Rank exact block PCs separately for Snow, Wild West and Ship resource epochs,
with raw windows retained. Compare sample count, total retained ownMs and average
own duration; do not conflate frequency with per-execution cost. Exclude mixed
loading/match-end windows where defensible, keeping their records. Close-window
attribution and `crossedWindows` can carry a block across a resource boundary.
Without the actual log, no hotspot ranking, drop percentage or corrected JIT
time can be inferred from the user-provided address list alone.

## Analyzer seam found during audit

The existing `tools/analyze_block_profile.py` replaces backslashes but does not
remove the Xbox drive prefix before comparing file paths with `ARENAS`. Actual
`[file] OPEN D:\GFX\...` lines consequently fail that arena mapping. The separate
`analyze_locked60_log.py` already strips this prefix correctly. No active tool was
edited. The isolated `analyze_profile_quality.py` normalizes only an in-memory
copy of file-open lines before calling the existing parser, and exports the
normalization/provenance explicitly.

Run the isolated tool once the real file path is supplied:

```
python locked60-work/hotspot-evidence/analyze_profile_quality.py --log <capture> --out locked60-work/hotspot-evidence/physical-profile-quality.json
```

The tool preserves per-window headers/top rows, quantitative quality measures,
separate resource epochs and separate dispatcher bucket ranges. Missing block
data yields null rates, never assumed zero loss. Synthetic arithmetic/path tests
are independent of physical measurements.
