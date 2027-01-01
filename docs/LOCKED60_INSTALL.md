# r28 / 0.78.0-rc1 — recommended hardware-evaluation candidate

Switch performance has not yet been measured for this candidate. The 6 ms JIT
and stable 60 FPS objectives remain unverified. This package combines the
completed engineering cycles into one build for the next hardware evaluation.

## Existing installation

1. Close the game. Keep a copy of your working NRO and settings; the package also
   includes the exact user-tested r27 rollback.
2. Copy `wotw_switch_full_r16.nro` over the NRO you normally launch, retaining its
   launch filename and folder. The historical filename is intentional.
3. Reuse your existing `default.xbe`, `game/`, `_SAVES/`, `.wotw-originals/` and
   `wotw.ini`. Game files do not need conversion again. The supplied INI is a
   reference for new installations, not a replacement for your personal settings.
4. The supplied NRO uses Switch letter controls. For PlayStation position
   controls, run the included setup EXE from a Windows terminal:

   `Setup-WOTW-Locked60-r28.exe --game-dir "X:/switch/your-game-folder" --style ps2`

   Replace the example path with the prepared game folder. `--style switch`
   reverses the choice. The updated Python `prepare_game.py` in the source ZIP
   supports the same options. Both tools preserve backups, settings and saves.
5. Confirm `r28 performance campaign 0.78.0-rc1` in the log. Exit cleanly with
   ZL+ZR+PLUS to save deferred RAM logs. Save the log before relaunching.

Keep the established settings for comparison: `cpu=3`, `chain=1`, `optimize=1`,
`fast_x87=1`, `native=0`, `render_scale=50`, `ram_log=1`, `phase_timing=1`,
`math_counters=0`, `profile=0`. Keep audio, clocks, cache budget and other match
options matched to r27. No additional clock increase or resolution reduction is
part of this build. Restart after changing profiling settings.

## New installation

Run `Setup-WOTW-Locked60-r28.exe`, select your legitimate Xbox game folder and
output location, then choose the control layout. The EXE includes the homebrew
runtime and conversion components; Python is not required for this route.
See `SUPPORTED_FILES.md` in the source ZIP for asset-validation limits. No new
whole-game Xbox revision compatibility is claimed by this performance update.

## Rollback

Extract `WOTW-NX-r27-rollback.zip` to a temporary folder, then copy only its NRO
over your launched NRO. Keep the game files, settings and saves. For PS2 layout,
apply the new mapping tool after copying the rollback. The ZIP also preserves
the original public r27 source archive.

Original Switch-layout r27 NRO SHA-256:
`aca54b5fc1a346af5508f7e9d3a75660b323d24275807cfdf992270216328a90`.

The hardware evaluation procedure is in `LOCKED60_HARDWARE_EVALUATION.md`.
