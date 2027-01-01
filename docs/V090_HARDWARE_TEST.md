# v0.90.0 — the single hardware test

One session, about 45–60 minutes, stock clocks. Nothing needs to be installed
between steps. Note anything odd with the time it happened (or a screenshot);
the log does the rest.

## Before you start (5 min)

1. Back up `sdmc:/switch/wotw_nx/` (at least `_PROFILES`, `_SAVES`, `wotw.ini`).
2. Rename the current `wotw_nx.nro` to `wotw_nx_v081.nro` (same folder). It stays
   your rollback and uses the same assets and saves.
3. Copy the v0.90 `wotw_nx.nro` **of your layout** (Switch-controls or
   PlayStation-layout) to `sdmc:/switch/wotw_nx/`.
4. Replace `wotw.ini` with the v0.90 one (it sets `renderer=deko3d`,
   `render_scale=100`, `kernels=1`, `clock_boost=0`).
5. No sys-clk/overclock profile for this title. Launch through title override
   (hold R on a game), as before.

## The session

| # | Do this | Look for |
|---|---|---|
| 1 | Launch **handheld**. Title, profile, main menu. | Starts, music, menus look right at 720p. |
| 2 | Quick Game, 1 human + 3 CPU (Hard or above), **Snow Fight (Ice)**, play ~3 min. | Smoothness, frame pacing, no visual errors (characters, snow, ice, shadows, particles, HUD). |
| 3 | Same in the **Desert/Wild West** arena, ~3 min. | Same. |
| 4 | **Dock** the console during a match, play on, then undock again. | Picture returns at 1080p/720p within a second; game continues. |
| 5 | Docked: Quick Game with **2–4 humans** if you have the controllers (pairing screen, single sideways Joy-Cons OK), ~3 min. | Smoothness with several humans; controls, shoulder mappings. |
| 6 | **Tournament → Elimination**, 4 fighters, 1–2 players. Play your first match, SIMULATE a CPU match, then **SAVE AND EXIT**. | Bracket/hub readable, match starts, result recorded, back to hub. |
| 7 | Tournament → **RESUME**, finish it (or ABANDON). Start a **Points League** with 3 fighters and play one match. | Resume works; table shows points. |
| 8 | **Challenge** for 15–20 minutes, several stages in a row. | No crash, no slowdown over time, music each round, rewards/saves. |
| 9 | Optional (2 min): exit, **hold ZL while launching**, enter one Quick Game. | GLES rollback renderer still runs. |
| 10 | Exit cleanly: **ZL+ZR+Plus** (full controller or attached Joy-Cons). | Clean exit writes the log. |

## Send back

- `sdmc:/switch/wotw_nx/bulk_renderer.log` (and `bulk_renderer.previous.log` if
  you launched twice, e.g. for step 9).
- If it crashed: the newest file in `sdmc:/atmosphere/crash_reports/` and the step
  number. The log after a crash may be short (diagnostics are buffered in RAM
  until a clean exit); that is expected.
- Your impressions: smooth / occasional hitch / clearly below 60, per step.

## If something is wrong

- Black screen or graphics fault with deko3d: hold **ZL** while launching (or set
  `renderer=gl`) — that is the v0.81 renderer with the v0.90 CPU work.
- Suspected gameplay/physics difference: `kernels=0` turns the call kernels off.
- Anything else: launch `wotw_nx_v081.nro` (your previous build, same saves).
  It ignores the new INI keys; for its old look set `render_scale=50` and
  `clock_boost=1` again.
