# v0.93.0 — the single hardware test

One session, about 75 minutes, stock clocks, nothing to install between steps.
Write down the step number and time of anything odd (a photo helps); the log does
the rest (it is saved after every match, every 30 s in the menus, on HOME and when
the software is closed). Steps marked **(2P)** need a second controller — skip them
if you have only one. Steps marked **(SaltyNX)** need SaltyNX + Status Monitor.

## Before you start (5 min)

1. Back up `sdmc:/switch/wotw_nx/` (at least `_PROFILES`, `_SAVES`, `wotw.ini`).
   Nothing in this version deletes or resets a profile, a save or a tournament.
2. Rename the current `wotw_nx.nro` to `wotw_nx_v092.nro` (same folder): your
   rollback, same assets and saves.
3. Copy `wotw_nx.nro` and `wotw.ini` from the folder of **your layout**
   (`Switch-controls/` or `PlayStation-layout/`) to `sdmc:/switch/wotw_nx/`.
   Keep `game/`, `default.xbe`, `_PROFILES`, `_SAVES`, `control_style.json`.
   (If you keep your own `wotw.ini`, everything works too; SaltyNX support is on
   unless the file says `saltynx=0`.)
4. No sys-clk/overclock profile for this title; launch through title override.

## The session

| # | Do this | Look for |
|---|---|---|
| 1 | Launch **handheld**. | First the warning screen (your image, ~3 s), then the game's own loading screen with the orange bar — **no blank blue screen** — then the legal screens and the title. |
| 2 | Title → **SAVE PROFILES**. Move up/down, then **create a new profile** in an empty slot (type a name), then select it. | Original menu look: rows "PROFILE n:NAME/EMPTY", selected row grows smoothly, the burst breathes, cursor/select/back sounds. **Profile 2 and your other profiles are untouched.** |
| 3 | Main menu → **QUICK GAME** (the controller screen opens) → you + 3 CPU → any arena → play ~1 min. | **No error / fatal** when the controller screen opens right after creating the profile (this was the crash). |
| 4 | Back to the main menu. Hold **L + R** and press **−** (OPTIONS) → **ACHIEVEMENTS**. Page with L/R, back with the back button. | 55 achievements with portraits/medals, points, LOCKED / UNLOCKED / NOT TRACKED YET; the header shows *n OF 55* and points. If this profile has every costume of a character, its costume achievement is already unlocked. |
| 5 | Main menu → **TOURNAMENT**. | Rows **CLASSIC TOURNAMENT / ELIMINATION TOURNAMENT / LEAGUE TOURNAMENT**, each with its one-line description under the list; no BACK row; original animation and sounds. If your main menu is **red** (unlocked), the tournament screens are red too. |
| 6 | **ELIMINATION TOURNAMENT** → MATCH TYPE MELEE, HUMAN 1, CPU 7 → **CONTINUE** → settings → **CONTINUE** → fighter cards: give **yourself COLOR 14** (orange) and a CPU **COLOR 24** (blue). **START TOURNAMENT**. | CONTINUE rows are there and selectable; the roster shows START TOURNAMENT with the CPU rule centred below it. |
| 7 | On the bracket note your panel colour, play your match. | In the match **your** marker number, portrait ring, health/berserk frames and **1P** label are **orange like your bracket panel**; a CPU with a non-original colour shows its bracket colour too. The arena title on the next-match screen is the arena loaded (e.g. TOWERING INFURNO, UNFURGIVEN). |
| 8 | Finish the match (QUIT & SAVE or CONTINUE). | You return **straight to the bracket** — no main-menu flash in between. |
| 9 | X → MENU → simulate a few CPU matches, play the next match if it is yours, then SAVE AND EXIT. Start a **Quick Game** afterwards. | In the Quick Game everyone has the **original** colours again (blue/red/yellow/green). |
| 10 | TOURNAMENT → **LEAGUE TOURNAMENT**, MELEE, 1 human + 2 CPU, CPU DIFFICULTY **UNFAIR**. Play; try to win a round **without being hit** (hard!). Finish the match. | You return **straight to the League table**. If you win a round untouched you get **PURRFECT** (it never appeared for the player on UNFAIR before) and the PURRFECT! achievement pop-up. A CPU no longer gets PURRFECT after being hit. |
| 11 | Quick Game or a tournament on **EXTREME**, then on **UNFAIR**, a few minutes each. | EXTREME clearly harder than HARD: blocks quickly, counterattacks right after blocking, punishes missed attacks, dodges weapon swings. UNFAIR sharper still (faster reactions, adapts within the match). Tell me whether each feels right. |
| 12 | **(2P)** TOURNAMENT → ELIMINATION → **TEAM**, 2 humans + 2 CPU → play one match. | Both teams show their **team colour** in the match (markers, rings, frames). |
| 13 | **Dock** the console on the main menu. Play one tournament match docked. | 1080p, readable; colours as in step 7. |
| 14 | **(SaltyNX)** With Status Monitor open (FPS counter), play ~1 min. | Status Monitor shows the game's **FPS** (≈60) and resolution with the default deko3d renderer. |
| 15 | During a menu press **HOME**, wait 5 s, return. Then from the HOME menu **close the software**. | Game continues; then closes within a few seconds. |
| 16 | On a PC: run the new **Setup-WOTW.exe** once with your game source and a **test output folder** (not your SD card). | It builds the folder without the v0.92 "Unsupported or incomplete NRO" error; `switch/wotw_nx/wotw_nx.nro` is v0.93 for the layout you chose. If it fails, press **Export diagnostics…** and send the file (it contains no paths or user names). |

## Send back

- `sdmc:/switch/wotw_nx/bulk_renderer.log` and `bulk_renderer.previous.log`.
  New lines this time: `[controllers-applet]` and `[keyboard]` (steps 2–3), `[startup-warning]` (step 1),
  `[player-colors]` (steps 7–9), `[purrfect-check]` (step 10), `[achievements]`,
  `[difficulty-match] … cpuTier` (step 11), `[saltynx]` (step 14).
- `sdmc:/switch/wotw_nx/_PROFILES/slotN/tournament.dat` and `achievements.dat` of
  the profile you used.
- If it crashed: the newest file in `sdmc:/atmosphere/crash_reports/` and the step.
- Per step: OK / problem (+ time, photo if visual). Step 16: the setup's message or
  the exported diagnostics file.

## If something is wrong

- Graphics fault with deko3d: hold **ZL** while launching (or set `renderer=gl`).
- SaltyNX conflict: set `saltynx=0` in `wotw.ini`.
- Anything else: launch `wotw_nx_v092.nro` (same saves and tournament file; it
  ignores `achievements.dat`).
- Setup-WOTW.exe problem: keep the v0.92 folder and copy the NRO of your layout by
  hand (as in "Before you start", step 3).
