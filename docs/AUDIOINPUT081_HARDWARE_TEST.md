# One combined audio, controls and stability acceptance session

Back up the complete working `switch/wotw_nx` folder, especially profiles, saves,
settings and learned data. Use the same face-layout package as before. Replace
only `switch/wotw_nx/wotw_nx.nro`; prepared assets and saves remain compatible.
Confirm startup says `0.81.0 audio and controls stability experimental`.
Keep RAM logging enabled; no profiling/configuration changes are required.

1. Check the existing profile/progress and unchanged face-button combinations.
   Enter Quick Game using the accepted native pairing screen. Check attached
   Handheld and full-controller input where available. Full controllers: L Tag,
   R Block, ZL+ZR Taunt/Rage. Single triggers alone should not Taunt or Block.
2. Play a best-of-three through **all three rounds**, then a longer multi-round
   match. Listen for music in every round, voices/effects, intended victory
   music and normal volume. Pause/resume and restart a round once. Include a
   long round so the original soundtrack can reach its loop/playlist boundary.
3. Play Tag Team with at least two human participants, including one single left
   and one single right Joy-Con where available. Solo SL tap/release Tags; SR
   Blocks immediately. Try simultaneous and staggered SL+SR, hold either first,
   hold both, release one first and repeat. Chords must not Tag; partial releases
   must not Block or Tag. Release both before the next solo shoulder action.
   Normal game restrictions still apply to switching and defensive animation.
4. Check Melee/Team, Quick Game and the existing Classic Tournament/Challenge
   entry paths. L must not bypass Tag eligibility in ordinary non-Tag play.
   Confirm Rage requirements and original Taunt timing. Do not change profiles
   or reset learned AI merely for these checks; include Extreme/Unfair rounds.
5. Rematch, change stage, return to the menu (check menu music) and start another
   match. Briefly enter/cancel Tournament setup, then complete Tom and Jerry
   Challenge sequences and continue until at least **20 stage/match transitions**
   have occurred. Check completion rewards, saves, audio, skins and normal AI.
6. During this session, reconnect/reassign a controller and switch full/single
   layouts through native pairing. Pause, sleep/wake, and use available handheld,
   tabletop/docked configurations. Check independent slots, audio and no stuck
   shoulders afterward. Preserve the log before relaunch; exit cleanly, restart
   once and verify saves/profile isolation and learned data.

Use the existing clean-exit shortcut (full controllers ZL+ZR+Plus) or host menu
Exit/save diagnostics. Save the complete log, any Atmosphere report and notes
of round/music changes. New records: `[music-stream]`, `[music-lifecycle]` and
final `[snd]` totals. Retain `[memory]`, owner/free-span, `[challenge-entry]` and
final PASS records. `healthResetSerial` may advance for multiple fighters in one
round; do not interpret it as an exact round number. Do not use audio silence in
a victory/menu fade alone as proof of a stream bug; record the actual transition.

This is one integrated physical test, not seven separate builds. Internal replay
does not prove audible playback or complete Challenge stability. If a failure
occurs, preserve this capture and saves instead of resetting progress. Roll back
by replacing only the NRO with the same-layout tested expert fallback. The public
v0.80 fallback predates profiles; read INSTALL before using it.
