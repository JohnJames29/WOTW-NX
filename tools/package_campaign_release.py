"""Export campaign source, or package ONE candidate only after bound validation."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
from package_restoration_release import write_zip
from package_r25_release import verify_elf

ROOT = Path(__file__).resolve().parents[1]
BASELINE_ELF = '84b0a060daee2bb3a8b6f2382fee256c5f3d1b862b78757e3a081684f2ca872f'
ROLLBACK = {'r25': '34e226a87ba7470eefb7328074540f3de3682b01cf0479891b916a1d20209244',
            'r26': 'e37156e3ff9f2f99120af6ab5b1299ff550ab9589dcdcc08ce10ff93ec854217'}
CPU = {'selftest', 'jit', 'mixed', 'sse', 'memory', 'integer', 'fault', 'load',
       'stack', 'word', 'variable_shift', 'fp_edge', 'fp_retail', 'fp_bridge',
       'fp_status', 'fp_range', 'fp_context', 'fucompp', 'fp_workload', 'fp_counter',
       'fp_dense', 'retail_kernels', 'block_profile', 'audio'}
OTHER = ['campaign_geometry_replay', 'campaign_geometry_sanitizer',
         'campaign_vertex_reuse', 'campaign_skin_weight', 'campaign_rebase_sanitizer',
         'campaign_vertex_reuse_sanitizer', 'campaign_geometry_isolated_host',
         'campaign_block_sampler_sanitized', 'campaign_frame_ledger',
         'campaign_block_analysis', 'campaign_controls', 'campaign_ram_log',
         'campaign_source_audit', 'campaign_source_rebuild', 'campaign_evidence_tests']


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read(name):
    return json.loads((ROOT / 'validation' / (name + '.json')).read_text(encoding='utf-8-sig'))


def source_files():
    private = {'source/engine/native/generated_regions.inc', 'source/engine/native/manifest.json'}
    excluded = {'.git', 'dist', 'build', '__pycache__', '.wotw-originals', 'game', '_SAVES', 'validation'}
    forbidden = {'.exe', '.dll', '.o', '.elf', '.map', '.nacp', '.d', '.pyc', '.zip',
                 '.xbe', '.iso', '.xmf', '.xmh', '.xmb', '.xbk', '.xbh', '.xbd', '.xad', '.bin', '.log'}
    files = {}
    for f in sorted(ROOT.rglob('*')):
        if not f.is_file():
            continue
        rel = f.relative_to(ROOT)
        if any(x in excluded for x in rel.parts) or rel.as_posix() in private:
            continue
        assert f.suffix.lower() not in forbidden, rel
        if f.suffix.lower() == '.nro':
            assert rel.as_posix() == 'runtime/retained-runtime.nro'
        files['WOTW-NX/' + rel.as_posix()] = f.read_bytes()
    return files


def gates(runtime, elf):
    nh, eh = sha(runtime.read_bytes()), sha(elf.read_bytes())
    suite = read('campaign_final_cpu_suite')
    assert suite['passed'] and suite['candidate_elf_sha256'] == eh
    assert suite['baseline_elf_sha256'] == BASELINE_ELF
    assert {r['name'] for r in suite['tests']} == CPU
    names = ['campaign_final_cpu_suite'] + ['campaign_final_' + n for n in sorted(CPU)] + OTHER
    names += ['campaign_install_' + n for n in ['r20', 'r23', 'r24', 'r25', 'r26']]
    reports = {}
    for name in names:
        r = read(name)
        assert r['passed'], name
        if 'candidate_elf_sha256' in r:
            assert r['candidate_elf_sha256'] == eh, name
        if 'baseline_elf_sha256' in r:
            assert r['baseline_elf_sha256'] == BASELINE_ELF, name
        if name.startswith('campaign_final_') or name in ['campaign_controls', 'campaign_ram_log'] or name.startswith('campaign_install_'):
            assert (ROOT / 'validation' / (name + '.json')).stat().st_mtime >= runtime.stat().st_mtime, name
        reports[name] = r
    for row in suite['tests']:
        assert row['passed'] and row['exit_code'] == 0
    assert reports['campaign_final_selftest']['cases'] == 91168
    assert reports['campaign_final_jit']['total_cases'] == 28236
    for name, count in [('integer', 37424), ('sse', 2324), ('memory', 1634), ('fault', 21),
                        ('load', 6967), ('stack', 633), ('word', 39608), ('variable_shift', 63638),
                        ('fp_edge', 1508), ('fp_bridge', 2048), ('fp_status', 2218),
                        ('fp_range', 1656), ('fp_context', 540), ('fp_retail', 990),
                        ('fucompp', 343), ('retail_kernels', 504), ('block_profile', 294)]:
        assert reports['campaign_final_' + name]['cases'] == count, name
    assert reports['campaign_final_audio']['pcm_samples_compared'] == 98304
    assert reports['campaign_controls']['button_states_tested'] == 524288
    assert reports['campaign_controls']['disconnect_reconnect_cycles'] == 8
    geometry = reports['campaign_geometry_replay']
    assert geometry['mesh_parts'] == 9385 and geometry['differential_checks'] == 234806
    assert geometry['reference_vertex_comparisons'] == 178439760
    assert geometry['arm64_differential']['passed'] and len(geometry['arm64_differential']['cases']) == 63
    audit = reports['campaign_source_audit']
    assert audit['all_replayed_renderer_functions_match_final_source']
    assert audit['main_outside_two_renderer_functions_include_and_banner_unchanged']
    for rel, digest in audit['source_sha256'].items():
        assert sha((ROOT / 'source' / rel).read_bytes()) == digest, ('changed runtime', rel)
    assert geometry['candidate_main_sha256'] == audit['source_sha256']['main.cpp']
    for name in ['campaign_geometry_replay', 'campaign_geometry_sanitizer', 'campaign_rebase_sanitizer']:
        r = reports[name]
        for rel, digest in r['tracked_inputs'].items():
            assert sha((ROOT / 'source/runtime/platform' / rel).read_bytes()) == digest, rel
        if 'sanitizer_diagnostics' in r:
            assert r['sanitizer_diagnostics'] == 0
    assert reports['campaign_geometry_sanitizer']['source_sha256'] == audit['replayed_geometry_source_sha256']
    assert reports['campaign_vertex_reuse']['candidate_header_sha256'] == geometry['tracked_inputs']['vertex_reuse.h']
    assert reports['campaign_skin_weight']['header_sha256'] == geometry['tracked_inputs']['skin_weights.h']
    assert reports['campaign_vertex_reuse_sanitizer']['sanitizer_diagnostics'] == 0
    assert reports['campaign_vertex_reuse_sanitizer']['candidate_header_sha256'] == geometry['tracked_inputs']['vertex_reuse.h']
    assert reports['campaign_geometry_isolated_host']['source_sha256'] == audit['replayed_geometry_source_sha256']
    for name in ['campaign_block_sampler_sanitized', 'campaign_frame_ledger']:
        for rel, digest in reports[name]['tracked_source_sha256'].items():
            assert sha((ROOT / rel).read_bytes()) == digest, (name, rel)
    ram = reports['campaign_ram_log']
    for key, expected in [('restored_candidate', eh), ('r26_baseline', BASELINE_ELF)]:
        r = ram[key]
        assert r['elf_sha256'] == expected and r['first_swap_ram_logging_active']
        assert r['gameplay_file_calls']['writes'] == r['gameplay_file_calls']['flushes'] == 0
        assert r['finish_flush_checked']
    for version in ['r20', 'r23', 'r24', 'r25', 'r26']:
        assert reports['campaign_install_' + version]['current_switch_nro_sha256'] == nh
    for name in ['campaign_capacity_off', 'campaign_capacity_on']:
        r = read(name)
        assert r['completed'] and r['candidate']['elf_sha256'] == eh
        assert r['baseline']['elf_sha256'] == BASELINE_ELF
        for label in ['baseline', 'candidate']:
            c = r[label]
            assert c['emission_failures'] == c['code_cache_resets_during_census'] == 0
            assert c['peak_resident_native_bytes'] < c['code_cache_cap_bytes']
            assert c['largest_block_image_words'] < 8192
        assert r['candidate']['profile_enabled'] == name.endswith('_on')
        reports[name] = r
    rebuild = reports['campaign_source_rebuild']
    assert rebuild['candidate_nro_sha256'] == nh and rebuild['all_73_translation_units_rebuilt']
    assert rebuild['runtime_program_identical_except_gnu_build_id']
    for rel, digest in rebuild['build_input_sha256'].items():
        assert sha((ROOT / rel).read_bytes()) == digest, ('build input changed', rel)
    build = read('campaign_build')
    assert build['nro_sha256'] == nh and build['translation_units'] == 73 and build['version'] == '0.77.0-rc1'
    return reports


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--mode', choices=['source', 'release'], required=True)
    p.add_argument('--out', type=Path, required=True)
    for n in ['runtime', 'elf', 'r25-preserved', 'r26-preserved', 'source-zip']:
        p.add_argument('--' + n, type=Path)
    a = p.parse_args()
    assert not a.out.exists(), 'Use a fresh destination; preserve previous packages'
    files = source_files()
    if a.mode == 'source':
        write_zip(a.out, files)
        print(json.dumps({'source_files': len(files), 'sha256': sha(a.out.read_bytes())}))
        return
    assert a.runtime and a.elf and a.r25_preserved and a.r26_preserved and a.source_zip
    assert not a.out.with_suffix('.zip').exists(), 'Preserve previous release archives'
    reports = gates(a.runtime, a.elf)
    nro, elf = a.runtime.read_bytes(), a.elf.read_bytes()
    assert nro == (ROOT / 'runtime/retained-runtime.nro').read_bytes()
    sections = verify_elf(nro, elf)
    # The delivered ZIP is the exact archive used for the independent rebuild.
    assert sha(a.source_zip.read_bytes()) == reports['campaign_source_rebuild']['exported_source_zip_sha256']
    import zipfile
    with zipfile.ZipFile(a.source_zip) as z:
        assert z.testzip() is None
        assert set(z.namelist()) == set(files) | {'SHA256SUMS.txt'}
        for name, data in files.items():
            assert z.read(name) == data, ('source changed after clean export', name)
    preserved = {}
    for version, folder in [('r25', a.r25_preserved), ('r26', a.r26_preserved)]:
        manifest = json.loads((folder / 'SHA256.json').read_text(encoding='utf-8-sig'))
        for name, r in manifest.items():
            data = (folder / name).read_bytes()
            assert len(data) == r['bytes'] and sha(data) == r['sha256'], name
        assert manifest[version + '-tested.nro']['sha256'] == ROLLBACK[version]
        preserved[version] = manifest
    a.out.mkdir(parents=True)
    (a.out / 'wotw_switch_full_r16.nro').write_bytes(nro)
    shutil.copyfile(a.source_zip, a.out / 'WOTW-NX-campaign-source.zip')
    for name in ['INSTALL.md', 'RELEASE_NOTES.md', 'wotw.ini']:
        shutil.copyfile(ROOT / name, a.out / name)
    for name in ['CAMPAIGN_FINDINGS_AND_TESTS.md', 'CAMPAIGN_ENGINEERING_JOURNAL.md']:
        shutil.copyfile(ROOT / 'docs' / name, a.out / name)
    for version, folder in [('r25', a.r25_preserved), ('r26', a.r26_preserved)]:
        write_zip(a.out / ('rollback-' + version + '.zip'), {
            'wotw_switch_full_r16.nro': (folder / (version + '-tested.nro')).read_bytes(),
            'README.txt': ('Exact previously hardware-tested ' + version + ' rollback.\n'
                           'Replace only your launched NRO; retain assets, settings and saves.\n'
                           'For PS2 layout, use the current checked prepare_game.py after copying.\n'
                           'SHA-256 ' + ROLLBACK[version] + '\n').encode()})
    destination = a.out / 'validation'
    destination.mkdir()
    allowed = set(reports) | {'campaign_build', 'campaign_input_offset_review', 'campaign_r26_hardware'}
    for name in sorted(allowed):
        shutil.copyfile(ROOT / 'validation' / (name + '.json'), destination / (name + '.json'))
    for name in ['campaign_r26_all_windows.csv', 'campaign_runtime_changes.diff']:
        shutil.copyfile(ROOT / 'validation' / name, destination / name)
    (destination / 'campaign_preserved_baselines.json').write_text(json.dumps({'passed': True, 'files': preserved}, indent=2) + '\n', encoding='utf-8')
    summary = {'packaged': True, 'candidate': 'r27 / 0.77.0-rc1', 'one_recommended_test_candidate': True,
               'nro_sha256': sha(nro), 'nro_bytes': len(nro), 'elf_sha256': sha(elf),
               'elf_sections_match_shipped_nro': sections, 'source_zip_sha256': sha(a.source_zip.read_bytes()),
               'validation_reports': sorted(reports), 'rollback_nro_sha256': ROLLBACK,
               'retail_game_assets_bundled': False, 'switch_fps_improvement_verified': False,
               'complete_gameplay_or_hardware_stability_verified': False,
               'next_step': 'One matched unprofiled comparison and one short consolidated hot-block profile; see INSTALL.md',
               'validation_sha256': {f.name: sha(f.read_bytes()) for f in sorted(destination.iterdir())}}
    (a.out / 'PACKAGE_CHECKS.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')
    write_zip(a.out.with_suffix('.zip'), {f.relative_to(a.out).as_posix(): f.read_bytes() for f in a.out.rglob('*') if f.is_file()})
    print(json.dumps({k: v for k, v in summary.items() if k not in ['validation_sha256', 'validation_reports']}))


if __name__ == '__main__':
    main()
