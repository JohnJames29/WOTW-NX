# One replacement candidate: controlled Switch comparison

Use your **confirmed working r16/r20 NRO** as the control and this single r23
candidate as the replacement. Do not use the source-rebuilt baseline or failed
r22 as the control. No more experimental NROs are requested.

## Keep conditions identical

Use the same app folder, prepared Xbox files, saves, launcher/full-memory mode,
console, handheld/docked state, charger state and `wotw.ini` for both runs.
The supplied INI preserves the known working settings: cpu=3, chain=1, audio=1,
fast_x87=1, profile=0, turbo=1, native=0, optimize=1, render_scale=50,
jit_slice=327680, log_every=150, clock_boost=1, mesh_reuse=1,
asset_cache_mib=64 and ram_log=1. It adds `world_cache=0`; both baseline and r23
ignore that setting because neither contains the r22 world cache. No new clock
policy is introduced. Keep any chosen settings identical for both runs.

Back up your current NRO and INI. On your setup the log reports the app folder
`sdmc:/switch/Tom-and-Jerry-War-of-the-Whiskers/`. Replace the NRO you actually
launch there with the supplied file; retain its existing filename if your
launcher expects another name. Keep `default.xbe`, `game/` and `_SAVES/`.

## Two controlled runs, one candidate

1. Run the confirmed working NRO with the shared INI. Wait at the same title/menu
   for 60 seconds. Use the same characters/map and player count for the match
   comparison. If practical, include one four-player ice match and one other
   demanding map for the same duration in each run.
2. Exit cleanly (the supported emergency exit is **ZL+ZR+PLUS**). Save
   `bulk_renderer.log` as `baseline.log`. Do not force-close the app while the RAM
   log is pending.
3. Replace only the NRO with r23 and repeat the same sequence. Save
   `bulk_renderer.log` as `r23.log`. The automatic `bulk_renderer.previous.log`
   should also retain the preceding launch, but keeping named copies avoids
   ambiguity after further launches.

The r23 homebrew launcher version is **0.73.0-rc1**. Its engine banner remains
**r16 performance 0.68.0** deliberately: its runtime is identical to the working
core except GNU build-ID metadata. A log still saying r22/0.72.0 means the failed
NRO was launched again. The supplied NRO's SHA256 is in SHA256SUMS.txt.

## Send these results

Send `baseline.log`, `r23.log`, and the exact shared `wotw.ini`. State the map,
characters, player count, launch method, handheld/docked/charger state and whether
the menu and matches returned to working-version speed. Note approximately
where each match begins in the run so loading and gameplay windows can be compared.

Look for these lines in the r23 log:

```
[log] gameplay diagnostics now retained in RAM; clean exit saves them
[config] ...
[render-scale] ...
[clocks] ...
[perf] ...
[phases] ...
[loading] ...
[hitch] ... ramLog=1
[log] RAM saved receivedBytes=... droppedBytes=...
```

An absence of hitch lines is fine. `ramLog=1` applies when a hitch is reported.
The activation line and RAM-save footer establish that buffering engaged and
the clean exit saved the log. Nonzero droppedBytes means the bounded 2 MiB tail
overflowed; shorten that capture so the comparable windows are retained.
`mode=direct-fallback` or continued `ramLog=0` means buffering did not engage and
must be investigated before treating the run as a valid comparison.

The log includes average frame/phase timing windows every 150 swaps. Compare
matching stages and player counts. These timings do not measure actual GPU work
directly. The optional source tool can summarize logs without inventing missing
frame statistics:

```
python tools/analyze_switch_regression_log.py baseline.log --comparison r23.log --out comparison.json
```

This candidate targets restoration first. No gain over the already working NRO
is claimed, and the regression is not declared fixed on Switch until this
controlled comparison confirms it.
