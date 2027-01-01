# WOTW-NX v1.0.0 configuration

Keep `wotw.ini` beside `wotw_nx.nro`. Updates preserve your existing file; fresh installations use the existing working defaults. Unknown keys are ignored.

- `renderer=deko3d`: existing native renderer. `renderer=gl` or holding ZL at launch selects the preserved GLES fallback.
- `render_scale=100`: existing native display scale, 1280×720 handheld / 1920×1080 docked. Lower values render smaller and upscale; v1.0.0 does not change rendering quality.
- `clock_boost=0`: automatic clock boosting **disabled** (shipped default).
- `clock_boost=1`: existing automatic firmware clock-boost requests **enabled**. No separate clock-management utility is mandatory.
- `profile=0`, `math_counters=0`: diagnostic hot-block/FP profiling remains off by default.
- `ram_log=1`: existing RAM-deferred gameplay logging; clean exit and existing safe checkpoints save diagnostics.
- `phase_timing=1`: existing low-overhead phase summaries.
- `asset_cache_mib=64`, `kernels=1`, `mesh_reuse=1`: established working cache/kernel settings, unchanged.
- `saltynx=1`: optional existing overlay integration. The game does not require SaltyNX or Status Monitor.

There are no new gameplay/performance configuration keys. `control_style.json` is ignored by the unified mapper but preserved for rollback. Do not edit binary save records.

Profiles remain under `_PROFILES/slotN/`, including `profile.dat`, `_SAVES`, `difficulty.dat`, achievement/tournament data and learned AI records. Legacy `_SAVES` remains available for verified migration. No save format was changed for v1.0.0.
