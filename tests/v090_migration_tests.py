"""v0.90 manual upgrade: verified copy, layout preservation, v0.90 settings applied to a
preserved wotw.ini (old file kept), rollback and failure cases; no retail assets needed."""
import argparse,hashlib,json,shutil,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from migrate_install import migrate,V090_SETTINGS
from runtime_controls import mapped_runtime,runtime_style

def main():
    p=argparse.ArgumentParser();p.add_argument('--work',type=Path,required=True);p.add_argument('--runtime',type=Path,required=True);p.add_argument('--baseline',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    a.work.mkdir(parents=True,exist_ok=False);template=a.work/'package';template.mkdir()
    (template/'wotw_nx.nro').write_bytes(a.runtime.read_bytes());(template/'wotw.ini').write_bytes((ROOT/'wotw.ini').read_bytes());(template/'INSTALL.md').write_bytes((ROOT/'INSTALL.md').read_bytes())
    baseline=a.baseline.read_bytes();cases=0
    def fixture(name,style,modern=False):
        root=a.work/name;app=root/('switch/wotw_nx' if modern else 'switch/Tom-and-Jerry-War-of-the-Whiskers');app.mkdir(parents=True)
        for d in ('GFX','AUDMUSIC','AUDSoundFX'):(app/'game'/d).mkdir(parents=True)
        (app/'default.xbe').write_bytes(b'opaque prepared executable placeholder')
        (app/('wotw_nx.nro' if modern else 'WOTW-NX-v0.80.0.nro')).write_bytes(mapped_runtime(baseline,style))
        for name,data in {'_SAVES/old.xsv':b'ORIGINAL PROGRESS','_PROFILES/slot2/_SAVES/new.xsv':b'PROFILE 2','wotw.ini':b'clock_boost=1\nrender_scale=50\ncustom=preserve\n','control_style.json':json.dumps({'style':style,'custom':True}).encode(),'game/GFX/opaque.test':bytes(range(256))}.items():
            f=app/name;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(data)
        return root,app
    for style in ('switch','ps2'):
        for modern in (False,True):
            root,old=fixture(style+str(modern),style,modern);preserved={p.relative_to(old):p.read_bytes() for p in old.rglob('*') if p.is_file() and p.suffix!='.nro'}
            result=migrate(root,template);app=result['folder'];assert runtime_style((app/'wotw_nx.nro').read_bytes())==style
            for name,data in preserved.items():
                if str(name)=='control_style.json':assert json.loads((app/name).read_text())['custom'] is True
                elif str(name)=='wotw.ini':
                    text=(app/name).read_text();assert (app/'wotw.ini.pre-v090').read_bytes()==data
                    assert 'custom=preserve' in text and all(k+'='+v in text.splitlines() for k,v in V090_SETTINGS)
                    assert 'clock_boost=0' in text.splitlines() and text.count('clock_boost=')==1
                else:assert (app/name).read_bytes()==data
            assert result['settings_changes']
            assert len(list((root/'switch').rglob('*.nro')))==1
            if modern:assert (result['backup']/'previous-wotw_nx/wotw_nx.nro').read_bytes()==mapped_runtime(baseline,style)
            else:assert any(p.read_bytes()==mapped_runtime(baseline,style) for p in old.glob('*.v080-backup-*'))
            # Repeat upgrade must replace the same NRO and preserve both save trees.
            again=migrate(root,template);assert (again['folder']/'_SAVES/old.xsv').read_bytes()==b'ORIGINAL PROGRESS'
            assert again['settings_changes']==[] and (again['folder']/'wotw.ini.pre-v090').read_bytes()==preserved[Path('wotw.ini')];cases+=1
    root,old=fixture('failure','switch');before={p.relative_to(old):p.read_bytes() for p in old.rglob('*') if p.is_file()}
    try:migrate(root,template,fail_after=2);raise AssertionError('injected copy failure accepted')
    except OSError:pass
    assert before=={p.relative_to(old):p.read_bytes() for p in old.rglob('*') if p.is_file()};assert not (root/'switch/wotw_nx').exists();cases+=1
    root,old=fixture('conflict','switch');partial=root/'switch/wotw_nx';partial.mkdir();(partial/'wotw.ini').write_bytes(b'KEEP BOTH')
    try:migrate(root,template);raise AssertionError('conflict accepted')
    except ValueError as error:assert 'user state' in str(error)
    assert (partial/'wotw.ini').read_bytes()==b'KEEP BOTH' and (old/'_SAVES/old.xsv').read_bytes()==b'ORIGINAL PROGRESS';cases+=1
    (template/'wotw_nx.nro').write_bytes(baseline);root,old=fixture('old-payload','switch')
    try:migrate(root,template);raise AssertionError('older payload accepted')
    except ValueError as error:assert 'must contain the actual v0.' in str(error) # names the release version
    cases+=1
    report={'passed':True,'cases':cases,'both_layouts':True,'legacy_and_fixed_folder':True,'four_slot_data_and_legacy_saves_preserved':True,'repeated_upgrade_and_failure_checked':True,'one_active_launcher':True,'old_runtime_rejected_as_update':True,'v090_settings_applied_with_backup':True,'runtime_sha256':hashlib.sha256(a.runtime.read_bytes()).hexdigest(),'hardware_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
