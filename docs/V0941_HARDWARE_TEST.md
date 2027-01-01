# v0.94.1 — quick hardware check (SaltyNX start-up audio)

About 10 minutes, stock clocks. Only the start-up path changed; everything else is v0.94.0
(the full v0.94 session in `V094_HARDWARE_TEST.md` still applies if you have not run it).

## Before you start

1. Back up `sdmc:/switch/wotw_nx/` (at least `_PROFILES`, `_SAVES`, `wotw.ini`).
2. Rename the current `wotw_nx.nro` to `wotw_nx_v0940.nro` (rollback, same folder).
3. Copy `wotw_nx.nro` from the folder of **your** layout (`Switch-controls/` or
   `PlayStation-layout/`) to `sdmc:/switch/wotw_nx/`. Keep everything else.
4. Keep `saltynx=1` in `wotw.ini` (the default) and SaltyNX installed, as when the
   problem appeared.

## Steps

| # | Do this | Look for |
|---|---|---|
| 1 | Launch handheld with SaltyNX installed (title override, as usual). | Music on the title screen; menu sounds when you move and select. |
| 2 | Open the Status Monitor overlay (Tesla) on the main menu and during a fight. | It shows the game's FPS and resolution (1280x720), as in v0.94.0. |
| 3 | Play one Quick Game round. | Fight sounds and music. |
| 4 | Close the software from HOME. Launch it once more and repeat step 1. | Music again (the second launch reuses SaltyNX's block). |
| 5 | Optional: dock and launch once. | Music; Status Monitor shows 1920x1080. |
| 6 | Optional: disable SaltyNX (or set `saltynx=0`) and launch once. | Music; the log says `[saltynx] not installed` or `disabled`. |

## Send back

`sdmc:/switch/wotw_nx/bulk_renderer.log` and `bulk_renderer.previous.log`. The lines
that matter, near the top:

- `[saltynx] out of sessions (rc=00010801 sessions=…): lending sm:` (only when the
  process had no free session), then
- `[saltynx] sm: restored attempts=… waitedUs=… sessions=…` — this must appear; an
  `[saltynx] ERROR sm: not restored` line means the fix did not work on the console,
- `[saltynx] connected page=1 block=1 …`,
- `[clocks] reason=before … validDomains=7` (as in v0.91–v0.92 logs) instead of
  `[clock-boost] … service refused result=0000E401`,
- **no** `[snd] audout init failed` line.

If music is still missing: send both logs, launch `wotw_nx_v0940.nro` with
`saltynx=0` in `wotw.ini` to play with sound meanwhile.
