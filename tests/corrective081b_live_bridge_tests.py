"""Production Run -> emitted/threaded x86 -> real feature callbacks.
Original menu code/private trampolines are supplied by the owner. HID semantic
events, audio UI clicks and Horizon applet service are explicit boundaries.
"""
import argparse,hashlib,json,re,struct
from pathlib import Path
from jit_workload_tests import setup
from corrective081b_io import Files
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *
ROOT=Path(__file__).resolve().parents[1]

class Rig:
    obj=0x3100000;master=0x2000000;fe=0x2100000;stack=0x3200000
    def __init__(self,path,image,tramp,meta,native=True):
        self.e=e=setup(path,jit_available=native);self.u=u=e.uc;u.hook_del(e.counter_hook)
        u.mem_map(e.RAM+0x200000,0x3e00000)
        e.call(e.symbol('EngineSetGuestWindow'),0x10000,e.RAM,0x4000000)
        e.call(e.symbol('EngineSetExecRange'),0x10000,0x3400000)
        u.mem_write(e.RAM,image[0x10000:]);self.write(0x3000000,tramp)
        u.mem_write(e.symbol('L18gFeatureTrampolineE'),struct.pack('<32I',*meta['trampolines']))
        u.mem_write(e.symbol('L15gFeatureStringsE'),struct.pack('<I',meta['strings']))
        # Install exactly the production signature/ID list, using private bytes.
        source=(ROOT/'source/runtime/platform/feature_guest.inc').read_text()
        value=80;ids={}
        for item in source.split('enum FeatureHook : uint32_t {',1)[1].split('};',1)[0].split(','):
            parts=item.strip().split('=');name=parts[0].strip()
            if len(parts)>1:value=int(parts[1])
            ids[name]=value;value+=1
        for address,name in re.findall(r'featureHook\((0x[0-9A-Fa-f]+),(H_\w+),',source):
            at=int(address,16);self.write(at,b'\xe9'+struct.pack('<I',((0xf1000000|ids[name])-(at+5))&0xffffffff))
        self.events={};self.native_pairs=[];self.pair_result=0
        self.p(self.master+0x4d4,'I',self.fe);self.p(0x15c470c,'I',self.master)
        self.p(self.master+0x4bc,'I',0x2400000);self.p(0x184661,'B',3)
        # Semantic input driver calls return to the real original menu. These
        # cannot use the optimized F1 ABI; F2 deliberately returns via dispatcher.
        for at in (0x13470,0x13590,0x13700,0x705e0):
            target=0xf2000000|at;self.write(at,b'\xe9'+struct.pack('<I',(target-at-5)&0xffffffff))
        platform=e.symbol('L14platformEscapeERN2tj6engine8CpuStateE')
        kernel=e.symbol('kernelEscape')
        def host(uc,at,size,data):
            state=uc.reg_read(UC_ARM64_REG_X0);pc=struct.unpack('<I',uc.mem_read(state+32,4))[0]
            if pc&0xffff0000==0xf1000000:uc.reg_write(UC_ARM64_REG_PC,platform);return
            assert pc&0xfff00000==0xf2000000,hex(pc)
            va=pc&0xfffff;sp=struct.unpack('<I',uc.mem_read(state+16,4))[0];ret=self.g(sp,'I')
            argc=0;result=0
            if va==0x13470:
                key,port=self.g(sp+4,'I'),self.g(sp+8,'I');result=int(port==0 and self.events.get(key,False));argc=8
            elif va==0x13590:result=int(self.g(sp+4,'I')<2);argc=4
            elif va==0x13700:argc=4
            elif va==0x705e0:argc=4
            uc.mem_write(state,struct.pack('<I',result));uc.mem_write(state+16,struct.pack('<I',sp+4+argc));uc.mem_write(state+32,struct.pack('<I',ret))
            uc.reg_write(UC_ARM64_REG_X0,1);uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_X30))
        u.hook_add(UC_HOOK_CODE,host,begin=kernel,end=kernel);e.call(e.symbol('EngineSetHostEscape'),kernel)
        def pair(uc,at,size,data):
            arg=uc.reg_read(UC_ARM64_REG_X1);record=bytes(uc.mem_read(arg,6));assert record[0]==1 and record[2:5]==b'\1\1\1'
            assert uc.reg_read(UC_ARM64_REG_X2)==0 # direct ControllerSupport, no qlaunch landing menu
            self.native_pairs.append(record[1]);uc.mem_write(uc.reg_read(UC_ARM64_REG_X0),struct.pack('<b3xI',2,0))
            uc.reg_write(UC_ARM64_REG_X0,self.pair_result);uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_X30))
        at=e.symbol('hidLaShowControllerSupportForSystem');u.hook_add(UC_HOOK_CODE,pair,begin=at,end=at)
        players=e.symbol('L8gPlayersE')
        def pads(uc,at,size,data):
            pointer=uc.reg_read(UC_ARM64_REG_X0)
            if players<=pointer<players+224:
                uc.mem_write(pointer+4,struct.pack('<II',1,1));uc.mem_write(pointer+16,bytes(32))
            uc.reg_write(UC_ARM64_REG_X0,0);uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_X30))
        at=e.symbol('padUpdate');u.hook_add(UC_HOOK_CODE,pads,begin=at,end=at)
        self.p(self.obj+0x120,'B',0);self.p(self.obj+0x1a4,'B',0);self.p(self.obj+4,'I',self.obj+0x1a8)
    def write(self,at,data):self.u.mem_write(self.e.RAM+at-0x10000,data)
    def p(self,at,fmt,*v):self.write(at,struct.pack('<'+fmt,*v))
    def g(self,at,fmt):return struct.unpack('<'+fmt,self.u.mem_read(self.e.RAM+at-0x10000,struct.calcsize('<'+fmt)))[0]
    def global_(self,name,value):self.u.mem_write(self.e.symbol(name),struct.pack('<I',value))
    def run(self,start,stop=0x18000,regs=None,budget=100000):
        e=self.e;u=self.u;values=[0,self.obj,0,0,self.stack,0,0,0]
        if regs:
            for r,v in regs.items():values[r]=v
        state=bytearray(276);struct.pack_into('<8I',state,0,*values);struct.pack_into('<II',state,32,start,2)
        struct.pack_into('<H',state,40,0x27f);struct.pack_into('<H',state,48,0xffff)
        self.p(self.stack,'I',stop);u.mem_write(e.CPU,bytes(state));u.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
        e.call(e.symbol('_ZN2tj6engine3RunERNS0_8CpuStateEjm'),e.CPU,stop,budget)
        result=struct.unpack('<III4xQ',u.mem_read(e.CPU+0x2000,24));assert result[0]==0,(hex(start),result)
        return struct.unpack('<8I',u.mem_read(e.CPU,32))
    def state(self):return bytes(self.u.mem_read(self.e.CPU,276))

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','image','trampolines','native-log','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();meta=json.loads(re.search(r'BRIDGE_MAP (.*)',a.native_log.read_text()).group(1))
    image=a.image.read_bytes();tramp=a.trampolines.read_bytes();rows=[]
    for native in (True,False):
        r=Rig(a.candidate,image,tramp,meta,native);checks=0
        # Full ORIGINAL FightSettings update receives each direction through the
        # input driver and executes the real hook via production M2/M1 routing.
        for initial in range(5):
            r.global_('L11gDifficultyE',initial);r.p(0x16a269,'B',min(initial,2));r.run(0x27a70)
            current=initial
            for step in range(40):
                direction=-1 if step%7<3 else 1;r.events={3:direction<0,4:direction>0}
                r.p(r.obj+4,'I',r.obj+0x1a8);r.run(0x27e50)
                current=(current+direction)%5
                assert r.g(r.obj+0x224,'B')==(0x45,0x46,0x47,0xe3,0xe4)[current],(native,initial,step,current,r.g(r.obj+0x224,'B'))
                assert r.g(r.obj+0x228,'B')==min(current,2);checks+=1
        # Dynamic jumps use the same full-state feature ABI, not only static stubs.
        print('original-menu-updates', 'M2' if native else 'M1', checks, flush=True)
        files=Files(r.e);profiles=files.profiles();r.u.mem_write(profiles+256,struct.pack('<i',0));r.u.mem_write(profiles+64+2*48,b'\1')
        committed=0
        for initial in range(5):
            r.global_('L11gDifficultyE',initial);r.p(0x16a269,'B',min(initial,2));r.run(0x27a70)
            r.events={4:True};r.p(r.obj+4,'I',r.obj+0x1a8);r.run(0x27e50);want=(initial+1)%5
            r.events={1:True};r.p(r.obj+4,'I',r.obj+0x334);r.run(0x27e50)
            assert files.files['_PROFILES/slot1/difficulty.dat']==b'WDF1'+bytes([want,want^0xa5,0,0])
            assert r.g(0x16a269,'B')==min(want,2)
            # Restarted host preference state and a conflicting original save:
            # all five sidecar values remain authoritative after profile load.
            r.global_('L11gDifficultyE',1);r.u.mem_write(r.e.symbol('gDifficultyPreferenceLoadedE'),b'\0')
            assert r.e.call(r.e.symbol('activateProfile'),0);r.p(0x16a269,'B',2);r.events={};r.run(0x27a70)
            assert r.g(r.obj+0x224,'B')==(0x45,0x46,0x47,0xe3,0xe4)[want]
            r.run(0x27e50);assert r.g(r.obj+0x224,'B')==(0x45,0x46,0x47,0xe3,0xe4)[want];committed+=1
        for slot,want in enumerate((0,1,3,4)):
            r.u.mem_write(profiles+256,struct.pack('<i',slot));assert r.e.call(r.e.symbol('chooseDifficulty'),want)
        for slot,want in enumerate((0,1,3,4)):
            assert r.e.call(r.e.symbol('activateProfile'),slot)
            assert struct.unpack('<I',r.u.mem_read(r.e.symbol('L11gDifficultyE'),4))[0]==want
        # Use the actual font hook, whose continuation is not already linked by
        # the menu workload. Run's requested stop is a dispatcher boundary, not
        # an instrumentation breakpoint inside a warmed native chain.
        colors=r.obj+0x900;r.p(colors,'4I',7,8,9,40)
        code=b'\xbb'+struct.pack('<I',colors)+bytes.fromhex('b802000000 b9680000f1 ffe1')
        r.write(0x17000,code);r.e.call(r.e.symbol('EngineInvalidateCode'),0x17000,len(code));r.run(0x17000,0x165ef)
        assert tuple(r.g(r.stack+0x34+i*4,'I') for i in range(4))==(255,36,24,40)
        # Main menu -> original FE manager -> native system applet, with pads
        # already connected. No custom menu, chord or second confirmation.
        r.p(r.master+0x4d8,'I',0x2500000);r.p(0x250005a,'B',1);r.p(r.obj+0x10,'I',0)
        main_vtable=image.find(struct.pack('<I',0x212d0),0xe0000)-0x10;assert main_vtable>0xe0000;r.p(r.obj,'I',main_vtable)
        for choice,tournament in [(0xa4,0),(0x128,1)]:
            r.p(r.fe,'I',4);r.p(r.fe+0x14,'I',r.obj);r.p(r.fe+0x5c,'B',0);r.p(r.fe+0x50c,'I',4)
            r.p(r.obj+4,'I',r.obj+choice);r.events={1:True};before=len(r.native_pairs)
            state=r.run(0x1d3e0,0x1d4d7,{1:r.fe})
            assert len(r.native_pairs)==before+1 and r.native_pairs[-1]==4
            assert r.g(r.fe+0x508,'B')==tournament and state[7]==11
        r.p(r.fe,'I',4);r.events={};before=len(r.native_pairs);r.run(0x1d3e0,0x1d4d7,{1:r.fe});assert len(r.native_pairs)==before
        # Cancelled applet keeps the old screen. It does not disconnect pads.
        r.events={1:True};r.p(r.obj+4,'I',r.obj+0xa4);r.pair_result=0x1234
        state=r.run(0x1d3e0,0x1d4d7,{1:r.fe});assert state[7]==4;r.pair_result=0
        r.p(r.fe,'I',11);r.p(r.fe+0x30,'I',r.obj);r.p(r.fe+0x508,'B',1)
        for active,want in [(2,2),(2,2),(4,4)]:
            for i in range(4):r.p(r.obj+0x2dd8+i*0x84,'B',0 if i<active else 2)
            before=len(r.native_pairs);capacity=struct.unpack('<I',r.u.mem_read(r.e.symbol('L24gPlayableControllerSlotsE'),4))[0]
            code=b'\xbd'+struct.pack('<I',r.fe)+bytes.fromhex('b810000000 e9')+struct.pack('<I',(0x1d4d2-(0x17100+15))&0xffffffff)
            r.write(0x17100,code);r.e.call(r.e.symbol('EngineInvalidateCode'),0x17100,len(code));r.run(0x17100,0x1d4d7)
            assert len(r.native_pairs)==before+int(capacity!=want)
            assert struct.unpack('<I',r.u.mem_read(r.e.symbol('L24gPlayableControllerSlotsE'),4))[0]==want
        rows.append({'mode':'M2' if native else 'M1','complete_original_menu_updates':checks,'confirmed_original_menu_selections':committed,'all_five_initial_values':True,'both_directions':True,'reopen_restart_and_four_profile_preferences':True,'dynamic_feature_call_checked':True,'original_quick_game_and_tournament_launch_native_applet':True,'cancellation_stays_on_previous_screen':True,'tournament_two_and_four_playable_slots':True,'unchanged_selection_does_not_relaunch':True})
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'runs':rows,'physical_switch_verified':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
