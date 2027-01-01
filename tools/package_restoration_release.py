"""Package one baseline-restoration candidate after identity/behavior checks."""
import argparse
import hashlib
import json
import shutil
import struct
import zipfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]


def sha(b):return hashlib.sha256(b).hexdigest()


def write_zip(path,files):
    files=dict(files);files['SHA256SUMS.txt']=''.join(sha(b)+'  '+n+'\n' for n,b in sorted(files.items())).encode()
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n,b in sorted(files.items()):
            item=zipfile.ZipInfo(n,(2026,10,16,0,0,0));item.compress_type=zipfile.ZIP_DEFLATED
            z.writestr(item,b,compresslevel=9)
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        for n,b in files.items():assert z.read(n)==b


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('runtime','elf','out'):p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();nro=a.runtime.read_bytes();elf=a.elf.read_bytes()
    assert nro==(ROOT/'runtime/retained-runtime.nro').read_bytes()
    reports={}
    for name in ['restore_identity_tests','ram_log_regression_tests','r23_jit_selftest','r23_controls_tests','candidate_install_tests']:
        record=json.loads((ROOT/f'validation/{name}.json').read_text());assert record['passed'],name;reports[name]=record
        assert (ROOT/f'validation/{name}.json').stat().st_mtime>=a.runtime.stat().st_mtime,'stale report '+name
    assert reports['restore_identity_tests']['candidate_nro_sha256']==sha(nro)
    assert reports['candidate_install_tests']['current_switch_nro_sha256']==sha(nro)
    assert reports['ram_log_regression_tests']['restored_candidate']['elf_sha256']==sha(elf)
    # Tie the actual NRO text/data bytes to the ELF used for ARM64 tests.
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
    a.out.mkdir(parents=True,exist_ok=True);assert not any(a.out.iterdir()),'Use an empty destination'
    (a.out/'wotw_switch_full_r16.nro').write_bytes(nro)
    for src,dst in [('wotw.ini','wotw.ini'),('INSTALL.md','INSTALL.md'),
                    ('docs/R23_REGRESSION_ANALYSIS.md','R23_REGRESSION_ANALYSIS.md'),
                    ('docs/R23_HARDWARE_COMPARISON.md','R23_HARDWARE_COMPARISON.md')]:
        shutil.copyfile(ROOT/src,a.out/dst)
    validation=a.out/'validation';validation.mkdir()
    for name in list(reports)+['failed_r22_switch_log_analysis','r23_build','preserved_checkpoints']:
        shutil.copyfile(ROOT/f'validation/{name}.json',validation/f'{name}.json')
    source={};private={'source/engine/native/generated_regions.inc','source/engine/native/manifest.json'}
    excluded={'.git','dist','build','__pycache__','.wotw-originals','game','_SAVES'}
    forbidden={'.exe','.dll','.o','.elf','.map','.nacp','.d','.pyc','.zip','.xbe','.iso','.xmf','.xmh','.xmb','.xbk','.xbh','.xbd','.xad'}
    for f in sorted(ROOT.rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(ROOT)
        if any(x in excluded for x in rel.parts) or rel.as_posix() in private:continue
        assert f.suffix.lower() not in forbidden,rel
        if f.suffix.lower()=='.nro':assert rel.as_posix()=='runtime/retained-runtime.nro'
        source['WOTW-NX/'+rel.as_posix()]=f.read_bytes()
    write_zip(a.out/'WOTW-NX-r23-source.zip',source)
    summary={'packaged':True,'one_replacement_candidate':True,'nro_sha256':sha(nro),'nro_bytes':len(nro),
             'launcher_version':'0.73.0-rc1','engine_banner_intentionally_retained':'r16 performance 0.68.0',
             'program_matches_confirmed_working_except_build_id':True,'elf_sections_match_shipped_nro':verified,
             'switch_performance_verified':False,'retail_game_assets_bundled':False,'source_files':len(source)}
    (a.out/'PACKAGE_CHECKS.json').write_text(json.dumps(summary,indent=2)+'\n')
    (a.out/'README.txt').write_text(
        'WOTW-NX r23 / 0.73.0-rc1 — one BASELINE RESTORATION candidate\n\n'
        'r22 failed its actual Switch performance test. This package restores the\n'
        'confirmed working core and the RAM-log activation missing from stale source.\n'
        'The program matches the working NRO except GNU build-ID metadata.\n'
        'The engine intentionally still prints r16/0.68.0; launcher version is 0.73.0-rc1.\n'
        'Read INSTALL.md, R23_REGRESSION_ANALYSIS.md and R23_HARDWARE_COMPARISON.md.\n'
        'Existing prepared game assets and saves can be reused. Switch controls are\n'
        'the default; the source ZIP includes the checked optional layout tool.\n'
        'Hardware performance is NOT declared fixed pending the controlled test.\n'
        'No new FPS improvement or Xbox game data is included.\n',encoding='utf-8')
    files={f.relative_to(a.out).as_posix():f.read_bytes() for f in a.out.rglob('*') if f.is_file()}
    (a.out/'SHA256SUMS.txt').write_text(''.join(sha(b)+'  '+n+'\n' for n,b in sorted(files.items())))
    files['SHA256SUMS.txt']=(a.out/'SHA256SUMS.txt').read_bytes()
    assert len(list(a.out.rglob('*.nro')))==1
    write_zip(a.out.with_suffix('.zip'),{a.out.name+'/'+n:b for n,b in files.items()})
    print(json.dumps(summary,indent=2));print('ZIP SHA256',sha(a.out.with_suffix('.zip').read_bytes()))


if __name__=='__main__':main()
