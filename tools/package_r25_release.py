"""Export homebrew source or package one fully gated consolidated r25 candidate."""
import argparse,hashlib,json,shutil,struct
from pathlib import Path
from package_restoration_release import write_zip
ROOT=Path(__file__).resolve().parents[1]
GATES=['maximum_jit_selftest','maximum_jit_tests','maximum_jit_sse_tests','maximum_jit_mixed_tests',
    'maximum_fp_edge_tests','maximum_fp_retail_math_tests','maximum_fp_fucompp_tests',
    'maximum_fp_workloads','maximum_fp_emitter_limits','maximum_fp_counter_tests',
    'maximum_audio_tests','maximum_audio_arm64_tests','maximum_asset_tests','maximum_asset_sanitizer',
    'maximum_geometry_replay','maximum_geometry_indices','maximum_geometry_sanitizer',
    'maximum_controls_tests','maximum_ram_log_tests','maximum_frame_ledger_tests',
    'maximum_install_r20_tests','maximum_install_r23_tests','maximum_install_r24_tests',
    'maximum_source_audit','maximum_source_rebuild']

def sha(b):return hashlib.sha256(b).hexdigest()

def source_files():
    source={};private={'source/engine/native/generated_regions.inc','source/engine/native/manifest.json'}
    excluded={'.git','dist','build','__pycache__','.wotw-originals','game','_SAVES'}
    forbidden={'.exe','.dll','.o','.elf','.map','.nacp','.d','.pyc','.zip','.xbe','.iso','.xmf','.xmh','.xmb','.xbk','.xbh','.xbd','.xad','.bin'}
    for f in sorted(ROOT.rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(ROOT)
        if any(x in excluded for x in rel.parts) or rel.as_posix() in private:continue
        if rel.parts[0]=='validation' and not (len(rel.parts)==2 and rel.name.startswith('maximum_')):continue
        assert f.suffix.lower() not in forbidden,rel
        if f.suffix.lower()=='.nro':assert rel.as_posix()=='runtime/retained-runtime.nro'
        source['WOTW-NX/'+rel.as_posix()]=f.read_bytes()
    return source

def verify_elf(nro,elf):
    shoff=struct.unpack_from('<Q',elf,40)[0];shsz,shn,shstr=struct.unpack_from('<HHH',elf,58)
    sections=[struct.unpack_from('<IIQQQQIIQQ',elf,shoff+i*shsz) for i in range(shn)]
    s=sections[shstr];strings=elf[s[4]:s[4]+s[5]];verified=[]
    for s in sections:
        name=strings[s[0]:].split(b'\0')[0].decode()
        if name in ('.text','.rodata','.data'):
            skip=max(0,128-s[3]) if name=='.text' else 0
            assert elf[s[4]+skip:s[4]+s[5]]==nro[s[3]+skip:s[3]+s[5]],name
            verified.append(name)
    assert len(verified)==3
    return verified

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--mode',choices=['source','release'],default='release')
    p.add_argument('--out',type=Path,required=True)
    for name in ('runtime','elf','preserved'):p.add_argument('--'+name,type=Path)
    a=p.parse_args()
    if a.mode=='source':
        assert not a.out.exists(),'Preserve existing exports'
        files=source_files();write_zip(a.out,files)
        print(json.dumps({'source_files':len(files),'zip_sha256':sha(a.out.read_bytes())}));return
    assert a.runtime and a.elf and a.preserved
    nro=a.runtime.read_bytes();elf=a.elf.read_bytes();nh=sha(nro);eh=sha(elf)
    assert nro==(ROOT/'runtime/retained-runtime.nro').read_bytes()
    reports={}
    for name in GATES:
        r=json.loads((ROOT/f'validation/{name}.json').read_text(encoding='utf-8-sig'))
        assert r['passed'],name
        if 'candidate_elf_sha256' in r:assert r['candidate_elf_sha256']==eh,name
        reports[name]=r
    assert reports['maximum_jit_selftest']['cases']==91168
    assert reports['maximum_jit_tests']['total_cases']==28236
    assert reports['maximum_jit_sse_tests']['cases']==9475
    assert reports['maximum_controls_tests']['button_states_tested']==524288
    assert reports['maximum_geometry_replay']['mesh_parts']>=4236
    assert reports['maximum_geometry_replay']['differential_checks']>=106069
    assert reports['maximum_asset_tests']['cases']==533289
    assert reports['maximum_audio_tests']['pcm_samples_compared']==12288000
    assert reports['maximum_geometry_sanitizer']['sanitizer_diagnostics']==0
    assert reports['maximum_asset_sanitizer']['sanitizer_diagnostics']==0
    assert reports['maximum_source_rebuild']['candidate_nro_sha256']==nh
    for rel,digest in reports['maximum_source_rebuild']['build_input_sha256'].items():
        assert sha((ROOT/rel).read_bytes())==digest,('build input changed',rel)
    for rel,digest in reports['maximum_source_audit']['source_sha256'].items():
        assert sha((ROOT/'source'/rel).read_bytes())==digest,('runtime changed',rel)
    geometry=reports['maximum_geometry_replay']
    assert geometry['candidate_main_sha256']==sha((ROOT/'source/main.cpp').read_bytes())
    assert geometry['baseline_and_candidate_use_their_respective_vertex_reuse_headers']
    assert reports['maximum_geometry_sanitizer']['source_sha256']==geometry['generated_replay_source_sha256']
    assert reports['maximum_asset_sanitizer']['tracked_inputs']['asset_read_cache.h']==sha((ROOT/'source/runtime/platform/asset_read_cache.h').read_bytes())
    ram=reports['maximum_ram_log_tests']['restored_candidate']
    assert ram['elf_sha256']==eh and ram['first_swap_ram_logging_active']
    assert ram['gameplay_file_calls']['writes']==0 and ram['gameplay_file_calls']['flushes']==0
    for name in ['maximum_install_r20_tests','maximum_install_r23_tests','maximum_install_r24_tests']:
        assert reports[name]['current_switch_nro_sha256']==nh,name
    cap=json.loads((ROOT/'validation/maximum_jit_capacity_tests.json').read_text())
    assert cap['completed'] and cap['candidate']['elf_sha256']==eh
    assert cap['candidate']['emission_failures']==0 and cap['candidate']['code_cache_resets_during_census']==0
    assert cap['candidate']['peak_resident_native_bytes']<cap['candidate']['code_cache_cap_bytes']
    assert cap['candidate']['largest_block_image_words']<8192
    build=json.loads((ROOT/'validation/maximum_build.json').read_text());assert build['nro_sha256']==nh
    assert build['translation_units']==73 and build['version']=='0.75.0-rc1'
    # Reports from execution of the linked runtime must follow this build.
    for name in ['maximum_jit_selftest','maximum_jit_tests','maximum_fp_edge_tests',
                 'maximum_fp_retail_math_tests','maximum_controls_tests','maximum_ram_log_tests',
                 'maximum_audio_arm64_tests','maximum_fp_counter_tests','maximum_jit_mixed_tests']:
        assert (ROOT/f'validation/{name}.json').stat().st_mtime>=a.runtime.stat().st_mtime,name
    preserved={}
    for row in json.loads((a.preserved/'SHA256.json').read_text(encoding='utf-8-sig')):
        actual=sha((a.preserved/row['File']).read_bytes());assert actual.upper()==row['Hash']
        preserved[row['File']]=actual
    assert preserved['r23-working.nro']=='235fcd169d2bcbdf35133677d7c78a42cd3e39f0495505105656f50813a82877'
    assert preserved['wotw_switch_full_r16.nro']=='8e9a3b597bae436d27954e90a786efefc41cb118b52941bd3031b2ee45e6d499'
    (ROOT/'validation/maximum_preserved_baseline.json').write_text(json.dumps({'passed':True,'files':preserved},indent=2)+'\n')
    verified=verify_elf(nro,elf)
    a.out.mkdir(parents=True,exist_ok=True);assert not any(a.out.iterdir()),'Use an empty output folder'
    (a.out/'wotw_switch_full_r16.nro').write_bytes(nro)
    for name in ['wotw.ini','INSTALL.md','RELEASE_NOTES.md']:shutil.copyfile(ROOT/name,a.out/name)
    shutil.copyfile(ROOT/'docs/R25_FINDINGS_AND_TESTS.md',a.out/'R25_FINDINGS_AND_TESTS.md')
    (a.out/'validation').mkdir()
    for f in sorted((ROOT/'validation').glob('maximum_*')):
        if f.is_file():shutil.copyfile(f,a.out/'validation'/f.name)
    source=source_files();write_zip(a.out/'WOTW-NX-r25-source.zip',source)
    summary={'packaged':True,'candidate':'r25 / 0.75.0-rc1','one_recommended_test_nro':True,
       'nro_sha256':nh,'nro_bytes':len(nro),'elf_sha256':eh,
       'elf_sections_match_shipped_nro':verified,'correctness_gates_passed':GATES,
       'static_code_capacity_gate_passed':True,'clean_exported_source_build_inputs_identical':True,
       'r23_and_r24_preserved':True,'switch_fps_improvement_verified':False,
       'gpu_bottleneck_established':False,'retail_game_assets_bundled':False,'source_files':len(source)}
    summary['validation_sha256']={f.name:sha(f.read_bytes()) for f in sorted((a.out/'validation').iterdir())}
    (a.out/'PACKAGE_CHECKS.json').write_text(json.dumps(summary,indent=2)+'\n')
    (a.out/'README.txt').write_text(
       'WOTW-NX r25 / 0.75.0-rc1 — ONE recommended consolidated hardware candidate\n\n'
       'Guarded JIT/x87/SSE, geometry, mixer and asset-read improvements have passed\n'
       'the included development correctness, memory and clean-rebuild checks.\n'
       'The r23/r24 baseline remains preserved. Existing game assets and saves\n'
       'can be reused. No Xbox executable or game asset data is included.\n\n'
       'Switch FPS, pixels, audio playback and extended match stability have NOT\n'
       'been verified for r25. No 60 FPS claim or extrapolated FPS is made.\n'
       'Read INSTALL.md and R25_FINDINGS_AND_TESTS.md for the single consolidated\n'
       'comparison: Kitchen, four Toms, same settings as the r24 hardware log.\n',encoding='utf-8')
    files={f.relative_to(a.out).as_posix():f.read_bytes() for f in a.out.rglob('*') if f.is_file()}
    (a.out/'SHA256SUMS.txt').write_text(''.join(sha(b)+'  '+n+'\n' for n,b in sorted(files.items())))
    files['SHA256SUMS.txt']=(a.out/'SHA256SUMS.txt').read_bytes()
    assert len(list(a.out.rglob('*.nro')))==1
    write_zip(a.out.with_suffix('.zip'),{a.out.name+'/'+n:b for n,b in files.items()})
    print(json.dumps({k:v for k,v in summary.items() if k!='validation_sha256'},indent=2))
    print('Release ZIP SHA256',sha(a.out.with_suffix('.zip').read_bytes()))

if __name__=='__main__':main()
