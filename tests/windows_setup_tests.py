#!/usr/bin/env python3
"""Check the Windows build and exercise it, or its shared core, with owned inputs."""
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import tempfile
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from runtime_controls import mapped_runtime, runtime_style
import prepare_game as python_setup
ORIGINAL_XBE = 'af24eb1094ea69e66ae256d3da5f53f314109533f5f117e764311afb5970d7c9'
PS2_XBE = '2959b19e35f924335ea881704d4dabb8c5a82ed71f849557ca4c75720642ab7c'
SWITCH_XBE = '629f51c06d1c3a30ae5966641c1b2b67ede48e04c981efcd60a38667050730a2'
ORIGINAL_FONT = '7888a1b49eccd1c2ee7f45ec7759b8f3bb443b4e21be1710254b10c6cb383489'
SWITCH_FONT = 'e0fe9ff4aed21a26cd37c32c9b0657b82b74aa190ca02057f4fe1bdf3c97606e'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def snapshot(folder):
    return {p.relative_to(folder).as_posix(): digest(p.read_bytes())
            for p in folder.rglob('*') if p.is_file()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--original-xbe', type=Path, required=True)
    parser.add_argument('--original-font', type=Path, required=True)
    parser.add_argument('--working-runtime', type=Path, required=True)
    parser.add_argument('--wine', type=Path)
    parser.add_argument('--host-driver', type=Path,
                        help='Exercise the shared C++ core without claiming Windows execution.')
    parser.add_argument('--objdump', default='objdump')
    parser.add_argument('--report', type=Path, default=ROOT / 'validation/windows_setup_tests.json')
    parser.add_argument('--lock-fixture', type=Path)
    args = parser.parse_args()
    exe = args.exe.resolve()
    if args.wine and args.host_driver:
        parser.error('Choose Wine or a host driver, not both.')
    if not args.host_driver and not args.lock_fixture:
        parser.error('--lock-fixture is required for Windows/Wine execution.')
    runner = args.host_driver.resolve() if args.host_driver else exe
    xbe, font = args.original_xbe.read_bytes(), args.original_font.read_bytes()
    assert digest(xbe) == ORIGINAL_XBE and digest(font) == ORIGINAL_FONT
    runtime = mapped_runtime(args.working_runtime.read_bytes(), 'ps2')
    data = exe.read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    assert data[:2] == b'MZ' and data[pe:pe + 4] == b'PE\0\0'
    assert struct.unpack_from('<H', data, pe + 4)[0] == 0x8664
    info = subprocess.check_output([args.objdump, '-p', str(exe)], text=True)
    dlls = [line.split('DLL Name:', 1)[1].strip() for line in info.splitlines() if 'DLL Name:' in line]
    # v0.93: the llvm-mingw build uses the Universal C Runtime (api-ms-win-crt-*), a
    # Windows component since Windows 10 (an update on 7/8.1), instead of msvcrt.dll.
    assert dlls and all(d.lower() in {'bcrypt.dll', 'comctl32.dll', 'gdi32.dll', 'kernel32.dll',
                                     'msvcrt.dll', 'ole32.dll', 'shell32.dll', 'user32.dll',
                                     'advapi32.dll', 'shlwapi.dll', 'comdlg32.dll'} or
                        d.lower().startswith('api-ms-win-crt-') for d in dlls), dlls
    assert not any('python' in d.lower() or 'libstdc' in d.lower() or 'libgcc' in d.lower() or
                   'winpthread' in d.lower() for d in dlls)
    calls = 0

    def winpath(p):
        return 'Z:' + str(p.resolve()).replace('/', '\\') if args.wine else str(p.resolve())

    def run(folder, style=None, expected=0, verify=False, binary=runner, extra=()):
        nonlocal calls
        command = ([str(args.wine)] if args.wine else []) + [str(binary), '--quiet']
        if folder is not None:
            command += ['--game-dir', winpath(folder)]
        if style is not None:
            command += ['--style', style]
        if verify:
            command += ['--verify-only']
        command += list(extra)
        result = subprocess.run(command, capture_output=True, text=True, timeout=40)
        calls += 1
        assert result.returncode == expected, (result.returncode, expected, result.stdout, result.stderr)

    with tempfile.TemporaryDirectory(prefix='wotw-windows-setup-') as tmp:
        temp = Path(tmp)

        def fresh(name):
            folder = temp / name
            (folder / 'game/GFX/SFX').mkdir(parents=True)
            (folder / '_SAVES').mkdir()
            (folder / 'default.xbe').write_bytes(xbe)
            (folder / 'game/GFX/SFX/FONT.xmf').write_bytes(font)
            (folder / 'wotw.ini').write_bytes(b'custom settings stay unchanged\n')
            (folder / '_SAVES/save.bin').write_bytes(b'keep the save')
            (folder / 'game/other.asset').write_bytes(b'keep other assets')
            (folder / 'wotw_switch_full_r16.nro').write_bytes(runtime)
            return folder

        folder = fresh('app with spaces')
        keep = {n: h for n, h in snapshot(folder).items() if n not in ('default.xbe','game/GFX/SFX/FONT.xmf','wotw_switch_full_r16.nro')}
        for style in ('ps2', 'switch', 'switch', 'ps2'):
            run(folder, style)
            assert digest((folder / 'default.xbe').read_bytes()) == (PS2_XBE if style == 'ps2' else SWITCH_XBE)
            assert digest((folder / 'game/GFX/SFX/FONT.xmf').read_bytes()) == SWITCH_FONT
            assert (folder / '.wotw-originals/default.xbe').read_bytes() == xbe
            assert (folder / '.wotw-originals/FONT.xmf').read_bytes() == font
            assert (folder / '.wotw-originals/runtime-ps2.nro').read_bytes() == runtime
            assert (folder / 'wotw_switch_full_r16.nro').read_bytes() == mapped_runtime(runtime, style)
            assert all(snapshot(folder)[n] == h for n, h in keep.items())
            assert not list(folder.rglob('*.tmp'))
        before = snapshot(folder)
        run(folder, 'switch', verify=True)
        assert snapshot(folder) == before
        legacy = fresh('earlier-switch-prompt-package')
        (legacy / 'default.xbe').write_bytes(python_setup.platform_wording(python_setup.patched_xbe(xbe, 'ps2'), reverse=True))
        (legacy / 'game/GFX/SFX/FONT.xmf').write_bytes(python_setup.switch_font(font, ROOT / 'assets/switch_controls'))
        run(legacy, 'switch')
        assert digest((legacy / 'default.xbe').read_bytes()) == SWITCH_XBE
        assert (legacy / 'wotw_switch_full_r16.nro').read_bytes() == mapped_runtime(runtime, 'switch')
        assert not (legacy / '.wotw-originals/FONT.xmf').exists()
        legacy_ps2 = fresh('earlier-playstation-colored-package')
        old_xbe = bytearray(xbe)
        for offset, old, new in python_setup.NAME_PATCHES:
            old_xbe[offset:offset + len(new)] = new
        assert digest(old_xbe) == python_setup.LEGACY_PS2_XBE_SHA
        (legacy_ps2 / 'default.xbe').write_bytes(old_xbe)
        run(legacy_ps2, 'ps2')
        assert digest((legacy_ps2 / 'default.xbe').read_bytes()) == PS2_XBE
        assert digest((legacy_ps2 / 'game/GFX/SFX/FONT.xmf').read_bytes()) == SWITCH_FONT
        assert (legacy_ps2 / 'wotw_switch_full_r16.nro').read_bytes() == runtime
        for name, relative in [('wrong-xbe', 'default.xbe'), ('wrong-font', 'game/GFX/SFX/FONT.xmf'),
                               ('wrong-nro', 'wotw_switch_full_r16.nro')]:
            case = fresh(name)
            altered = bytearray((case / relative).read_bytes()); altered[0x200 if name == 'wrong-nro' else -1] ^= 1
            (case / relative).write_bytes(altered)
            before = snapshot(case)
            run(case, 'switch', expected=1)
            assert snapshot(case) == before
        case = fresh('bad-backup')
        (case / '.wotw-originals').mkdir()
        (case / '.wotw-originals/FONT.xmf').write_bytes(b'damaged backup')
        before = snapshot(case)
        run(case, 'switch', expected=1)
        assert snapshot(case) == before
        missing = temp / 'missing'
        run(missing, 'ps2', expected=1)
        assert not missing.exists()
        before = snapshot(folder)
        run(folder, 'invalid', expected=1)
        assert snapshot(folder) == before
        unicode_folder = fresh('نسخة اللعبة é with spaces')
        run(unicode_folder, 'switch')
        assert digest((unicode_folder / 'default.xbe').read_bytes()) == SWITCH_XBE
        assert digest((unicode_folder / 'game/GFX/SFX/FONT.xmf').read_bytes()) == SWITCH_FONT
        assert runtime_style((unicode_folder / 'wotw_switch_full_r16.nro').read_bytes()) == 'switch'
        # Already-patched files remain usable without inventing an original font backup.
        (unicode_folder / '.wotw-originals/FONT.xmf').unlink()
        run(unicode_folder, 'ps2')
        assert digest((unicode_folder / 'game/GFX/SFX/FONT.xmf').read_bytes()) == SWITCH_FONT
        assert (unicode_folder / 'wotw_switch_full_r16.nro').read_bytes() == runtime
        run(unicode_folder, 'switch')
        before = snapshot(unicode_folder)
        run(unicode_folder, 'switch')
        assert snapshot(unicode_folder) == before
        for style in ('ps2', 'switch'):
            case = fresh('default-' + style)
            binary = case / 'Setup-WOTW.exe'
            shutil.copyfile(runner, binary)
            binary.chmod(0o755)
            (case / 'control_style.json').write_text(json.dumps({'style': style}))
            run(None, binary=binary)
            assert digest((case / 'default.xbe').read_bytes()) == (PS2_XBE if style == 'ps2' else SWITCH_XBE)
            assert (case / 'wotw_switch_full_r16.nro').read_bytes() == mapped_runtime(runtime, style)
            if not args.host_driver:
                smoke = subprocess.run(([str(args.wine)] if args.wine else []) + [str(binary), '--ui-smoke-test'],
                                       capture_output=True, text=True, timeout=40)
                assert smoke.returncode == 0, (smoke.returncode, smoke.stdout, smoke.stderr)
        case = fresh('locked-font')
        before = snapshot(case)
        if args.host_driver:
            # Permit XBE replacement but reject the font's temporary-file creation.
            font_parent = case / 'game/GFX/SFX'
            font_parent.chmod(0o555)
            try:
                run(case, 'switch', expected=1)
            finally:
                font_parent.chmod(0o755)
        else:
            locked = subprocess.run(([str(args.wine)] if args.wine else []) +
                                    [str(args.lock_fixture), winpath(exe), winpath(case)],
                                    capture_output=True, text=True, timeout=40)
            assert locked.returncode == 0, (locked.returncode, locked.stdout, locked.stderr)
        assert all(snapshot(case)[n] == h for n, h in before.items())
        assert (case / '.wotw-originals/default.xbe').read_bytes() == xbe
        assert (case / '.wotw-originals/FONT.xmf').read_bytes() == font
        assert not list(case.rglob('*.tmp'))
    report = {'passed': True, 'exe_sha256': digest(data), 'exe_bytes': len(data),
              'runner': 'shared C++ core on Linux' if args.host_driver else ('Wine' if args.wine else 'Windows'),
              'windows_executable_launched': not bool(args.host_driver),
              'native_windows_machine_tested': not bool(args.wine or args.host_driver),
              'setup_invocations': calls, 'game_file_hashes_match_working_versions': True,
              'backups_retained': True, 'settings_saves_and_other_assets_preserved': True,
              'nro_mapping_and_prompts_updated_together': True, 'nro_launcher_assets_preserved': True,
              'earlier_prompt_only_switch_package_upgrade_tested': True,
              'earlier_colored_ps2_upgrade_keeps_runtime_exactly': True,
              'both_layouts_use_identical_switch_font': True,
              'both_layouts_work_without_original_font_backup': True,
              'unsupported_inputs_rejected_before_writes': True, 'verify_only_no_changes': True,
              'unicode_and_space_paths_tested': True, 'both_automatic_styles_tested': True,
              'both_gui_defaults_tested': not bool(args.host_driver),
              'font_write_failure_xbe_rollback_tested': True,
              'windows_locked_font_tested': not bool(args.host_driver),
              'dll_imports': dlls, 'python_runtime_required': False}
    args.report.write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: shared C++ setup outputs match both mappings and prompts; backups and user files preserved.')
    print('PASS: wrong/missing files, verification-only, Unicode paths and automatic styles.')
    print('PASS: font-write failure restores the executable; PE imports use only Windows system DLLs.')
    if args.host_driver:
        print('LIMIT: Windows executable/GUI and Windows API execution were not tested in this environment.')
    else:
        print('PASS: Windows EXE execution, GUI defaults and the locked-font rollback path.')


if __name__ == '__main__':
    main()
