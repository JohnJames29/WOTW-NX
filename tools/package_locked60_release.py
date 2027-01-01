"""Export public source or gate one consolidated hardware-evaluation package."""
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
R27_NRO = 'aca54b5fc1a346af5508f7e9d3a75660b323d24275807cfdf992270216328a90'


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
    assert b'r28 performance campaign 0.78.0-rc1' in nro
    assert verify_elf(nro, elf) == ['.text', '.rodata', '.data']
    core = report('campaign_final_cpu_suite.json');ext = report('locked60_extensions.json')
    for suite, count in [(core, 24), (ext, 23)]:
        assert len(suite['tests']) == count and all(row['passed'] for row in suite['tests'])
        assert suite['candidate_elf_sha256'] == eh and suite['baseline_elf_sha256'] == R27_ELF
        for name, value in suite['harness_sha256'].items():
            assert sha((ROOT/'tests'/name).read_bytes()) == value, ('harness drift', name)
    assert {row['name'] for row in core['tests']} == CPU
    audit = report('locked60_source_audit.json')
    assert audit['expected_startup_banner'] == 'r28 performance campaign 0.78.0-rc1'
    assert audit['main_changes_confined_to_histogram_prevalidated_index_max_and_expected_banner']
    for name, value in audit['runtime_sha256'].items():
        assert sha((ROOT/'source'/name).read_bytes()) == value
    geometry=report('locked60_geometry_components.json')
    assert geometry['renderer_function_sha256']==audit['unchanged_renderer_and_bound_replay']
    assert geometry['vertex_reuse_header_sha256']==sha((ROOT/'source/runtime/platform/vertex_reuse.h').read_bytes())
    assert geometry['mesh_parts']==9385 and geometry['differential_checks']==234806
    for name,value in geometry['report_sha256'].items():
        assert sha((ROOT/'validation'/name).read_bytes())==value
    for suffix in ['', '_profile']:
        row = report('locked60_cycle28_capacity'+suffix+'.json')['candidate']
        assert row['elf_sha256'] == eh
        assert row['emission_failures'] == row['code_cache_resets_during_census'] == 0
        assert row['peak_resident_native_bytes'] < row['code_cache_cap_bytes']
    log = report('locked60_cycle28_ram_logging.json')['candidate']
    assert log['elf_sha256'] == eh and log['gameplay_file_calls']['writes'] == log['gameplay_file_calls']['flushes'] == 0
    controls = report('locked60_controls.json');binding = report('locked60_controls_binding.json')
    assert controls['button_states_tested'] == 524288 and controls['disconnect_reconnect_cycles'] == 8
    assert binding['candidate_elf_sha256'] == eh
    assert binding['report_sha256'] == sha((ROOT/'validation/locked60_controls.json').read_bytes())
    for name, value in binding['tracked_source_sha256'].items():
        assert sha((ROOT/name).read_bytes()) == value
    install = report('locked60_install_r27.json')
    assert install['current_switch_nro_sha256'] == nh and install['legacy_switch_nro_sha256'] == R27_NRO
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
    assert sha((a.preserved/'r27-tested.nro').read_bytes()) == R27_NRO
    a.out.mkdir(parents=True)
    shutil.copy2(a.source_zip, a.out/'WOTW-NX-r28-source.zip')
    (a.out/'wotw_switch_full_r16.nro').write_bytes(nro)
    (a.out/'Setup-WOTW-Locked60-r28.exe').write_bytes(exe)
    docs = {'INSTALL.md': ROOT/'INSTALL.md',
            'LOCKED60_HARDWARE_EVALUATION.md': ROOT/'docs/LOCKED60_HARDWARE_EVALUATION.md',
            'LOCKED60_FINDINGS_AND_TESTS.md': ROOT/'docs/LOCKED60_FINDINGS_AND_TESTS.md',
            'ENGINEERING_JOURNAL.md': ROOT/'docs/LOCKED60_ENGINEERING_JOURNAL.md'}
    for name, path in docs.items():
        shutil.copy2(path, a.out/name)
    readme = ('r28 /0.78.0-rc1: ONE recommended hardware-evaluation candidate.\n'
              'Switch FPS/JIT time,6ms and locked60 remain unverified.\n'
              'Existing installation: copy only the NRO over your launched NRO; retain game files, settings and saves.\n'
              'New installation: use the included Windows EXE with your own Xbox files.\n'
              'See INSTALL.md and LOCKED60_HARDWARE_EVALUATION.md.\n'
              'Exactly three ZIPs: runtime package, complete public source, exact r27 rollback.\n')
    (a.out/'README.txt').write_text(readme)
    runtime_files = {'wotw_switch_full_r16.nro': nro, 'README.txt': readme.encode(),
                     'reference/wotw.ini': (ROOT/'wotw.ini').read_bytes()}
    runtime_files.update({name: path.read_bytes() for name, path in docs.items() if name != 'ENGINEERING_JOURNAL.md'})
    write_zip(a.out/'WOTW-NX-r28-runtime.zip', runtime_files)
    write_zip(a.out/'WOTW-NX-r27-rollback.zip', {
        'wotw_switch_full_r16.nro': (a.preserved/'r27-tested.nro').read_bytes(),
        'r27-source-public.zip': (a.preserved/'r27-source-public.zip').read_bytes(),
        'README.txt': ('Exact hardware-tested r27 Switch-layout rollback. Copy only its NRO; preserve assets/settings/saves.\n'
                       'Use the current mapping tool for PS2 layout.\nSHA256 '+R27_NRO+'\n').encode()})
    destination = a.out/'validation';destination.mkdir()
    for path in sorted((ROOT/'validation').glob('*.json')):
        shutil.copy2(path, destination/path.name)
    manifest = {'packaged': True, 'one_recommended_hardware_candidate': True,
                'version': 'r28 /0.78.0-rc1', 'campaign_complete': False,
                'primary_jit_target_ms': 6, 'fallback_selected': False,
                'candidate_switch_performance_measured': False,
                'stable60_or_complete_gameplay_verified': False,
                'nro_sha256': nh, 'elf_sha256': eh, 'setup_sha256': xh,
                'source_zip_sha256': sha(a.source_zip.read_bytes()), 'rollback_r27_sha256': R27_NRO,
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
