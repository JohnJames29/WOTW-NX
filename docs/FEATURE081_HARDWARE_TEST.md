# One consolidated adaptive/controller acceptance session

Historical procedure for the earlier candidate. Use
[EXPERT081_HARDWARE_TEST.md](EXPERT081_HARDWARE_TEST.md) for this update.

Back up the working installation, including _PROFILES, _SAVES, wotw.ini and
control_style.json. Install ONE matching controls package/Setup-WOTW.exe from this
candidate. Keep existing prepared assets and saves. Use the normal full-memory
title override. No per-feature configuration edits or rebuilds are needed.

1. Cold launch, select an existing profile and verify prior unlocks. Check title
   A on Switch layout / Plus on PlayStation, including idle demo. Create/rename
   another profile, return to the original and confirm isolation/music.
2. Undocked with physically attached Joy-Cons and no external pad, select Quick
   Game. Record the FIRST screen shown: it must already be Change Grip/Order,
   never the general Controllers landing menu. It must admit attached Player1.
   Cancel once; retry and return normally. One human + CPU must enter gameplay.
3. In the same session, detach Joy-Cons/use wireless pads for tabletop, then dock
   with two/four controllers. Select Quick Game and the existing Tournament
   setup. Already-connected pads must not skip pairing. Check each slot's input
   independently, sideways left/right, disconnect/reconnect and applet cancel.
   Also check attached P1 plus a wireless No1: they must control separate slots.
   Release buttons after any reassignment. Do not accept a settings shortcut.
4. Sleep/resume between matches; attach/detach and dock/undock. Check input order,
   no duplicated actions, return to the correct menu and no crash/hang.
5. In a CPU match on Extreme, spend roughly30seconds on each: rushdown, repeated
   primary attack, sustained guarding, lateral evasion, retreats, then switch
   strategy. Observe defense, contextual throws, spacing and varied commitment.
   Use real fighting rather than standing still. Note anything exploitably easy,
   unfair reactions, impossible attacks or navigation problems. Repeat a match
   within the same profile to check retained trends and changed-strategy recovery.
6. Run equivalent Unfair conditions. It must use the same adaptive tactics, with
   human75% and CPU125% HP/outgoing damage only. Check rematch/reset and then
   Extreme/Hard: modifiers must not stack or carry over. Include ordinary PvP.
7. Finish repeated matches/menu returns, save and exit cleanly via host options
   (L+R+Minus; sideways SL+SR+Minus/Plus). Relaunch and verify saves/models.

Keep wotw-log.txt after clean exit. Preserve [controllers-flow],
[controllers-applet], [controllers], [difficulty-match], [difficulty-ai],
[adaptive-model], [adaptive-save/load], [adaptive-actions], final PASS/RAM-log
summary and any crash report. Note controller styles, attached/tabletop/docked,
mode/characters/arena and the exact first native screen displayed. One combined
log/session is enough; do not repeatedly change diagnostic configurations.

This is acceptance of exact visual UI and gameplay strength, not a request for
another profiler campaign. A successful SDK result or PASS line alone is not
acceptance. If needed, use the included corrective-2 matching-layout rollback NRO
and keep all assets/saves/sidecars backed up; no public release is overwritten.
