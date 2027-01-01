#!/usr/bin/env python3
"""Test the complete shared installer using compatible user-owned Xbox files."""
import argparse
import hashlib
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools')]
import prepare_game as setup
from runtime_controls import mapped_runtime, PS2_PROGRAM_SHA, SWITCH_PROGRAM_SHA
from update_launcher import customize, TITLE


def digest(data):
    return hashlib.sha256(data).hexdigest()


def resources(data):
    """Read integer-named RCDATA from the actual Windows PE, without executing it."""
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    assert data[:2] == b'MZ' and data[pe:pe + 4] == b'PE\0\0'
    assert struct.unpack_from('<H', data, pe + 4)[0] == 0x8664
    count, optsize = struct.unpack_from('<H', data, pe + 6)[0], struct.unpack_from('<H', data, pe + 20)[0]
    optional = pe + 24
    assert struct.unpack_from('<H', data, optional)[0] == 0x20b
    rva = struct.unpack_from('<I', data, optional + 112 + 2 * 8)[0]
    sections = []
    for i in range(count):
        off = optional + optsize + i * 40
        vsize, address, rawsize, raw = struct.unpack_from('<IIII', data, off + 8)
        sections.append((address, max(vsize, rawsize), raw))
    def offset(address):
        for start, size, raw in sections:
            if start <= address < start + size:
                return raw + address - start
        raise AssertionError('PE resource outside sections')
    base = offset(rva)
    def entries(relative):
        at = base + relative
        n, m = struct.unpack_from('<HH', data, at + 12)
        return [struct.unpack_from('<II', data, at + 16 + i * 8) for i in range(n + m)]
    result = {}
    for kind, subtree in entries(0):
        if kind != 10:
            continue
        for resource_id, languages in entries(subtree & 0x7fffffff):
            for lang, entry in entries(languages & 0x7fffffff):
                assert not entry & 0x80000000
                address, size = struct.unpack_from('<II', data, base + entry)
                result[resource_id] = data[offset(address):offset(address) + size]
    return result


def snapshot(folder):
    if not folder.exists():
        return None
    return {p.relative_to(folder).as_posix(): digest(p.read_bytes()) for p in folder.rglob('*') if p.is_file()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host-driver', type=Path, required=True)
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--source-dir', type=Path, required=True)
    parser.add_argument('--runtime', type=Path, required=True)
    parser.add_argument('--legacy-runtime', type=Path, required=True)
    parser.add_argument('--objdump', default='objdump')
    parser.add_argument('--scratch-root',type=Path,help='Writable short fixture parent for Windows path-length constraints')
    args = parser.parse_args()
    manifest = json.loads((ROOT / 'assets/game_manifest.json').read_text())['files']
    exe = args.exe.read_bytes()
    embedded = resources(exe)
    expected_runtime, _ = customize(mapped_runtime(args.runtime.read_bytes(), 'ps2'),
                                    (ROOT / 'assets/public_icon.jpg').read_bytes(), True)
    assert embedded[201] == expected_runtime
    assert embedded[202] == (ROOT / 'wotw.ini').read_bytes()
    assert embedded[203] == (ROOT / 'INSTALL.md').read_bytes()
    info = subprocess.check_output([args.objdump, '-p', str(args.exe)], text=True)
    dlls = re.findall(r'DLL Name: (\S+)', info)
    allowed = {'bcrypt.dll','comctl32.dll','gdi32.dll','kernel32.dll','msvcrt.dll','ole32.dll','shell32.dll','user32.dll','advapi32.dll','shlwapi.dll'}
    assert dlls and all(d.lower() in allowed or d.lower()=='ucrtbase.dll' or
        re.fullmatch(r'api-ms-win-crt-[a-z0-9-]+\.dll',d.lower()) for d in dlls), dlls
    original = snapshot(args.source_dir)
    calls = 0
    temporary_root=(args.scratch_root or ROOT/'validation/installer-scratch').resolve()
    temporary_root.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='wotw-full-installer-',dir=temporary_root) as tmp:
        tmp = Path(tmp).resolve()
        assert tmp.parent==temporary_root
        payload = tmp / 'payload'; payload.mkdir()
        for name, rid in (('runtime.nro',201),('wotw.ini',202),('INSTALL.md',203)):
            (payload / name).write_bytes(embedded[rid])
        # Independent writable fixtures also work in restricted Windows sessions
        # where creating hard links is denied. Original files remain read-only.
        source = tmp / 'Xbox Game Files'
        shutil.copytree(args.source_dir, source, copy_function=shutil.copyfile)
        # Replace fixture links before writing sentinel content; a user's
        # same-named extra file must never be modified through a hard link.
        for extra in ['game.exe','unrelated.dll']:
            (source/extra).unlink(missing_ok=True)
        (source / 'game.exe').write_bytes(b'PC executable must not be copied')
        (source / 'unrelated.dll').write_bytes(b'PC library must not be copied')
        flat_before = snapshot(source)
        def run(src, out, style='switch', expected=0, extra=()):
            nonlocal calls
            result = subprocess.run([str(args.host_driver.resolve()), '--payload-dir', str(payload),
                '--source-dir', str(src), '--output-dir', str(out), '--style', style, *extra],
                capture_output=True, text=True, timeout=90)
            calls += 1
            assert result.returncode == expected, (result.returncode, result.stdout, result.stderr)
            return result
        def app(root):
            return root / 'switch/Tom-and-Jerry-War-of-the-Whiskers'
        def check(folder, style):
            xbe = (folder / 'default.xbe').read_bytes()
            assert digest(xbe) == (setup.PS2_XBE_SHA if style == 'ps2' else setup.SWITCH_XBE_SHA)
            assert setup.original_xbe(xbe) == (args.source_dir / 'default.xbe').read_bytes()
            assert (folder / 'WOTW-NX-v0.80.0.nro').read_bytes() == mapped_runtime(expected_runtime, style)
            assert (folder / '_SAVES').is_dir()
            assert not (folder / 'game.exe').exists() and not (folder / 'unrelated.dll').exists()
            for entry in manifest:
                data = (folder / 'game' / entry['path']).read_bytes()
                assert len(data) == entry['bytes']
                assert digest(data) == (setup.SWITCH_FONT_SHA if entry['path'] == 'GFX/SFX/FONT.xmf' else entry['sha256'])
            table = xbe[setup.TABLE:setup.TABLE + 6 * setup.RECORDS * setup.STRIDE]
            assert b'xbox' not in table.lower() and table.count(b'Nintendo Switch') == 29
            nro = (folder / 'WOTW-NX-v0.80.0.nro').read_bytes()
            end = struct.unpack_from('<I', nro, 0x18)[0]
            assert digest(nro[:end]) == (PS2_PROGRAM_SHA if style == 'ps2' else SWITCH_PROGRAM_SHA)
            _, _, icoff, icsize, noff, nsize, _, _ = struct.unpack_from('<4sI6Q', nro, end)
            icon = nro[end+icoff:end+icoff+icsize]
            assert icon == (ROOT / 'assets/public_icon.jpg').read_bytes()
            assert Image.open(io.BytesIO(icon)).size == (256,256)
            nacp = nro[end+noff:end+noff+nsize]
            assert nacp[0x3060:0x3070].split(b'\0',1)[0] == b'0.80.0'
            assert not (folder / 'wotw_switch_full_r16.nro').exists()
            for lang in range(16):
                assert nacp[lang*0x300:lang*0x300+0x200].split(b'\0',1)[0].decode() == TITLE
        out = tmp / 'Switch-ready with spaces'
        run(source, out, 'ps2'); check(app(out), 'ps2')
        custom_ini = b'custom settings, never overwrite\n'
        (app(out) / 'wotw.ini').write_bytes(custom_ini)
        (app(out) / '_SAVES/player.sav').write_bytes(b'my save')
        (app(out) / 'game/private-extra.asset').write_bytes(b'keep extra asset')
        # Model an existing r28 installation using its exact historical filename and program.
        (app(out) / 'WOTW-NX-v0.80.0.nro').unlink()
        (app(out) / 'wotw_switch_full_r16.nro').write_bytes(args.legacy_runtime.read_bytes())
        run(source, out, 'switch'); check(app(out), 'switch')
        run(source, out, 'switch'); check(app(out), 'switch')
        assert (app(out) / 'wotw.ini').read_bytes() == custom_ini
        assert (app(out) / '_SAVES/player.sav').read_bytes() == b'my save'
        assert (app(out) / 'game/private-extra.asset').read_bytes() == b'keep extra asset'
        before = snapshot(app(out))
        run(source, out, 'ps2', expected=1, extra=('--fail-after-copy','6'))
        assert snapshot(app(out)) == before
        assert not list((out / 'switch').glob('.wotw-install-*'))
        fresh_failure = tmp / 'injected failure'
        run(source, fresh_failure, expected=1, extra=('--fail-after-copy','6'))
        assert not app(fresh_failure).exists()
        assert not list((fresh_failure / 'switch').glob('.wotw-install-*'))
        # Nested source, case-insensitive names, Unicode/space output and real audio assets.
        nested = tmp / 'نسخة اللعبة é'; nested.mkdir()
        shutil.copyfile(source / 'default.xbe', nested / 'DEFAULT.XBE')
        (nested / 'GAME').mkdir()
        for name in ('GFX','AUDMUSIC','AUDSoundFX'):
            shutil.copytree(source / name, nested / 'GAME' / name.lower(), copy_function=shutil.copyfile)
        unicode_out = tmp / 'بطاقة Switch é'
        run(nested, unicode_out); check(app(unicode_out), 'switch')
        # Invalid sources/payload/style are rejected without creating an output directory.
        for folder_name in ('AUDMUSIC','AUDSoundFX'):
            path = source / folder_name; hidden = source / (folder_name + '.missing'); path.rename(hidden)
            rejected = tmp / ('no-' + folder_name)
            try:
                run(source, rejected, expected=1); assert not rejected.exists()
            finally:
                hidden.rename(path)
        asset = source / manifest[0]['path']; hold = asset.with_suffix(asset.suffix+'.hold'); asset.rename(hold)
        try:
            rejected = tmp / 'missing asset'; run(source, rejected, expected=1); assert not rejected.exists()
            asset.write_bytes(b'broken')
            rejected = tmp / 'damaged asset'; run(source, rejected, expected=1); assert not rejected.exists()
        finally:
            asset.unlink(missing_ok=True); hold.rename(asset)
        xbe = source / 'default.xbe'; hold = source / 'default.xbe.hold'; xbe.rename(hold)
        try:
            xbe.write_bytes(b'bad executable')
            rejected = tmp / 'damaged xbe'; run(source, rejected, expected=1); assert not rejected.exists()
        finally:
            xbe.unlink(); hold.rename(xbe)
        for style, extra in (('invalid',()),('switch',('--bad-payload',))):
            rejected = tmp / ('rejected-'+style+str(bool(extra)))
            run(source, rejected, style, expected=1, extra=extra); assert not rejected.exists()
        overlap = source / 'new output'; run(source, overlap, expected=1); assert not overlap.exists()
        unrelated = tmp / 'unrelated output'; app(unrelated).mkdir(parents=True)
        (app(unrelated) / 'private.txt').write_bytes(b'unrelated user folder')
        before = snapshot(app(unrelated)); run(source, unrelated, expected=1); assert snapshot(app(unrelated)) == before
        assert snapshot(source) == flat_before
    assert snapshot(args.source_dir) == original
    report = {'passed':True, 'installer_invocations':calls, 'asset_files_checked':len(manifest),
        'required_folders':['GFX','AUDMUSIC','AUDSoundFX'], 'both_layouts_tested':True, 'legacy_r28_upgrade_and_v080_reinstall_tested':True,
        'all_six_language_message_tables_use_nintendo_switch':True, 'exact_title_in_all_16_launcher_slots':True,
        'provided_square_cover_embedded_without_padding':True, 'working_program_hashes_preserved':True,
        'actual_exe_embeds_complete_homebrew_runtime_ini_and_instructions':True,
        'source_files_unchanged':True, 'flat_nested_case_insensitive_sources_tested':True,
        'unicode_and_space_paths_tested':True, 'updates_preserve_saves_settings_other_files':True,
        'staging_failure_keeps_old_installation_and_cleans_up':True,
        'missing_audio_incomplete_assets_bad_executable_payload_style_and_overlap_rejected':True,
        'retail_game_payload_bundled':False, 'python_required_for_windows_players':False,
        'exe_sha256':digest(exe), 'exe_bytes':len(exe), 'dll_imports':dlls,
        'shared_core_executed_on':'Windows native driver' if os.name=='nt' else 'Linux',
        'windows_executable_gui_api_tested':False, 'switch_hardware_tested':False,
        'harness_sha256':digest(Path(__file__).read_bytes()),
        'tracked_source_sha256':{p.relative_to(ROOT).as_posix():digest(p.read_bytes())
            for p in sorted((ROOT/'tools/windows_setup').glob('*')) if p.is_file()}}
    (ROOT / 'validation/locked60_full_installer.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS: complete installations, both layouts, all 453 assets and audio folders, updates and failures.')
    print('PASS: actual EXE payload, exact launcher title/icon, Nintendo Switch messages, unchanged engine/source.')
    print('LIMIT: Windows GUI interaction and Switch hardware not run here. Native core host: '+report['shared_core_executed_on'])


if __name__ == '__main__':
    main()
