# Achievement verification checklist (v0.94.0 final build)

All 55 achievements have unlock detection; none is marked NOT SUPPORTED YET. This list
records, per achievement, the condition as implemented, the scenario that must unlock it,
the scenario that must leave it locked, and what was observed. Conditions and addresses:
`docs/achievements_reference.md`.

**What "verified" means here.** Everything below ran in the deterministic harness (the
port's own runtime on the original XBE, deko3d mocked or real), not on a Switch. Three test
aids are used and are only setup, never part of a decision:

- *KO assist* (`HARNESS_KO_ASSIST`, harness builds only): when a real original hit matches
  the spec, the victim's health is lowered just before it, so that this blow ends the round.
  The achievement code then judges the round exactly as it would in play.
- *Played by the original CPU logic*: in some scenarios the human fighter is driven by the
  game's own CPU logic after the match set-up was read (poke of +0x7074), which produces
  real item pick-ups, throws and combos; the tracker still treats that fighter as the human.
- *Hidden weapons released*: the original MAP DESTROYED flags (objmgr+0x1D8A/0x1D8B) are set
  so the game's own spawner hands out the arena's hidden weapon.

Every unlock is written at once to the profile's `achievements.dat` (`saved=1` in the log;
the files of the test runs were decoded and contain the unlocked bits) and queued as the
pop-up; the page shows it as UNLOCKED and the OPTIONS row counts it (`ach_opts`, v0.94
lane V). An achievement already unlocked is never unlocked or announced again.

Legend: **+** must unlock, **−** must stay locked. Test names are lanes V/W1/W2 of
`harness/v094_suite.sh` (scenarios in `harness/scenarios/v095`) unless noted.

| # | Achievement | Implemented condition (short) | + scenario → result | − scenario → result |
|---|---|---|---|---|
| 1–9 | Challenge characters | original Challenge final-stage code (0x2DEAB); from a save: reward character unlocked | `chal_tom` (live) → #1; save progress `ach_opts`, `retro*` → #1–#9 | profile without rewards (`kbcreate`) → locked |
| 10 | I Fear No Man… | Challenge Monster Jerry stage won before the devolve flag; Versus: power 3 vs MJ CPU 6, Hard+, ≤20 s | `fear` (Versus) → unlocked | `fear` rounds over 20 s → no second unlock; Challenge stage: note C |
| 11 | Give It a Spin | Robot Cat opponent, Hard+, no damage taken during his action 62 | `spin` → unlocked | rounds hit during the spin → locked |
| 12 | King of the Whiskers! | all of #1–#9 | with #1–#9 → unlocked | — |
| 13–18 | costume sets | complete set in the saved costume list | `costume`, `retro`, `retro2` → #13, #15 | Jerry 3 OF 5 → #14 locked; `relaunch` → nothing repeated; `cheatcost` → UNLOCKED (CHEAT) |
| 19 | Yolk's on You | KO by the poison drain of a poison the human's rotten eggs started | `sw_a0` → unlocked | `sw_a0_nohid` (KO by a drain without the eggs) → locked |
| 20 | Stabotage… | KO by the 3rd consecutive pirate-sword strike | `sw_a1p` (opponent a second, idle human) → unlocked | `neg_a5_first` (same code, 1st strike KO) → locked |
| 21 | Accidents Wheel Happen | KO blow: human's hammer | `sw_a2` → unlocked | `neg_a2_bare` (bare-hand KO) → locked |
| 22 | Sorry for the Inkonvenience | KO blow: human's octopus | `sw_a3` → unlocked | KO blows of other kinds (`neg_a2_bare` etc., same code) → locked |
| 23 | Frost Come, Frost Served | KO by the freeze drain of the human's frozen barrel | `sw_a4` → unlocked | `neg_a4_bare` (punch while frozen) → locked |
| 24 | Mark My Swords! | KO by the 3rd consecutive sword strike | not produced (note S) | `neg_a5_first` (1st sword strike KO) → locked |
| 25 | Eelectric Shock! | KO blow: human's eel | `sw_a6` → unlocked | `neg_a6_cpu` (CPU knocks the human out with the eel) → locked |
| 26 | You Really Blew This One | KO blow: human's dynamite hitting the opponent itself | `sw_a7` → unlocked | `neg_a7_blast` (KO by an explosion's radius) → locked |
| 27 | That Hertz! | KO blow: human's electric bomb or Frankenmouse's electricity | `sw_a8` → unlocked | bare-hand KOs (same code as `neg_a2_bare`) → locked |
| 28 | This Match Only Sparks… | KO blow: human's branding iron | `sw_a9` → unlocked | as #27 |
| 29 | Honey, Beehave! | KO by a sting of the bees a human's beehive called | `sw_a11` → unlocked | `neg_a11_bare` → locked; bees out without a hive → not credited (log) |
| 30 | G.O.O.D. Boys | Tag, Fridge, Tom & Butch vs Jerry & Nibbles, Hard+, unlimited, max power, no map part destroyed this round | `map_pos` (quick win, 0 of 13 parts destroyed) → unlocked | `map_neg` (win after parts were destroyed) → locked |
| 31 | Dynamic Beat Up | Lion vs MJ in Haunted Mouse, Hard+, unlimited, max power, no attack repeated | `dynamic2` → unlocked | `dynamic` (attacks repeated) → locked |
| 32 | I've Got a Big Crush on You | an opponent entering the Crusha 4 times in one round, Hard+ | 4-entry unlock not reached by the CPU logic (note K) | `crusha_long`: the human's fighter entered 5 times in one round, the CPU twice → locked (correct: not the opponent / fewer than 4) |
| 33 | Cruisin' for a Bruisin' | Tom vs Jerry, Ship: only items the CPU threw grabbed and used | needs deliberate play (note P) | `cruisin` (own items grabbed: good=0 bad=1) → locked |
| 34 | Snowball Fight Gone Wrong | Jerry vs Duckling, Snow, only thrown hits | needs deliberate play (note P) | `snow_neg` (bare-hand KO) → locked; `snow_pos` (thrown KO after 3 punches) → locked |
| 35 | Touché, Pussy Cat | Tom vs Nibbles, Banquet, only held-weapon hits | needs deliberate play (note P) | `touche_neg` (bare-hand KO) → locked; `touche_pos` (weapon KO after punches) → locked |
| 36 | Black Cat Bossa Nova | Butch 1 bolt vs Tom 6, Paws, berserk bar never 100 | `bossa2` → unlocked | rounds with a full bar → locked |
| 37 | Solid | an opponent hit by the cement bags, Hard+ | `cement_long` (CPU hit by a real cement bag) → unlocked | the human hit by cement in the same run → not unlocked |
| 38 | Me, Myself, and I | Tag, Tom & RC vs Jerry & MJ, every stint ≤10 s, ≥1 switch | `meself` round 2 (longest stint 8.3 s) → unlocked | `meself` rounds 1 and 3 (13.9 s, 28.6 s) → locked |
| 39 | Nowhere to Hide | Tag, Unfurgiven, the CPU team never switched | not produced (the human team lost `hide`) | v0.94 `hide` (CPU switched) → locked |
| 40 | The Tortoise and the Hare | Tag, Ciao Meow, Eagle & Butch vs Nibbles & Duckling, every team hit in berserk | needs deliberate play (note P) | `tortoise` (hits outside berserk) → locked |
| 41–49 | timed Challenges | Challenge run ≤ limit, every match Hard+ and unlimited | `chal_tom`: Tom's Challenge, 44.4 s, Hard, unlimited → #1 and #41 | `chal_tom_neg` (time limit set) → #1 only |
| 50 | The Time Is Meow | Tag, Robot Cat alone ≤2:00 | `meow` → unlocked | — |
| 51 | Poor Fragile Thingies… | Tag, Monster Jerry alone ≤0:30 | `fragile` → unlocked | — |
| 52 | Purrfect! | original PURRFECT with a human on the winning team | many runs → unlocked | CPU PURRFECT → locked |
| 53 | Can't Get Any More Purrfect… | PURRFECT, never hurt, Hard+, CPU max power, not Robot Cat | `fear`, `dynamic` → unlocked | `spin` (Robot Cat) → locked |
| 54 | Flasktastrophe | Challenge MJ stage: the flask devolve within 5 s, thrown by the human | not reproducible here (note C) | — |
| 55 | Compulsive Unlocking Disorder | ≥4 costumes added during one round, or within 10 s after it | `cost4` (+4 during a fight) → unlocked | `cost3b` (+3) → locked; `costume` (+5 at the main menu) → locked |

**Note S (#24).** The code path is the one #20 unlocked with (`sw_a1p`), with the
arena's sword kind; the CPU logic playing the human landed at most two sword strikes in a
row in four runs (it stops after the second, stunning hit). Check on hardware.

**Note K (#32).** The counter reads the original Crusha state and counted real entries
(5 in one round for one fighter, 2 for the other in 62,000 frames); the unlock is the
same counter reaching 4 for an opponent of a human. Check on hardware.

**Note P (#33, #34, #35, #40).** Each needs a human who deliberately limits how they
fight (only thrown items, only held weapons, only in berserk, only what the CPU threw).
The CPU logic does not play that way, so only the negative side could be produced; the
hit classification they use (thrown, held strike, berserk, object thrower) is the one the
positive stage tests rely on (#21, #22, #26, #19).

**Note C (#10 Challenge stage, #54).** Both need the Challenge's Monster Jerry stage
(Frankenmouse with Monster Jerry as the opponent, set by 0x1D758); #54 also needs the
flask thrown at him within 5 s. The live Challenge path itself was exercised (`chal_tom`),
the Versus form of #10 unlocks (`fear`); the stage itself was not reached in the harness.
The flask hook (0x3F437) reads the object that hit Monster Jerry from EBP. Until the
follow-up build, compiled code passed the full register file only to the game hooks that
existed in v0.81, so this hook could see a stale EBP and credit the wrong thrower; every
game hook now gets the full register file (`docs/V094_REPORT.md` section 2b).

**Not produced in the harness and therefore to be checked on hardware:** #24, #32, #33,
#34, #35, #39, #40, #54 and the Challenge form of #10 (positive side). All other
achievements unlocked from real game events in the harness and stayed locked in their
negative scenarios.

**Builds.** Stage scenarios ran on the development harness builds of this source (the
detection code was frozen except for #23, made stricter after `neg_a4_bare`, and #55's
window, re-run on the final build: `cost4`, `cost3b`, lane V). Final build: lanes A, B,
R, V and the profile lane, see `validation/v094-harness.json`.
