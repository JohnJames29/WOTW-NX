# v0.91.0 — the single hardware test

One session, about 60–75 minutes, stock clocks, nothing to install between steps.
Write down the step number and time of anything odd (a photo helps); the log does
the rest. Steps marked **(2P)** need a second controller — skip them if you have
only one.

## Before you start (5 min)

1. Back up `sdmc:/switch/wotw_nx/` (at least `_PROFILES`, `_SAVES`, `wotw.ini`).
2. Rename the current `wotw_nx.nro` to `wotw_nx_v090.nro` (same folder): your
   rollback, same assets and saves.
3. Copy `wotw_nx.nro` and `wotw.ini` from the folder of **your layout**
   (`Switch-controls/` or `PlayStation-layout/`) to `sdmc:/switch/wotw_nx/`.
   Keep `game/`, `default.xbe`, `_PROFILES`, `_SAVES`, `control_style.json`.
4. No sys-clk/overclock profile for this title; launch through title override
   (hold R on a game) as before.

## The session

| # | Do this | Look for |
|---|---|---|
| 1 | Launch **handheld**. Title → profile → main menu. Leave it on the main menu ~1 minute. | Music plays and keeps playing (no cut-outs). |
| 2 | **Quick Game**, 4 slots (you + 3 CPU). On the slot screen look at the **yellow PLAYER 3** panel. Fight in **The Lab** as **Duckling** (or Tom) ~2 min; pick up items so the **power bar** above a fighter shows. Win if you can. | Yellow panel has a **gold border** like the others. Power bar is a clean bar (no blocky/garbled pieces). Duckling's **eyes visible** on the winner screen. |
| 3 | Repeat step 2 twice more (any arena, Duckling at least once more) and choose QUIT at the end. | Eyes visible **every** time; normal QUIT / FIGHT AGAIN prompt outside tournaments. |
| 4 | Main menu → **TOURNAMENT**. | Tournament menu appears quickly (first time loads the artwork, < 1 s expected); music continues. |
| 5 | **CLASSIC** → controller screen → set CPU difficulty **EXTREME** → START. Play one original-tournament match, then quit back to the main menu. | Controller screen opens once (not twice); original screens; music. |
| 6 | TOURNAMENT → **ELIMINATION** → controller screen → MATCH TYPE **MELEE**, HUMAN PLAYERS **1**, CPU PLAYERS **7** → settings: CPU **MEDIUM**, TIME **60 SECONDS**, CPU FIGHTERS **RANDOM** → fighters: change your **skin** (if you have unlocked skins) and **rename** yourself (Y). Press **+** to start. | Every screen readable at 720p; keyboard appears and the name is used; the bracket shows 8 panels, trophy, gold/grey lines. |
| 7 | NEXT MATCH → FIGHT. Let the time run out on purpose with roughly **equal health** if you can (or just play). | Music and sound effects in the match. At the end: **QUIT & SAVE / CONTINUE** prompt that **stays** until you press (wait 20 s before pressing). |
| 8 | Press **CONTINUE**. | Bracket updated (gold/grey lines, red X); if it was a draw: "TIEBREAK SERIES 0-0", next game has **no time limit**. |
| 9 | Play on until you have played one more match, then choose **QUIT & SAVE** at its result. | Back on the main menu, music plays. |
| 10 | **Dock** the console on the main menu. TOURNAMENT → **RESUME ELIMINATION**. | 1080p, readable; RESUME shows the same bracket; the finished match is **not** replayed. |
| 11 | Hub: press **X** → **SIMULATE ALL CPU MATCHES**; then use **L/R** views. Play your next match docked or **ABANDON** (X menu) when bored. | Smooth (60 fps feel) on the bracket screens; results recorded. |
| 12 | **(2P)** TOURNAMENT → **POINTS** → MATCH TYPE **TEAM**, HUMAN PLAYERS **2**, CPU PLAYERS **2** → start. Play the first match (2 v 2). | Next-match screen shows CONTROLLER 1 / CONTROLLER 2; team match runs; standings rows `KO TW D P L PTS`. |
| 13 | **(2P)** Same with **TAG TEAM** (abandon the previous one when asked to replace it). Play one match. | Tag match runs; prompt and standings as above. |
| 14 | With **one** controller connected: POINTS → MELEE, HUMAN PLAYERS **3**, CPU **1**, start, play the first match. | Hot-seat: next-match screen says which controller each player uses; if a match needs two controllers it asks for the controller screen. |
| 15 | Undock during a tournament screen, then during a match. | Picture back within a second at 720p; game continues. |
| 16 | Main menu for 1–2 minutes, then **Options** and back. | Music continuous after the tournaments. |
| 17 | Exit cleanly: **ZL+ZR+Plus**. | Clean exit writes the log. |

## Send back

- `sdmc:/switch/wotw_nx/bulk_renderer.log` (and `bulk_renderer.previous.log` if
  you launched twice).
- `sdmc:/switch/wotw_nx/_PROFILES/slot1/tournament.dat` (small; lets me replay
  your tournament state).
- If it crashed: the newest file in `sdmc:/atmosphere/crash_reports/` and the
  step number. After a crash the log may be short (diagnostics are kept in RAM
  until a clean exit); that is expected.
- Per step: OK / problem (+ time, photo if visual).

## If something is wrong

- Graphics fault with deko3d: hold **ZL** while launching (or set `renderer=gl`).
- Anything else: launch `wotw_nx_v090.nro` (same saves). It ignores
  `tournament.dat` written by v0.91 (a v0.91 tournament is not visible there).
