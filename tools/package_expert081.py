"""Gate and package one expert-combat candidate. Never export private game inputs."""
import argparse,hashlib,json,struct,sys,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT),str(ROOT/'tests')]
from package_campaign_release import source_files
from package_features081 import archive,version,launcher
from package_r25_release import verify_elf
from runtime_controls import mapped_runtime,runtime_style
from installer_tests import resources

def sha(b):return hashlib.sha256(b).hexdigest()
def read(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def encoded(x):return (json.dumps(x,indent=2)+'\n').encode()
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-only',action='store_true');p.add_argument('--out',type=Path,required=True)
    for key in ['runtime','elf','setup','evidence','preserved','baseline-source','rebuilt-nro','rebuilt-elf','rebuilt-source','previous-preserved']:p.add_argument('--'+key,type=Path)
    a=p.parse_args();source=source_files()
    if a.source_only:archive(a.out,source);print(json.dumps({'source_files':len(source),'private_game_bytes_exported':False}));return
    nro=a.runtime.read_bytes();elf=a.elf.read_bytes();exe=a.setup.read_bytes();eh=sha(elf);nh=sha(nro)
    assert version(nro)=='0.81.0' and runtime_style(nro)=='switch';assert nro==(ROOT/'runtime/retained-runtime.nro').read_bytes()
    sections=verify_elf(nro,elf);embedded=resources(exe);end=struct.unpack_from('<I',nro,24)[0]
    assert embedded[201][:end]==mapped_runtime(nro,'ps2')[:end] and version(embedded[201])=='0.81.0'
    assert embedded[202]==(ROOT/'wotw.ini').read_bytes() and embedded[203]==(ROOT/'INSTALL.md').read_bytes()
    fixed=exe.index(struct.pack('<I',0xfeef04bd));assert struct.unpack_from('<4I',exe,fixed+8)==(81,0,81,0)
    reports={}
    for group,name,count in [('cpu','campaign_final_cpu_suite.json',24),('extensions','locked60_extensions.json',23)]:
        row=read(a.evidence/group/name);assert row['passed'] and row['candidate_elf_sha256']==eh and len(row['tests'])==count
        assert all(t['passed'] and t['exit_code']==0 for t in row['tests']);reports[group]=row
    names=['controls-tests','arm64-guest-tests','arm64-safety-tests','startup-tests','mixed-bridge-tests','title-pairing-tests','migration-tests','x86-bridge-tests','menu-tests','core-tests','native-guest-tests','live-bridge-tests','jit-lifecycle-tests','profile-music-tests','sfx-startup-tests','adaptive-combat','adaptive-controllers','adaptive-policy','expert-live','expert-original','expert-policy','conservation']
    for name in names:
        row=read(a.evidence/(name+'.json'));assert row['passed'];assert row.get('candidate_elf_sha256',eh)==eh
        assert row.get('runtime_sha256',nh)==nh
        for rel,digest in row.get('tracked_source_sha256',{}).items():assert sha((ROOT/rel).read_bytes())==digest
        reports[name]=row
    for name in ['locked60_cycle81_capacity','locked60_cycle81_capacity_profile','locked60_cycle81_ram_logging']:
        row=read(a.evidence/'resources'/(name+'.json'));assert row['passed'] and row['candidate']['elf_sha256']==eh;reports[name]=row
    disc=read(a.evidence/'disc/results.json');assert disc['passed'] and disc['exe_sha256']==sha(exe);reports['disc-installer']=disc
    sanitized=read(a.evidence/'sanitizers/sanitizers.json');assert sanitized['passed'] and sanitized['sanitizer_diagnostics']==0 and len(sanitized['tests'])==5
    for rel,digest in sanitized['tracked_source_sha256'].items():assert sha((ROOT/rel).read_bytes())==digest
    reports['sanitizers']=sanitized
    # Compare every supplied source with the independently rebuilt export.
    for name,data in source.items():
        f=a.rebuilt_source/Path(name).relative_to('WOTW-NX');assert f.read_bytes()==data,('source changed after export',name)
    rebuilt=a.rebuilt_nro.read_bytes();assert len(rebuilt)==len(nro)
    verify_elf(rebuilt,a.rebuilt_elf.read_bytes())
    # Derive the GNU note from ELF section headers, rather than reusing a prior
    # build's offset. elf2nro also copies this SHA1 to the NRO header at 0x40.
    from arm64_elf import ArmElf
    layout=ArmElf(a.elf);note=layout.sections['.note.gnu.build-id'];note_at=note[3]
    assert nro[note_at+12:note_at+16]==rebuilt[note_at+12:note_at+16]==b'GNU\0'
    allowed=set(range(64,84))|set(range(note_at+16,note_at+36));different=[i for i,(x,y) in enumerate(zip(nro,rebuilt)) if x!=y]
    assert set(different)<=allowed
    # Existing performance implementation and owned-file configuration are intact.
    unchanged=0;changes=[]
    for f in sorted((ROOT/'source').rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(ROOT);old=a.baseline_source/rel
        if old.is_file() and old.read_bytes()==f.read_bytes():unchanged+=1
        else:changes.append(rel.as_posix())
    targeted_engine=set()
    assert set(changes)=={'source/main.cpp','source/runtime/platform/feature_guest.inc','source/runtime/platform/adaptive_ai.h','source/runtime/platform/expert_combat.h'},changes
    main=(ROOT/'source/main.cpp').read_text(encoding='utf-8-sig');old=(a.baseline_source/'source/main.cpp').read_text(encoding='utf-8-sig')
    begin='static void flushDrawQueue(bool alreadyInRender=false);';finish='enum PlatformHook:uint32_t{'
    assert main.split(begin,1)[1].split(finish,1)[0]==old.split(begin,1)[1].split(finish,1)[0]
    begin='static uint32_t connectedControllers(){';finish='static uint32_t platformArgReadCount'
    assert main.split(begin,1)[1].split(finish,1)[0]==old.split(begin,1)[1].split(finish,1)[0]
    bridge=(ROOT/'source/runtime/platform/feature_guest.inc').read_text();old_bridge=(a.baseline_source/'source/runtime/platform/feature_guest.inc').read_text()
    assert bridge.split('case H_ModeTransition:',1)[1].split('case H_FeatureText:',1)[0]==old_bridge.split('case H_ModeTransition:',1)[1].split('case H_FeatureText:',1)[0]
    assert (ROOT/'wotw.ini').read_bytes()==(a.baseline_source/'wotw.ini').read_bytes()
    previous=read(a.previous_preserved/'SHA256.json')
    for name,row in previous.items():assert sha((a.previous_preserved/name).read_bytes())==row['sha256']
    protected=read(a.preserved/'SHA256.json')
    for name,row in protected.items():assert sha((a.preserved/name).read_bytes())==row['sha256']
    icon,nacp=launcher(nro);old_icon,old_nacp=launcher((a.preserved/'v080.nro').read_bytes());assert icon==old_icon and nacp[:0x300]==old_nacp[:0x300]
    manifest={n:sha(b) for n,b in sorted(source.items())}
    hardware=read(a.evidence/'HARDWARE_EVIDENCE.json');reports['HARDWARE_EVIDENCE']=hardware
    verification={'passed':True,'version':'0.81.0','status':'expert combat experimental; physical acceptance pending','nro_sha256':nh,'elf_sha256':eh,'setup_sha256':sha(exe),
        'nacp_version':version(nro),'installer_embeds_this_candidate':True,'setup_filename':'Setup-WOTW.exe','nro_filename':'wotw_nx.nro',
        'elf_sections_equal_nro':sections,'cpu_suites_passed':24,'extension_suites_passed':23,
        'clean_export_rebuild':{'runtime_equal_except_gnu_build_ids':True,'different_bytes':len(different),'rebuilt_nro_sha256':sha(rebuilt),'private_generated_translation_identical':(ROOT/'source/engine/native/generated_regions.inc').read_bytes()==(a.rebuilt_source/'source/engine/native/generated_regions.inc').read_bytes()},
        'source_preservation':{'unchanged_runtime_files':unchanged,'changed_runtime_files':changes,'targeted_engine_abi_lifecycle_changes':sorted(targeted_engine),'other_engine_audio_assets_and_existing_renderer_unchanged':True},
        'source_manifest_sha256':sha(encoded(manifest)),'source_files':len(manifest),'protected_v080':protected,'protected_tested_adaptive':previous,
        'reproduced_challenge_factory_defect_matches_fault':True,'physical_crash_cause_proven':False,'physical_switch_verified':False,'complete_game_compatibility_proven':False,'expert_ai_balance_verified':False,'original_xbox_files_distributed':False}
    assert verification['clean_export_rebuild']['private_generated_translation_identical']
    a.out.mkdir(parents=True,exist_ok=True);assert not any(a.out.iterdir()),'Use a fresh release folder; preserve existing releases.'
    (a.out/'wotw_nx.nro').write_bytes(nro);(a.out/'Setup-WOTW.exe').write_bytes(exe)
    docs=['README.md','INSTALL.md','RELEASE_NOTES.md','CONTROLS.md','CONFIGURATION.md','SUPPORTED_FILES.md','BUILDING.md','CREDITS.md','LICENSE_STATUS.md','docs/FEATURE081_REPORT.md','docs/FEATURE081_HARDWARE_TEST.md','docs/EXPERT081_REPORT.md','docs/EXPERT081_HARDWARE_TEST.md']
    for name in docs:
        f=a.out/name;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes((ROOT/name).read_bytes())
    v=a.out/'validation';v.mkdir();(v/'VERIFICATION.json').write_bytes(encoded(verification));(v/'SOURCE_MANIFEST.json').write_bytes(encoded(manifest))
    for group in ['cpu','extensions','resources']:
        (v/group).mkdir()
        for f in (a.evidence/group).glob('*.json'):(v/group/f.name).write_bytes(f.read_bytes())
    for name,row in reports.items():
        if name not in ('cpu','extensions'):(v/(name+'.json')).write_bytes(encoded(row))
    source['WOTW-NX/SOURCE_MANIFEST.json']=encoded(manifest);archive(a.out/'WOTW-NX-v0.81.0-source.zip',source)
    manual={name:(ROOT/name).read_bytes() for name in docs+['prepare_game.py','runtime_controls.py','platform_wording.py','migrate_install.py','assets/runtime_profiles.json']}
    for f in (ROOT/'assets/switch_controls').glob('*'):
        if f.is_file():manual[f.relative_to(ROOT).as_posix()]=f.read_bytes()
    for style,label in [('switch','Switch-controls'),('ps2','PlayStation-layout')]:
        folder='switch/wotw_nx/';files=dict(manual);files[folder+'wotw_nx.nro']=mapped_runtime(nro,style);files[folder+'wotw.ini']=(ROOT/'wotw.ini').read_bytes();files[folder+'control_style.json']=encoded({'style':style});files[folder+'INSTALL.md']=(ROOT/'INSTALL.md').read_bytes()
        archive(a.out/f'WOTW-NX-v0.81.0-{label}.zip',files,[folder+'game/'+n for n in ['GFX','AUDMUSIC','AUDSoundFX']])
    rollback=b'Protected v0.80.0 fallback. Choose ONE layout NRO and replace only switch/wotw_nx/wotw_nx.nro. Keep the entire corrective installation and both save trees backed up. v0.80 uses _SAVES, not _PROFILES. Read INSTALL.md before copying selected profile progress. No Xbox assets included.\n'
    archive(a.out/'WOTW-NX-v0.80.0-rollback.zip',{'v0.80.0-rollback/wotw_nx.nro':(a.preserved/'v080.nro').read_bytes(),'v0.80.0-rollback/PlayStation-layout/wotw_nx.nro':mapped_runtime((a.preserved/'v080.nro').read_bytes(),'ps2'),'v0.80.0-rollback/README.txt':rollback})
    prior=(a.previous_preserved/'adaptive-tested.nro').read_bytes()
    archive(a.out/'WOTW-NX-v0.81.0-tested-adaptive-rollback.zip',{'tested-adaptive-rollback/wotw_nx.nro':prior,'tested-adaptive-rollback/PlayStation-layout/wotw_nx.nro':mapped_runtime(prior,'ps2'),'tested-adaptive-rollback/README.txt':b'User-tested adaptive fallback with accepted pairing. Replace only the matching-layout NRO; keep assets, settings and all profile/save trees. Old build ignores ai_model.dat.expert. No Xbox assets included.\n'})
    (a.out/'START-HERE.txt').write_text('ONE expert-combat experimental candidate. Choose Setup-WOTW.exe or the SAME controls ZIP as your current installation. The root NRO uses Switch-style face mapping; PlayStation-layout users should take the NRO from that ZIP. Back up profiles/saves, preserve prepared assets/settings, and see INSTALL.md. Pairing and controls source are unchanged from the accepted build. This candidate is not physically verified. Follow docs/EXPERT081_HARDWARE_TEST.md for ONE combined AI/Challenge evaluation. No public or previous experimental release was overwritten.\n')
    files={f.relative_to(a.out).as_posix():f.read_bytes() for f in sorted(a.out.rglob('*')) if f.is_file()};(a.out/'SHA256SUMS.txt').write_text(''.join(sha(b)+'  '+n+'\n' for n,b in sorted(files.items())))
    print(json.dumps({'passed':True,'release_folder':str(a.out),'nro_sha256':nh,'physical_switch_verified':False}))
if __name__=='__main__':main()
