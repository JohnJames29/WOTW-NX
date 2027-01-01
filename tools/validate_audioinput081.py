"""Validate retained AI/pairing and targeted audio/shoulder source changes."""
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
    expected={'source/main.cpp','source/runtime/platform/gameplay_shoulders.h','source/runtime/snd/switch_audio.cpp','source/runtime/snd/switch_audio.h'}
    assert set(changed)==expected,changed
    now=(ROOT/'source/main.cpp').read_text();old=(a.baseline_source/'source/main.cpp').read_text()
    def function(text,name):
        start=text.index(name+'(');brace=text.index('{',start);depth=1;i=brace+1
        while depth:depth+=(text[i]=='{')-(text[i]=='}');i+=1
        return text[start:i]
    # Compare exact definition regions, including the unchanged linked applet route.
    for first,last in [('static uint32_t connectedControllers(){','static bool probeGuest('),
                       ('static bool showControllerPairing(unsigned maxPlayers,unsigned humans){','static bool probeGuest('),
                       ('static bool gameHostPoll(uint64_t guestSteps, uint32_t eip){','static tj::platform::ControllerSample playerSample(')]:
        assert now.split(first,1)[1].split(last,1)[0]==old.split(first,1)[1].split(last,1)[0],first
    reviewed=now.replace('#include "runtime/platform/gameplay_shoulders.h"\n','')
    reviewed=reviewed.replace('    static tj::platform::GameplayShoulders shoulders[4];\n    auto raw=playerSample(port);auto sample=tj::platform::OrientController(raw);','    auto sample=tj::platform::OrientController(playerSample(port));')
    reviewed=reviewed.replace('raw.buttons=sample.buttons=0;sample.lx=sample.ly=sample.rx=sample.ry=0;shoulders[port].Reset();','sample.buttons=0;sample.lx=sample.ly=sample.rx=sample.ry=0;')
    reviewed=reviewed.replace('    sample.buttons=shoulders[port].Apply(sample.buttons,raw.buttons,raw.style,gControllerEpoch,gSwapCount);\n','')
    reviewed=reviewed.replace('    static uint64_t audioMatch=~0ull,audioReset=~0ull;\n    if(audioMatch!=gMatchEpoch||audioReset!=gRoundResets||(gSwapCount%150u)==0){\n        audioMatch=gMatchEpoch;audioReset=gRoundResets;tj::snd::AudioCheckpoint(gMatchEpoch,gRoundResets,featureScreen());\n    }\n','')
    reviewed=reviewed.replace('0.81.0 audio and controls stability experimental','0.81.0 stability experimental')
    assert reviewed==old,'main.cpp differs outside reviewed shoulder/diagnostic/banner edits'
    for rel in ['adaptive_ai.h','expert_combat.h','feature_guest.inc','controller_mapping.h','controller_slots.h','profile_store.cpp','profile_store.h','host_menu.cpp','host_menu.h','profile_overlay.inc','range_allocator.h','virtual_memory.h','bridge_memory.h','memory_diagnostics.inc']:
        n='source/runtime/platform/'+rel;assert (ROOT/n).read_bytes()==(a.baseline_source/n).read_bytes(),n
    # All packet composition after the shoulder adjustment remains original:
    # face controls, title confirmation, axes and packet numbering.
    assert now.split('    u64 buttons=sample.buttons;uint8_t st[24]{};',1)[1].split('static uint32_t platformArgReadCount',1)[0]==old.split('    u64 buttons=sample.buttons;uint8_t st[24]{};',1)[1].split('static uint32_t platformArgReadCount',1)[0]
    assert (ROOT/'wotw.ini').read_bytes()==(a.baseline_source/'wotw.ini').read_bytes()
    protected=json.loads((a.preserved/'SHA256.json').read_text())
    for n,row in protected.items():assert sha(a.preserved/n)==row['sha256']
    row={'passed':True,'candidate_elf_sha256':eh,'changed_runtime_sources':changed,'unchanged_runtime_source_files':len(tracked)-len(changed),
        'accepted_ai_pairing_faces_profiles_jit_geometry_memory_preserved':True,'protected_stability_verified':protected,'tracked_source_sha256':tracked,'physical_switch_verified':False}
    (a.out/'conservation.json').write_text(json.dumps(row,indent=2)+'\n');print(json.dumps({'passed':True,'gates':7}))
if __name__=='__main__':main()
