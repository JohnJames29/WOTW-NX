#!/usr/bin/env python3
"""Package the v0.90.0 single-test candidate. Never exports private game inputs.

Layout (no game assets, no copies of earlier release archives):
  START-HERE.txt, ROLLBACK.md, top-level guides, docs/ (v0.90 documents)
  Switch-controls/switch/wotw_nx/{wotw_nx.nro,wotw.ini}      ready-to-copy update
  PlayStation-layout/switch/wotw_nx/{wotw_nx.nro,wotw.ini}
  WOTW-NX-v0.90.0-Switch-controls.zip / -PlayStation-layout.zip   manual packages
  WOTW-NX-v0.90.0-source.zip                                  public source
  validation/                                                 candidate-bound results
  SHA256SUMS.txt
"""
import argparse, hashlib, json, struct, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools')]
from package_campaign_release import source_files
from package_features081 import archive, version
from runtime_controls import mapped_runtime, runtime_style

GUIDES = ['README.md', 'RELEASE_NOTES.md', 'INSTALL.md', 'CONFIGURATION.md', 'CONTROLS.md',
          'SUPPORTED_FILES.md', 'BUILDING.md', 'CREDITS.md', 'LICENSE_STATUS.md']
DOCS = ['docs/V090_REPORT.md', 'docs/V090_HARDWARE_TEST.md', 'docs/TOURNAMENT090.md']
TOOLS = ['prepare_game.py', 'migrate_install.py', 'runtime_controls.py', 'platform_wording.py',
         'assets/runtime_profiles.json']
sha = lambda b: hashlib.sha256(b).hexdigest()

START = """WOTW-NX v0.90.0 - performance, deko3d and tournaments. ONE test candidate.

1. Read docs/V090_HARDWARE_TEST.md (the single test session, ~45-60 min).
2. In sdmc:/switch/wotw_nx/ rename wotw_nx.nro to wotw_nx_v081.nro (rollback),
   then copy wotw_nx.nro and wotw.ini from the folder of YOUR layout:
   Switch-controls/switch/wotw_nx/  or  PlayStation-layout/switch/wotw_nx/
3. Keep game/, default.xbe, _PROFILES, _SAVES, control_style.json as they are.
4. After the session, send back sdmc:/switch/wotw_nx/bulk_renderer.log.

Stock clocks: the new wotw.ini has clock_boost=0. Hold ZL while launching for the
v0.81 GLES renderer. Not verified on a Switch yet; see docs/V090_REPORT.md.
No game files are included. Earlier release folders were not modified.
"""

ROLLBACK = """# Rollback (v0.90.0 candidate)

| Level | How |
|---|---|
| One launch | Hold **ZL** while the game starts: v0.81 GLES renderer, v0.90 CPU work. |
| Setting | `renderer=gl` (GLES), `kernels=0` (plain JIT), `clock_boost=1` (boost clocks). |
| Whole build | Launch `wotw_nx_v081.nro` (your previous NRO, renamed, same folder). It uses the same assets, profiles and saves; it ignores the new INI keys and `tournament.dat`. For its previous look set `render_scale=50`. |
| Release | Your unchanged `WOTW-NX-v0.81.0-Audio-Controls-Stability-Experimental-Release` folder (NROs, setup, rollback ZIPs). |
| Source | Git tags `v0.81.0-baseline` (commit ac8463f, the v0.81.0 source as released) and `v0.90.0-rc` (this candidate). |

Saves and profiles are format-compatible in both directions. `migrate_install.py`
also keeps the complete previous folder under `wotw_nx-backups/` and the old
settings as `wotw.ini.pre-v090`.
"""


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--runtime', type=Path, required=True, help='Switch-layout v0.90.0 NRO (registered profile)')
    p.add_argument('--build-report', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    a = p.parse_args()
    nro = a.runtime.read_bytes()
    assert version(nro) == '0.90.0' and runtime_style(nro) == 'switch'
    layouts = {'Switch-controls': nro, 'PlayStation-layout': mapped_runtime(nro, 'ps2')}
    assert runtime_style(layouts['PlayStation-layout']) == 'ps2'
    ini = (ROOT / 'wotw.ini').read_bytes()
    out = a.out; out.mkdir(parents=True, exist_ok=False)
    files = {}
    def put(rel, data):
        dst = out / rel; dst.parent.mkdir(parents=True, exist_ok=True); dst.write_bytes(data); files[rel] = data
    put('START-HERE.txt', START.encode()); put('ROLLBACK.md', ROLLBACK.encode())
    for name in GUIDES + DOCS: put(name, (ROOT / name).read_bytes())
    for layout, runtime in layouts.items():
        put(f'{layout}/switch/wotw_nx/wotw_nx.nro', runtime)
        put(f'{layout}/switch/wotw_nx/wotw.ini', ini)
        style = 'switch' if layout == 'Switch-controls' else 'ps2'
        manual = {name: (ROOT / name).read_bytes() for name in GUIDES + DOCS + TOOLS}
        for f in sorted((ROOT / 'assets/switch_controls').iterdir()):
            manual['assets/switch_controls/' + f.name] = f.read_bytes()
        manual.update({'switch/wotw_nx/wotw_nx.nro': runtime, 'switch/wotw_nx/wotw.ini': ini,
                       'switch/wotw_nx/INSTALL.md': (ROOT / 'INSTALL.md').read_bytes(),
                       'switch/wotw_nx/control_style.json': (json.dumps({'style': style}) + '\n').encode()})
        zpath = out / f'WOTW-NX-v0.90.0-{layout}.zip'
        archive(zpath, manual, ['switch/wotw_nx/game/GFX/', 'switch/wotw_nx/game/AUDMUSIC/', 'switch/wotw_nx/game/AUDSoundFX/'])
        files[zpath.name] = zpath.read_bytes()
    src = source_files()
    assert not any(k.endswith(('generated_regions.inc', 'manifest.json')) and '/native/' in k for k in src)
    zpath = out / 'WOTW-NX-v0.90.0-source.zip'; archive(zpath, src); files[zpath.name] = zpath.read_bytes()
    for v in sorted((ROOT / 'validation').glob('v090-*.json')): put('validation/' + v.name, v.read_bytes())
    put('validation/switch-build.json', a.build_report.read_bytes())
    summary = {'candidate': '0.90.0', 'switch_nro_sha256': sha(layouts['Switch-controls']),
               'ps2_nro_sha256': sha(layouts['PlayStation-layout']), 'source_files': len(src),
               'private_game_bytes_exported': False, 'hardware_verified': False}
    put('validation/package.json', (json.dumps(summary, indent=2) + '\n').encode())
    sums = ''.join(f'{sha(d)}  {n}\n' for n, d in sorted(files.items()))
    (out / 'SHA256SUMS.txt').write_text(sums)
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
