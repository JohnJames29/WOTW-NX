"""Package one tested r24 candidate; never infer hardware FPS from ISA tests."""
import argparse,hashlib,json,shutil,struct,zipfile
from pathlib import Path
from package_restoration_release import write_zip
ROOT=Path(__file__).resolve().parents[1]
def sha(b):return hashlib.sha256(b).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('runtime','elf','preserved','out'):p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();nro=a.runtime.read_bytes();elf=a.elf.read_bytes()
    assert nro==(ROOT/'runtime/retained-runtime.nro').read_bytes()
    names=['r24_jit_selftest','r24_fp_counter_tests','r24_controls_tests','r24_ram_log_tests',
        'r24_frame_ledger_tests','r24_source_audit','r24_install_r23_tests','r24_install_r20_tests','r24_source_rebuild']
    reports={}
    for name in names:
        f=ROOT/f'validation/{name}.json';r=json.loads(f.read_text(encoding='utf-8-sig'))
        assert r['passed'] and f.stat().st_mtime>=a.runtime.stat().st_mtime,name
        reports[name]=r
    assert reports['r24_jit_selftest']['cases']==91168
    assert reports['r24_controls_tests']['button_states_tested']==524288
    assert reports['r24_fp_counter_tests']['candidate_elf_sha256']==sha(elf)
    assert reports['r24_source_rebuild']['candidate_nro_sha256']==sha(nro)
    assert reports['r24_ram_log_tests']['restored_candidate']['elf_sha256']==sha(elf)
    for name in ['r24_install_r23_tests','r24_install_r20_tests']:
        assert reports[name]['current_switch_nro_sha256']==sha(nro)
    build=json.loads((ROOT/'validation/r24_build.json').read_text());assert build['nro_sha256']==sha(nro)
    preserved={}
    for row in json.loads((a.preserved/'SHA256.json').read_text(encoding='utf-8-sig')):
        actual=sha((a.preserved/row['File']).read_bytes());assert actual.upper()==row['Hash']
        preserved[row['File']]=actual
    assert preserved['wotw_switch_full_r16.nro']=='235fcd169d2bcbdf35133677d7c78a42cd3e39f0495505105656f50813a82877'
    (ROOT/'validation/r24_preserved_baseline.json').write_text(json.dumps({'passed':True,'files':preserved},indent=2)+'\n')
    # Tie the tested ARM64 ELF to the shipped NRO; elf2nro changes the first header.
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
    a.out.mkdir(parents=True,exist_ok=True);assert not any(a.out.iterdir()),'Use an empty output folder'
    (a.out/'wotw_switch_full_r16.nro').write_bytes(nro)
    for name in ['wotw.ini','INSTALL.md']:shutil.copyfile(ROOT/name,a.out/name)
    shutil.copyfile(ROOT/'docs/R24_FINDINGS_AND_TESTS.md',a.out/'R24_FINDINGS_AND_TESTS.md')
    validation={f.name:f.read_bytes() for f in (ROOT/'validation').glob('r24*') if f.is_file()}
    validation['r23_four_player_hardware.json']=(ROOT/'validation/r23_four_player_hardware.json').read_bytes()
    (a.out/'validation').mkdir()
    for name,b in validation.items():(a.out/'validation'/name).write_bytes(b)
    source={};private={'source/engine/native/generated_regions.inc','source/engine/native/manifest.json'}
    excluded={'.git','dist','build','__pycache__','.wotw-originals','game','_SAVES'}
    forbidden={'.exe','.dll','.o','.elf','.map','.nacp','.d','.pyc','.zip','.xbe','.iso','.xmf','.xmh','.xmb','.xbk','.xbh','.xbd','.xad'}
    for f in sorted(ROOT.rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(ROOT)
        if any(x in excluded for x in rel.parts) or rel.as_posix() in private:continue
        if rel.parts[0]=='validation' and rel.name not in validation:continue
        assert f.suffix.lower() not in forbidden,rel
        if f.suffix.lower()=='.nro':assert rel.as_posix()=='runtime/retained-runtime.nro'
        source['WOTW-NX/'+rel.as_posix()]=f.read_bytes()
    write_zip(a.out/'WOTW-NX-r24-source.zip',source)
    summary={'packaged':True,'candidate':'r24 / 0.74.0-rc1','one_recommended_test_nro':True,
       'nro_sha256':sha(nro),'nro_bytes':len(nro),'elf_sha256':sha(elf),
       'elf_sections_match_shipped_nro':verified,'correctness_gates_passed':names,
       'r23_baseline_preserved':True,'switch_fps_improvement_verified':False,
       'exact_cause_of_full_unattributed_time_established':False,'gpu_bottleneck_established':False,
       'retail_game_assets_bundled':False,'source_files':len(source)}
    (a.out/'PACKAGE_CHECKS.json').write_text(json.dumps(summary,indent=2)+'\n')
    (a.out/'README.txt').write_text(
       'WOTW-NX r24 / 0.74.0-rc1 — ONE recommended four-player test candidate\n\n'
       'Preserves r23 and its RAM logger. Removes optional generated FP diagnostic\n'
       'work and adds exclusive attribution for the real four-player slowdown.\n'
       'No r24 Switch FPS gain or complete explanation of the 18 ms is claimed.\n'
       'Read INSTALL.md and R24_FINDINGS_AND_TESTS.md before the comparison.\n'
       'Existing prepared game assets/saves can be reused. One NRO, source ZIP,\n'
       'settings and fresh validation are included. No Xbox game data is included.\n',encoding='utf-8')
    files={f.relative_to(a.out).as_posix():f.read_bytes() for f in a.out.rglob('*') if f.is_file()}
    (a.out/'SHA256SUMS.txt').write_text(''.join(sha(b)+'  '+n+'\n' for n,b in sorted(files.items())))
    files['SHA256SUMS.txt']=(a.out/'SHA256SUMS.txt').read_bytes()
    assert len(list(a.out.rglob('*.nro')))==1
    write_zip(a.out.with_suffix('.zip'),{a.out.name+'/'+n:b for n,b in files.items()})
    print(json.dumps(summary,indent=2));print('Release ZIP SHA256',sha(a.out.with_suffix('.zip').read_bytes()))
if __name__=='__main__':main()
