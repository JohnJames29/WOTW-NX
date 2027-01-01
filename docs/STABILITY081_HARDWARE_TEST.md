# One consolidated long-session acceptance run

Back up the complete working `switch/wotw_nx` folder, particularly `_PROFILES`,
`_SAVES`, settings and learned-model files. Choose the same controller-layout
package as before. Replace the NRO at `switch/wotw_nx/wotw_nx.nro`; prepared game
assets, XBE, settings, profiles and learned data can be reused. The startup log
must identify `WOTW-NX 0.81.0 stability experimental`.

No per-feature build, configuration changes or model reset are required.

1. Open the existing profile and confirm progress, unlocks, difficulty and normal
   controls. Use native pairing as usual; do not change its configuration merely
   for this test. AI behavior should retain the accepted expert improvement.
2. Briefly enter Tournament setup, cancel to the main menu, then complete Tom's
   Challenge. Confirm results, rewards, unlocks, saving and return to the menu.
3. Continue directly into Jerry's Challenge and complete it. Continue with other
   characters/stages, rematches and returns to the main menu until at least 20
   match/stage transitions have occurred. Include a few Extreme/Unfair rounds;
   movement, speed, controls and the existing difficulty modifiers must agree.
4. During the same session, pause/resume, briefly sleep/wake the console and
   reconnect/reassign a controller normally. Include handheld/tabletop/docked
   changes only where available. Check audio, visuals and player assignments.
5. Change to another profile and back, checking isolation. Exit cleanly, relaunch
   once and confirm completed progress and learned data remain. Preserve the log
   from before relaunch so the long-session capture is not replaced.

Keep the full `bulk_renderer.log` / `wotw-log.txt`, any Atmosphere crash report,
and notes of characters, arena, completion rewards and controller changes.
Useful new lines are `[memory]`, `[memory-owner]`, `[memory-virtual]`,
`[memory-backing]`, `[alloc:*]`, `[memory-fatal]` and `[memory-invalid-free]`.
Existing `[challenge-entry]`, `[frontend-invalid-transition]`, profile/AI summaries
and final PASS remain useful. Logging stays deferred in RAM; no continuous SD
logging or special profiling capture is needed.

Compare memory at the same kinds of checkpoints, especially successive
`phase=main-menu` / `phase=match-start`. A stage may legitimately retain different
resources; increasing live bytes are not automatically a leak. Owners, largest
free region, total free, allocation/free differences and later returns establish
whether it is bounded. Any allocation assertion must stop with diagnostics,
not continue with a null copy or claim success.

This is the first physical test of this stability candidate. Automated resource
and heap endurance do not prove complete game endurance. If a problem occurs,
keep this one integrated capture and save backup; do not reset progression.

Rollback: fully close the game and replace only the NRO with the matching layout
from the tested expert rollback. Keep the same assets, profile/save trees,
settings and learned data. The public v0.80.0 fallback is also retained but predates
profiles and the new difficulties; consult INSTALL before using it.
