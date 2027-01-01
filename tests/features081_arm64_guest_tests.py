"""Integrated production ARM64 feature hooks on explicit guest-state fixtures."""
import argparse,hashlib,json,math,random,struct
from pathlib import Path
from jit_workload_tests import setup

def main():
    p=argparse.ArgumentParser();p.add_argument('--candidate',type=Path,required=True);p.add_argument('--image',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    e=setup(a.candidate);u=e.uc;u.hook_del(e.counter_hook);u.mem_map(e.RAM+0x200000,0x3e00000)
    e.call(e.symbol('EngineSetGuestWindow'),0x10000,e.RAM,0x4000000);u.mem_write(e.RAM,a.image.read_bytes()[0x10000:])
    def put(va,fmt,*values):u.mem_write(e.RAM+va-0x10000,struct.pack(fmt,*values))
    def get(va,fmt):return struct.unpack(fmt,u.mem_read(e.RAM+va-0x10000,struct.calcsize(fmt)))[0]
    source=(Path(__file__).resolve().parents[1]/'source/runtime/platform/feature_guest.inc').read_text()
    assert 'H_FeatureText=80' in source
    master=0x2000000;human=master+0x4e0;cpu=human+0x7080;stack=0x2f00000;anim=0x2e00000
    put(0x15c470c,'<I',master);put(master+0x1c8e4,'<B',4)
    for i in range(4):
        f=human+i*0x7080;put(f+0x7023,'<B',int(i<2));put(f+0x7024,'<B',int(i<2));put(f+0x7074,'<B',int(i!=0));put(f+0x701c,'<B',i)
        put(f+0x559c,'<f',100.);put(f+0x55a4,'<f',100.);put(f+0x5578,'<B',i);put(f+0x6c8c,'<f',.5);put(f+0x556f,'<B',0x63)
    tramp=e.symbol('L18gFeatureTrampolineE');u.mem_write(tramp,struct.pack('<32I',*[0x3000000+i*32 for i in range(32)]))
    difficulty=e.symbol('L11gDifficultyE');entry=e.symbol('L14platformEscapeERN2tj6engine8CpuStateE')
    def level(n):
        u.mem_write(difficulty,struct.pack('<I',n));put(0x16a269,'<B',min(n,2));hook(93)
        for i in range(4):
            f=human+i*0x7080;put(f+0x559c,'<f',100.);put(f+0x55a4,'<f',100.);hook(85,esi=f+0x5578)
        hook(105)
    def hook(id,ecx=0,esi=0,edi=0):
        state=bytearray(276);struct.pack_into('<I',state,4,ecx);struct.pack_into('<I',state,16,stack);struct.pack_into('<I',state,24,esi);struct.pack_into('<I',state,28,edi);struct.pack_into('<II',state,32,id,0x246);u.mem_write(e.CPU,bytes(state))
        assert e.call(entry,e.CPU)==1
        assert struct.unpack('<I',u.mem_read(e.CPU+36,4))[0]==0x246
    level(4)
    hook(90);assert get(human+0x559c,'<f')==75. and get(cpu+0x559c,'<f')==125.
    put(cpu+0x559c,'<f',55.);hook(90);assert get(cpu+0x559c,'<f')==55.
    rng=random.Random(810);checks=0
    for selected in range(5):
        level(selected)
        for owner in (human,cpu):
            put(anim+0x834,'<I',owner)
            for amount in [0.,-1.,20.,.125,math.inf,-math.inf,math.nan]+[rng.uniform(.001,1000.) for _ in range(100)]:
                raw=struct.pack('<f',amount);amount=struct.unpack('<f',raw)[0];put(stack,'<I',0x3acca);u.mem_write(e.RAM+stack+4-0x10000,raw);hook(86,esi=anim,ecx=(cpu if owner==human else human)+0x5578)
                actual=bytes(u.mem_read(e.RAM+stack+4-0x10000,4));factor=(.75 if owner==human else 1.25) if selected==4 and math.isfinite(amount) and amount>0 else 1.
                assert actual==(struct.pack('<f',amount*factor) if factor!=1 else raw);checks+=1
    level(4);put(stack,'<I',0x12345678);hp=get(cpu+0x559c,'<f');hook(88)
    assert get(human+0x559c,'<f')==100. and get(cpu+0x559c,'<f')==hp*100/125
    hook(89);assert get(human+0x559c,'<f')==75. and get(cpu+0x559c,'<f')==hp
    # Native production tactical hook, with identical observed states for both
    # levels. Only past world observations enter the delayed shared decision.
    traces=[]
    put(cpu+0x584+0x64,'<I',0x2b00000);put(0x2b00000,'<I',human)
    for selected in (3,4):
        e.call(e.symbol('loadAdaptiveModel'));level(selected);hook(85,esi=cpu+0x5578);trace=[]
        for tick in range(180):
            put(0x15c4710,'<I',0);u.mem_write(e.symbol('L10gSwapCountE'),struct.pack('<I',tick));put(human+0x6f9c,'<3f',1.,0.,0.);put(cpu+0x6f9c,'<3f',0.,0.,0.)
            put(human+0x5510,'<B',0 if tick%90<45 else 0x15);put(cpu+0x5510,'<B',0x15);put(stack+0x24,'<I',0);put(stack+0x2c,'<f',.5);put(stack+0x34,'<f',0.)
            hook(84,esi=cpu);trace.append((get(stack+0x24,'<I',),get(stack+0x2c,'<f'),get(stack+0x34,'<f')))
        assert not any(x[0] for x in trace[:12]) and any(x[0] for x in trace[12:]),(selected,trace[:20]);traces.append(trace)
    assert traces[0]==traces[1]
    starts=sum(bool(row[0]&0x1b) for row in traces[0]);releases=sum((row[0]&0xe0)==0xe0 for row in traces[0]);assert starts>0 and releases>0
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'production_arm64_damage_cases':checks,'all_five_levels_checked':True,'health_caps_once_and_hud_restore':True,'advanced_ai_identical_trace_ticks':180,'actual_primary_attack_requests':starts,'actual_attack_release_groups':releases,'delayed_visible_world_response':True,'guest_flags_preserved':True,'execution':'Actual integrated ARM64 platformEscape feature hooks; explicit guest-world fixtures and host heap/stdio boundaries','complete_game_or_switch_tested':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
