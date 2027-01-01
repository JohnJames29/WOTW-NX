"""Check final archives and run their extracted manual tools on private fixtures."""
import argparse,hashlib,json,os,struct,subprocess,sys,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from runtime_controls import mapped_runtime,runtime_style
from prepare_game import PS2_XBE_SHA,SWITCH_XBE_SHA,SWITCH_FONT_SHA

def sha(b):return hashlib.sha256(b).hexdigest()
def main():
    p=argparse.ArgumentParser();p.add_argument('--release',type=Path,required=True);p.add_argument('--work',type=Path,required=True);p.add_argument('--xbe',type=Path,required=True);p.add_argument('--font',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    a.work.mkdir(parents=True,exist_ok=False);nro=(a.release/'wotw_nx.nro').read_bytes();zip_count=0;runs=0
    for line in (a.release/'SHA256SUMS.txt').read_text().splitlines():
        expected,name=line.split('  ',1);assert sha((a.release/name).read_bytes())==expected,name
    forbidden={'.xbe','.iso','.xiso','.xmf','.xmh','.xmb','.xbk','.xbh','.xbd','.xad','.elf','.bin','.o','.dll'}
    for f in a.release.glob('*.zip'):
        with zipfile.ZipFile(f) as z:
            assert z.testzip() is None
            for info in z.infolist():
                n=Path(info.filename);assert not n.is_absolute() and '..' not in n.parts and n.suffix.lower() not in forbidden
                assert n.name!='generated_regions.inc' and '_SAVES' not in n.parts and '_PROFILES' not in n.parts
            for line in z.read('SHA256SUMS.txt').decode().splitlines():
                expected,name=line.split('  ',1);assert sha(z.read(name))==expected
        zip_count+=1
    for style,label in [('switch','Switch-controls'),('ps2','PlayStation-layout')]:
        work=a.work/style;work.mkdir()
        with zipfile.ZipFile(a.release/f'WOTW-NX-v0.81.0-{label}.zip') as z:z.extractall(work)
        app=work/'switch/wotw_nx';assert (app/'wotw_nx.nro').read_bytes()==mapped_runtime(nro,style)
        for name in ('GFX','AUDMUSIC','AUDSoundFX'):assert (app/'game'/name).is_dir()
        (app/'default.xbe').write_bytes(a.xbe.read_bytes());font=app/'game/GFX/SFX/FONT.xmf';font.parent.mkdir();font.write_bytes(a.font.read_bytes())
        save=app/'_SAVES/opaque.xsv';save.parent.mkdir();save.write_bytes(b'KEEP PROGRESS');config=(app/'wotw.ini').read_bytes()
        for selection in (style,'ps2' if style=='switch' else 'switch',style):
            r=subprocess.run([sys.executable,str(work/'prepare_game.py'), '--game-dir',str(app.resolve()),'--style',selection],env={**os.environ,'PYTHONUTF8':'1'},capture_output=True,text=True,timeout=45);runs+=1
            assert r.returncode==0,(r.stdout,r.stderr)
            assert runtime_style((app/'wotw_nx.nro').read_bytes())==selection
            assert sha((app/'default.xbe').read_bytes())==(SWITCH_XBE_SHA if selection=='switch' else PS2_XBE_SHA)
            assert sha(font.read_bytes())==SWITCH_FONT_SHA and save.read_bytes()==b'KEEP PROGRESS' and (app/'wotw.ini').read_bytes()==config
            assert json.loads((app/'control_style.json').read_text())['style']==selection
        # Both fallback layouts must retain their registered v0.80 program,
        # rather than making PS users roll back into mismatched face inputs.
        with zipfile.ZipFile(a.release/'WOTW-NX-v0.80.0-rollback.zip') as z:
            fallback=z.read('v0.80.0-rollback/'+('PlayStation-layout/' if style=='ps2' else '')+'wotw_nx.nro')
        assert runtime_style(fallback)==style
        (app/'wotw_nx.nro').write_bytes(fallback)
        r=subprocess.run([sys.executable,str(work/'prepare_game.py'),'--game-dir',str(app.resolve()),'--style',style,'--verify-only'],env={**os.environ,'PYTHONUTF8':'1'},capture_output=True,text=True,timeout=45)
        assert r.returncode==0,(r.stdout,r.stderr)
        assert (app/'wotw_nx.nro').read_bytes()==fallback
    with zipfile.ZipFile(a.release/'WOTW-NX-v0.81.0-source.zip') as z:
        manifest=json.loads(z.read('WOTW-NX/SOURCE_MANIFEST.json'))
        for name,expected in manifest.items():assert sha(z.read(name))==expected
    report={'passed':True,'release_zip_files_verified':zip_count,'manual_package_preparation_runs':runs,'v080_rollback_layout_verifications':2,'both_layout_archives_match_recommended_program':True,'archive_checksums_verified':True,'source_manifest_verified':True,'original_game_files_or_private_translation_distributed':False,'saves_and_settings_unchanged':True,'nro_sha256':sha(nro),'zip_sha256':{p.name:sha(p.read_bytes()) for p in a.release.glob('*.zip')},'hardware_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
