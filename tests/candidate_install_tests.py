"""Check current/legacy controls, prepared assets and native Windows patch core."""
import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from runtime_controls import mapped_runtime,runtime_style,FACE_PATCHES,PROGRAM_SIZE
import prepare_game


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('runtime','legacy','xbe','font','driver','out'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--report',type=Path,default=ROOT/'validation/candidate_install_tests.json')
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True);nro=a.runtime.read_bytes();legacy=a.legacy.read_bytes();cases=0
    for b in (nro,legacy):
        assert runtime_style(b)=='switch';assert mapped_runtime(mapped_runtime(b,'ps2'),'switch')==b;cases+=1
    changed=[i for i,(x,y) in enumerate(zip(nro,mapped_runtime(nro,'ps2'))) if x!=y]
    assert set(changed)<={off+j for off,_,_ in FACE_PATCHES for j in range(4)}
    assert mapped_runtime(nro,'ps2')[PROGRAM_SIZE:]==nro[PROGRAM_SIZE:];cases+=1
    for core,filename,source_nro in [(c,f,b) for c in ('python','windows') for f in ('WOTW-NX-v0.80.0.nro','wotw_switch_full_r16.nro') for b in (nro,legacy)]:
        folder=a.out/(core+'-'+filename+'-'+hashlib.sha256(source_nro).hexdigest()[:8]);folder.mkdir(exist_ok=True)
        (folder/'game/GFX/SFX').mkdir(parents=True,exist_ok=True);(folder/'.wotw-originals').mkdir(exist_ok=True)
        (folder/'default.xbe').write_bytes(a.xbe.read_bytes());(folder/'game/GFX/SFX/FONT.xmf').write_bytes(a.font.read_bytes())
        (folder/filename).write_bytes(source_nro)
        (folder/'.wotw-originals/runtime-ps2.nro').write_bytes(mapped_runtime(legacy,'ps2'))
        (folder/'wotw.ini').write_text('preserve-user-settings\n');(folder/'_SAVES').mkdir(exist_ok=True);(folder/'_SAVES/test').write_bytes(b'preserve-save')
        for style in ('switch','ps2','switch'):
            if core=='python':prepare_game.prepare(folder,style,ROOT/'assets/switch_controls')
            else:subprocess.run([str(a.driver.resolve()),'--game-dir',str(folder.resolve()),'--style',style],check=True,capture_output=True)
            assert (folder/'default.xbe').read_bytes()==prepare_game.patched_xbe(a.xbe.read_bytes(),style)
            assert (folder/'game/GFX/SFX/FONT.xmf').read_bytes()==prepare_game.switch_font(a.font.read_bytes(),ROOT/'assets/switch_controls')
            assert (folder/filename).read_bytes()==mapped_runtime(source_nro,style)
            assert (folder/'.wotw-originals/runtime-ps2.nro').read_bytes()==mapped_runtime(legacy,'ps2')
            assert (folder/'wotw.ini').read_text()=='preserve-user-settings\n' and (folder/'_SAVES/test').read_bytes()==b'preserve-save';cases+=1
        before=(folder/'default.xbe').read_bytes();bad=bytearray(source_nro);bad[0x120000]^=1;(folder/filename).write_bytes(bad)
        if core=='python':
            try:prepare_game.prepare(folder,'ps2',ROOT/'assets/switch_controls');raise AssertionError('corruption accepted')
            except ValueError:pass
        else:assert subprocess.run([str(a.driver.resolve()),'--game-dir',str(folder.resolve()),'--style','ps2'],capture_output=True).returncode!=0
        assert (folder/'default.xbe').read_bytes()==before;cases+=1
    report={'passed':True,'cases':cases,'native_windows_patch_core_executed':True,'legacy_backups_settings_saves_and_asset_outputs_preserved':True,
            'current_switch_nro_sha256':hashlib.sha256(nro).hexdigest(),'retail_assets_packaged':False,'switch_hardware_tested':False}
    report['legacy_switch_nro_sha256']=hashlib.sha256(legacy).hexdigest()
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))


if __name__=='__main__':main()
