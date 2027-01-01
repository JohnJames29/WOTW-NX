#!/usr/bin/env python3
"""Package the v0.94.1 candidate (v0.94.0 plus the SaltyNX start-up audio fix). Never exports private game inputs.

Layout (no game assets, no copies of earlier release archives):
  START-HERE.txt, ROLLBACK.md, top-level guides, docs/ (v0.94 documents)
  Switch-controls/switch/wotw_nx/{wotw_nx.nro,wotw.ini}      ready-to-copy update
  PlayStation-layout/switch/wotw_nx/{wotw_nx.nro,wotw.ini}
  Setup-WOTW.exe                                              Windows setup for v0.94.1
  WOTW-NX-v0.94.1-Switch-controls.zip / -PlayStation-layout.zip   manual packages
  WOTW-NX-v0.94.1-source.zip                                  public source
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
DOCS = ['docs/V0941_REPORT.md', 'docs/V0941_HARDWARE_TEST.md', 'docs/V094_REPORT.md', 'docs/V094_HARDWARE_TEST.md', 'docs/ACHIEVEMENTS_CHECKLIST.md', 'docs/V093_REPORT.md', 'docs/TOURNAMENT093.md', 'docs/achievements_reference.md']
TOOLS = ['prepare_game.py', 'migrate_install.py', 'runtime_controls.py', 'platform_wording.py',
         'assets/runtime_profiles.json']
sha = lambda b: hashlib.sha256(b).hexdigest()

START = """WOTW-NX v0.94.1 - v0.94.0 plus the SaltyNX start-up audio fix.

1. Read docs/V0941_HARDWARE_TEST.md (quick check, ~10 min). The full v0.94 session
   (docs/V094_HARDWARE_TEST.md) still applies to everything else.
2. In sdmc:/switch/wotw_nx/ rename wotw_nx.nro to wotw_nx_v0940.nro (rollback),
   then copy wotw_nx.nro (and wotw.ini if you want; no new keys) from the folder of
   YOUR layout: Switch-controls/switch/wotw_nx/  or  PlayStation-layout/switch/wotw_nx/
3. Keep game/, default.xbe, _PROFILES, _SAVES, control_style.json as they are.
4. Send back sdmc:/switch/wotw_nx/bulk_renderer.log and bulk_renderer.previous.log.

Setup-WOTW.exe (Windows) builds or upgrades a complete switch folder for v0.94.1. It is
built from source (llvm-mingw) and was run under Wine on Linux, not on Windows.

Stock clocks (clock_boost=0). Hold ZL while launching for the GLES renderer.
Not verified on a Switch yet; see docs/V0941_REPORT.md. No game files included.
Earlier release folders were not modified.
"""

ROLLBACK = """# Rollback (v0.94.1 candidate)

| Level | How |
|---|---|
| One launch | Hold **ZL** while the game starts: GLES renderer, everything else v0.94.1. |
| SaltyNX only | `saltynx=0` in `wotw.ini`: the port does not contact SaltyNX at all (no FPS in Status Monitor). With v0.94.0 this also avoids the silent start. |
| Whole build | Launch `wotw_nx_v0940.nro` (your previous NRO, renamed, same folder). Same assets, profiles, saves, `tournament.dat` and `achievements.dat`. |
| Release | Your unchanged `WOTW-NX-v0.94.0-...` folder and its Setup-WOTW.exe. |
| Source | Git tags `v0.94.0-rc` (start) and `v0.94.1-rc` (this candidate) in `_checkpoints/wotw-nx-history-v0.94.1-rc.bundle` (beside this folder): `git clone` it and check out any tag. |

Profiles, `_SAVES`, the tournament and achievements formats are unchanged; nothing is
deleted or reset by this version.
"""


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--runtime', type=Path, required=True, help='Switch-layout v0.94.1 NRO (registered profile)')
    p.add_argument('--setup', type=Path, required=True, help='patched Setup-WOTW.exe')
    p.add_argument('--build-report', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    a = p.parse_args()
    nro = a.runtime.read_bytes()
    assert version(nro) == '0.94.1' and runtime_style(nro) == 'switch'
    layouts = {'Switch-controls': nro, 'PlayStation-layout': mapped_runtime(nro, 'ps2')}
    assert runtime_style(layouts['PlayStation-layout']) == 'ps2'
    setup = a.setup.read_bytes()
    setup_report = json.loads((ROOT / 'validation/v0941-windows-setup.json').read_text())
    assert setup_report['sha256'] == sha(setup), 'validation/v0941-windows-setup.json is not about this Setup-WOTW.exe'
    core = json.loads((ROOT / 'validation/v0941-setup-core.json').read_text())
    assert core['passed'] and core['executable_sha256'] == sha(setup), 'setup core test not run on this Setup-WOTW.exe'
    ini = (ROOT / 'wotw.ini').read_bytes()
    out = a.out; out.mkdir(parents=True, exist_ok=False)
    files = {}
    def put(rel, data):
        dst = out / rel; dst.parent.mkdir(parents=True, exist_ok=True); dst.write_bytes(data); files[rel] = data
    put('START-HERE.txt', START.encode()); put('ROLLBACK.md', ROLLBACK.encode())
    for name in GUIDES + DOCS: put(name, (ROOT / name).read_bytes())
    put('Setup-WOTW.exe', setup)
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
        zpath = out / f'WOTW-NX-v0.94.1-{layout}.zip'
        archive(zpath, manual, ['switch/wotw_nx/game/GFX/', 'switch/wotw_nx/game/AUDMUSIC/', 'switch/wotw_nx/game/AUDSoundFX/'])
        files[zpath.name] = zpath.read_bytes()
    src = source_files()
    assert not any(k.endswith(('generated_regions.inc', 'manifest.json')) and '/native/' in k for k in src)
    zpath = out / 'WOTW-NX-v0.94.1-source.zip'; archive(zpath, src); files[zpath.name] = zpath.read_bytes()
    # v0.94.1 records, plus the harness regression record of the v0.94.0 build it is based on
    for v in sorted((ROOT / 'validation').glob('v0941-*.json')): put('validation/' + v.name, v.read_bytes())
    put('validation/v094-harness.json', (ROOT / 'validation/v094-harness.json').read_bytes())
    # Setup window screenshots (Wine) inside a zip: transfers re-encode loose PNG files.
    shots = {'v0941-setup-gui/' + f.name: f.read_bytes() for f in sorted((ROOT / 'validation/v0941-setup-gui').glob('*.png'))}
    zpath = out / 'validation/v0941-setup-gui.zip'; zpath.parent.mkdir(parents=True, exist_ok=True); archive(zpath, shots); files['validation/' + zpath.name] = zpath.read_bytes()
    put('validation/switch-build.json', a.build_report.read_bytes())
    summary = {'candidate': '0.94.1', 'switch_nro_sha256': sha(layouts['Switch-controls']),
               'ps2_nro_sha256': sha(layouts['PlayStation-layout']), 'setup_exe_sha256': sha(setup),
               'source_files': len(src), 'private_game_bytes_exported': False, 'hardware_verified': False,
               'setup_exe_executed_on_windows': False}
    put('validation/package.json', (json.dumps(summary, indent=2) + '\n').encode())
    sums = ''.join(f'{sha(d)}  {n}\n' for n, d in sorted(files.items()))
    (out / 'SHA256SUMS.txt').write_text(sums)
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
