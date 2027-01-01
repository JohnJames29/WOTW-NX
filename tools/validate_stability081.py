"""Preserve accepted AI/pairing; run their production regression gates."""
import argparse,concurrent.futures,hashlib,json,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','image','baseline-source','preserved','out'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--cxx',required=True);a=p.parse_args()
    for n in ('candidate','image','baseline_source','preserved','out'):setattr(a,n,getattr(a,n).resolve())
    a.out.mkdir(parents=True,exist_ok=True);eh=sha(a.candidate)
    tracked={f.relative_to(ROOT).as_posix():sha(f) for f in (ROOT/'source').rglob('*') if f.is_file()}
    def run(name,command,cpp=False):
        r=subprocess.run(list(map(str,command)),cwd=ROOT,capture_output=True,text=True,encoding='utf-8',errors='replace')
        (a.out/(name+'.log')).write_text(r.stdout+r.stderr,encoding='utf-8');assert r.returncode==0,(name,r.stdout[-1000:],r.stderr[-3000:])
        report=a.out/(name+'.json');row=json.loads(next(s for s in reversed(r.stdout.splitlines()) if s.startswith('{'))) if cpp else json.loads(report.read_text())
        assert row['passed'];row['candidate_elf_sha256']=eh;row['tracked_source_sha256']=tracked
        report.write_text(json.dumps(row,indent=2)+'\n');print('PASS',name,flush=True)
    for name,test in [('adaptive-policy','adaptive081_policy_tests.cpp'),('expert-policy','expert081_policy_tests.cpp')]:
        exe=a.out/(name+'.exe');r=subprocess.run([a.cxx,'-std=c++17','-O2','-static','-I'+str(ROOT/'source'),str(ROOT/'tests'/test),'-o',str(exe)],capture_output=True,text=True)
        assert r.returncode==0,r.stderr;run(name,[exe],True)
    common=['--candidate',a.candidate,'--image',a.image,'--trampolines',a.out/'trampolines-private.bin','--native-log',a.out/'native-guest-tests.log']
    cases=[('expert-original','expert081_original_tests.py',['--image',a.image]),('expert-live','expert081_live_tests.py',common),
        ('adaptive-combat','adaptive081_combat_tests.py',common),('adaptive-controllers','adaptive081_controller_tests.py',['--candidate',a.candidate])]
    def one(c):
        name,test,args=c;run(name,[sys.executable,ROOT/'tests'/test,*args,'--report',a.out/(name+'.json')])
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:list(pool.map(one,cases))
    changed=[n for n,h in tracked.items() if not (a.baseline_source/n).exists() or sha(a.baseline_source/n)!=h]
    expected={'source/main.cpp','source/engine/guest_memory.cpp','source/engine/guest_memory.h'}|{'source/runtime/platform/'+n for n in ['bridge_memory.h','memory_diagnostics.inc','range_allocator.h','virtual_memory.h','profile_store.cpp']}
    assert set(changed)==expected,changed
    for rel in ['adaptive_ai.h','expert_combat.h','feature_guest.inc','controller_mapping.h','controller_slots.h','profile_store.h','host_menu.cpp','host_menu.h','profile_overlay.inc']:
        n='source/runtime/platform/'+rel;assert n not in changed
    now=(ROOT/'source/main.cpp').read_text();old=(a.baseline_source/'source/main.cpp').read_text()
    first='static uint32_t connectedControllers(){';last='static uint32_t platformArgReadCount'
    region=now.split(first,1)[1].split(last,1)[0]
    # The only added block inside the old input/title region is explicitly
    # delimited; every original controller, applet and title/UI byte must match.
    begin=region.index('static void memoryLifecycleCheckpoint(){')
    prefix=region[:begin];tail=region[begin:]
    # Locate the end of the added lock function by balanced braces.
    pos=tail.index('static bool lockRectGuest(');brace=tail.index('{',pos);depth=1;i=brace+1
    while depth:depth+=(tail[i]=='{')-(tail[i]=='}');i+=1
    region=prefix+tail[i:].lstrip('\n')
    assert region==old.split(first,1)[1].split(last,1)[0], 'controller/title region changed'
    profile=(a.baseline_source/'source/runtime/platform/profile_store.cpp').read_text()
    profile=profile.replace('for(;;){size_t n=std::fread(x.data(),1,x.size(),left),m=std::fread(y.data(),1,y.size(),right);',
        'while(!std::ferror(left)&&!std::ferror(right)&&!std::feof(left)&&!std::feof(right)){\n        size_t n=std::fread(x.data(),1,x.size(),left),m=std::fread(y.data(),1,y.size(),right);')
    profile=profile.replace('while((n=std::fread(buffer.data(),1,buffer.size(),in)))',
        'while(!std::ferror(in)&&!std::feof(in)&&(n=std::fread(buffer.data(),1,buffer.size(),in)))')
    assert profile==(ROOT/'source/runtime/platform/profile_store.cpp').read_text(), 'profile schema/logic changed beyond I/O guards'
    assert (ROOT/'wotw.ini').read_bytes()==(a.baseline_source/'wotw.ini').read_bytes()
    protected=json.loads((a.preserved/'SHA256.json').read_text())
    for n,row in protected.items():assert sha(a.preserved/n)==row['sha256']
    row={'passed':True,'candidate_elf_sha256':eh,'changed_runtime_sources':changed,'unchanged_runtime_source_files':len(tracked)-len(changed),
        'accepted_ai_pairing_controls_profiles_jit_audio_geometry_preserved':True,'protected_expert_verified':protected,'tracked_source_sha256':tracked,'physical_switch_verified':False}
    (a.out/'conservation.json').write_text(json.dumps(row,indent=2)+'\n');print(json.dumps({'passed':True,'gates':7}))
if __name__=='__main__':main()
