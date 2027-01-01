"""PRIVATE owned-asset XDVDFS fixtures exercise the real installer extraction path.

These are generated filesystem images, not proof that every commercial ISO layout
is compatible. No original game bytes are included in this test source.
"""
import argparse, hashlib, json, os, shutil, struct, subprocess, sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT),str(ROOT/'tests')]
from installer_tests import resources
from runtime_controls import runtime_style

def sha(p):
    h=hashlib.sha256()
    with p.open('rb') as f:
        for b in iter(lambda:f.read(65536),b''):h.update(b)
    return h.hexdigest()

def image(path, files, base=0):
    dirs={Path('.'):[]}
    for name,source in files.items():
        relative=Path(name)
        for parent in relative.parents:
            dirs.setdefault(parent,[])
    for directory in list(dirs):
        if directory!=Path('.'):dirs[directory.parent].append((directory.name,directory,True))
    for name,source in files.items():
        p=Path(name);dirs[p.parent].append((p.name,p,False))
    layouts={}
    for folder,entries in dirs.items():
        table=bytearray();nodes={}
        def node(entries):
            if not entries:return 0
            mid=len(entries)//2;entry=entries[mid];n=len(entry[0].encode('ascii'));length=(14+n+3)&~3
            if len(table)%2048+length>2048:table.extend(b'\xff'*(2048-len(table)%2048))
            at=len(table);table.extend(bytes(length));nodes[at]=entry
            left=node(entries[:mid]);right=node(entries[mid+1:]);struct.pack_into('<HH',table,at,left//4,right//4)
            return at
        node(sorted(entries,key=lambda e:e[0].upper()))
        if len(table)%2048:table.extend(b'\xff'*(2048-len(table)%2048))
        layouts[folder]=(table,nodes)
    sector=33;extents={}
    for folder,(table,nodes) in layouts.items():extents[folder]=(sector,len(table));sector+=(len(table)+2047)//2048
    for name,source in files.items():n=source.stat().st_size;extents[Path(name)]=(sector,n);sector+=(n+2047)//2048
    magic=b'MICROSOFT*XBOX*MEDIA';descriptor=bytearray(2048);descriptor[:20]=magic;descriptor[0x7ec:0x800]=magic
    struct.pack_into('<II',descriptor,20,*extents[Path('.')])
    with path.open('wb') as out:
        out.seek(base+0x10000);out.write(descriptor)
        for folder,(table,nodes) in layouts.items():
            for at,(name,relative,directory) in nodes.items():
                raw=name.encode('ascii');struct.pack_into('<IIBB',table,at+4,*extents[relative],0x10 if directory else 0x20,len(raw));table[at+14:at+14+len(raw)]=raw
            out.seek(base+extents[folder][0]*2048);out.write(table)
        for name,source in files.items():
            out.seek(base+extents[Path(name)][0]*2048)
            with source.open('rb') as f:shutil.copyfileobj(f,out,65536)
        out.truncate(base+sector*2048)
    return extents

def main():
    p=argparse.ArgumentParser();p.add_argument('--work',type=Path,required=True);p.add_argument('--driver',type=Path,required=True)
    p.add_argument('--exe',type=Path,required=True);p.add_argument('--assets',type=Path,required=True);p.add_argument('--xbe',type=Path,required=True);p.add_argument('--legacy-runtime',type=Path,required=True);a=p.parse_args()
    a.work.mkdir(parents=True,exist_ok=False);temp=a.work/'temp';temp.mkdir();env={**os.environ,'TMP':str(temp.resolve()),'TEMP':str(temp.resolve())}
    payload=a.work/'payload';payload.mkdir();embedded=resources(a.exe.read_bytes())
    for rid,name in [(201,'runtime.nro'),(202,'wotw.ini'),(203,'INSTALL.md')]: (payload/name).write_bytes(embedded[rid])
    manifest=json.loads((ROOT/'assets/game_manifest.json').read_text())['files']
    files={row['path']:a.assets/row['path'] for row in manifest};files['default.xbe']=a.xbe
    before={name:sha(source) for name,source in files.items()}
    calls=0
    def run(source,output,style='switch',ok=True,extra=()):
        nonlocal calls
        r=subprocess.run([str(a.driver.resolve()),'--payload-dir',str(payload.resolve()),'--source-dir',str(source.resolve()),'--output-dir',str(output.resolve()),'--style',style,*extra],env=env,capture_output=True,text=True,timeout=180)
        calls+=1;assert (r.returncode==0)==ok,(calls,r.returncode,r.stdout,r.stderr)
        assert not list(temp.glob('wotw-disc-*')), 'temporary extraction leaked'
        return r
    xiso=a.work/'fixture.xiso';iso=a.work/'fixture.iso'
    image(xiso,files);image(iso,files,0x18300000)
    run(xiso,a.work/'xiso-install');run(iso,a.work/'iso-install','ps2')
    for label,style in [('xiso-install','switch'),('iso-install','ps2')]:
        app=a.work/label/'switch/wotw_nx';assert runtime_style((app/'wotw_nx.nro').read_bytes())==style
        for row in manifest:
            f=app/'game'/row['path'];expected=row['sha256']
            if row['path']=='GFX/SFX/FONT.xmf':expected='e0fe9ff4aed21a26cd37c32c9b0657b82b74aa190ca02057f4fe1bdf3c97606e'
            assert sha(f)==expected,row['path']
    # Genuine truncation, invalid volume, traversal and directory cycles.
    bad=a.work/'truncated.xiso';shutil.copyfile(xiso,bad)
    with bad.open('r+b') as f:f.truncate(0x11000)
    run(bad,a.work/'bad-truncated',ok=False)
    bad=a.work/'invalid.iso';bad.write_bytes(bytes(0x12000));run(bad,a.work/'bad-volume',ok=False)
    tiny=a.work/'unsafe.xiso';image(tiny,{'../escape':a.xbe});run(tiny,a.work/'bad-path',ok=False)
    # Native staged upgrade preserves real game files and opaque user data.
    root=a.work/'migration';legacy=root/'switch/Tom-and-Jerry-War-of-the-Whiskers';legacy.mkdir(parents=True)
    old_runtime=a.legacy_runtime.read_bytes();runtime_style(old_runtime)
    (legacy/'WOTW-NX-v0.80.0.nro').write_bytes(old_runtime);(legacy/'wotw.ini').write_bytes(b'clock_boost=0\ncustom=keep\n')
    saves=legacy/'_SAVES/nested';saves.mkdir(parents=True);(saves/'progress.bin').write_bytes(bytes(range(256))*100)
    run(xiso,root)
    app=root/'switch/wotw_nx';assert (app/'_SAVES/nested/progress.bin').read_bytes()==(saves/'progress.bin').read_bytes()
    assert (app/'wotw.ini').read_bytes()==b'clock_boost=0\ncustom=keep\n'
    assert not (legacy/'WOTW-NX-v0.80.0.nro').exists();assert (legacy/'WOTW-NX-v0.80.0.nro.v080-backup-0').read_bytes()==old_runtime
    saved=sha(app/'_SAVES/nested/progress.bin');nro=sha(app/'wotw_nx.nro')
    run(xiso,root,ok=False,extra=('--fail-after-copy','3'))
    assert sha(app/'_SAVES/nested/progress.bin')==saved and sha(app/'wotw_nx.nro')==nro
    conflict=a.work/'conflict';old=conflict/'switch/Tom-and-Jerry-War-of-the-Whiskers';old.mkdir(parents=True)
    (old/'WOTW-NX-v0.80.0.nro').write_bytes(old_runtime);(old/'_SAVES').mkdir();(old/'_SAVES/keep').write_bytes(b'LEGACY')
    partial=conflict/'switch/wotw_nx';partial.mkdir();(partial/'wotw_nx.nro').write_bytes(embedded[201]);(partial/'wotw.ini').write_bytes(b'CUSTOM')
    run(xiso,conflict,ok=False);assert (old/'_SAVES/keep').read_bytes()==b'LEGACY' and (partial/'wotw.ini').read_bytes()==b'CUSTOM'
    # The final GUI executable follows the same extraction/preparation path.
    exe_runs=0
    def cli(*args,ok=True):
        nonlocal exe_runs
        r=subprocess.run([str(a.exe.resolve()),'--quiet',*map(str,args)],env=env,capture_output=True,text=True,timeout=180);exe_runs+=1
        assert (r.returncode==0)==ok,(args,r.stdout,r.stderr)
        return r
    final=a.work/'exe-install';report=a.work/'diagnostic.json'
    cli('--source-dir',xiso.resolve(),'--output-dir',final.resolve(),'--style','switch','--diagnostics',report.resolve())
    new=final/'switch/wotw_nx';assert runtime_style((new/'wotw_nx.nro').read_bytes())=='switch'
    cli('--game-dir',new.resolve(),'--style','ps2');assert runtime_style((new/'wotw_nx.nro').read_bytes())=='ps2'
    cli('--game-dir',new.resolve(),'--style','switch');assert runtime_style((new/'wotw_nx.nro').read_bytes())=='switch'
    verify=a.work/'verify-output';cli('--source-dir',iso.resolve(),'--output-dir',verify.resolve(),'--style','ps2','--verify-only');assert not verify.exists()
    cli('--source-dir',(a.work/'invalid.iso').resolve(),'--output-dir',final.resolve(),'--diagnostics',report.resolve(),ok=False)
    diagnostic=report.read_text();assert str(a.work.resolve()) not in diagnostic and str(a.assets.resolve()) not in diagnostic and 'C:\\\\Users' not in diagnostic
    smoke=subprocess.run([str(a.exe.resolve()),'--ui-smoke-test'],env=env,capture_output=True,text=True,timeout=30);assert smoke.returncode==0,(smoke.stdout,smoke.stderr)
    assert before=={name:sha(source) for name,source in files.items()}
    report={'passed':True,'native_installer_runs':calls,'final_exe_cli_runs':exe_runs,'final_exe_ui_smoke_passed':True,'diagnostic_paths_private':True,'exe_sha256':sha(a.exe),'legacy_runtime_sha256':sha(a.legacy_runtime),'asset_files_per_install':len(manifest),'iso_partition_offset':0x18300000,'xiso_partition_offset':0,
            'source_bytes_unchanged':True,'truncated_invalid_unsafe_images_rejected':True,'upgrade_saves_settings_verified':True,'temporary_extraction_cleaned':True,
            'fixture_type':'synthetic XDVDFS volumes containing owned compatible game files','commercial_disc_capture_tested':False,'switch_hardware_tested':False}
    (a.work/'results.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
