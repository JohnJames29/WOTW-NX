# v0.94.0 — the single hardware test

One session, about 65 minutes, stock clocks, nothing to install between steps.
Write down the step number and time of anything odd (a photo helps); the log does
the rest (it is saved after every match, every 30 s in the menus, on HOME and when
the software is closed). Steps marked **(2P)** need a second controller — skip them
if you have only one.

## Before you start (5 min)

1. Back up `sdmc:/switch/wotw_nx/` (at least `_PROFILES`, `_SAVES`, `wotw.ini`).
   Nothing in this version deletes or resets a profile, a save, a tournament or
   achievements; the achievements it recognises are only added.
2. Rename the current `wotw_nx.nro` to `wotw_nx_v093.nro` (same folder): your
   rollback, same assets and saves.
3. Copy `wotw_nx.nro` (and `wotw.ini` if you want; v0.94 adds no keys) from the folder
   of **your layout** (`Switch-controls/` or `PlayStation-layout/`) to
   `sdmc:/switch/wotw_nx/`. Keep `game/`, `default.xbe`, `_PROFILES`, `_SAVES`,
   `control_style.json`.
4. No sys-clk/overclock profile for this title; launch through title override.

## The session

| # | Do this | Look for |
|---|---|---|
| 1 | Launch **handheld** and watch the start (a stopwatch helps). | The **LEGAL NOTICE** (your image, sharp, full screen) for about **5 s**, no button needed; then the game's own loading screen **from its first frame** with its bar filling; then its legal screens and the title. A still loading picture with an empty bar may appear before the real one only if the game is slow to start. Note roughly how long each part lasts. |
| 1b | Select **your existing profile** (the one with Challenge progress and costumes). Wait on the main menu ~2 s. | One pop-up **YOUR PROGRESS COUNTS – n ACHIEVEMENTS RECOGNISED FROM YOUR PROGRESS** (only the first time; none if nothing new). |
| 2 | Main menu → **OPTIONS**. | Rows FIGHT SETTINGS, SAVE GAME, AUDIO, CREDITS, **ACHIEVEMENTS: n/55**, CHEATS MENU, EXIT: same font, size, spacing, grow animation, glow and sounds as the others; *ACHIEVEMENTS:* in the label colour, *n/55* in the value colour; n = the count from step 1 and up. |
| 3 | Select **ACHIEVEMENTS**. Up/down, L/R, then back. Look at page 3 (achievements 13–18, the costume sets). | The page opens with the select sound; each beaten Challenge character, King of the Whiskers (if all nine) and every character whose costumes you all own are **UNLOCKED**; the other costume rows say **LOCKED - n OF m COSTUMES** — check that n matches the skins you can pick for that character (Tom and Jerry have 5 costumes each including the default, Spike, Butch, Nibbles and Duckling 3). no row says NOT SUPPORTED YET (all 55 are detected); back returns to OPTIONS with the cursor on ACHIEVEMENTS. |
| 4 | On the main menu hold **L + R** and press **−**. | Nothing happens (the old hidden menu is gone). |
| 5 | Title → **SAVE PROFILES** → an **empty** slot → type a name: a few letters, a **backspace**, move the cursor left and type in the middle, then OK. | Above the keyboard a box shows exactly what you type (letters as capitals in the game's font), the cursor where you are and *n/24*. The profile is created with that name. |
| 6 | Right after, **QUICK GAME** (controller screen opens). Back out. | No error / fatal (v0.93 fix kept). |
| 7 | SAVE PROFILES → your new profile → **Y (rename)** → change it → OK. Then Y again → type → **cancel** on the keyboard. | The box follows every key; after OK the list shows the new name; after cancel the name is unchanged. Your other profiles are untouched. Select **your main profile** again for the rest. |
| 8 | Main menu → **TOURNAMENT**, move through the rows; **ELIMINATION** → players → settings → fighter cards. | The selected row has a **blue glow** behind it (blue menus) or a **gold glow** (red menus); the page titles have **no** glow. The one-line descriptions sit just **above** A BACK / B SELECT, never on their line or over a row. |
| 9 | On a fighter card press **Y** (rename) → type a name → OK. | Same name box above the keyboard (*n/15*); the card shows the name. Back out (you can abandon this tournament or keep it). |
| 10 | **QUICK GAME**, MELEE: you **Butch** with **1** power bolt, CPU **Tom** with **6** bolts, the rest OFF; OPTIONS → FIGHT SETTINGS: difficulty **HARD** (or EXTREME/UNFAIR), time **∞**; arena **PAWS**. Win a round **without letting your berserk bar fill**. | Pop-up **BLACK CAT BOSSA NOVA** when the round is won. (If it is too hard, note "not achieved" — the log tells whether the conditions were met.) |
| 11 | **QUICK GAME**, **TAG**: your team vs a CPU team (any characters), arena **UNFURGIVEN**, any difficulty. Win a round before the CPU switches its fighter. | Pop-up **NOWHERE TO HIDE**. If the CPU switches first, no pop-up (expected). |
| 12 | Optional: QUICK GAME on HARD, you **3** bolts vs CPU **Robot Cat 6** bolts, win a round without being hit while his propeller spins. | Pop-up **GIVE IT A SPIN**. |
| 13 | Optional: League or Elimination on **UNFAIR**, win a round without being hit. | **PURRFECT** for you (v0.93 fix kept). |
| 13b | Optional: **QUICK GAME** in **PAWS** (any difficulty). Break the arena's breakable parts until **MAP DESTROYED!** appears, pick up the **electric eel** that then appears and knock the CPU out with it. | Pop-up **EELECTRIC SHOCK!**. (Any arena's hidden weapon works the same way for its own achievement; the log line `[achievements] knockout` names the blow.) |
| 13c | **FAST FINISH.** (a) **QUICK GAME**, **TEAM**: you + a CPU partner vs two CPUs. Get knocked out, then **hold** the button shown in the prompt (B in the PlayStation layout, A in the Switch layout) while **FAST FINISH** is on screen. (b) **TOURNAMENT**, type **TEAM**, CPU VS CPU MATCHES: **WATCH**; watch a CPU-only match (one between your matches, or after you are out); after its first knock out hold the same button. | (a) and (b): while held, every CPU's health bar runs down and the match ends within about 10–15 s; releasing stops it. (b) is the fix (before, holding did nothing). |
| 14 | **Dock** on the main menu; open OPTIONS → ACHIEVEMENTS. Later, start the game once **docked**. | 1080p, readable; the LEGAL NOTICE fills the TV screen. |
| 15 | During a menu press **HOME**, wait 5 s, return. Then close the software from HOME. | Game continues; then closes within a few seconds. |
| 16 | On a PC: run the new **Setup-WOTW.exe** once with your game source and a **test output folder** (not your SD card). | It builds the folder; `switch/wotw_nx/wotw_nx.nro` is v0.94 for your layout. If it fails, **Export diagnostics…** and send the file. |

## Send back

- `sdmc:/switch/wotw_nx/bulk_renderer.log` and `bulk_renderer.previous.log`.
  Useful lines: `[legal-notice]` and `[loading-screen]` (step 1: how long each part
  lasted), `[achievements]` (incl. `save progress … costumes owned=` and `save block` —
  your saved progress, step 1b) (save progress, page, every round won with its
  conditions, unlocks, `knockout` with the blow that ended a round), `[fast-finish]` (step 13c b), `[keyboard] text changed` (steps 5, 7, 9; lengths only, no
  names), `[controllers-applet]` (step 6), `[purrfect-check]` (step 13).
- `sdmc:/switch/wotw_nx/_PROFILES/slotN/achievements.dat` of the profiles you used.
- If it crashed: the newest file in `sdmc:/atmosphere/crash_reports/` and the step.
- Per step: OK / problem (+ time, photo if visual). Step 16: the setup's message or
  the exported diagnostics file.

## If something is wrong

- Graphics fault with deko3d: hold **ZL** while launching (or set `renderer=gl`).
- Anything else: launch `wotw_nx_v093.nro` (same saves; it reads the same
  `achievements.dat` and keeps what v0.94 added).
- Setup-WOTW.exe problem: copy the NRO of your layout by hand (as in "Before you
  start", step 3).
