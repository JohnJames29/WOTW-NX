"""Production M2/M1 policy/filter commands followed by owned x86 animation
selection/commit. Motion, resource I/O and hit-contact generation are boundaries.
Damage cases execute the original health routine and its real return callback.
These are integrated replays, not full matches or physical hardware acceptance.
"""
import argparse,hashlib,json,re,struct
from pathlib import Path
from corrective081b_live_bridge_tests import Rig
from corrective081b_io import Files
from expert081_original_tests import Original

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','image','trampolines','native-log','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();image=a.image.read_bytes();meta=json.loads(re.search(r'BRIDGE_MAP (.*)',a.native_log.read_text()).group(1));rows=[]
    for native in (True,False):
        r=Rig(a.candidate,image,a.trampolines.read_bytes(),meta,native);e=r.e;u=r.u
        files=Files(e);u.mem_write(files.profiles()+256,struct.pack('<i',-1))
        human=r.master+0x4e0;cpu=human+0x7080;descriptor=0x2600000;targetslot=0x2601000
        r.p(r.master+0x1c8e4,'B',2);r.p(r.master+0x1c8ec,'I',0x2700000)
        for i,f in enumerate((human,cpu)):
            r.p(f+0x7023,'2B',1,1);r.p(f+0x7074,'B',i);r.p(f+0x701c,'B',i);r.p(f+0x701e,'B',i);r.p(f+0x7020,'B',0 if i==0 else 0x63)
            r.p(f+0x559c,'f',100);r.p(f+0x6c8c,'f',.5);r.p(f+0x556f,'B',0x63);r.p(f+0x5510,'B',9);r.p(f+0x7072,'H',65535)
        r.p(cpu+0x109c,'I',cpu);r.p(cpu+0x10b0,'I',targetslot);r.p(targetslot,'I',human);r.p(cpu+0x10b4,'I',descriptor)
        r.p(cpu+0x1100,'I',cpu+0x6f9c);r.p(cpu+0x5574,'I',human);r.p(cpu+0x7038,'I',human)
        r.p(cpu+0x584+0x64,'I',targetslot);r.global_('L16gMatchDifficultyE',3);u.mem_write(e.symbol('L11gMatchReadyE'),b'\1')
        r.write(0x42ed8,b'\xe9'+struct.pack('<i',0x43594-0x42edd))
        r.write(0x435cb,b'\xe9'+struct.pack('<i',0x18000-0x435d0))
        r.write(0x34150,bytes.fromhex('b863000000 c20800'))
        r.write(0x17700,bytes.fromhex('d9ee e9')+struct.pack('<i',0x42ece-0x17707))
        sequences={}
        for name,distance in [('ground',1.),('aerial',2.)]:
            e.call(e.symbol('loadAdaptiveModel'));r.global_('L16gMatchDifficultyE',3)
            r.p(cpu+0x5508,'I',0);r.p(cpu+0x7068,'I',0);original=Original(image);original.p(original.master+0x4e0+0x7074,'B',1)
            state=9;clock=0;states=[];airTicks=0
            for tick in range(90):
                r.p(human+0x6f9c,'3f',distance,0,0);r.p(human+0x5510,'B',0x14 if name=='ground' else 9)
                r.p(cpu+0x5510,'B',state);r.p(cpu+0x868+0x4c90,'f',clock);r.p(cpu+0x7078,'B',min(airTicks,255))
                r.global_('L10gSwapCountE',tick);r.p(r.stack+0x24,'2I',0,0);r.p(r.stack+0x2c,'f',1);r.p(r.stack+0x34,'f',0)
                r.run(0x17700,regs={6:cpu})
                command=r.g(cpu+0x7060,'I')|(r.g(cpu+0x7064,'I')<<32)
                nextState=original.select(state,command,clock)
                if nextState!=255 and nextState!=state:
                    original.commit(nextState);state=nextState;clock=0;states.append(state)
                else:clock+=1
                if state==0xc:airTicks+=1
                if (name=='ground' and state in (2,5)) or (name=='aerial' and state in (0x1c,0x1d)):break
            if name=='ground':assert states in ([0,1,2],[3,4,5]),(native,name,states)
            else:assert states in ([0xc,0xd,0x1c],[0xc,0xd,0x1d]),(native,name,states)
            sequences[name]=states;print('actual-animation-sequence',native,name,states,flush=True)
        weaponStates={}
        r.p(human+0x6f9c,'3f',1,0,0);r.p(human+0x5510,'B',9);r.p(cpu+0x5510,'B',9);r.p(cpu+0x5508,'I',0);r.p(cpu+0x556f,'B',0)
        for kind in range(14):
            e.call(e.symbol('loadAdaptiveModel'));r.p(cpu+0x5570,'B',kind)
            for tick in range(15):
                r.global_('L10gSwapCountE',tick);r.p(r.stack+0x24,'2I',0,0);r.p(r.stack+0x2c,'f',1);r.p(r.stack+0x34,'f',0);r.run(0x17700,regs={6:cpu})
                command=r.g(cpu+0x7060,'I')|(r.g(cpu+0x7064,'I')<<32)
                nextState=original.select(9,command,0)
                if nextState in (0x1e,0x21,0x24):original.commit(nextState);weaponStates[kind]=nextState;break
        assert weaponStates,(native,'all original weapon filters rejected expert commands')
        throwStates={};r.p(human+0x6f9c,'3f',3,0,0)
        for kind in range(14):
            e.call(e.symbol('loadAdaptiveModel'));r.p(cpu+0x5570,'B',kind)
            for tick in range(15):
                r.global_('L10gSwapCountE',tick);r.p(r.stack+0x24,'2I',0,0);r.p(r.stack+0x2c,'f',1);r.p(r.stack+0x34,'f',0);r.run(0x17700,regs={6:cpu})
                command=r.g(cpu+0x7060,'I')|(r.g(cpu+0x7064,'I')<<32)
                nextState=original.select(9,command,0)
                if nextState==0x12:original.commit(nextState);throwStates[kind]=nextState;break
        assert throwStates,(native,'all original weapon filters rejected expert throw')
        r.p(cpu+0x556f,'B',0x63)
        # Tournament -> Challenge uses the full original main-menu update. The
        # targeted Challenge entry clears only the stale factory mode flag.
        r.p(r.master+0x4d8,'I',0x2500000);r.p(0x250005a,'B',1);r.p(r.obj+0x10,'I',0)
        r.p(r.obj,'I',image.find(struct.pack('<I',0x212d0),0xe0000)-0x10);r.events={1:True}
        r.p(r.obj+4,'I',r.obj+0x128);r.run(0x212d0);assert r.g(r.fe+0x508,'B')==1
        r.p(r.obj+4,'I',r.obj+0x20);r.run(0x212d0);assert r.g(r.fe+0x508,'B')==0
        assert struct.unpack('<I',u.mem_read(e.symbol('L12gCombatDepthE'),4))[0]==0
        # Normal health constructor, original subtraction, accepted return and
        # exact owner attribution. Visual dust/bookkeeping are explicit stubs.
        r.write(0x317e0,bytes.fromhex('c20800'));r.write(0x70590,bytes.fromhex('c20400'))
        r.write(0x3acc5,b'\xe8'+struct.pack('<i',0x45be0-0x3acca))
        r.write(0x3acca,b'\xe9'+struct.pack('<i',0x18000-0x3accf))
        health=[]
        for level in (3,4):
            r.global_('L16gMatchDifficultyE',level)
            for owner,victim,amount in [(cpu,human,25 if level==4 else 20),(human,cpu,15 if level==4 else 20)]:
                r.p(victim+0x559c,'f',100);r.p(victim+0x5594,'B',0);r.p(victim+0x55a8,'B',0)
                actor=owner+0x868;r.p(actor+0x834,'I',owner)
                code=b'\xbe'+struct.pack('<I',actor)+b'\xb9'+struct.pack('<I',victim+0x5578)+bytes.fromhex('6a01 680000a041 e9')
                code+=struct.pack('<i',0x3acc5-(0x17780+len(code)+4));r.write(0x17780,code)
                e.call(e.symbol('EngineInvalidateCode'),0x17780,len(code));r.run(0x17780)
                assert r.g(victim+0x559c,'f')==100-amount,(native,level,amount,r.g(victim+0x559c,'f'))
                assert struct.unpack('<I',u.mem_read(e.symbol('L12gCombatDepthE'),4))[0]==0
                health.append(100-r.g(victim+0x559c,'f'))
        rows.append({'tier':'M2' if native else 'M1','production_commands_and_original_animation_sequences':sequences,'original_weapon_types_with_accepted_chain_start':weaponStates,'original_weapon_types_with_accepted_throw':throwStates,'original_tournament_then_challenge_clears_factory_flag':True,'actual_health_loss_and_balanced_return_callbacks':health})
    assert rows[0]['production_commands_and_original_animation_sequences']==rows[1]['production_commands_and_original_animation_sequences']
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'runs':rows,'scope':__doc__,'physical_switch_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
