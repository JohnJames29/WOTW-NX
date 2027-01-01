#!/usr/bin/env python3
"""Run the install logic of a (patched) Setup-WOTW.exe on Linux.

The installer core (tools/windows_setup: installer_core, patch_core, asset checks) is
portable C++; Setup-WOTW.exe is that code plus a GUI. This test compiles the core with
the runtime table and payload taken *from the given executable* (not from the source
tree), then installs both layouts into fresh output roots and upgrades an existing
v0.91 installation, checking the results. It does not execute the Windows program.

usage: v092_setup_core_test.py --exe Setup-WOTW.exe --xbox <extracted Xbox folder>
       --old-runtime <v0.91 wotw_nx.nro> --work <scratch dir> [--report out.json]
"""
import argparse, hashlib, json, shutil, struct, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools')]
from patch_windows_setup import PE, ENTRY, parse_resources, find, leaves_of
from runtime_controls import runtime_style, mapped_runtime
from package_features081 import version


def table(exe):
    pe = PE(exe); rd = pe.section('.rdata'); out = []
    for o in range(rd['ra'], rd['ra'] + rd['rs'] - ENTRY, 8):
        size, p1, p2 = struct.unpack_from('<QQQ', exe, o)
        if not (7_000_000 < size < 9_000_000 and pe.base < p1 < pe.base + 0x10000000 and pe.base < p2 < pe.base + 0x10000000):
            continue
        try:
            s1, s2 = pe.cstr(p1), pe.cstr(p2)
        except Exception:
            continue
        if len(s1) == 64 and len(s2) == 64:
            out.append((size, s1.decode(), s2.decode(), [struct.unpack_from('<QII', exe, o + 24 + 16 * k) for k in range(4)]))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--exe', type=Path, required=True); p.add_argument('--xbox', type=Path, required=True)
    p.add_argument('--old-runtime', type=Path, required=True); p.add_argument('--work', type=Path, required=True)
    p.add_argument('--report', type=Path)
    a = p.parse_args()
    exe = a.exe.read_bytes(); w = a.work; shutil.rmtree(w, ignore_errors=True); w.mkdir(parents=True)
    src = w / 'src'; shutil.copytree(ROOT / 'tools/windows_setup', src)
    rows = table(exe)
    h = ('#pragma once\n#include <cstddef>\n#include <cstdint>\nnamespace wotw_setup {\n'
         'struct FacePatch { std::size_t offset; std::uint32_t ps2, nintendo; };\n'
         'struct RuntimeProfile { std::size_t size; const char *ps2Sha,*switchSha; FacePatch patches[4]; };\n'
         '// extracted from the executable under test\ninline constexpr RuntimeProfile RUNTIME_PROFILES[] = {\n')
    h += ''.join('    {%d, "%s", "%s", {%s}},\n' % (s, x, y, ','.join('{0x%X,0x%X,0x%X}' % q for q in ps)) for s, x, y, ps in rows)
    (src / 'runtime_controls.h').write_text(h + '};\n}\n')
    tree = parse_resources(PE(exe)); payload = {}
    for i, n in ((201, 'runtime.nro'), (202, 'wotw.ini'), (203, 'INSTALL.md')):
        payload[n] = leaves_of(find(find(tree, 10), i))[0]['data']; (w / n).write_bytes(payload[n])
    shas = {n: hashlib.sha256(d).hexdigest() for n, d in payload.items()}
    for s in shas.values():
        assert exe.count(s.encode()) == 1, 'payload checksum not in the executable'
    (src / 'installer_payload.h').write_text('#pragma once\n' + ''.join(
        'inline constexpr const char* %s = "%s";\n' % (k, shas[n]) for k, n in
        (('BUNDLE_RUNTIME_SHA', 'runtime.nro'), ('BUNDLE_SETTINGS_SHA', 'wotw.ini'), ('BUNDLE_GUIDE_SHA', 'INSTALL.md'))))
    cli = w / 'setup_core_cli'
    subprocess.run(['g++', '-std=c++17', '-O1', '-I', str(src), '-o', str(cli),
                    str(ROOT / 'tests/setup_core_cli.cpp')] + [str(src / n) for n in ('patch_core.cpp', 'installer_core.cpp',
                    'asset_validation.cpp', 'xmf_compat.cpp', 'disc_image.cpp', 'diagnostics.cpp')] + ['-lcrypto'], check=True)
    run = lambda out, style, *extra: subprocess.run([str(cli), str(a.xbox), str(out), style, str(w / 'runtime.nro'), str(w / 'wotw.ini'),
                                                     str(w / 'INSTALL.md'), *extra], capture_output=True, text=True)
    cases = []
    def check(name, ok, detail):
        cases.append({'case': name, 'passed': bool(ok), 'detail': detail}); print(('PASS ' if ok else 'FAIL ') + name, detail)
    embedded = payload['runtime.nro']
    for style in ('ps2', 'switch'):
        out = w / ('out_' + style); out.mkdir()
        r = run(out, style); nro = (out / 'switch/wotw_nx/wotw_nx.nro').read_bytes() if r.returncode == 0 else b''
        size = struct.unpack_from('<I', embedded, 24)[0]
        ok = r.returncode == 0 and version(nro) == '0.92.0' and runtime_style(nro) == style and \
             nro[:size] == mapped_runtime(embedded, style)[:size] and \
             json.loads((out / 'switch/wotw_nx/control_style.json').read_text())['style'] == style
        check('fresh install ' + style, ok, r.stdout.strip().splitlines()[-1] if r.stdout else r.stderr[-300:])
    out = w / 'out_upgrade'; shutil.copytree(w / 'out_switch', out); app = out / 'switch/wotw_nx'
    shutil.copyfile(a.old_runtime, app / 'wotw_nx.nro'); assert version((app / 'wotw_nx.nro').read_bytes()) == '0.91.0'
    (app / 'wotw.ini').write_text('[video]\nrenderer=gl\n# user edit\n')
    (app / '_PROFILES/slot1').mkdir(parents=True); (app / '_PROFILES/slot1/tournament.dat').write_bytes(b'TOR2 kept')
    (app / '_SAVES/test.sav').write_bytes(b'save kept')
    r = run(out, 'switch'); nro = (app / 'wotw_nx.nro').read_bytes()
    ok = r.returncode == 0 and version(nro) == '0.92.0' and runtime_style(nro) == 'switch' and \
         '# user edit' in (app / 'wotw.ini').read_text() and (app / '_PROFILES/slot1/tournament.dat').read_bytes() == b'TOR2 kept' and \
         (app / '_SAVES/test.sav').read_bytes() == b'save kept'
    check('upgrade v0.91 install (switch)', ok, 'runtime 0.92.0 switch; wotw.ini, _PROFILES and _SAVES kept')
    r = run(out, 'ps2', 'verify'); check('verify-only run', r.returncode == 0 and 'verified_only' in r.stdout, r.stdout.strip().splitlines()[-1])
    report = {'executable_sha256': hashlib.sha256(exe).hexdigest(), 'runtime_table_entries': len(rows), 'payload_sha256': shas,
              'cases': cases, 'passed': all(c['passed'] for c in cases),
              'note': 'installer core compiled for Linux with the executable\'s own runtime table and payload; the Windows GUI program was not executed'}
    if a.report:
        a.report.write_text(json.dumps(report, indent=2) + '\n')
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
