"""Repeat the integrated corrective feature gates with private owned inputs."""
import argparse,concurrent.futures,hashlib,json,os,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for k in ['candidate','runtime','image','assets','baseline-runtime','out']:p.add_argument('--'+k,type=Path,required=True)
    p.add_argument('--cxx',required=True);p.add_argument('--only',nargs='*');a=p.parse_args()
    for key in ['candidate','runtime','image','assets','baseline_runtime','out']:setattr(a,key,getattr(a,key).resolve())
    a.out.mkdir(parents=True,exist_ok=True)
    def run(name,command,report=True):
        r=subprocess.run(list(map(str,command)),cwd=ROOT,capture_output=True,text=True,encoding='utf-8',errors='replace');(a.out/(name+'.log')).write_text(r.stdout+r.stderr)
        if r.returncode:raise RuntimeError(name+' failed: '+r.stdout[-1200:]+r.stderr[-2200:])
        if report:
            rows=[json.loads(s) for s in r.stdout.splitlines() if s.startswith('{')];assert rows and rows[-1]['passed'],name
            row=rows[-1];row['tracked_source_sha256']={str(f.relative_to(ROOT)).replace('\\','/'):hashlib.sha256(f.read_bytes()).hexdigest() for f in (ROOT/'source/runtime/platform').glob('*') if f.name in ['host_menu.cpp','host_menu.h','feature_guest.inc','profile_overlay.inc','profile_store.cpp','difficulty_rules.h','controller_mapping.h','deferred_log.h']}
            (a.out/(name+'.json')).write_text(json.dumps(row,indent=2)+'\n')
        print('PASS',name,flush=True)
    def cpp(name,test,sources,args):
        exe=a.out/(name+'.exe');run(name+'-build',[a.cxx,'-std=c++17','-O2','-static','-I',ROOT/'source',ROOT/'tests'/test,*[ROOT/s for s in sources],'-o',exe],False)
        run(name,[exe,*args])
    if not a.only or 'native' in a.only:
        cpp('core-tests','features081_core_tests.cpp',['source/runtime/platform/profile_store.cpp'],[a.out/'profile-fixtures'])
        cpp('native-guest-tests','features081_guest_tests.cpp',['source/runtime/platform/profile_store.cpp'],[a.image,a.out/'guest-profile-fixtures',a.out/'trampolines-private.bin'])
        cpp('menu-tests','corrective081_menu_tests.cpp',['source/runtime/platform/host_menu.cpp','source/runtime/assets/xmf_texture.cpp'],[a.assets,a.image,a.out/'menu-private'])
    cases=[
        ('controls-tests','features081_controls_tests.py',['--candidate',a.candidate]),
        ('arm64-guest-tests','features081_arm64_guest_tests.py',['--candidate',a.candidate,'--image',a.image]),
        ('arm64-safety-tests','features081_arm64_safety_tests.py',['--candidate',a.candidate,'--xbe',a.assets/'default.xbe']),
        ('startup-tests','corrective081_startup_tests.py',['--candidate',a.candidate]),
        ('mixed-bridge-tests','corrective081_mixed_bridge_tests.py',['--candidate',a.candidate,'--image',a.image,'--trampolines',a.out/'trampolines-private.bin','--native-log',a.out/'native-guest-tests.log']),
        ('title-pairing-tests','corrective081b_profile_tests.py',['--candidate',a.candidate]),
        ('live-bridge-tests','corrective081b_live_bridge_tests.py',['--candidate',a.candidate,'--image',a.image,'--trampolines',a.out/'trampolines-private.bin','--native-log',a.out/'native-guest-tests.log']),
        ('jit-lifecycle-tests','corrective081b_jit_lifecycle_tests.py',['--candidate',a.candidate]),
        ('profile-music-tests','corrective081b_profile_music_tests.py',['--candidate',a.candidate,'--music',a.assets/'AUDMUSIC/HMFILES/CottClub.xmb']),
        ('sfx-startup-tests','corrective081b_sfx_startup_tests.py',['--candidate',a.candidate,'--image',a.image,'--trampolines',a.out/'trampolines-private.bin','--native-log',a.out/'native-guest-tests.log','--bank',a.assets/'AUDSoundFX/DSSTDFX.BIN']),
        ('x86-bridge-tests','features081_x86_bridge_tests.py',['--image',a.image,'--trampolines',a.out/'trampolines-private.bin','--native-log',a.out/'native-guest-tests.log']),
        ('migration-tests','features081_migration_tests.py',['--work',a.out/'migration-fixtures','--runtime',a.runtime,'--baseline',a.baseline_runtime]),
    ]
    if a.only:cases=[c for c in cases if c[0] in a.only]
    def one(c):
        name,test,args=c;run(name,[sys.executable,ROOT/'tests'/test,*args,'--report',a.out/(name+'.json')],False)
        row=json.loads((a.out/(name+'.json')).read_text());assert row['passed']
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:list(pool.map(one,cases))
    print(json.dumps({'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'switch_hardware_verified':False}),flush=True)
if __name__=='__main__':main()
