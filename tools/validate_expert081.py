"""Expert-policy, original-mechanics and integration gates with private owner inputs.
Run validate_corrective081.py first to create checked private trampolines.
"""
import argparse,concurrent.futures,hashlib,json,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','image','baseline-source','preserved','out'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--cxx',required=True);a=p.parse_args()
    for name in ('candidate','image','baseline_source','preserved','out'):setattr(a,name,getattr(a,name).resolve())
    a.out.mkdir(parents=True,exist_ok=True)
    eh=sha(a.candidate)
    tracked={f.relative_to(ROOT).as_posix():sha(f) for f in (ROOT/'source/runtime/platform').glob('*') if f.name in ('adaptive_ai.h','expert_combat.h','feature_guest.inc','controller_mapping.h','controller_slots.h')}
    def run(name,command,cpp=False):
        r=subprocess.run(list(map(str,command)),cwd=ROOT,capture_output=True,text=True,encoding='utf-8',errors='replace')
        (a.out/(name+'.log')).write_text(r.stdout+r.stderr,encoding='utf-8')
        assert r.returncode==0,(name,r.stdout[-2000:],r.stderr[-3000:])
        report=a.out/(name+'.json')
        row=json.loads(next(s for s in reversed(r.stdout.splitlines()) if s.startswith('{'))) if cpp else json.loads(report.read_text())
        assert row['passed'];row['candidate_elf_sha256']=eh;row['tracked_source_sha256']=tracked
        report.write_text(json.dumps(row,indent=2)+'\n');print('PASS',name,flush=True)
    for name,test in [('adaptive-policy','adaptive081_policy_tests.cpp'),('expert-policy','expert081_policy_tests.cpp')]:
        exe=a.out/(name+'.exe');r=subprocess.run([a.cxx,'-std=c++17','-O2','-static','-I'+str(ROOT/'source'),str(ROOT/'tests'/test),'-o',str(exe)],capture_output=True,text=True)
        assert r.returncode==0,r.stderr;run(name,[exe],True)
    common=['--candidate',a.candidate,'--image',a.image,'--trampolines',a.out/'trampolines-private.bin','--native-log',a.out/'native-guest-tests.log']
    cases=[('expert-original','expert081_original_tests.py',['--image',a.image]),
        ('expert-live','expert081_live_tests.py',common),('adaptive-combat','adaptive081_combat_tests.py',common),
        ('adaptive-controllers','adaptive081_controller_tests.py',['--candidate',a.candidate])]
    def one(c):
        name,test,args=c;run(name,[sys.executable,ROOT/'tests'/test,*args,'--report',a.out/(name+'.json')])
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:list(pool.map(one,cases))
    changed=[];unchanged=0
    for f in sorted((ROOT/'source').rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(ROOT);prior=a.baseline_source/rel
        if prior.is_file() and sha(f)==sha(prior):unchanged+=1
        else:changed.append(rel.as_posix())
    assert set(changed)=={'source/main.cpp','source/runtime/platform/adaptive_ai.h','source/runtime/platform/expert_combat.h','source/runtime/platform/feature_guest.inc'},changed
    now=(ROOT/'source/main.cpp').read_text(encoding='utf-8-sig');old=(a.baseline_source/'source/main.cpp').read_text(encoding='utf-8-sig')
    for first,last in [('static void flushDrawQueue(bool alreadyInRender=false);','enum PlatformHook:uint32_t{'),('static uint32_t connectedControllers(){','static uint32_t platformArgReadCount')]:
        assert now.split(first,1)[1].split(last,1)[0]==old.split(first,1)[1].split(last,1)[0]
    now=(ROOT/'source/runtime/platform/feature_guest.inc').read_text();old=(a.baseline_source/'source/runtime/platform/feature_guest.inc').read_text()
    assert now.split('case H_ModeTransition:',1)[1].split('case H_FeatureText:',1)[0]==old.split('case H_ModeTransition:',1)[1].split('case H_FeatureText:',1)[0]
    assert (ROOT/'wotw.ini').read_bytes()==(a.baseline_source/'wotw.ini').read_bytes()
    protected=json.loads((a.preserved/'SHA256.json').read_text(encoding='utf-8-sig'))
    for name,row in protected.items():assert sha(a.preserved/name)==row['sha256']
    report={'passed':True,'candidate_elf_sha256':eh,'changed_runtime_sources':changed,'unchanged_runtime_source_files':unchanged,
        'controller_pairing_inputs_title_and_slots_frozen':True,'original_engine_audio_renderer_profiles_unchanged':True,
        'protected_tested_adaptive_verified':protected,'tracked_source_sha256':tracked,'physical_switch_verified':False}
    (a.out/'conservation.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({'passed':True,'candidate_elf_sha256':eh,'expert_gates':7,'physical_switch_verified':False}))
if __name__=='__main__':main()
