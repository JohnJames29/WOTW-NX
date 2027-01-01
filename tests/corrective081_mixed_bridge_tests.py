"""Original x86 menu/font/combat with actual integrated ARM64 feature hooks.
Storage/stdio/heap are host service boundaries; this is not full game emulation.
All retail bytes are supplied privately and never included in the distribution.
"""
import argparse,hashlib,json,struct,re
from pathlib import Path
from unicorn import Uc,UC_ARCH_X86,UC_MODE_32,UC_HOOK_CODE
from unicorn.x86_const import *
from unicorn.arm64_const import *
from jit_workload_tests import setup

def main():
    p=argparse.ArgumentParser()
    for key in ('candidate','image','trampolines','native-log','report'):p.add_argument('--'+key,type=Path,required=True)
    a=p.parse_args();image=a.image.read_bytes();meta=json.loads(re.search(r'BRIDGE_MAP (.*)',a.native_log.read_text()).group(1))
    e=setup(a.candidate);arm=e.uc;arm.hook_del(e.counter_hook);arm.mem_map(e.RAM+0x200000,0x3e00000)
    e.call(e.symbol('EngineSetGuestWindow'),0x10000,e.RAM,0x4000000)
    u=Uc(UC_ARCH_X86,UC_MODE_32);u.mem_map(0x10000,0x3400000-0x10000);u.mem_map(0xf1000000,0x1000)
    u.mem_write(0x10000,image[0x10000:]);u.mem_write(0x3000000,a.trampolines.read_bytes())
    arm.mem_write(e.RAM,image[0x10000:]);arm.mem_write(e.RAM+0x3000000-0x10000,a.trampolines.read_bytes())
    arm.mem_write(e.symbol('L18gFeatureTrampolineE'),struct.pack('<32I',*meta['trampolines']))
    arm.mem_write(e.symbol('L15gFeatureStringsE'),struct.pack('<I',meta['strings']))
    # A selected profile with initialized empty SSO root; actual storage commit is
    # a controlled success/failure boundary. Native tests exercise real files.
    profiles=e.symbol('9gProfilesE');arm.mem_write(profiles,struct.pack('<QQ',profiles+16,0));arm.mem_write(profiles+16,b'\0');arm.mem_write(profiles+256,struct.pack('<i',0))
    persisted=True
    def disk(uc,at,size,data):uc.reg_write(UC_ARM64_REG_X0,int(persisted));uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_X30))
    at=e.symbol('AtomicWriteFile');arm.hook_add(UC_HOOK_CODE,disk,begin=at,end=at)
    entry=e.symbol('L14platformEscapeERN2tj6engine8CpuStateE');difficulty=e.symbol('L11gDifficultyE')
    stack=0x3200000;obj=0x3100000;master=0x2000000;human=master+0x4e0;cpu=human+0x7080;anim=0x2e00000;fe=0x2100000;stop=0x3300000
    regs=[UC_X86_REG_EAX,UC_X86_REG_ECX,UC_X86_REG_EDX,UC_X86_REG_EBX,UC_X86_REG_ESP,UC_X86_REG_EBP,UC_X86_REG_ESI,UC_X86_REG_EDI]
    regions=[(stack-0x1000,0x2000),(obj,0x1000),(master,0x1c940),(0x16a1f8,0x74),(anim,0x1000),(0x114c18,8),(0x15c470c,4)]
    def put(at,fmt,*values):u.mem_write(at,struct.pack(fmt,*values))
    def get(at,fmt):return struct.unpack(fmt,u.mem_read(at,struct.calcsize(fmt)))[0]
    def invoke(id):
        for at,n in regions:arm.mem_write(e.RAM+at-0x10000,bytes(u.mem_read(at,n)))
        state=bytearray(276);struct.pack_into('<8I',state,0,*[u.reg_read(r) for r in regs]);struct.pack_into('<II',state,32,id,u.reg_read(UC_X86_REG_EFLAGS));arm.mem_write(e.CPU,bytes(state))
        assert e.call(entry,e.CPU)==1,('hook rejected',id)
        state=bytes(arm.mem_read(e.CPU,276))
        for at,n in regions:u.mem_write(at,bytes(arm.mem_read(e.RAM+at-0x10000,n)))
        for r,v in zip(regs,struct.unpack_from('<8I',state)):u.reg_write(r,v)
        u.reg_write(UC_X86_REG_EFLAGS,struct.unpack_from('<I',state,36)[0]);return struct.unpack_from('<I',state,32)[0]
    def bridge(uc,at,size,data):uc.reg_write(UC_X86_REG_EIP,invoke(at&0xffff))
    u.hook_add(UC_HOOK_CODE,bridge,begin=0xf1000050,end=0xf100006f)
    for va,id in [(0x19910,80),(0x27b84,81),(0x28073,83),(0x27f97,98),(0x28153,99),(0x16181,104),(0x4625b,85)]:
        u.mem_write(va,b'\xe9'+struct.pack('<I',((0xf1000000|id)-(va+5))&0xffffffff))
    def run(start,end):
        u.emu_start(start,end,count=20000);assert u.reg_read(UC_X86_REG_EIP)==end,(hex(start),hex(u.reg_read(UC_X86_REG_EIP)))
    put(0x15c470c,'<I',master);put(master+0x4d4,'<I',fe);put(master+0x1c8e4,'<B',2);put(0x114c18,'<B',0)
    def text(index):
        u.reg_write(UC_X86_REG_ESP,stack);put(stack,'<II',stop,index);run(0x19910,stop)
        pointer=u.reg_read(UC_X86_REG_EAX);return bytes(u.mem_read(pointer,32)).split(b'\0')[0]
    checks=0
    for initial in range(5):
        arm.mem_write(difficulty,struct.pack('<I',initial));put(0x16a269,'<B',min(initial,2));u.reg_write(UC_X86_REG_ESI,obj);u.reg_write(UC_X86_REG_ESP,stack)
        run(0x27b84,0x27bd6);current=initial
        for n in range(200):
            direction=-1 if n%7<3 else 1;current=(current+direction)%5
            u.reg_write(UC_X86_REG_ESI,obj);u.reg_write(UC_X86_REG_EAX,obj+0x1a8);u.reg_write(UC_X86_REG_EBX,direction&0xffffffff)
            run(0x27f8d,0x27fb6);run(0x28153,0x2817a)
            label=get(obj+0x224,'<B');assert label==(0x45,0x46,0x47,0xe3,0xe4)[current]
            assert get(obj+0x228,'<B')==min(current,2)
            s=text(label);assert (s==b'\x072EXTREME\x070' if current==3 else s==b'\x072UNFAIR\x070' if current==4 else b'EXTREME' not in s and b'UNFAIR' not in s)
            checks+=1
        u.reg_write(UC_X86_REG_ESI,obj);run(0x2806d,0x28079)
        assert get(0x16a269,'<B')==min(current,2) and struct.unpack('<I',arm.mem_read(difficulty,4))[0]==current
        run(0x28153,0x2817a);assert get(obj+0x224,'<B')==(0x45,0x46,0x47,0xe3,0xe4)[current]
    # Storage refusal is nonfatal in the actual original confirmation path.
    persisted=False;arm.mem_write(difficulty,struct.pack('<I',4));u.reg_write(UC_X86_REG_ESI,obj);run(0x27b84,0x27bd6);run(0x2806d,0x28079);assert get(0x16a269,'<B')==2
    for ps in (0,1):
        arm.mem_write(e.symbol('10gPs2LayoutE'),bytes([ps]))
        for index in (0x2e,0x9c):assert text(index)==(b'PRESS + BUTTON' if ps else b'PRESS A')
    # Actual original font parser, including the displaced relative branch.
    color_cases=0;characters=obj+0x800;defaults=obj+0x900
    put(defaults,'<4I',7,8,9,127)
    for code,want in [(b'0',(7,8,9,127)),(b'1',(199,100,0,127)),(b'2',(255,36,24,127))]:
        put(characters,'<3s',b'\x07'+code+b'\0');u.reg_write(UC_X86_REG_EBP,characters);u.reg_write(UC_X86_REG_EBX,defaults);u.reg_write(UC_X86_REG_ESP,stack)
        run(0x16177,0x165ef);assert struct.unpack('<4I',u.mem_read(stack+0x34,16))==want;color_cases+=1
    for alpha in (0,40):
        put(defaults+12,'<I',alpha);put(characters,'<3s',b'\x072\0');u.reg_write(UC_X86_REG_EBP,characters);u.reg_write(UC_X86_REG_EBX,defaults);u.reg_write(UC_X86_REG_ESP,stack)
        run(0x16177,0x165ef);assert get(stack+0x40,'<I')==alpha;color_cases+=1
    # Initialize and execute the ORIGINAL controller->fighter command builder.
    # Input acquisition is the boundary; none of the command bits is mocked.
    u.reg_write(UC_X86_REG_ESP,stack);put(stack,'<I',stop);run(0x95660,stop)
    put(master+0x4bc,'<I',0x2400000);key_state={'pressed':0,'held':0,'released':0}
    input_services={0x13650:'pressed',0x13680:'held',0x136d0:'released',0x136b0:'analog'}
    def input_service(uc,at,size,data):
        sp=uc.reg_read(UC_X86_REG_ESP);ret=get(sp,'<I');key=get(sp+4,'<H');kind=input_services[at]
        result=key_state.get(kind,0)&key;uc.reg_write(UC_X86_REG_EAX,result);uc.reg_write(UC_X86_REG_ESP,sp+12);uc.reg_write(UC_X86_REG_EIP,ret)
    handles=[u.hook_add(UC_HOOK_CODE,input_service,begin=at,end=at) for at in input_services]
    def dodge_query(uc,at,size,data):
        sp=uc.reg_read(UC_X86_REG_ESP);uc.reg_write(UC_X86_REG_EAX,0);uc.reg_write(UC_X86_REG_EIP,get(sp,'<I'));uc.reg_write(UC_X86_REG_ESP,sp+4)
    handles.append(u.hook_add(UC_HOOK_CODE,dodge_query,begin=0x3e4d0,end=0x3e4d0))
    input_cases=0
    for kind,key,expected in [('pressed',0x400,0x10),('pressed',0x800,0x8),('pressed',0x200,0xc0003),('pressed',0x8000,0x400),('held',0x8000,0x800),('released',0x8000,0x1000),('released',0x400,0x2e0),('released',0x800,0x1e0)]:
        key_state.update(pressed=0,held=0,released=0);key_state[kind]=key
        u.reg_write(UC_X86_REG_ESP,stack);put(stack,'<III',stop,0,0);run(0x3e610,stop)
        assert u.reg_read(UC_X86_REG_EAX)==expected,(kind,key,hex(u.reg_read(UC_X86_REG_EAX)),hex(expected));input_cases+=1
    for h in handles:u.hook_del(h)
    # Execute original health subtraction, armor calculation, gates and ret 8.
    # The only stub is the dust effect emitter (not combat or HP arithmetic).
    def dust(uc,at,size,data):
        sp=uc.reg_read(UC_X86_REG_ESP);ret=get(sp,'<I');uc.reg_write(UC_X86_REG_ESP,sp+12);uc.reg_write(UC_X86_REG_EIP,ret)
    u.hook_add(UC_HOOK_CODE,dust,begin=0x317e0,end=0x317e0)
    def bookkeeping(uc,at,size,data):
        sp=uc.reg_read(UC_X86_REG_ESP);ret=get(sp,'<I');uc.reg_write(UC_X86_REG_ESP,sp+8);uc.reg_write(UC_X86_REG_EIP,ret)
    u.hook_add(UC_HOOK_CODE,bookkeeping,begin=0x70590,end=0x70590)
    combat=0
    for selected in range(5):
        arm.mem_write(difficulty,struct.pack('<I',selected));put(0x16a269,'<B',min(selected,2));u.reg_write(UC_X86_REG_ESI,master);invoke(93)
        for i in range(2):
            f=human+i*0x7080;put(f+0x7023,'<B',1);put(f+0x7024,'<B',1);put(f+0x7074,'<B',i);put(f+0x7072,'<H',65535)
            u.reg_write(UC_X86_REG_ECX,f+0x5578);u.reg_write(UC_X86_REG_ESP,stack);put(stack,'<II',stop,i);run(0x461f0,stop)
            assert get(f+0x559c,'<f')==100. and get(f+0x5578,'<B')==i
        invoke(105)
        assert get(human+0x559c,'<f')==(75. if selected==4 else 100.) and get(cpu+0x559c,'<f')==(125. if selected==4 else 100.)
        for owner,victim in [(human,cpu),(cpu,human)]:
            for baseline in (1.,4.,8.,20.,24.):
                maximum=125. if selected==4 and victim==cpu else 75. if selected==4 else 100.
                put(victim+0x559c,'<f',maximum);put(anim+0x834,'<I',owner);u.reg_write(UC_X86_REG_ESI,anim);u.reg_write(UC_X86_REG_ECX,victim+0x5578);u.reg_write(UC_X86_REG_ESP,stack)
                put(stack,'<IfI',0x3acca,baseline,1);invoke(86)
                expected=baseline*((.75 if owner==human else 1.25) if selected==4 else 1.)
                assert get(stack+4,'<f')==expected
                u.reg_write(UC_X86_REG_FPCW,0x37f);u.reg_write(UC_X86_REG_FPSW,0);u.reg_write(UC_X86_REG_FPTAG,0xffff)
                run(0x45be0,0x3acca);assert get(victim+0x559c,'<f')==maximum-expected,(selected,owner,victim,baseline,get(victim+0x559c,'<f'))
                assert u.reg_read(UC_X86_REG_ESP)==stack+12;combat+=1
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'original_menu_with_arm64_bridge_transitions':checks,'post_confirmation_label_updates':True,'actual_font_parser_color_cases':color_cases,'original_input_command_builder_cases':input_cases,'attack_starts_distinguished_from_releases':True,'title_and_demo_strings_both_layouts':True,'preference_write_failure_nonfatal':True,'original_health_constructors_with_arm64_reset_hook':10,'original_combat_hp_subtraction_cases':combat,'unfair_initial_hp_human75_cpu125':True,'actual_damage_human15_cpu25_for_baseline20':True,'hardware_verified':False,'boundaries':'Original x86 production functions plus integrated ARM64 platformEscape; explicit world state, disk/stdio/heap, HID acquisition, bookkeeping and dust effect boundaries'}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
