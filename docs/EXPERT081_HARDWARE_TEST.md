# One expert-combat and Challenge acceptance session

Back up the working folder, profiles, saves and settings. Install this candidate
using the existing control style. Reuse prepared Xbox assets and saves; no model
reset, configuration changes or rebuilds are required. The log must start with
`WOTW-NX 0.81.0 expert combat experimental`. The accepted controller system is
unchanged; check it normally while entering matches, without repeating a special
pairing capture.

1. Select the existing profile and Extreme. Fight actively using the documented
   B B Y attack, B B X approaches/escapes, both three-hit chains, repeated guard,
   thrown/melee weapons, taunts and Rage. Spend several exchanges on each habit,
   then switch tactics. Check actual combinations, counters, grabs, item contests,
   defense and navigation, not just diagnostic counts. Note unfair reactions,
   repeated failed requests, excessive taunts, endless circling or idle behavior.
2. Include furniture and walls in the fight. Check whether positioning leads to
   real original environmental impacts. Static wall planning is a known limit;
   report observed success/failure rather than expecting guaranteed throws.
3. Continue through multiple best-of-three rounds. Record whether the first
   round is competitive and later choices adapt. Try another character and a
   match with several CPUs, then briefly compare Hard. Controls and game speed
   must remain unchanged.
4. Use equivalent conditions on Unfair: it must use the same tactics with CPU
   125% / human 75% HP and damage, with no speed advantage. Rematch and switch
   back to Extreme/Hard; check for stacking or carried modifiers. Briefly check
   ordinary human-versus-human play.
5. For the crash regression, enter Tournament setup, cancel back to the main
   menu, then enter and complete the full Tom Challenge sequence on Extreme.
   Verify results, progression rewards, return to the menu, saving and a relaunch
   with the same progress. Also check a Challenge begun without preceding
   Tournament selection. These can be in the same consolidated session.
6. Select a different profile and confirm its progression remains independent;
   return to the first, finish a short match and exit cleanly using the existing
   host menu. Relaunch once and confirm the same profile and progress load.

Keep the resulting `wotw-log.txt` / `bulk_renderer.log` and any crash report from
this one session. Useful lines are `[challenge-entry]`, any
`[frontend-invalid-transition]`, `[expert-load]`, `[expert-outcome]`,
`[expert-final]`, `[adaptive-model]`, `[difficulty-health]`,
`[difficulty-damage]`, frame timings and final PASS. Record the character, arena,
round results and tactics alongside the log. No per-feature transfer is needed.

Rollback: close the application fully and replace only the NRO using the supplied
tested adaptive rollback of the same control style. Preserve game files and
profiles. The old build ignores the separate expert sidecar. The public v0.80.0
rollback remains available but predates profiles and the new difficulties.
