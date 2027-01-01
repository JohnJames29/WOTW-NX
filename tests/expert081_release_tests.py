"""Check the consolidated archives/manual tools and both tested rollback layouts.
Original XBE/font remain private fixtures and are never included in the release.
"""
import argparse,hashlib,json,os,subprocess,sys,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from runtime_controls import runtime_style
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('release','work','xbe','font','report'):p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args()
    for name in ('release','work','xbe','font','report'):setattr(a,name,getattr(a,name).resolve())
    a.work.mkdir(parents=True,exist_ok=False);report=a.work/'manual.json'
    r=subprocess.run([sys.executable,str(ROOT/'tests/features081_release_tests.py'),'--release',str(a.release),'--work',str(a.work/'manual'),
        '--xbe',str(a.xbe),'--font',str(a.font),'--report',str(report)],capture_output=True,text=True,encoding='utf-8',env={**os.environ,'PYTHONUTF8':'1'})
    (a.work/'manual.log').write_text(r.stdout+r.stderr,encoding='utf-8');assert not r.returncode,(r.stdout,r.stderr)
    row=json.loads(report.read_text());assert row['passed'];checks=0
    for style in ('switch','ps2'):
        name='tested-adaptive-rollback/'+('PlayStation-layout/' if style=='ps2' else '')+'wotw_nx.nro'
        with zipfile.ZipFile(a.release/'WOTW-NX-v0.81.0-tested-adaptive-rollback.zip') as z:fallback=z.read(name)
        assert runtime_style(fallback)==style
        work=a.work/'manual'/style;app=work/'switch/wotw_nx';(app/'wotw_nx.nro').write_bytes(fallback)
        before=(app/'wotw.ini').read_bytes();save=app/'_SAVES/opaque.xsv';progress=save.read_bytes()
        r=subprocess.run([sys.executable,str(work/'prepare_game.py'),'--game-dir',str(app),'--style',style,'--verify-only'],capture_output=True,text=True,env={**os.environ,'PYTHONUTF8':'1'})
        assert not r.returncode,(r.stdout,r.stderr)
        assert (app/'wotw_nx.nro').read_bytes()==fallback and (app/'wotw.ini').read_bytes()==before and save.read_bytes()==progress
        checks+=1
    row.update({'tested_adaptive_rollback_layout_verifications':checks,'single_integrated_gameplay_revision':True,'physical_switch_verified':False})
    a.report.write_text(json.dumps(row,indent=2)+'\n');print(json.dumps(row))
if __name__=='__main__':main()
