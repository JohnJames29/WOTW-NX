#!/usr/bin/env python3
"""Exercise setup/rollback with user-owned files and inspect public archives."""
import argparse
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'tools'))
import prepare_game as setup
from update_launcher import customize, WORKING_PROGRAM_SHA
from runtime_controls import mapped_runtime, runtime_style, FACE_PATCHES, SWITCH_PROGRAM_SHA
from unittest.mock import patch

GENERATED_SOURCE_SHA = '3aa6f21dbdc52183f116a6c9deff171a736364ca39d185e33d0c89fe0145082f'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--original-xbe', type=Path, required=True)
    parser.add_argument('--original-font', type=Path, required=True)
    parser.add_argument('--working-runtime', type=Path, required=True)
    parser.add_argument('--packages', type=Path)
    args = parser.parse_args()
    xbe, font = args.original_xbe.read_bytes(), args.original_font.read_bytes()
    assert digest(xbe) == setup.ORIGINAL_XBE_SHA and digest(font) == setup.ORIGINAL_FONT_SHA
    original_runtime = args.working_runtime.read_bytes()
    runtime, info = customize(original_runtime, (ROOT / 'assets/public_icon.jpg').read_bytes(), True)
    end = struct.unpack_from('<I', original_runtime, 0x18)[0]
    assert runtime[:end] == original_runtime[:end] and digest(runtime[:end]) == WORKING_PROGRAM_SHA
    checked_styles = []
    with tempfile.TemporaryDirectory(prefix='wotw-public-check-') as temp:
        temp = Path(temp)
        game = temp / 'app'
        (game / 'game/GFX/SFX').mkdir(parents=True)
        (game / '_SAVES').mkdir()
        xp, fp = game / 'default.xbe', game / 'game/GFX/SFX/FONT.xmf'
        np = game / 'wotw_switch_full_r16.nro'
        xp.write_bytes(xbe); fp.write_bytes(font)
        np.write_bytes(runtime)
        keep = {game / 'wotw.ini': b'custom settings\n',
                game / '_SAVES/save.bin': b'keep my save',
                game / 'game/other.asset': b'keep other game assets'}
        for p, data in keep.items():
            p.write_bytes(data)
        for style in ('ps2', 'switch', 'switch', 'ps2'):
            report = setup.prepare(game, style, ROOT / 'assets/switch_controls')
            expected_xbe = setup.PS2_XBE_SHA if style == 'ps2' else setup.SWITCH_XBE_SHA
            expected_font = setup.SWITCH_FONT_SHA
            assert digest(xp.read_bytes()) == expected_xbe
            assert digest(fp.read_bytes()) == expected_font
            assert np.read_bytes() == mapped_runtime(runtime, style)
            assert (game / '.wotw-originals/default.xbe').read_bytes() == xbe
            assert (game / '.wotw-originals/FONT.xmf').read_bytes() == font
            assert setup.original_xbe(xp.read_bytes()) == xbe
            assert all(p.read_bytes() == data for p, data in keep.items())
            checked_styles.append(style)
        before = xp.read_bytes(), fp.read_bytes(), np.read_bytes()
        setup.prepare(game, 'switch', ROOT / 'assets/switch_controls', verify_only=True)
        assert (xp.read_bytes(), fp.read_bytes(), np.read_bytes()) == before
        # An earlier prompt-only Switch install upgrades to real Nintendo bindings.
        legacy = setup.platform_wording(setup.patched_xbe(xbe, 'ps2'), reverse=True)
        assert digest(legacy) == setup.LEGACY_SWITCH_XBE_SHA
        xp.write_bytes(legacy)
        fp.write_bytes(setup.switch_font(font, ROOT / 'assets/switch_controls'))
        setup.prepare(game, 'switch', ROOT / 'assets/switch_controls')
        assert digest(xp.read_bytes()) == setup.SWITCH_XBE_SHA
        assert np.read_bytes() == mapped_runtime(runtime, 'switch')
        # Failure at the last file restores both already-written game files.
        xp.write_bytes(xbe); fp.write_bytes(font); np.write_bytes(runtime)
        before = xp.read_bytes(), fp.read_bytes(), np.read_bytes()
        original_write = setup.atomic_write
        def fail_nro(path, data):
            if path == np:
                raise OSError('simulated NRO write failure')
            original_write(path, data)
        with patch.object(setup, 'atomic_write', side_effect=fail_nro):
            try:
                setup.prepare(game, 'switch', ROOT / 'assets/switch_controls')
                raise AssertionError('Expected NRO write failure')
            except OSError:
                pass
        assert (xp.read_bytes(), fp.read_bytes(), np.read_bytes()) == before
        broken = bytearray(xbe); broken[0x200] ^= 1
        xp.write_bytes(broken)
        snapshot = xp.read_bytes(), fp.read_bytes()
        try:
            setup.prepare(game, 'switch', ROOT / 'assets/switch_controls')
            raise AssertionError('Unsupported executable accepted')
        except ValueError:
            pass
        assert (xp.read_bytes(), fp.read_bytes()) == snapshot
        xp.write_bytes(xbe)
        bad_font = bytearray(font); bad_font[-1] ^= 1; fp.write_bytes(bad_font)
        snapshot = xp.read_bytes(), fp.read_bytes()
        try:
            setup.prepare(game, 'switch', ROOT / 'assets/switch_controls')
            raise AssertionError('Unsupported font accepted')
        except ValueError:
            pass
        assert (xp.read_bytes(), fp.read_bytes()) == snapshot
        fp.write_bytes(font)
        # The exact runtime source controller table is compiled into a host fixture.
        source = (ROOT / 'source/main.cpp').read_text()
        tables = re.findall(r'const u64 analog\[\]=\{[^}]+\};', source)
        assert len(tables) == 2
        fixture = temp / 'controls.cpp'
        for table, expected in zip(tables, ('1,2,4,8,32,16,64,128', '2,1,8,4,32,16,64,128')):
            fixture.write_text('#include <cstdint>\nusing u64=uint64_t;\n'
            'enum {HidNpadButton_A=1,HidNpadButton_B=2,HidNpadButton_X=4,HidNpadButton_Y=8,'
            'HidNpadButton_L=16,HidNpadButton_R=32,HidNpadButton_ZL=64,HidNpadButton_ZR=128};\n'
            'int main(){' + table +
            'unsigned expected[]={' + expected + '};'
            'for(unsigned mask=0;mask<256;++mask)for(unsigned channel=0;channel<8;++channel)'
            'if(bool(mask&analog[channel])!=bool(mask&expected[channel]))return 1;return 0;}\n')
            subprocess.run(['g++', '-std=c++17', str(fixture), '-o', str(temp / 'controls')], check=True)
            subprocess.run([str(temp / 'controls')], check=True)
        subprocess.run([sys.executable, str(ROOT / 'tools/prepare_native.py'),
                        '--xbe', str(args.original_xbe), '--output', str(temp / 'native')], check=True)
        generated = (temp / 'native/generated_regions.inc').read_bytes()
        assert digest(generated) == GENERATED_SOURCE_SHA
        # The shipped setup CLI defaults correctly to each release's selected style.
        cli = temp / 'cli'
        (cli / 'game/GFX/SFX').mkdir(parents=True)
        shutil.copyfile(ROOT / 'prepare_game.py', cli / 'prepare_game.py')
        shutil.copyfile(ROOT / 'runtime_controls.py', cli / 'runtime_controls.py')
        shutil.copyfile(ROOT / 'platform_wording.py', cli / 'platform_wording.py')
        shutil.copytree(ROOT / 'assets/switch_controls', cli / 'assets/switch_controls')
        (cli / 'default.xbe').write_bytes(xbe)
        (cli / 'game/GFX/SFX/FONT.xmf').write_bytes(font)
        (cli / 'wotw_switch_full_r16.nro').write_bytes(runtime)
        for style in ('ps2', 'switch'):
            (cli / 'control_style.json').write_text(json.dumps({'style': style}))
            subprocess.run([sys.executable, str(cli / 'prepare_game.py')], check=True)
            assert digest((cli / 'default.xbe').read_bytes()) == (setup.PS2_XBE_SHA if style == 'ps2' else setup.SWITCH_XBE_SHA)
    packages = []
    if args.packages:
        for p in sorted(args.packages.glob('WOTW-NX-*.zip')):
            with zipfile.ZipFile(p) as archive:
                assert archive.testzip() is None
                for line in archive.read('SHA256SUMS.txt').decode().splitlines():
                    sha, name = line.split('  ', 1)
                    assert digest(archive.read(name)) == sha
                assert not any(Path(n).suffix.lower() in ('.xbe', '.xmf', '.iso', '.xad', '.xbh', '.xbd')
                               for n in archive.namelist())
                if p.name == 'WOTW-NX-source-upload.zip':
                    assert 'WOTW-NX/.gitignore' in archive.namelist()
                    assert 'WOTW-NX/README.md' in archive.namelist()
                    assert not any(n.endswith(('generated_regions.inc','native/manifest.json','.nro'))
                                   for n in archive.namelist())
                else:
                    style = 'ps2' if 'PlayStation' in p.name else 'switch'
                    assert archive.read('switch/Tom-and-Jerry-War-of-the-Whiskers/wotw_switch_full_r16.nro') == mapped_runtime(runtime, style)
                    assert archive.read('switch/Tom-and-Jerry-War-of-the-Whiskers/prepare_game.py') == (ROOT / 'prepare_game.py').read_bytes()
            packages.append(p.name)
        assert len(packages) == 3
    report = {'passed': True, 'prompt_style_transitions': checked_styles,
              'exact_expected_xbe_and_font_hashes': True,
              'original_backups_unchanged': True, 'settings_saves_and_other_assets_unchanged': True,
              'verify_only_does_not_write': True, 'unknown_xbe_and_font_rejected_before_write': True,
              'controller_masks_tested_from_actual_source': 256, 'source_control_styles_checked': 2,
              'legacy_switch_prompt_only_upgrade_tested': True,
              'both_layouts_use_identical_switch_font': True,
              'both_layouts_use_switch_plus_wording': True,
              'nro_write_failure_restores_both_game_files': True,
              'native_source_regeneration_sha256': GENERATED_SOURCE_SHA,
              'default_cli_styles_tested': ['ps2', 'switch'],
              'program_sha256': WORKING_PROGRAM_SHA,
              'switch_program_sha256': SWITCH_PROGRAM_SHA,
              'ps2_program_bytes_changed_from_working_build': 0,
              'switch_input_instructions_changed_from_working_build': len(FACE_PATCHES),
              'archives_verified': packages, 'original_game_files_in_archives': False,
              'switch_hardware_tested': False}
    (ROOT / 'validation/public_setup_tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: exact prompts, rollback/backups, retained settings/saves, unsupported-file rejection')
    print('PASS: both source bindings, exact generated routines, both CLI defaults, retained working engine')
    if packages:
        print('PASS: three archive CRC/manifests, complete player NROs, excluded proprietary game-file payloads')


if __name__ == '__main__':
    main()
