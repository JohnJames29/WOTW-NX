"""Export public source or package the gated r26 candidate with exact r25 rollback."""
import argparse
import hashlib
import json
import shutil
from pathlib import Path
from package_restoration_release import write_zip
from package_r25_release import verify_elf

ROOT = Path(__file__).resolve().parents[1]
GATES = [
    'polish_audio_arm64_tests', 'polish_controls_tests', 'polish_fault_tests',
    'polish_fp_bridge_tests', 'polish_fp_counter_tests', 'polish_fp_edge_tests',
    'polish_fp_emitter_limits', 'polish_fp_retail_math_tests', 'polish_fp_status_tests',
    'polish_fp_workloads', 'polish_frame_ledger_tests', 'polish_fucompp_tests',
    'polish_geometry_replay', 'polish_geometry_sanitizer',
    'polish_index_packet_sanitizer', 'polish_index_packet_tests',
    'polish_install_r20_tests', 'polish_install_r23_tests', 'polish_install_r24_tests',
    'polish_install_r25_tests', 'polish_integer_tests', 'polish_jit_selftest',
    'polish_jit_tests', 'polish_memory_tests', 'polish_mixed_tests',
    'polish_pushbuffer_tests', 'polish_ram_log_tests', 'polish_source_audit',
    'polish_source_rebuild', 'polish_sse_isolated_tests', 'polish_sse_tests',
    'polish_texture_memo_sanitizer', 'polish_texture_memo_tests',
]
BASELINE_NRO = '34e226a87ba7470eefb7328074540f3de3682b01cf0479891b916a1d20209244'
BASELINE_ELF = '50e0128601b720d5ba050cb03003559ed1258e4fe0f89ecfec2e746d61985f2e'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read_report(name):
    return json.loads((ROOT / 'validation' / (name + '.json')).read_text(encoding='utf-8-sig'))


def source_files():
    private = {'source/engine/native/generated_regions.inc', 'source/engine/native/manifest.json'}
    excluded = {'.git', 'dist', 'build', '__pycache__', '.wotw-originals', 'game', '_SAVES'}
    forbidden = {'.exe', '.dll', '.o', '.elf', '.map', '.nacp', '.d', '.pyc', '.zip',
                 '.xbe', '.iso', '.xmf', '.xmh', '.xmb', '.xbk', '.xbh', '.xbd', '.xad', '.bin'}
    files = {}
    for f in sorted(ROOT.rglob('*')):
        if not f.is_file():
            continue
        rel = f.relative_to(ROOT)
        if any(x in excluded for x in rel.parts) or rel.as_posix() in private:
            continue
        if rel.parts[0] == 'validation' and not (len(rel.parts) == 2 and rel.name.startswith('polish_')):
            continue
        assert f.suffix.lower() not in forbidden, rel
        if f.suffix.lower() == '.nro':
            assert rel.as_posix() == 'runtime/retained-runtime.nro'
        files['WOTW-NX/' + rel.as_posix()] = f.read_bytes()
    return files


def check_reports(nro, elf, runtime_path):
    nh, eh = sha(nro), sha(elf)
    reports = {}
    for name in GATES:
        r = read_report(name)
        assert r['passed'], name
        if 'candidate_elf_sha256' in r:
            assert r['candidate_elf_sha256'] == eh, name
        if 'baseline_elf_sha256' in r:
            assert r['baseline_elf_sha256'] == BASELINE_ELF, name
        reports[name] = r
    assert reports['polish_jit_selftest']['cases'] == 91168
    assert reports['polish_jit_tests']['total_cases'] == 28236
    for name, count in [('polish_integer_tests', 37424), ('polish_sse_tests', 2324),
                        ('polish_memory_tests', 1634), ('polish_fault_tests', 21),
                        ('polish_fp_bridge_tests', 2048), ('polish_fp_status_tests', 2218),
                        ('polish_sse_isolated_tests', 9475)]:
        assert reports[name]['cases'] == count, name
    assert reports['polish_controls_tests']['button_states_tested'] == 524288
    assert reports['polish_geometry_replay']['mesh_parts'] == 9385
    assert reports['polish_geometry_replay']['differential_checks'] == 234806
    assert reports['polish_audio_arm64_tests']['pcm_samples_compared'] == 98304
    audit = reports['polish_source_audit']
    assert audit['all_replayed_renderer_functions_match_final_source']
    assert audit['main_outside_two_renderer_functions_includes_and_banner_unchanged']
    for rel, digest in audit['source_sha256'].items():
        assert sha((ROOT / 'source' / rel).read_bytes()) == digest, ('runtime changed', rel)
    geometry = reports['polish_geometry_replay']
    assert audit['replayed_geometry_source_sha256'] == geometry['generated_replay_source_sha256']
    assert reports['polish_geometry_sanitizer']['source_sha256'] == geometry['generated_replay_source_sha256']
    for name in ['polish_geometry_sanitizer', 'polish_index_packet_sanitizer',
                 'polish_texture_memo_sanitizer']:
        r = reports[name]
        assert r['sanitizer_diagnostics'] == 0
        for filename, digest in r['tracked_inputs'].items():
            assert sha((ROOT / 'source/runtime/platform' / filename).read_bytes()) == digest
    rebuild = reports['polish_source_rebuild']
    assert rebuild['candidate_nro_sha256'] == nh
    assert rebuild['all_73_translation_units_rebuilt']
    assert rebuild['runtime_program_identical_except_gnu_build_id']
    for rel, digest in rebuild['build_input_sha256'].items():
        assert sha((ROOT / rel).read_bytes()) == digest, ('build input changed', rel)
    ram = reports['polish_ram_log_tests']
    for key, expected in [('restored_candidate', eh), ('r25_baseline', BASELINE_ELF)]:
        r = ram[key]
        assert r['elf_sha256'] == expected and r['first_swap_ram_logging_active']
        assert r['gameplay_file_calls']['writes'] == r['gameplay_file_calls']['flushes'] == 0
        assert r['finish_flush_checked']
    for version in ['r20', 'r23', 'r24', 'r25']:
        assert reports[f'polish_install_{version}_tests']['current_switch_nro_sha256'] == nh
    cap = read_report('polish_capacity_tests')
    assert cap['completed'] and cap['candidate']['elf_sha256'] == eh
    assert cap['baseline']['elf_sha256'] == BASELINE_ELF
    for which in ['baseline', 'candidate']:
        r = cap[which]
        assert r['emission_failures'] == r['code_cache_resets_during_census'] == 0
        assert r['peak_resident_native_bytes'] < r['code_cache_cap_bytes']
        assert r['largest_block_image_words'] < 8192
    build = read_report('polish_build')
    assert build['nro_sha256'] == nh and build['translation_units'] == 73
    assert build['version'] == '0.76.0-rc1'
    # Executed-runtime reports must have been rerun after the final linked build.
    for name in GATES:
        if 'candidate_elf_sha256' in reports[name] or name in ['polish_controls_tests', 'polish_ram_log_tests']:
            assert (ROOT / 'validation' / (name + '.json')).stat().st_mtime >= runtime_path.stat().st_mtime, name
    return reports


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--mode', choices=['source', 'release'], default='release')
    p.add_argument('--out', type=Path, required=True)
    for name in ['runtime', 'elf', 'preserved']:
        p.add_argument('--' + name, type=Path)
    a = p.parse_args()
    if a.mode == 'source':
        assert not a.out.exists(), 'Preserve existing exports'
        files = source_files()
        write_zip(a.out, files)
        print(json.dumps({'source_files': len(files), 'zip_sha256': sha(a.out.read_bytes())}))
        return
    assert a.runtime and a.elf and a.preserved
    nro, elf = a.runtime.read_bytes(), a.elf.read_bytes()
    assert nro == (ROOT / 'runtime/retained-runtime.nro').read_bytes()
    reports = check_reports(nro, elf, a.runtime)
    preserved = json.loads((a.preserved / 'SHA256.json').read_text(encoding='utf-8-sig'))
    for filename, r in preserved.items():
        data = (a.preserved / filename).read_bytes()
        assert len(data) == r['bytes'] and sha(data) == r['sha256'], filename
    assert preserved['r25-tested.nro']['sha256'] == BASELINE_NRO
    assert preserved['r25-tested.elf']['sha256'] == BASELINE_ELF
    (ROOT / 'validation/polish_preserved_baseline.json').write_text(
        json.dumps({'passed': True, 'read_only_checkpoint_verified': True, 'files': preserved}, indent=2) + '\n')
    verified = verify_elf(nro, elf)
    assert not a.out.with_suffix('.zip').exists(), 'Preserve existing release ZIP'
    a.out.mkdir(parents=True, exist_ok=True)
    assert not any(a.out.iterdir()), 'Use an empty output folder'
    (a.out / 'wotw_switch_full_r16.nro').write_bytes(nro)
    for filename in ['wotw.ini', 'INSTALL.md', 'RELEASE_NOTES.md']:
        shutil.copyfile(ROOT / filename, a.out / filename)
    shutil.copyfile(ROOT / 'docs/R26_FINDINGS_AND_TESTS.md', a.out / 'R26_FINDINGS_AND_TESTS.md')
    rollback = {
        'wotw_switch_full_r16.nro': (a.preserved / 'r25-tested.nro').read_bytes(),
        'README_ROLLBACK.txt': (
            'Exact hardware-tested r25 / 0.75.0-rc1 rollback, not an experimental build.\n'
            'Copy only the NRO over your launched NRO, preserving its filename.\n'
            'Retain your existing assets, saves and settings. For PlayStation layout,\n'
            'use the current checked prepare_game.py --style ps2 afterwards.\n'
            'See the outer INSTALL.md.\nSHA-256 ' + BASELINE_NRO + '\n').encode(),
    }
    write_zip(a.out / 'rollback-r25.zip', rollback)
    (a.out / 'validation').mkdir()
    for f in sorted((ROOT / 'validation').glob('polish_*')):
        if f.is_file():
            shutil.copyfile(f, a.out / 'validation' / f.name)
    source = source_files()
    write_zip(a.out / 'WOTW-NX-r26-source.zip', source)
    summary = {
        'packaged': True, 'candidate': 'r26 / 0.76.0-rc1', 'one_recommended_candidate': True,
        'nro_sha256': sha(nro), 'nro_bytes': len(nro), 'elf_sha256': sha(elf),
        'elf_sections_match_shipped_nro': verified, 'correctness_gates_passed': GATES,
        'static_code_capacity_gate_passed': True, 'clean_exported_source_rebuild_passed': True,
        'hardware_tested_r25_preserved_and_rollback_bundled': True,
        'rollback_nro_sha256': BASELINE_NRO, 'switch_fps_improvement_verified': False,
        'gpu_bottleneck_established': False, 'retail_game_assets_bundled': False,
        'source_files': len(source),
        'validation_sha256': {f.name: sha(f.read_bytes()) for f in sorted((a.out / 'validation').iterdir())},
    }
    (a.out / 'PACKAGE_CHECKS.json').write_text(json.dumps(summary, indent=2) + '\n')
    (a.out / 'README.txt').write_text(
        'WOTW-NX r26 / 0.76.0-rc1: ONE consolidated final-polish candidate\n\n'
        'CPU/JIT, static geometry and within-callback texture work are reduced in\n'
        'the included development comparisons. Correctness, sanitizer, input,\n'
        'audio, logger, installer and clean public-source rebuild checks pass.\n'
        'Read R26_FINDINGS_AND_TESTS.md for before/after evidence and limits.\n\n'
        'Switch FPS improvement, 60 FPS, visual/audio correctness and extended\n'
        'match stability remain UNVERIFIED for this candidate. r25 is the exact\n'
        'hardware-tested rollback in rollback-r25.zip.\n\n'
        'Replace only your launched NRO; keep game assets, saves and settings.\n'
        'INSTALL.md contains the one consolidated physical comparison.\n'
        'Source ZIP includes homebrew/installer/conversion source and rebuild\n'
        'instructions. Private code is regenerated from your owned XBE. No game\n'
        'assets, Xbox executable or replacement Windows setup EXE is included.\n', encoding='utf-8')
    files = {f.relative_to(a.out).as_posix(): f.read_bytes() for f in a.out.rglob('*') if f.is_file()}
    (a.out / 'SHA256SUMS.txt').write_text(''.join(sha(b) + '  ' + n + '\n' for n, b in sorted(files.items())))
    files['SHA256SUMS.txt'] = (a.out / 'SHA256SUMS.txt').read_bytes()
    assert len(list(a.out.rglob('*.nro'))) == 1
    write_zip(a.out.with_suffix('.zip'), {a.out.name + '/' + n: b for n, b in files.items()})
    print(json.dumps({k: v for k, v in summary.items() if k != 'validation_sha256'}, indent=2))
    print('Release ZIP SHA256', sha(a.out.with_suffix('.zip').read_bytes()))


if __name__ == '__main__':
    main()
