# v0.92.0 — the single hardware test

One session, about 60 minutes, stock clocks, nothing to install between steps.
Write down the step number and time of anything odd (a photo helps); the log does
the rest. Steps marked **(2P)** need a second controller — skip them if you have
only one. You do not need to exit with ZL+ZR+Plus any more: the log is saved after
every match, every 30 s in the menus, on HOME and when you close the software.

## Before you start (5 min)

1. Back up `sdmc:/switch/wotw_nx/` (at least `_PROFILES`, `_SAVES`, `wotw.ini`).
2. Rename the current `wotw_nx.nro` to `wotw_nx_v091.nro` (same folder): your
   rollback, same assets and saves.
3. Copy `wotw_nx.nro` and `wotw.ini` from the folder of **your layout**
   (`Switch-controls/` or `PlayStation-layout/`) to `sdmc:/switch/wotw_nx/`.
   Keep `game/`, `default.xbe`, `_PROFILES`, `_SAVES`, `control_style.json`.
4. No sys-clk/overclock profile for this title; launch through title override
   (hold R on a game) as before.

## The session

| # | Do this | Look for |
|---|---|---|
| 1 | Launch **handheld**. Title → **SAVE PROFILES** → your profile → main menu. | SAVE PROFILES looks like the original menus: centred rows, the selected one larger on a blue burst, (B)/(A) hints in the bottom corners (back left, select right). |
| 2 | **Quick Game**, you + 3 CPU, any arena. Pick up several items (bat, frying pan, bomb…) so the **power bar** above your fighter shows, ~2 min. | The power bar is one clean bar that empties smoothly — no gaps, no blocks of other textures (compare with your v0.91 photos). |
| 3 | Main menu → **TOURNAMENT**. Move up/down, press back once and enter again. | Original menu look (like FIGHT SETTINGS); **cursor and select/back sounds** as in the original menus. |
| 4 | **CLASSIC** → controller screen → CPU DIFFICULTY: press right until **EXTREME** and **UNFAIR**. Back out (don't start). | EXTREME and UNFAIR in **red**, like the main menu's difficulty option; a sound on every change. |
| 5 | **ELIMINATION** → controller screen → MATCH TYPE **MELEE**, HUMAN PLAYERS **1**, CPU PLAYERS **7** → settings: CPU FIGHTERS **RANDOM**, ARENA **RANDOM**. On the fighter cards write down the 7 CPU fighters. Change one CPU's **skin** (a character with unlocked skins) and another CPU's **fighter**. | Sounds on every screen; the CPU cards' fighter and skin really change (the portrait changes). |
| 6 | **+** to start. On the bracket, NEXT MATCH (or simulate with X → SIMULATE THIS CPU MATCH until your match). On the **next-match screen** note the arena name, then FIGHT. | The arena that loads is the one the next-match screen named (Scrapyard, Banquet Hall, Boxing Ring, Hell…). In the match: the CPU skin you chose. |
| 7 | Finish the match → CONTINUE. Play or simulate on to the end (X → SIMULATE ALL CPU MATCHES helps); note each next-match arena against the one loaded. | Names always match; no arena twice in a row; Elimination champion screen as before. |
| 8 | Start a second **ELIMINATION** with the same settings (RANDOM). | **Different** random CPU fighters than in step 5 (and a different arena order). |
| 9 | **(2P)** TOURNAMENT → **LEAGUE** (the former POINTS) → **TAG TEAM**, HUMAN PLAYERS 2, CPU PLAYERS 2 → start → play one match. | Standings and next-match screen: each team's **first** member's portrait in **front** of the second. |
| 10 | In that league: X → SIMULATE ALL CPU MATCHES, play or simulate to the end. (Without a second controller: LEAGUE, MELEE, 1 human + 3 CPUs.) | **League victory screen**: cup, laurels, champion panel, points, 2nd/3rd; L/R shows the final standings. |
| 11 | **Dock** the console on the main menu. TOURNAMENT → LEAGUE → start a short one (1 human + 2 CPU), play the first match docked. | 1080p, readable; sounds; power bar clean docked too. |
| 12 | During a tournament screen press **HOME**, wait 5 s, return to the game. | Game continues normally. |
| 13 | From the HOME menu **close the software** (X → Close). | It closes within a few seconds. |
| 14 | On a PC: run **Setup-WOTW.exe** (new) once with your game source and a test output folder (not your SD card). | Same window as before; it builds the folder; `switch/wotw_nx/wotw_nx.nro` is the v0.92 runtime of the layout you chose. |

## Send back

- `sdmc:/switch/wotw_nx/bulk_renderer.log` and `bulk_renderer.previous.log` (the
  last two launches). They now contain `[segment-perf]` lines (average FPS, 1 %
  and 5 % lows, frame-time percentiles per match and per menu stretch, docked or
  handheld) and `[log] checkpoint` lines (match end, menus, HOME, close).
- `sdmc:/switch/wotw_nx/_PROFILES/slot1/tournament.dat` (if a tournament is saved).
- If it crashed: the newest file in `sdmc:/atmosphere/crash_reports/` and the
  step number.
- Per step: OK / problem (+ time, photo if visual). For step 14 the setup's
  message (or the exported diagnostics file if it failed).

## If something is wrong

- Graphics fault with deko3d: hold **ZL** while launching (or set `renderer=gl`).
- Anything else: launch `wotw_nx_v091.nro` (same saves). It reads the v0.92
  tournament file (same format); a tournament saved by v0.92 can be resumed there.
- Setup-WOTW.exe problem: keep using the v0.81 Setup-WOTW.exe and copy the NRO of
  your layout by hand (as in step 3).
