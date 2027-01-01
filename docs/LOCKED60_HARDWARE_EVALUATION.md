# One consolidated Switch evaluation

Your completed r27 `profile=1` capture has been analyzed. It does not need to be
repeated. This evaluation measures the new implementation on the same original
Switch hardware; development-side instruction counts do not establish its FPS.

Use `profile=0`, `math_counters=0`, `phase_timing=1`, `ram_log=1` and the same
resolution, clocks, audio, cache settings, launch method, charging/dock state,
match options and four human/CPU assignments as your comparison baseline.

1. Play four Tom characters in Snow/Ice, Wild West and Ship, with about two active
   minutes per arena. Include normal combat and effects. Note arena changes and
   approximate log swaps or elapsed times. Kitchen is a useful regression check.
2. If a recent matched unprofiled baseline is unavailable, one short r27 Snow
   timing run followed by the same actions in r28 provides a controlled reference.
   Keep this separate from the already completed native-block profiling capture.
3. In the same r28 session, check one/two/three/four players, pause/resume, leaving
   and re-entering matches, controller disconnect/reconnect, menu inputs, sound,
   music, saves and visible effects. Note character combinations or arenas that
   were not exercised; this is not proof that every combination works.
4. Exit cleanly and save the complete log before relaunching. Include the startup
   settings, `[exclusive]`, `[thread-time]`, `[perf]`, `[latency]`, loading/mesh
   lines, clocks, final `[jit]` and RAM-log/shutdown footer, plus your observations.

Compare several sustained active-gameplay windows, not menus or one best window.
The primary question is JIT time toward 6 ms; also examine total frame time
against 16.667 ms, slow-frame frequency, game speed, responsiveness and audio.
Do not add helper estimates to JIT time: they overlap it. Graphics-call wall time
is not a measurement of GPU busy time. Histogram quantiles are bounds from their
reported bins, not exact per-frame P95/P99 measurements.

Report regressions even if the final footer says PASS. A clean shutdown does not
prove full stability. Keep the r28 log and use the r27 rollback if needed.
No new profiling capture or separate diagnostic NRO is required for this first
consolidated evaluation.
