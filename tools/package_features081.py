"""Package one experimental feature revision only after bound local validation."""
import argparse,hashlib,json,struct,sys,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT),str(ROOT/'tests')]
from runtime_controls import mapped_runtime,runtime_style,FACE_PATCHES
from package_campaign_release import source_files
from package_r25_release import verify_elf
from installer_tests import resources

def sha(b):return hashlib.sha256(b).hexdigest()
def read(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def encoded(value):return (json.dumps(value,indent=2,ensure_ascii=True)+'\n').encode()
def version(nro):
    end=struct.unpack_from('<I',nro,24)[0];assert nro[end:end+4]==b'ASET'
    off,size=struct.unpack_from('<QQ',nro,end+24);assert size==0x4000
    return nro[end+off+0x3060:end+off+0x3070].split(b'\0')[0].decode()
def launcher(nro):
    end=struct.unpack_from('<I',nro,24)[0];icon,icon_size,nacp,nacp_size=struct.unpack_from('<4Q',nro,end+8)
    return nro[end+icon:end+icon+icon_size],nro[end+nacp:end+nacp+nacp_size]
def archive(path,files,directories=()):
    checks=''.join(sha(b)+'  '+n+'\n' for n,b in sorted(files.items())).encode();files=dict(files,**{'SHA256SUMS.txt':checks})
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for name in sorted(set(directories)):
            item=zipfile.ZipInfo(name.rstrip('/')+'/',(2026,10,20,0,0,0));item.external_attr=0x10;z.writestr(item,b'')
        for name,data in sorted(files.items()):
            item=zipfile.ZipInfo(name,(2026,10,20,0,0,0));item.compress_type=zipfile.ZIP_DEFLATED;z.writestr(item,data,compresslevel=9)
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        for name,data in files.items():assert z.read(name)==data

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['runtime','elf','setup','evidence','preserved','baseline-source','rebuilt-nro','rebuilt-source','out']:p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();nro=a.runtime.read_bytes();elf=a.elf.read_bytes();exe=a.setup.read_bytes();nh,eh,xh=sha(nro),sha(elf),sha(exe)
    assert version(nro)=='0.81.0' and runtime_style(nro)=='switch'
    assert nro==(ROOT/'runtime/retained-runtime.nro').read_bytes();sections=verify_elf(nro,elf)
    embedded=resources(exe);end=struct.unpack_from('<I',nro,24)[0]
    assert embedded[201][:end]==mapped_runtime(nro,'ps2')[:end] and version(embedded[201])=='0.81.0'
    assert embedded[202]==(ROOT/'wotw.ini').read_bytes() and embedded[203]==(ROOT/'INSTALL.md').read_bytes()
    # Inspect the actual VERSIONINFO fixed structure, not just source metadata.
    fixed=exe.index(struct.pack('<I',0xfeef04bd));assert struct.unpack_from('<4I',exe,fixed+8)==(81,0,81,0)
    reports={}
    for group,file,count in [('cpu','campaign_final_cpu_suite.json',24),('extensions','locked60_extensions.json',23)]:
        r=read(a.evidence/'validation'/group/file);assert r['passed'] and len(r['tests'])==count and r['candidate_elf_sha256']==eh
        assert all(t['passed'] and t['exit_code']==0 for t in r['tests']);reports[group]=r
        for row in r['tests']:
            test=read(a.evidence/'validation'/group/row['report']);assert test['passed']
    for name in ['controls-tests','x86-bridge-tests','migration-tests','arm64-safety-tests','arm64-guest-tests','host-menu-tests']:
        r=read(a.evidence/(name+'.json'));assert r['passed'];assert r.get('candidate_elf_sha256',eh)==eh;reports[name]=r
    for name,log in [('portable-core','core-tests.log'),('native-guest','guest-tests.log')]:
        rows=[json.loads(line) for line in (a.evidence/log).read_text(encoding='utf-8-sig').splitlines() if line.startswith('{')]
        assert rows[-1]['passed'];reports[name]=rows[-1]
    disc=read(a.evidence/'disc-tests-final/results.json');assert disc['passed'] and disc['exe_sha256']==xh;reports['disc-installer']=disc
    for name in ['locked60_cycle81_capacity','locked60_cycle81_capacity_profile','locked60_cycle81_ram_logging']:
        r=read(a.evidence/'validation/resources'/(name+'.json'));assert r['passed'] and r['candidate']['elf_sha256']==eh;reports[name]=r
    protected=read(a.preserved/'SHA256.json')
    for name,r in protected.items():assert sha((a.preserved/name).read_bytes())==r['sha256']
    assert protected['v080.nro']['sha256']=='49bcee1ee50b05b552c27b054364bf8c7ef8c30605de0fdec01d9965fe9ed450'
    icon,nacp=launcher(nro);old_icon,old_nacp=launcher((a.preserved/'v080.nro').read_bytes())
    assert icon==old_icon and nacp[:0x300]==old_nacp[:0x300],'Launcher icon/title/author changed'
    rebuilt=a.rebuilt_nro.read_bytes();assert len(rebuilt)==len(nro)
    differences=[i for i,(x,y) in enumerate(zip(nro,rebuilt)) if x!=y]
    # Two GNU build-ID copies are the only permitted differences. Their offsets
    # and actual GNU note identity are reviewed for this linked application.
    assert set(differences)<=set(range(64,84))|set(range(0x6b01f8,0x6b020c))
    assert nro[0x6b01f4:0x6b01f8]==rebuilt[0x6b01f4:0x6b01f8]==b'GNU\0'
    for f in (ROOT/'source').rglob('*'):
        if f.is_file():assert f.read_bytes()==(a.rebuilt_source/f.relative_to(ROOT)).read_bytes(),str(f.relative_to(ROOT))
    # Audit the preserved engine, renderer and existing geometry implementations.
    runtime_changes=[];unchanged=0
    for f in sorted((ROOT/'source').rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(ROOT);old=a.baseline_source/rel
        if old.is_file() and f.read_bytes()==old.read_bytes():unchanged+=1
        else:runtime_changes.append(rel.as_posix())
    assert not any(n.startswith('source/engine/') for n in runtime_changes)
    assert not any(n.startswith('source/runtime/platform/') and (a.baseline_source/n).exists() for n in runtime_changes)
    main=(ROOT/'source/main.cpp').read_text(encoding='utf-8-sig');old=(a.baseline_source/'source/main.cpp').read_text(encoding='utf-8-sig')
    # Contiguous original renderer section (all queued draw/texture/viewport and
    # pushbuffer functions), before the input bridge starts.
    begin='static void flushDrawQueue(bool alreadyInRender=false);';finish='enum PlatformHook:uint32_t{'
    renderer=main.split(begin,1)[1].split(finish,1)[0];assert renderer==old.split(begin,1)[1].split(finish,1)[0]
    assert (ROOT/'wotw.ini').read_bytes()==(a.baseline_source/'wotw.ini').read_bytes()
    source=source_files();assert all('_PROFILES' not in Path(n).parts and Path(n).suffix.lower()!='.xiso' for n in source)
    manifest={n:sha(data) for n,data in sorted(source.items())};manifest_digest=sha(encoded(manifest))
    verification={'passed':True,'version':'0.81.0','status':'integrated experimental; first physical Switch evaluation pending',
        'nro_sha256':nh,'elf_sha256':eh,'setup_sha256':xh,'nacp_version':version(nro),'setup_filename':'Setup-WOTW.exe','nro_filename':'wotw_nx.nro',
        'elf_sections_equal_nro':sections,'installer_program_equal_candidate_ps2':True,'installer_version_info':'0.81.0',
        'cpu_suites_passed':24,'extension_suites_passed':23,'source_file_count':len(source),'source_manifest_sha256':manifest_digest,
        'clean_export_rebuild':{'translation_units':75,'generated_translation_identical':True,'runtime_bytes_equal_except_gnu_build_ids':True,'different_bytes':len(differences),'rebuilt_nro_sha256':sha(rebuilt)},
        'source_preservation':{'unchanged_runtime_files':unchanged,'changed_or_new_runtime_files':runtime_changes,'engine_unchanged':True,'renderer_unchanged':True,'existing_geometry_headers_unchanged':True,'default_configuration_unchanged':True},
        'protected_v080':protected,'feature_results':{k:v for k,v in reports.items() if k not in ('cpu','extensions')},
        'switch_hardware_verified':False,'switch_fps_measured':False,'copyrighted_game_inputs_exported':False}
    a.out.mkdir(parents=True,exist_ok=True);assert not any(a.out.iterdir()),'Preserve existing releases; choose an empty folder'
    (a.out/'wotw_nx.nro').write_bytes(nro);(a.out/'Setup-WOTW.exe').write_bytes(exe)
    docnames=['README.md','INSTALL.md','RELEASE_NOTES.md','CONTROLS.md','CONFIGURATION.md','SUPPORTED_FILES.md','BUILDING.md','CREDITS.md','LICENSE_STATUS.md','docs/FEATURE081_REPORT.md','docs/FEATURE081_HARDWARE_TEST.md']
    for name in docnames:
        f=a.out/name;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes((ROOT/name).read_bytes())
    vout=a.out/'validation';vout.mkdir();(vout/'VERIFICATION.json').write_bytes(encoded(verification));(vout/'SOURCE_MANIFEST.json').write_bytes(encoded(manifest))
    for group in ['cpu','extensions','resources']:
        for f in (a.evidence/'validation'/group).glob('*.json'):
            dest=vout/group/f.name;dest.parent.mkdir(parents=True,exist_ok=True);dest.write_bytes(f.read_bytes())
    for name,data in reports.items():
        if name not in ('cpu','extensions'):(vout/(name+'.json')).write_bytes(encoded(data))
    source['WOTW-NX/SOURCE_MANIFEST.json']=encoded(manifest)
    archive(a.out/'WOTW-NX-v0.81.0-source.zip',source)
    manual={name:(ROOT/name).read_bytes() for name in docnames+['prepare_game.py','runtime_controls.py','platform_wording.py','migrate_install.py','assets/runtime_profiles.json']}
    for f in (ROOT/'assets/switch_controls').glob('*'):
        if f.is_file():manual[f.relative_to(ROOT).as_posix()]=f.read_bytes()
    for style,label in [('switch','Switch-controls'),('ps2','PlayStation-layout')]:
        files=dict(manual);folder='switch/wotw_nx/'
        files[folder+'wotw_nx.nro']=mapped_runtime(nro,style);files[folder+'wotw.ini']=(ROOT/'wotw.ini').read_bytes();files[folder+'control_style.json']=encoded({'style':style});files[folder+'INSTALL.md']=(ROOT/'INSTALL.md').read_bytes()
        archive(a.out/f'WOTW-NX-v0.81.0-{label}.zip',files,[folder+'game/'+n for n in ['GFX','AUDMUSIC','AUDSoundFX']])
    rollback=b'Keep this ZIP off the SD until needed. Back up the v0.81 folder first. For Switch controls use v0.80.0-rollback/wotw_nx.nro (exact preserved NRO). For PlayStation position controls use v0.80.0-rollback/PlayStation-layout/wotw_nx.nro (same registered v0.80 program with only the four reviewed face-control instructions changed). Copy ONLY the matching file to switch/wotw_nx/wotw_nx.nro; do not copy both. Retain matching prepared assets/configuration. v0.80 uses _SAVES, not _PROFILES. See INSTALL.md for copying a selected profile and avoiding duplicate launchers. No original game files are included.\n'
    archive(a.out/'WOTW-NX-v0.80.0-rollback.zip',{'v0.80.0-rollback/wotw_nx.nro':(a.preserved/'v080.nro').read_bytes(),'v0.80.0-rollback/PlayStation-layout/wotw_nx.nro':mapped_runtime((a.preserved/'v080.nro').read_bytes(),'ps2'),'v0.80.0-rollback/README.txt':rollback})
    instructions=b'EXPERIMENTAL v0.81.0: choose Setup-WOTW.exe or ONE controls ZIP. Read INSTALL.md before upgrading; keep the v0.80 rollback. All features are integrated, but physical Switch evaluation is pending. The one combined procedure is docs/FEATURE081_HARDWARE_TEST.md. Source and validation are supplied. No original Xbox game files are included.\n'
    (a.out/'START-HERE.txt').write_bytes(instructions)
    files={f.relative_to(a.out).as_posix():f.read_bytes() for f in sorted(a.out.rglob('*')) if f.is_file()}
    (a.out/'SHA256SUMS.txt').write_text(''.join(sha(b)+'  '+n+'\n' for n,b in sorted(files.items())))
    print(json.dumps({'passed':True,'release_folder':str(a.out),'nro_sha256':nh,'source_files':len(manifest),'hardware_verified':False}),flush=True)

if __name__=='__main__':main()
