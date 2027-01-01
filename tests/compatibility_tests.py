#!/usr/bin/env python3
"""Run the actual Windows installers against user-owned prepared and retail files."""
import argparse
import collections
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / 'tests')]
from installer_tests import resources
from runtime_controls import mapped_runtime
import prepare_game


def sha(data):
    return hashlib.sha256(data).hexdigest()


def snapshot(folder):
    return {p.relative_to(folder).as_posix(): sha(p.read_bytes())
            for p in folder.rglob('*') if p.is_file()} if folder.exists() else {}


def dll_imports(data):
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    count, optsize = struct.unpack_from('<H', data, pe + 6)[0], struct.unpack_from('<H', data, pe + 20)[0]
    optional = pe + 24
    def offset(rva):
        for i in range(count):
            at = optional + optsize + i * 40
            vsize, address, size, raw = struct.unpack_from('<IIII', data, at + 8)
            if address <= rva < address + max(vsize, size):
                return raw + rva - address
        raise AssertionError('Invalid import address')
    at = offset(struct.unpack_from('<I', data, optional + 112 + 8)[0])
    result = []
    while any(data[at:at + 20]):
        name = offset(struct.unpack_from('<I', data, at + 12)[0])
        result.append(data[name:data.index(0, name)].decode())
        at += 20
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--exe', type=Path, required=True)
    p.add_argument('--original-exe', type=Path, required=True)
    p.add_argument('--working-source', type=Path, required=True)
    p.add_argument('--retail-source', type=Path, required=True)
    p.add_argument('--supplied-xmf', type=Path, required=True)
    p.add_argument('--original-source-zip', type=Path, required=True)
    p.add_argument('--host-driver', type=Path, required=True)
    p.add_argument('--asset-driver', type=Path, required=True)
    p.add_argument('--test-dir', type=Path, required=True)
    args = p.parse_args()
    if os.name != 'nt':
        p.error('This suite executes the shipped Windows EXE natively; run on Windows.')
    tmp = args.test_dir.resolve()
    tmp.mkdir(parents=True, exist_ok=False)
    args.exe = args.exe.resolve()
    args.original_exe = args.original_exe.resolve()
    args.working_source = args.working_source.resolve()
    args.retail_source = args.retail_source.resolve()
    manifest = json.loads((ROOT / 'assets/game_manifest.json').read_text())['files']
    variants = json.loads((ROOT / 'assets/retail_variants.json').read_text())['files']
    before_working, before_retail = snapshot(args.working_source), snapshot(args.retail_source)
    supplied = args.supplied_xmf.read_bytes()
    assert supplied == (args.retail_source / 'GFX/BANQUET/OBJECTS.xmf').read_bytes()
    assert len(supplied) == 651080 and sha(supplied) == variants[0]['sha256']
    old_payload, payload = resources(args.original_exe.read_bytes()), resources(args.exe.read_bytes())
    assert payload[201] == old_payload[201] and payload[202] == old_payload[202]
    imports = dll_imports(args.exe.read_bytes())
    system = {'bcrypt.dll', 'comctl32.dll', 'shell32.dll', 'ole32.dll', 'gdi32.dll',
              'user32.dll', 'kernel32.dll', 'advapi32.dll', 'shlwapi.dll', 'msvcrt.dll'}
    assert imports and all(x.lower() in system or
        (x.lower().startswith('api-ms-win-crt-') and x.lower().endswith('.dll')) for x in imports)
    # Source for every runtime subsystem must also be identical to the preserved archive.
    unchanged_runtime_files = 0
    with zipfile.ZipFile(args.original_source_zip) as z:
        for name in z.namelist():
            if name.startswith('WOTW-NX/source/') and not name.endswith('/'):
                assert z.read(name) == (ROOT / name.removeprefix('WOTW-NX/')).read_bytes()
                unchanged_runtime_files += 1
    results, reports, calls = [], [], 0

    def process(command, expected=0):
        nonlocal calls
        info = subprocess.STARTUPINFO()
        info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        info.wShowWindow = 0
        r = subprocess.run(list(map(str, command)), capture_output=True, text=True,
                           encoding='utf-8', errors='replace', timeout=90, startupinfo=info)
        calls += 1
        assert r.returncode == expected, (command[0], r.returncode, r.stdout, r.stderr)
        return r

    def run(source, out, style='switch', expected=0, binary=None, verify=False):
        report = tmp / ('diagnostic-%03d.json' % calls)
        cmd = [binary or args.exe, '--quiet', '--source-dir', source,
               '--output-dir', out, '--style', style]
        if binary is None:
            cmd += ['--diagnostics', report]
        if verify:
            cmd += ['--verify-only']
        process(cmd, expected)
        if binary is None:
            d = json.loads(report.read_text())
            text = report.read_text().lower()
            assert str(tmp).lower() not in text
            assert 'c:\\\\users\\\\' not in text and 'john' not in text
            assert not any(str(x).lower() in text for x in (args.working_source, args.retail_source))
            reports.append(d)
            return d

    def app(out):
        return out / 'switch/Tom-and-Jerry-War-of-the-Whiskers'

    def normalized_snapshot(folder):
        s = snapshot(folder)
        s.pop('INSTALL.md', None)
        return s

    golden = {}
    for style in ('ps2', 'switch'):
        old_out = tmp / ('baseline-' + style)
        run(args.working_source, old_out, style, binary=args.original_exe)
        golden[style] = normalized_snapshot(app(old_out))
        new_out = tmp / ('prepared-' + style)
        d = run(args.working_source, new_out, style)
        assert d['converted_arena_files'] == 0
        assert normalized_snapshot(app(new_out)) == golden[style]
        raw_out = tmp / ('retail-' + style)
        d = run(args.retail_source, raw_out, style)
        assert d['converted_arena_files'] == 13 and len(d['files']) == 454
        assert normalized_snapshot(app(raw_out)) == golden[style]
        results.append('Actual EXE: prepared and retail inputs match old installer output for ' + style + ' (guide excluded)')
    results.append('Embedded NRO and settings unchanged; %d runtime source files unchanged' % unchanged_runtime_files)

    fixture = tmp / 'mixed-source'
    shutil.copytree(args.working_source, fixture)
    banquet = fixture / 'GFX/BANQUET/OBJECTS.xmf'
    banquet.unlink()
    banquet.write_bytes(supplied)
    d = run(fixture, tmp / 'affected-file-in-prepared-source')
    assert d['converted_arena_files'] == 1
    assert normalized_snapshot(app(tmp / 'affected-file-in-prepared-source')) == golden['switch']
    results.append('Supplied Banquet file normalized with prepared Kitchen donor; complete mixed package matches baseline')

    # Check conversion/structure in the independently compiled C++ component.
    for v in variants:
        dest = tmp / 'last-converted.xmf'
        process([args.asset_driver, args.retail_source / v['path'],
                 args.retail_source / 'GFX/KITCHEN/OBJECTS.xmf', dest])
        assert sha(dest.read_bytes()) == v['canonical_sha256']
    results.append('All 13 native C++ conversions reproduce canonical SHA-256')
    read_only_out = tmp / 'verify-does-not-create'
    d = run(args.retail_source, read_only_out, verify=True)
    assert not read_only_out.exists() and d['outcome'] == 'verified_only'
    assert d['converted_arena_files'] == 13
    d = run(args.retail_source, args.retail_source / 'would-overlap', verify=True)
    assert d['outcome'] == 'verified_only' and not (args.retail_source / 'would-overlap').exists()

    nested = tmp / 'نسخة اللعبة é'
    nested.mkdir()
    shutil.copy2(args.retail_source / 'default.xbe', nested / 'DEFAULT.XBE')
    (nested / 'GAME').mkdir()
    for name in ('GFX', 'AUDMUSIC', 'AUDSoundFX'):
        shutil.copytree(args.retail_source / name, nested / 'GAME' / name.lower())
    unicode_out = tmp / 'بطاقة Switch é'
    run(nested, unicode_out)
    assert normalized_snapshot(app(unicode_out)) == golden['switch']
    results.append('Nested game folder, mixed case, Unicode and spaces work in actual Windows EXE')

    out = tmp / 'retail-switch'
    (app(out) / 'wotw.ini').write_bytes(b'custom settings stay\n')
    (app(out) / '_SAVES/player.sav').write_bytes(b'keep save')
    (app(out) / 'private-extra.txt').write_bytes(b'keep extras')
    run(args.retail_source, out, 'ps2')
    assert (app(out) / 'wotw.ini').read_bytes() == b'custom settings stay\n'
    assert (app(out) / '_SAVES/player.sav').read_bytes() == b'keep save'
    assert (app(out) / 'private-extra.txt').read_bytes() == b'keep extras'
    assert sha((app(out) / 'default.xbe').read_bytes()) == prepare_game.PS2_XBE_SHA
    results.append('Updates and control changes preserve saves, settings and extra files')

    def reject_file(relative, data, code, test_name):
        file = fixture / relative
        hold = file.with_name(file.name + '.test-original')
        file.rename(hold)
        try:
            if data is not None:
                file.write_bytes(data)
            before = snapshot(app(out))
            d = run(fixture, out, expected=1)
            assert d['code'] == code, d
            assert snapshot(app(out)) == before
            assert not list((out / 'switch').glob('.wotw-install-*'))
            fresh = tmp / ('rejected-' + test_name)
            run(fixture, fresh, expected=1)
            assert not fresh.exists()
            results.append(test_name + ': rejected before output changes (' + code + ')')
            return d
        finally:
            file.unlink(missing_ok=True)
            hold.rename(file)

    reject_file('GFX/BANQUET/OBJECTS.xmf', supplied[:-1], 'corrupted_or_incomplete', 'truncated-tail')
    reject_file('GFX/BANQUET/OBJECTS.xmf', supplied[:32], 'corrupted_or_incomplete', 'truncated-header')
    bad = bytearray(supplied)
    struct.pack_into('<I', bad, 0x2c, 0xffffffff)
    reject_file('GFX/BANQUET/OBJECTS.xmf', bad, 'corrupted_or_incomplete', 'overflowed-section-length')
    changed = bytearray(supplied)
    changed[-32] ^= 1
    reject_file('GFX/BANQUET/OBJECTS.xmf', changed, 'unsupported_revision', 'unknown-structurally-valid-arena')
    missing_audio = next(x['path'] for x in manifest if x['path'].startswith('AUDMUSIC/'))
    reject_file(missing_audio, None, 'missing_file', 'missing-music')
    xbe = (fixture / 'default.xbe').read_bytes()
    reject_file('default.xbe', xbe[:100], 'corrupted_or_incomplete', 'truncated-executable')
    changed = bytearray(xbe)
    base, certificate = struct.unpack_from('<I', xbe, 0x104)[0], struct.unpack_from('<I', xbe, 0x118)[0]
    changed[certificate - base + 4] ^= 1
    reject_file('default.xbe', changed, 'unsupported_revision', 'unknown-valid-executable')
    changed = bytearray((fixture / 'GFX/SFX/FONT.xmf').read_bytes())
    changed[-16] ^= 1
    reject_file('GFX/SFX/FONT.xmf', changed, 'unsupported_revision', 'unknown-valid-font')
    wrong = tmp / 'wrong-root'
    wrong.mkdir()
    d = run(wrong, tmp / 'wrong-root-output', expected=1)
    assert d['code'] == 'incorrect_folder'
    d = reject_file('default.xbe', None, 'missing_file', 'missing-executable')
    music = fixture / 'AUDMUSIC'
    hidden = fixture / 'not-music'
    music.rename(hidden)
    try:
        d = run(fixture, tmp / 'no-music-output', expected=1)
        assert sum(f['status'] == 'missing_file' for f in d['files']) == 55
        assert len(d['files']) == 454 and not (tmp / 'no-music-output').exists()
    finally:
        hidden.rename(music)
    results.append('Missing audio folder yields complete inventory of all 55 missing music files')

    # Controlled shared-core failure after staging starts; exact shipping core, native Windows.
    payload_dir = tmp / 'payload'
    payload_dir.mkdir()
    for name, rid in (('runtime.nro', 201), ('wotw.ini', 202), ('INSTALL.md', 203)):
        (payload_dir / name).write_bytes(payload[rid])
    before = snapshot(app(out))
    process([args.host_driver, '--payload-dir', payload_dir, '--source-dir', args.retail_source,
             '--output-dir', out, '--style', 'switch', '--fail-after-copy', '6'], expected=1)
    assert snapshot(app(out)) == before and not list((out / 'switch').glob('.wotw-install-*'))
    results.append('Injected staging failure preserves previous installation and removes staging folder')
    r = process([args.host_driver, '--payload-dir', payload_dir, '--source-dir', args.retail_source,
                 '--output-dir', out, '--style', 'switch', '--tamper-staged-xbe'], expected=1)
    assert 'Preparing executable, font or controls failed' in r.stderr
    assert snapshot(app(out)) == before and not list((out / 'switch').glob('.wotw-install-*'))
    results.append('Injected conversion failure is classified separately and preserves previous installation')
    process([args.exe, '--ui-smoke-test'])
    results.append('Native Windows GUI construction and diagnostic export button smoke check passed')
    assert snapshot(args.working_source) == before_working
    assert snapshot(args.retail_source) == before_retail
    results.append('Both full input trees unchanged')
    result = {
        'passed': True, 'actual_windows_exe_tested': True, 'native_invocations': calls,
        'exe_sha256': sha(args.exe.read_bytes()), 'retail_asset_files': len(manifest),
        'retail_conversions': len(variants), 'supplied_xmf_bytes': len(supplied),
        'supplied_xmf_sha256': sha(supplied), 'matches_available_disc_file': True,
        'working_output_byte_equivalence': True, 'equivalence_exclusions': ['INSTALL.md (updated instructions)'],
        'runtime_source_files_unchanged': unchanged_runtime_files,
        'dll_imports': imports,
        'source_paths_in_reports': False, 'switch_hardware_tested': False,
        'affected_users_complete_dump_available': False,
        'supported_executable_original_sha256': prepare_game.ORIGINAL_XBE_SHA,
        'tests': results
    }
    (ROOT / 'validation/compatibility_tests.json').write_text(json.dumps(result, indent=2) + '\n')
    for item in results:
        print('PASS:', item, flush=True)
    print('PASS:', calls, 'native invocations; see validation/compatibility_tests.json', flush=True)


if __name__ == '__main__':
    main()
