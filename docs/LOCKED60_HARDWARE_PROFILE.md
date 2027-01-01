# Completed r27 hot-block capture

The requested capture was supplied and fully analyzed on17 October2026.
No repeat profiling capture is requested. See
`LOCKED60_PROFILE_FINDINGS.md` for all110 windows,28 block snapshots, resource
boundaries, sampling bias and the verified original-code relationships.
The original file is `Pasted text(20261017-081537).txt`, SHA-256
`1bf4f52a2ef9d89dbc4b36ac5dade47710a7d896569ca9393175e64fcecdcc34`.

The procedure below records the completed capture configuration. It is retained
for reproducibility, not an instruction to repeat the test.

The development changes have no measured Switch frame-time result. The primary
target remains JIT <=6 ms with correct gameplay and locked 60 FPS. Neither 8 ms nor
10 ms has been selected as a fallback.

The earlier unprofiled log could not locate expensive blocks inside native
chains. The new capture fills that gap. It does not capture complete CPU/RAM
states, exact invocation frequencies, or post-change hardware performance.
Code-size percentages and dispatcher entry contexts are not a substitute.

Use your existing tested r27 NRO. It already contains the required profiler.
Internal development binaries are not recommended builds.

1. Save your current `wotw.ini` and log.
2. Set `profile=1` and restart r27. Keep `phase_timing=1`, `ram_log=1`,
   `math_counters=0`, `native=0`, and all other settings unchanged.
3. In one session play four-player matches with Tom in all four slots:
   Snow/Ice, Wild West, then Ship. Capture 60–90 seconds of active combat in each
   arena. Keep the same options, controllers and launch method.
4. Exit cleanly using ZL+ZR+PLUS so the RAM log is saved. Preserve the complete
   log before relaunching, with arena order and unusual events noted.
5. Restore `profile=0` and restart for normal play.

Useful output includes `[block-profile] ON`, window headers with nonzero
`samples`, and `top=` rows containing `eip`, `rawWallMs`, `nestedMs`, `ownMs`.
Keep complete `[exclusive]`, `[thread-time]`, `[helper-sample]`, `[mesh]`,
`[loading]`, final `[jit]` and RAM-log footer as well.

The profiler adds instructions at native block boundaries. Its FPS is diagnostic
and cannot be used as a matched unprofiled performance result. Older
`[r4-profile]` lines time whole-chain entry contexts; `[block-profile]` rows
locate work inside chains. The top 16 rows are partial sample summaries, not a complete
trace. Clock-pair calibration does not measure the full sampling boundary and
OS descheduling remains included in wall time.

This completed grouped capture identifies routines for the current substantial
changes. A later consolidated optimized candidate needs a matched unprofiled
comparison and frame-pacing measurement. The capture cannot establish P95/P99
or development performance.

## Development continuation

`tools/analyze_block_profile.py` has been run on the complete log, using locally owned
`default.xbe` with `--xbe` for original-code annotations. Review resource epochs
and cancellation/drop counters before ranking. Original-code annotations are
not captured runtime bytes and do not prove function ownership. Keep executable
and generated game fixtures out of public reports.

Replay the leading blocks against preserved r27 through the production emitter
and helpers, comparing full CPU/FPU/RAM/fault/retirement state. Measure actual A57
execution time before accepting performance claims; offline ARM64 instruction
counts and desktop geometry replay times do not establish Switch FPS.
