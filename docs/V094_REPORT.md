# WOTW-NX v0.94.0 — achievements and final corrections

v0.93.0 (tag `v0.93.0-rc`) is the starting point. v0.94 answers the v0.93 follow-up
list (7 items) and the two items added while it was being made (name keyboard text,
LEGAL NOTICE and startup sequence). **Nothing in this report was measured on a
Switch**: results come from the deterministic qemu harness (the production runtime
built for aarch64 Linux with a software model of deko3d and, where stated, the real
deko3d library in debug mode), host unit tests, static analysis of the original XBE,
and Wine on Linux for the Windows setup. Hardware-only questions are in section 8 and
in the single session `V094_HARDWARE_TEST.md`.

## 1. Item by item

| # | Request | Done |
|---|---|---|
| 1 | ACHIEVEMENTS visible in OPTIONS; hidden menu and L + R + − removed | The original OPTIONS screen (0x27590) builds a VIDEO row (+0x1A8, string 0x49, result screen 9) that this game never adds. A guest patch at 0x2787D adds it to the element list between CREDITS and CHEATS MENU (list order = cursor order) and moves CHEATS MENU and EXIT down one row (0.07 apart, EXIT keeps its gap). Its text is **ACHIEVEMENTS:n/55** with the original colour escapes (label gold, count in the value orange), read from the active profile every frame. Choosing it (OPTIONS → 9) opens the achievements page over OPTIONS with the select sound; back plays the back sound and returns. The host OPTIONS menu, its shortcut (L+R+−, SL+SR+− / SL+SR++) and its code are removed. |
| 2 | Tournament glow: blue / gold, titles without | The selected row's flare is the original's: SPRK (blue) on the blue theme, SPR2 (gold) on the red one (both from the installed FE.xmf), breathing ±5 % as measured in v0.93. Page titles no longer draw a flare. Same in SAVE PROFILES (DrawHostMenu). |
| 3 | Descriptions just above A BACK / B SELECT | One rule for every page: a description ends at y 610 (the hint bar's centre is 644), never above the last row + 8 (tournament pages, Replace/Abandon confirmations, SAVE PROFILES, achievements). |
| 4 | Recognise earlier progress | At the main menu of every profile (30 frames after its save is loaded; every load, for old, new and migrated profiles), everything the save proves is unlocked quietly, then one pop-up "YOUR PROGRESS COUNTS – n ACHIEVEMENTS RECOGNISED FROM YOUR PROGRESS"; later progress found the same way gives one pop-up per achievement. Saves are only read; achievements are only added. **What a save proves** — the game saves one 0x74-byte block (0x16A1F8, `save.xsv`, signed; 0x145D9): costume lists, unlocked characters and arenas, 7 flags, settings. (a) Challenge: the final-stage code (0x2DE50 → 0x2DEAB) unlocks exactly one reward character per Challenge character (byte 15 of its ladder record at 0x16A148 + c·16: Tom→Spike, Jerry→Tyke, Spike→Nibbles, Butch→Lion, Nibbles→Duckling, Duckling→Eagle, Tyke→Butch, Eagle→Monster Jerry, Lion→Robot Cat), so "c and its reward unlocked" proves c was beaten (#1–#9, #12). (b) Costumes (#13–#18): each character's record is 5 costume ids + a count; the game adds each earned id once (0x2DFA0; ids per character and arena at 0x2DA50: Tom/Jerry 1–4, Spike/Butch/Nibbles/Duckling 1–2, 0 = default; Spike's 2 also when the bosses are beaten, 0x2DF13), so a complete set is exactly 5/5/3/3/3/3 distinct ids. (c) Nothing else is recorded. **Costume fix (follow-up)**: the first v0.94 packages ignored the costume list whenever 0x16A253 was set; that flag is written only by the original ALL COSTUMES cheat code (0x207A3 → 0x2DCB0), which overwrites the list with the complete one (0x16A058) — earned costumes are kept nowhere. Owner's decision: a complete set in that state counts, marked UNLOCKED (CHEAT) (stored in bytes 16–23 of `achievements.dat`, inside its checked range; v0.93 still reads the file). The owner reports no cheat use, so on that profile only complete sets count; the page now shows each costume achievement's progress (LOCKED - n OF m COSTUMES) and the log has the whole saved block (`[achievements] save block 16A1F8: …`). Verified with a save the game itself wrote (Tom 5/5, Jerry 3/5, Spike 3/3 → #13 and #15 on load, profile 1 and profile 2 of 4, nothing repeated on the next launch). The unlock-everything cheat code (0x207BE) leaves the same character state as beating every Challenge and cannot be told apart. |
| 5 | HARD, EXTREME, UNFAIR satisfy "Hard" | Every "Hard" condition is match difficulty ≥ 2 (0 Easy, 1 Medium, 2 Hard, 3 Extreme, 4 Unfair): the timed Challenge achievements (checked for every match of the run) and all new ones. No achievement depends on another difficulty. |
| 6 | Remaining 28 achievements | **All 28 detected (55 of 55)**: 13 in the first packages, the 15 stage achievements in the final build (section 2). No row says NOT SUPPORTED YET. |
| 7 | Keep the PURRFECT fix | Unchanged (0x45F12: each winner's health against its own maximum); CAN'T GET ANY MORE PURRFECT THAN THIS! builds on it. |
| 8 | Name keyboard shows what is typed | Section 3. |
| 9 | LEGAL NOTICE, shorter stand-in loading picture, sequence | Section 4. |
| 10 | ROUND ROBIN wording (follow-up) | Removed from the League players page ("6 FIGHTERS - 15 MATCHES"); the League's schedule and standings are unchanged. It appeared nowhere else in the menus. |
| 11 | "B fast finish" when the player loses does not work in team play (follow-up) | Section 2b. Cause: the original FAST FINISH only reads the controllers of human fighters; a watched CPU-only tournament match (team type) shows the prompt but has no such controller. Fixed for matches without any human fighter; Quick Game team matches were already correct. |

## 2. Achievements

All conditions are read from the original game's state (addresses checked against the
supported XBE). A per-match / per-round tracker (`achievements.inc`) reads the match
set-up once and samples the fighters every presented frame; hits are classified at the
original damage call (H_CombatDamage, now for every hit, not only on EXTREME/UNFAIR).

| Fact | Where |
|---|---|
| Mode | front end (master+0x4D4) +0x502: 0 Challenge, 4 Quick Game; tournaments: +0x508 or the port's tournament; "Versus" = Quick Game only |
| Tag match | front end +0x507 = 1 (the Quick Game commit sets it for TAG, 0x26143; the set-up screen's own type byte is cleared at 0x26279) |
| Monster Jerry stage | front end +0x503 = 2 (Challenge set-up 0x1D758, Frankenmouse with Monster Jerry) |
| Arena | front end +0x501 (also in Challenge) |
| SET POWER | team record front end +0x4A4 + team·0x17, member power at +4+member, 0..5; 0x40C2C moves the fighter's stats (100−base)·value/6 towards 100: value = bolts − 1, so "power 6"/max = 5, "power 3" = 2, min = 0 (harness: one press on the power row 0→… and six bolts = 5) |
| Fighter | master+0x4E0+i·0x7080: team +0x701C, member +0x701D, character +0x701F (fighter init 0x40B10), on stage +0x7023 (the original's own test at 0x41EE0), action +0x5510, held item +0x556F, berserk bar +0x5590 (capped at 100, 0x45AB4) and berserk +0x5594 |
| Round | master+0x1C919 set when a round is decided (0x45FF2), cleared by the next round's set-up (0x18A50). Health resets do not mark rounds: a tag fighter's health resets when it first tags in |
| Fight time | master+0x1C90C set by the round set-up (0x18A43), cleared when the fight starts after READY/FIGHT (harness trace) |
| Devolve | 0x15C47C4: flask hit (0x3F437), Monster Jerry's berserk end (0x458DA) or countdown (0x4A708) |
| Hit kinds | strike 0x3ACCA (armed when the striker holds an item, as the original's lookup 0x3A973, not for attack class 9), thrown/projectile object 0x3F668/0x3F688/0x3FFBC/0x4001F (owned object), thrown fighter 0x40A7D, status 0x41B75 |
| Robot Cat's rotary attack | action 62: harness captures show his propeller spinning for as long as the action lasts |

New detections (harness: each unlocked by its scenario, see section 6):

| # | Achievement | Condition as detected |
|---|---|---|
| 10 | I Fear No Man… | Challenge Monster Jerry stage won on Hard+ with the devolve flag still clear; or Versus Hard+, you power 3 vs CPU Monster Jerry power 6, won within 20 s of fight time |
| 11 | Give It a Spin | single opponent CPU Robot Cat, Hard+, round won without taking damage while he is in his rotary attack; Challenge, or Versus with power 3 vs 6 |
| 31 | Dynamic Beat Up | Versus Haunted Mouse, you Lion vs Monster Jerry, Hard+, unlimited time, all max power; no attack action used twice (a restarted attack counts) |
| 34 | Snowball Fight Gone Wrong | Versus Snow Fight, Jerry vs Duckling, Hard+, unlimited, max power; every hit you landed a thrown item |
| 35 | Touché, Pussy Cat | Versus Luncheons and Dragons, Tom vs Nibbles, Hard+, unlimited, max power; every hit you landed a strike with a held item |
| 36 | Black Cat Bossa Nova | Versus Paws, Butch min power vs Tom max power, Hard+, unlimited; berserk bar never full, berserk never started |
| 38 | Me, Myself, and I | Tag Frankenmouse, Tom & Robot Cat vs Jerry & Monster Jerry, Hard+, unlimited, max power; switched, never one fighter more than 10 s in a row |
| 39 | Nowhere to Hide | Tag Unfurgiven vs a CPU team that never changed its fighter during the round |
| 40 | The Tortoise and the Hare: Reimagined | Tag Ciao Meow, Eagle & Butch vs Nibbles & Duckling, Hard+, unlimited, max power; every hit by your team landed in berserk |
| 50 | The Time Is Meow | Tag Haunted Mouse vs Jerry & Monster Jerry, Hard+, unlimited, max power; only your Robot Cat on stage, won within 2:00 |
| 51 | Poor Fragile Thingies… | Tag Frankenmouse vs Tom & Butch, Hard+, unlimited, max power; only your Monster Jerry on stage, won within 0:30 |
| 53 | Can't Get Any More Purrfect… | PURRFECT in Challenge or Versus, Hard+, every CPU opponent max power and not Robot Cat, never below full health this round |
| 54 | Flasktastrophe | the original flask devolve (hook at 0x3F437) with the flask thrown by you within 5 s of fight time |

"Max power" in the RetroAchievements notes is taken as every fighter of the round at
six bolts (it cannot be met by the player alone); where the notes name each side's
power, that is used. Time conditions use fight time (after READY/FIGHT).

**The 15 stage achievements (final v0.94.0 build).** Found in the original code and
data rather than guessed; details and addresses in `docs/achievements_reference.md`:

| # | Achievement | Detection |
|---|---|---|
| 19–29 | the eleven special-weapon achievements | Each arena's hidden weapon is the item kind whose static descriptor (+0x7D kind, 0x80 bytes) has +0x6A set; the item spawner only spawns it after MAP DESTROYED. The knockout blow (the last damage before the round ends with the opponent at 0 health) is read at the original damage routine with its call site, item kind, effect (table 0x173A88) and strike column: poison (rotten eggs → status 2 from request bit 21) and freeze (frozen barrel → flag 0x4000) are credited to the hit that requested them; the 3-hit combos count three consecutive special-weapon strikes; the dynamite must hit the opponent itself (not its explosion radius); Frankenmouse also accepts its electricity (0x401A0); the bees are the stage's bees after a beehive the human stuck on a fighter comes off (hook at 0x689B0). |
| 30 | G.O.O.D. Boys | the Fridge's destructibles manager (objmgr+0x145C, destroyed count +0x476, reset each round): the round is won with nothing destroyed |
| 32 | I've Got a Big Crush on You | the Crusha state in the Scrap Yard class (level master+0x1C8F0, +0xC0A+fighter set while inside): four entries of an opponent in one round |
| 33 | Cruisin' for a Bruisin' | every object slot's thrower (class 6 in flight, +0x1409) is remembered; everything the human grabs and every hit must come from objects the CPU threw |
| 37 | Solid | an opponent hit by Towering Infurno's cement bags (kind 9, effect 16 = the original's immobilise request) |

## 2b. FAST FINISH (follow-up report, item 11)

**The original feature.** When a knockout leaves no human fighter in play while two or
more teams are still in (0x45E56–0x45FA7), the game shows "No Humans Left!" and sets
master+0x1C90E; its HUD then draws "Ⓧ Fast Finish" (0x5BC97–0x5BD3C; the X glyph is the
confirm button: B in the PlayStation layout, A in the Switch layout). In every frame of
the fight state (0x18D14) it asks 0x17950 whether the controller of a **human fighter**
(fighter+0x7020) *holds* logical button 0x10 (Xbox A; pad +0xC2 now / +0xC4 before,
0x13F50); while it does, every CPU fighter's health is multiplied by 0.992 per frame
(0x45B70, floor 1.0), so the next blow ends the fight. The rule depends on the fighters,
not on the mode. Harness, Quick Game TEAM set-up (you + CPU vs two CPUs; you + CPU vs one
CPU; three teams; one fighter per team), you knocked out, the button held from frame
3190: the CPUs' health falls at exactly that rate and the rounds end at 3516 / 3482 /
3513 / 3563. Tag never gets there (a Tag knockout ends the round, 0x45E1A).

**The failure.** The port's tournaments play CPU-only matches when CPU VS CPU MATCHES is
WATCH (between the player's matches, and every remaining match after the player is out).
The original front end never builds a match without a human, so 0x17950 has no controller
to ask. In a one-against-one match the first knockout ends the round and no prompt
appears; in a team match (2 v 2) the first knockout leaves both teams in, the prompt
appears, and holding the button did nothing (harness: League, TEAM type, watched
TEAM B vs TEAM C; first knockout at 2813, button held 1200 frames from 3469, health lost
only to blows).

**Fix.** At the caller (0x18D1E, the `mov esi,0x10` before `call 0x17950`): when no
fighter of the match is human, the port answers instead, with the same "held" test over
every connected pad (logical map pad+8+id·2, pad+0xC2/+0xC4); in every other match the
original instruction and call run unchanged. Log: `[fast-finish]`. Same watched match
after the fix: held from 3469, every CPU at the 1.0 floor by 4018, knockout at 4290,
result committed at 4470; without the hold nothing changes. The Quick Game runs give the
same frame numbers before and after.

**Engine finding on the way.** The first attempt hooked 0x17950's entry and read ESI:
the first call saw 0x10, every later one a stale value. Linked (in-chain) host escapes
spill and reload the full x86 register file only for feature hooks 80–111 — the range
was written when 111 was the last feature hook; hooks 112+ (added in v0.91–v0.94) got
the lean D3D treatment (ESP, ECX, EDX out; EAX, ESP back). Of those, only the v0.94 flask
hook (119, #54 Flasktastrophe) reads a register outside that set (EBP, the object that hit
Monster Jerry), so #54 could have credited the wrong thrower on hardware; the harness
never reached that stage. The range now covers every feature hook (80–127, the same range
`platformEscape` routes to `featureEscape`); they run a few times per round, so the cost
is nil. Verified with a probe hook at 0x17950: ESI 0x10 on every call after the change.

## 3. Name keyboard (item 8)

The profile and tournament names use the system's inline keyboard in AppletDisplay
mode. That mode draws only the keys: showing the text is the application's job (libnx:
ChangedString / MovedCursor replies). v0.93 never drew it. v0.94 registers both
callbacks (they arrive in `swkbdInlineUpdate`, including the initial text of a rename)
and draws the current text, a blinking caret at the reported cursor and *n/24* (*n/15*
for tournament names) in a box above the keyboard: NEW PROFILE n / RENAME PROFILE n on
the SAVE PROFILES backdrop, PARTICIPANT NAME over the dimmed roster. The menu font has
capitals only, as the profile list itself. The keyboard's lifetime is unchanged from
v0.93 (created per name, closed as soon as the name is decided or cancelled, before any
other applet). The log records each change as length/cursor only (no names).

Harness keyboard model (`harness/nx_shim.cpp`): typing one key every 3 updates,
backspace, cursor to start/end, cancel; reports the initial text and every change as
the system keyboard does. Checked: new profile with lower case and two backspaces
("tom and jerry fan"), rename with an insertion at the start and backspaces ("NEW CAT"),
cancel (name unchanged), tournament participant ("ACE 1"); the typed text, caret and
count are visible in every capture, the names are saved and shown afterwards.

## 4. Startup (item 9)

| | v0.93 | v0.94 |
|---|---|---|
| First screen | cartoon warning (DXT1, 1280×720), minimum 3 s; the game started only after it | **LEGAL NOTICE**: the supplied PNG stored losslessly (QOI, 1672×941, 1.0 MB, round trip checked by `tools/build_legal_notice.py`), drawn full screen and scaled by the GPU to 720p / 1080p, **5 s**, no input. The port initialises and the game starts underneath; the game's blank first presents show the notice |
| Game's own loading screen | after the stand-in picture | **always complete, right after the notice**: the game's first drawn frame is its loading screen; if it comes before the 5 s are up, the game waits on that frame (not yet shown) for the rest of them. Startup is slower only by that rest (at most what the port and the game would have saved) |
| Stand-in loading picture (LOAD_ENB with the empty bar) | from the game's start until its first drawn frame | only if the game has still drawn nothing when the notice ends, and only until it draws (harness: not needed) |

Harness (`t94_boot`): notice from the first frame; the game's first drawn frame came at
swap 2 and waited 4984 ms; then the game's loading screen with its bar filling, its legal
screens and the WB logo. The log has `[legal-notice] shown for … ms (port initialisation
… ms, blank game presents covered …, game's first frame held … ms)` and
`[loading-screen] …`; the hardware session asks for these timings.

(The first v0.94.0 package let the notice cover the game's frames instead of holding
the game: a loading screen drawn within the 5 s could be hidden. Replaced.)

## 5. Menus (harness captures, 720p)

OPTIONS with ACHIEVEMENTS:n/55 (original font, spacing, motion, glow; label gold / count
orange), the achievements page, tournament pages on the blue and the red theme (blue and
gold flares, titles without), descriptions above the hints, the name boxes and the
LEGAL NOTICE were captured and checked.

## 6. Validation

**Follow-up build (this package: FAST FINISH and the feature-hook register file).** The
final source built for the harness, 720p output: lane F (FAST FINISH, section 2b), lane V,
lanes A and B, the profile lane and lanes W1/W2 (the whole stage-achievement set on one
build) — **77 runs, 0 crashes, 0 deko3d errors, 0 tournament warnings, 0 applet faults**;
per-run results in `validation/v094-harness.json` (`groups`). Compared run by run with the
fourth package's runs of the same scenarios: the same results, and W1 now unlocks all twelve
of its achievements on this single build (#19–#23, #25–#30, #55). Two lane A/B runs differ, as
expected: the fourth package's lane A/B runs came from a build before the #55 window rule
and gave #55 for costumes added in the menus (`t92_cpuskin`, `t93_ach`); this build does
not. Lane R (the real deko3d library) was not re-run: nothing
in this change reaches the renderer.

The fourth package's runs (116, below) are kept in the same file as `earlier_builds`.

Harness (the final candidate source built for the harness, 720p output; `harness/v094_suite.sh`
lanes A, B, R from v0.93, lane V for v0.94, lanes W1/W2 for the stage achievements,
`harness/v093_profiles.sh`): **116 runs, 0 crashes, 0 deko3d errors, 0 tournament warnings,
0 applet faults** (fourth package).

| Group | Runs | Result |
|---|---|---|
| OPTIONS row and page (`t94_ach_opts`) | 1 | ACHIEVEMENTS:10/55 between CREDITS and CHEATS MENU after the unlock-everything pokes (10 recognised from the save state, one summary pop-up), page opened from OPTIONS and closed with back |
| Gameplay achievements (`t94_*`, profile on HARD, Quick Game set up through the original set-up screen's own bytes) | 6 | unlocked by their scenarios: #10 (Versus, Monster Jerry in 20 s), #11 (Robot Cat, no rotary hit), #36 (berserk bar tracked, max 100 never reached), #50 (Robot Cat alone 15.8 s), #51 (Monster Jerry alone 8.6 s), #52/#53 (not for a Robot Cat opponent, not in tournaments); #31 unlocked in an earlier build of the same code (a mash that repeats no attack is luck); negative checks (earlier build of the same tracker): tag switches of a CPU team counted (#39 correctly not given), Purrfect+ refused against Robot Cat and in tournament matches, Bossa Nova refused in another arena |
| Progress already in a save (`t94_costume`, `t94_retro*`, `t94_cheatcost`) | 5 | a save the game itself wrote (OPTIONS > SAVE GAME, signed) with Tom 5/5, Jerry 3/5, Spike 3/3 costumes: #13 and #15 recognised on load with one summary pop-up, as profile 1 and as profile 2 of 4 (achievements.dat written only in that profile), Jerry shown LOCKED - 3 OF 5 COSTUMES; the next launch recognises nothing new and shows no pop-up; with the ALL COSTUMES cheat flag the complete sets show UNLOCKED (CHEAT) |
| League players line (`t94_league_text`) | 1 | "4 FIGHTERS - 6 MATCHES", no ROUND ROBIN |
| Name keyboard (`t94_kb*`) | 3 | typed text, caret and count visible while typing; lower case, backspace, insertion at the start, cancel; "tom and jerry fan", "NEW CAT", "ACE 1" saved and shown; keyboard launched/closed once per name |
| Profiles + Quick Game controller applet (create in slots 1–4, select 1–4, rename) | 9 | pass: keyboard closed before every controller applet (`keyboardAlive=0`, `rc=0`), match reached, all profiles kept |
| Tournament flows, colours, PURRFECT/CPU tiers, menus (blue and red) | 7 + 9 | same flows as v0.93: launches, results, colour restores, PURRFECT keep=1/0, no achievement in tournament matches. Two runs differ only by time-seeded chance: `t91_draw` drew a different random CPU (Nibbles instead of Butch), so its scripted tiebreak match was still running when the script ended; `t93_extreme`'s CPU won its match sooner, so the script's later presses simulated 3 more matches |
| Gameplay regressions (Ice 4P, Desert 4P, Challenge win, Quick Game result, dock switching, block-linear model) | 6 | pass |
| Startup (`t94_boot`) | 1 | LEGAL NOTICE 1672×941 for 5 s, the game's first frame held 4984 ms, then its own loading screen complete (bar filling), stand-in not needed |
| Real deko3d library (debug, all checks): menus, Elimination 8, Ice 4P, colours | 4 | 0 errors / warnings |
| Stage achievements and the achievements without a v0.94 test (lanes W1/W2, `harness/scenarios/v095`) | 53 | positive and negative scenario per achievement; results per achievement in `docs/ACHIEVEMENTS_CHECKLIST.md` |

Not exercised in the harness: the Challenge-only paths (Monster Jerry stage, flask
devolve, timed Challenge; hooks installed with their signatures checked), Tag runs that
need the player to switch on purpose (#38) or attack only in berserk (#40), the
thrown-item / held-weapon-only runs (#34, #35; their hit classes are seen in the logs),
SaltyNX with SaltyNX present.

Unit tests: `tests/v093_tests.cpp` (menu motion, durable log ordering, CPU tiers) with
ASan/UBSan pass; `tools/build_legal_notice.py` checks the QOI round trip against the
source pixels. Layout patch: the four face-button extracts of the final NRO (0x68358,
0x68360, 0x68374, 0x68398) located with `tools/find_face_patches.py`, checked by
disassembly (`ubfx #1`, `sbfx #0`, `ubfx #2`, `ubfx #3` on the same register) and
registered as profile `v094-achievements-final-corrections`.

## 7. Setup-WOTW.exe

| Check | Result |
|---|---|
| Build | llvm-mingw clang 19.1.4, x86-64 PE, version 0.94.0, embeds the v0.94 runtime (registered profile `v094-achievements-final-corrections`) and guides; imports only Windows system DLLs + the Universal C Runtime; two builds byte-identical (sha256 `fec489cae702115a277218473d13f2c29afc67eddbd342ae4780afd8c54259b2…`); no game files embedded. |
| CLI suite under Wine (`tests/windows_setup_tests.py`, 19 invocations) | pass: both layouts, repeated runs, verify-only, earlier package upgrades, wrong/missing inputs rejected before any write, Unicode/space paths, GUI defaults, locked-font rollback. |
| GUI under Wine + Xvfb (the real window, real clicks) | Build PlayStation layout: complete. Build Switch layout: complete (461 files). Upgrade of a v0.93 folder: complete; profiles, saves and `wotw.ini` unchanged; runtime now v0.94. Missing `default.xbe`: "Setup failed", nothing written, diagnostics exported without paths. Screenshots in `validation/v094-setup-gui/`. |
| Output runtime | Code image identical to the registered v0.94 build for both layouts (Switch `ad2ad5ac…`, PlayStation `ece8c65d…`). |
| Manual migration (`migrate_install.py`) | 7 cases pass (both layouts, legacy and current folder, repeat, failure), baseline v0.93. |

**Wine is not Windows.** The program was not run on a Windows PC; step 16 of the
hardware session checks it.

## 8. Hardware-only questions

1. The OPTIONS row and the achievements page on the console (look, sounds).
2. Recognition of the real profile's earlier progress (step 1b).
3. The name box above the real system keyboard (position under the keyboard, typing,
   backspace, cursor, cancel).
4. Startup timings: LEGAL NOTICE length, whether the stand-in loading picture appears.
5. One or two of the new achievements in real play (steps 10–13b), including one hidden weapon.
6. Setup-WOTW.exe on Windows.
7. The achievements whose unlock could not be produced in the harness (positive side):
   #24, #32, #33, #34, #35, #39, #40, #54 and the Challenge form of #10 — see
   `docs/ACHIEVEMENTS_CHECKLIST.md` (their negative side and the hit classification they
   use were verified).
8. A harness-only crash seen when a match's CPU fighter was switched to "human" by a
   memory poke in the middle of a fight (no controller behind it); a normal 2-player set-up
   with both controllers ran the same scenarios cleanly. Not reachable through the menus,
   listed so a disconnected second controller during a fight is tried once on hardware.

## 9. Checkpoints

Git tags `v0.93.0-rc` (start), `v0.94.0-rc1-notice-overlap`, `v0.94.0-rc2-notice-hold`,
`v0.94.0-rc3-save-progress` and `v0.94.0-rc4-achievements` (the four earlier v0.94.0
packages, superseded) and `v0.94.0-rc` (this candidate: all 55 achievements detected, the
FAST FINISH follow-up and the feature-hook register file); the history bundle is part of
the delivery; no earlier release folder was changed.
