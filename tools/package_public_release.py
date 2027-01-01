#!/usr/bin/env python3
"""Build both player releases and a source upload without original game files."""
import argparse
import hashlib
import json
import os
import struct
import tempfile
import zipfile
import sys
from pathlib import Path
from update_launcher import customize

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from runtime_controls import mapped_runtime, runtime_style, PS2_PROGRAM_SHA, SWITCH_PROGRAM_SHA
APP = 'switch/Tom-and-Jerry-War-of-the-Whiskers/'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def write_zip(path, files):
    content = dict(files)
    content['SHA256SUMS.txt'] = ''.join(digest(data) + '  ' + name + '\n'
                                      for name, data in sorted(files.items())).encode()
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix=path.name + '.', suffix='.tmp', dir=path.parent, delete=False) as handle:
        temporary = Path(handle.name)
    try:
        with zipfile.ZipFile(temporary, 'w', zipfile.ZIP_DEFLATED, compresslevel=9, allowZip64=False) as archive:
            for name, data in sorted(content.items()):
                item = zipfile.ZipInfo(name, (2026, 10, 6, 0, 0, 0))
                item.create_system = 0
                item.external_attr = 0x20
                item.compress_type = zipfile.ZIP_DEFLATED
                archive.writestr(item, data, compresslevel=9)
        with temporary.open('rb') as handle:
            os.fsync(handle.fileno())
        with zipfile.ZipFile(temporary) as archive:
            if archive.testzip() is not None:
                raise ValueError('ZIP CRC failed: ' + path.name)
            for line in archive.read('SHA256SUMS.txt').decode().splitlines():
                expected, name = line.split('  ', 1)
                if digest(archive.read(name)) != expected:
                    raise ValueError('ZIP hash failed: ' + name)
            if any(Path(name).suffix.lower() in ('.xbe', '.xmf', '.iso', '.xad', '.xbh', '.xbd')
                   for name in archive.namelist()):
                raise ValueError('Original game payload included.')
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)
    return {'filename': path.name, 'bytes': path.stat().st_size,
            'sha256': digest(path.read_bytes()), 'entries': len(content),
            'crc_and_manifest_verified': True}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', type=Path, required=True)
    parser.add_argument('--setup-exe', type=Path, required=True,
                        help='The standalone x64 Windows setup built with build_windows_setup.py.')
    parser.add_argument('--out', type=Path, default=ROOT / 'dist')
    parser.add_argument('--require-working-program', action='store_true')
    args = parser.parse_args()
    setup_exe = args.setup_exe.read_bytes()
    if len(setup_exe) < 256 or setup_exe[:2] != b'MZ':
        raise ValueError('A complete Windows setup executable is required.')
    pe = struct.unpack_from('<I', setup_exe, 0x3c)[0]
    if setup_exe[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', setup_exe, pe + 4)[0] != 0x8664:
        raise ValueError('Expected the Windows x64 setup executable.')
    setup_info = {'bytes': len(setup_exe), 'sha256': digest(setup_exe),
                  'python_runtime_required': False, 'windows_x64': True}
    runtime, info = customize(args.runtime.read_bytes(),
        (ROOT / 'assets/public_icon.jpg').read_bytes(), args.require_working_program)
    end = struct.unpack_from('<I', runtime, 0x18)[0]
    if runtime[:end] != args.runtime.read_bytes()[:end]:
        raise ValueError('Program changed during packaging.')
    check = {'runtime': info, 'known_working_program_required': args.require_working_program,
             'windows_setup': setup_info,
             'original_game_files_bundled': False, 'switch_hardware_tested': False,
             'physical_bindings_shared_by_both_styles': False,
             'switch_button_artwork_shared_by_both_styles': True,
             'switch_plus_wording_shared_by_both_styles': True,
             'switch_confirm': 'A', 'switch_cancel': 'B',
             'switch_program_sha256': SWITCH_PROGRAM_SHA,
             'ps2_program_sha256': PS2_PROGRAM_SHA,
             'switch_input_instructions_changed': 4, 'switch_runtime_rebuilt': False,
             'public_icon_is_user_supplied_cover': True,
             'title': 'Tom and Jerry War of the Whiskers',
             'complete_sd_folder_installer': True,
             'required_asset_folders': ['GFX', 'AUDMUSIC', 'AUDSoundFX']}
    (ROOT / 'validation/public_release_build.json').write_text(json.dumps(check, indent=2) + '\n')
    packages = []
    for style, filename in (('ps2', 'WOTW-NX-r19-PlayStation-layout.zip'),
                            ('switch', 'WOTW-NX-r20-Switch-controls.zip')):
        style_runtime = mapped_runtime(runtime, style)
        files = {APP + 'wotw_switch_full_r16.nro': style_runtime,
                 'Setup-WOTW.exe': setup_exe,
                 'setup_windows.bat': (ROOT / 'setup_windows.bat').read_bytes(),
                 'control_style.json': (json.dumps({'style': style}, indent=2) + '\n').encode(),
                 'INSTALL.md': (ROOT / 'INSTALL.md').read_bytes(),
                 APP + 'control_style.json': (json.dumps({'style': style}, indent=2) + '\n').encode()}
        for name in ('prepare_game.py', 'runtime_controls.py', 'platform_wording.py', 'wotw.ini', 'README.md',
                     'CONTROLS.md', 'INSTALL.md', 'SUPPORTED_FILES.md',
                     'CREDITS.md', 'LICENSE_STATUS.md'):
            files[APP + name] = (ROOT / name).read_bytes()
        for folder in ('licenses', 'assets/switch_controls'):
            for p in sorted((ROOT / folder).iterdir()):
                if p.is_file() and (folder == 'licenses' or p.suffix == '.dds'):
                    files[APP + p.relative_to(ROOT).as_posix()] = p.read_bytes()
        packages.append(write_zip(args.out / filename, files))
        with zipfile.ZipFile(args.out / filename) as archive:
            if archive.read(APP + 'wotw_switch_full_r16.nro') != style_runtime or runtime_style(style_runtime) != style:
                raise ValueError('Complete runtime missing.')
            if archive.read('Setup-WOTW.exe') != setup_exe:
                raise ValueError('Complete Windows setup missing.')
    source = {}
    omitted = {'source/engine/native/generated_regions.inc', 'source/engine/native/manifest.json'}
    for p in sorted(ROOT.rglob('*')):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT)
        name = rel.as_posix()
        if name in omitted or any(part in ('__pycache__', '.git', 'build', 'dist', '.wotw-originals', 'game', '_SAVES') for part in rel.parts):
            continue
        if p.suffix.lower() in ('.nro', '.exe', '.elf', '.nacp', '.o', '.d', '.map', '.xbe', '.xmf',
                                '.iso', '.zip', '.xad', '.xbh', '.xbd', '.pyc'):
            continue
        source['WOTW-NX/' + name] = p.read_bytes()
    packages.append(write_zip(args.out / 'WOTW-NX-source-upload.zip', source))
    result = {'passed': True, 'runtime': info, 'windows_setup': setup_info, 'packages': packages}
    (args.out / 'public_package_checks.json').write_text(json.dumps(result, indent=2) + '\n')
    for package in packages:
        print(json.dumps(package))
    print('PASS: ZIP32/CRC/hashes, complete runtime in both player ZIPs, no original game-file payloads')


if __name__ == '__main__':
    main()
