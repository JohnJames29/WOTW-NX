"""Export and verify the official WOTW-NX v0.80.0 release."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import zipfile
from package_campaign_release import source_files, CPU
from package_restoration_release import write_zip
from package_r25_release import verify_elf

ROOT = Path(__file__).resolve().parents[1]
R27_ELF = '3a58b2fce67d9d508e0bbf25347bca855f10aa9611215d76ec91615a8e6f2e09'
R28_NRO = 'e558995a0a5984d1eb4ec3bbf3d4b43674f523bf7e5b4c4497e2f15d11f9d813'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def report(name):
    data = json.loads((ROOT/'validation'/name).read_text(encoding='utf-8-sig'))
    assert data['passed'], name
    return data


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--mode', choices=['source', 'release'], required=True)
    p.add_argument('--out', type=Path, required=True)
    for name in ['runtime', 'elf', 'setup', 'preserved', 'source-zip']:
        p.add_argument('--'+name, type=Path)
    a = p.parse_args();files = source_files()
    assert not a.out.exists(), 'Preserve existing outputs'
    if a.mode == 'source':
        write_zip(a.out, files)
        print(json.dumps({'public_source_files': len(files), 'sha256': sha(a.out.read_bytes())}));return
    assert all([a.runtime, a.elf, a.setup, a.preserved, a.source_zip])
    nro, elf, exe = [path.read_bytes() for path in [a.runtime, a.elf, a.setup]]
    nh, eh, xh = sha(nro), sha(elf), sha(exe)
    assert nro == (ROOT/'runtime/retained-runtime.nro').read_bytes()
    assert a.runtime.name == 'WOTW-NX-v0.80.0.nro' and a.setup.name == 'Setup-WOTW.exe'
    assert b'WOTW-NX 0.80.0' in nro
    assert verify_elf(nro, elf) == ['.text', '.rodata', '.data']
    core = report('campaign_final_cpu_suite.json');ext = report('locked60_extensions.json')
    for suite, count in [(core, 24), (ext, 23)]:
        assert len(suite['tests']) == count and all(row['passed'] for row in suite['tests'])
        assert suite['candidate_elf_sha256'] == eh and suite['baseline_elf_sha256'] == R27_ELF
        for name, value in suite['harness_sha256'].items():
            assert sha((ROOT/'tests'/name).read_bytes()) == value, ('harness drift', name)
    assert {row['name'] for row in core['tests']} == CPU
    audit = report('release080_identity.json')
    assert audit['runtime_only_startup_label_changed'] and audit['gameplay_configuration_unchanged']
    assert audit['candidate_nro_sha256'] == nh and audit['candidate_elf_sha256'] == eh
    assert audit['setup_sha256'] == xh and audit['nacp_version'] == '0.80.0'
    for name, value in audit['runtime_sha256'].items():
        assert sha((ROOT/'source'/name).read_bytes()) == value
    geometry = report('locked60_geometry_components.json')
    assert geometry['vertex_reuse_header_sha256'] == sha((ROOT/'source/runtime/platform/vertex_reuse.h').read_bytes())
    assert geometry['mesh_parts'] == 9385 and geometry['differential_checks'] == 234806
    for name, value in geometry['report_sha256'].items():
        assert sha((ROOT/'validation'/name).read_bytes()) == value
    for suffix in ['', '_profile']:
        row = report('locked60_cycle80_capacity'+suffix+'.json')['candidate']
        assert row['elf_sha256'] == eh
        assert row['emission_failures'] == row['code_cache_resets_during_census'] == 0
        assert row['peak_resident_native_bytes'] < row['code_cache_cap_bytes']
    log = report('locked60_cycle80_ram_logging.json')['candidate']
    assert log['elf_sha256'] == eh and log['gameplay_file_calls']['writes'] == log['gameplay_file_calls']['flushes'] == 0
    controls = report('locked60_controls.json');binding = report('locked60_controls_binding.json')
    assert controls['button_states_tested'] == 524288 and controls['disconnect_reconnect_cycles'] == 8
    assert binding['candidate_elf_sha256'] == eh
    assert binding['report_sha256'] == sha((ROOT/'validation/locked60_controls.json').read_bytes())
    for name, value in binding['tracked_source_sha256'].items():
        assert sha((ROOT/name).read_bytes()) == value
    install = report('release080_install_r28.json')
    assert install['current_switch_nro_sha256'] == nh and install['legacy_switch_nro_sha256'] == R28_NRO
    full = report('locked60_full_installer.json')
    assert full['exe_sha256'] == xh and full['asset_files_checked'] == 453
    assert full['updates_preserve_saves_settings_other_files'] and full['source_files_unchanged']
    for name, value in full['tracked_source_sha256'].items():
        assert sha((ROOT/name).read_bytes()) == value
    smoke = report('locked60_exe_smoke.json');assert smoke['exe_sha256'] == xh
    rebuilt = report('locked60_source_rebuild.json')
    assert rebuilt['candidate_nro_sha256'] == nh and rebuilt['runtime_program_identical_except_gnu_build_id']
    assert rebuilt['exported_source_zip_sha256'] == sha(a.source_zip.read_bytes())
    assert rebuilt['all_73_translation_units_rebuilt']
    for name, value in rebuilt['build_input_sha256'].items():
        assert sha((ROOT/name).read_bytes()) == value
    with zipfile.ZipFile(a.source_zip) as archive:
        assert archive.testzip() is None
        assert set(archive.namelist()) == set(files)|{'SHA256SUMS.txt'}
        assert all(archive.read(name) == data for name, data in files.items())
    preserved = json.loads((a.preserved/'SHA256.json').read_text())
    for name, row in preserved.items():
        data = (a.preserved/name).read_bytes();assert len(data) == row['bytes'] and sha(data) == row['sha256']
    assert sha((a.preserved/'r28-tested.nro').read_bytes()) == R28_NRO
    a.out.mkdir(parents=True)
    shutil.copy2(a.source_zip, a.out/'WOTW-NX-v0.80.0-source.zip')
    (a.out/'WOTW-NX-v0.80.0.nro').write_bytes(nro)
    (a.out/'Setup-WOTW.exe').write_bytes(exe)
    docs = {name: ROOT/name for name in ['INSTALL.md', 'RELEASE_NOTES.md', 'README.md', 'BUILDING.md', 'CONTROLS.md', 'SUPPORTED_FILES.md']}
    docs['VERIFICATION.md'] = ROOT/'docs/RELEASE080_VERIFICATION.md'
    for name in ['LOCKED60_REPRODUCE.md', 'LOCKED60_FINDINGS_AND_TESTS.md']:
        docs['docs/'+name] = ROOT/'docs'/name
    for name, path in docs.items():
        (a.out/name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, a.out/name)
    runtime_files = {'WOTW-NX-v0.80.0.nro': nro,
                     'reference/wotw.ini': (ROOT/'wotw.ini').read_bytes()}
    runtime_files.update({name: path.read_bytes() for name, path in docs.items()})
    write_zip(a.out/'WOTW-NX-v0.80.0-runtime.zip', runtime_files)
    write_zip(a.out/'WOTW-NX-r28-rollback.zip', {
        'wotw_switch_full_r16.nro': (a.preserved/'r28-tested.nro').read_bytes(),
        'r28-source-public.zip': (a.preserved/'r28-source-public.zip').read_bytes(),
        'README.txt': ('Exact user-tested r28 Switch-layout rollback. Remove the v0.80.0 NRO and copy this NRO into the same game folder. Preserve assets/settings/saves.\n'
                       'Use the current mapping tool for PS2 layout.\nSHA256 '+R28_NRO+'\n').encode()})
    destination = a.out/'validation';destination.mkdir()
    for path in sorted((ROOT/'validation').glob('*.json')):
        shutil.copy2(path, destination/path.name)
    shutil.copy2(ROOT/'validation/release080_runtime_changes.diff', destination/'release080_runtime_changes.diff')
    manifest = {'packaged': True, 'version': '0.80.0',
                'gameplay_implementation': 'r28 unchanged except startup identification',
                'r28_user_reported_hardware_playtesting': True,
                'v080_rebuild_hardware_tested': False, 'locked60_guarantee': False,
                'nro_sha256': nh, 'elf_sha256': eh, 'setup_sha256': xh,
                'source_zip_sha256': sha(a.source_zip.read_bytes()), 'rollback_r28_sha256': R28_NRO,
                'production_suites': 24, 'targeted_suites': 23,
                'retail_executable_assets_or_private_source_bundled': False,
                'files_sha256': {path.relative_to(a.out).as_posix(): sha(path.read_bytes())
                                 for path in sorted(a.out.rglob('*')) if path.is_file()}}
    assert len(list(a.out.glob('*.zip'))) == 3 and len(list(a.out.glob('*.exe'))) == 1
    (a.out/'PACKAGE_CHECKS.json').write_text(json.dumps(manifest, indent=2)+'\n')
    (a.out/'SHA256SUMS.txt').write_text(''.join(value+'  '+name+'\n' for name, value in manifest['files_sha256'].items()))
    print(json.dumps({key: value for key, value in manifest.items() if key != 'files_sha256'}))


if __name__ == '__main__':
    main()
