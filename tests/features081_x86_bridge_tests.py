"""Execute production-generated guest trampolines against the owned original code.
Unicorn x86 validates numerical/control-flow behavior; it is not Horizon or gameplay.
"""
import argparse,json,math,random,re,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_X86,UC_MODE_32,UC_HOOK_CODE
from unicorn.x86_const import *

def main():
    p=argparse.ArgumentParser();p.add_argument('--image',type=Path,required=True);p.add_argument('--trampolines',type=Path,required=True)
    p.add_argument('--native-log',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    original=a.image.read_bytes();tramps=a.trampolines.read_bytes();addresses=list(map(int,re.search(r'TRAMPOLINES text=(\d+) regen75=(\d+) regen125=(\d+) pickup75=(\d+) pickup125=(\d+)',a.native_log.read_text()).groups()))
    u=Uc(UC_ARCH_X86,UC_MODE_32);u.mem_map(0x10000,0x3400000-0x10000);u.mem_write(0x10000,original[0x10000:]);u.mem_write(0x3000000,tramps)
    stack=0x3200000;obj=0x3100000;stop=0x3300000;regs=[UC_X86_REG_EAX,UC_X86_REG_EBX,UC_X86_REG_ECX,UC_X86_REG_EDX,UC_X86_REG_ESI,UC_X86_REG_EDI,UC_X86_REG_EBP]
    rng=random.Random(810);text_checks=0;regen_checks=0
    def call(va,values,args=b''):
        for reg,value in zip(regs,values):u.reg_write(reg,value)
        u.reg_write(UC_X86_REG_ESP,stack);u.mem_write(stack,struct.pack('<I',stop)+args)
        u.reg_write(UC_X86_REG_EFLAGS,0x246);u.reg_write(UC_X86_REG_FPCW,0x37f);u.reg_write(UC_X86_REG_FPSW,0);u.reg_write(UC_X86_REG_FPTAG,0xffff)
        try:u.emu_start(va,stop,count=1000)
        except Exception:
            print('guest failure',hex(va),hex(u.reg_read(UC_X86_REG_EIP)),[hex(u.reg_read(r)) for r in regs]);raise
        assert u.reg_read(UC_X86_REG_EIP)==stop
        return [u.reg_read(r) for r in regs]+[u.reg_read(UC_X86_REG_EFLAGS),u.reg_read(UC_X86_REG_ESP)]
    for language in range(7):
        u.mem_write(0x114c18,bytes([language]))
        for index in range(227):
            values=[rng.getrandbits(32) for _ in regs];args=struct.pack('<I',index)
            old=call(0x19910,values,args);new=call(addresses[0],values,args);assert old==new,(language,index,old,new);text_checks+=1
    values=[0x10203040,0x50607080,obj,0x90abcdef,0x23456789,0x3456789a,0x456789ab]
    delta=struct.unpack_from('<f',original,0xf124c)[0]
    for entry,maximum in [(0x45af0,100.),(addresses[1],75.),(addresses[2],125.)]:
        numbers=[-10.,0.,1.,74.,74.99,75.,99.,100.,124.,124.99,125.,150.,float('inf'),float('-inf'),float('nan')]
        numbers += [rng.uniform(-20,160) for _ in range(500)]
        for value in numbers:
            value=struct.unpack('<f',struct.pack('<f',value))[0];u.mem_write(obj+0x24,struct.pack('<f',value));u.mem_write(obj+0x2c,struct.pack('<f',value))
            call(entry,values);hp,trail=struct.unpack('<f4xf',u.mem_read(obj+0x24,12))
            # The original stores the x87 sum to float before comparison; if the
            # extended-precision sum crosses the cap, it clamps both fields.
            expected=min(value+delta,maximum);expected=struct.unpack('<f',struct.pack('<f',expected))[0]
            assert (math.isnan(hp) and math.isnan(expected)) or hp==expected,(maximum,value,hp,expected)
            assert (math.isnan(hp) and math.isnan(trail)) or hp==trail;regen_checks+=1
    pickup_checks=0
    for entry,maximum in [(0x46120,100.),(addresses[3],75.),(addresses[4],125.)]:
        for hp in [0.,10.,74.,75.,99.,100.,124.,125.]:
            for amount in [0,1,10,20,100,65535]:
                u.mem_write(obj+0x24,struct.pack('<f',hp));call(entry,values,struct.pack('<I',amount))
                actual=struct.unpack('<f',u.mem_read(obj+0x24,4))[0];assert actual==min(maximum,hp+amount),(entry,hp,amount,actual);pickup_checks+=1
    # Execute the actual original title/save-screen state machines with only
    # input, sound/text and storage-service boundaries stubbed. This verifies
    # the screen IDs and reload transition, rather than assuming their meaning.
    master=0x2000000;fe=0x2100000;title=0x2200000;desc=0x2210000;save=0x2300000
    u.mem_write(0x15c470c,struct.pack('<I',master));u.mem_write(master+0x4d4,struct.pack('<I',fe))
    u.mem_write(title+0xa4,struct.pack('<I',desc));u.mem_write(title+0xe8,struct.pack('<I',100));u.mem_write(title+0xf9,b'\x01')
    handlers={0x1da60:(4,0),0x2e0a0:(0,0),0x2e000:(0,0),0x13470:(8,1),0x13700:(4,0),0x19e70:(4,0),0x1da70:(0,0),0x14230:(0,0),0x14330:(4,0)}
    def stub(uc,address,size,data):
        if address not in handlers:return
        cleanup,result=handlers[address];sp=uc.reg_read(UC_X86_REG_ESP);ret=struct.unpack('<I',uc.mem_read(sp,4))[0]
        uc.reg_write(UC_X86_REG_EAX,result);uc.reg_write(UC_X86_REG_ESP,sp+4+cleanup);uc.reg_write(UC_X86_REG_EIP,ret)
    handles=[u.hook_add(UC_HOOK_CODE,stub,begin=address,end=address) for address in handlers]
    for already_loaded,expected in [(0,1),(1,4)]:
        u.mem_write(master+0x1c91d,bytes([already_loaded]));v=values.copy();v[2]=title
        assert call(0x2b560,v)[0]==expected
    u.mem_write(0x22f73,b'\x02');v=values.copy();v[2]=save
    u.mem_write(save+0x20,bytes(4));call(0x22ef0,v);assert struct.unpack('<I',u.mem_read(save+0x20,4))[0]==2
    handlers[0x14230]=(0,1);u.mem_write(save+0x20,bytes(4));call(0x22ef0,v);assert struct.unpack('<I',u.mem_read(save+0x20,4))[0]==5
    for h in handles:u.hook_del(h)
    # Original three-value arithmetic remains unmodified. The corrective mixed
    # ISA test separately executes all five choices through the new ARM64 bridge.
    difficulty_checks=0
    for level in range(3):
        for direction in (-1,1):
            u.mem_write(obj+0x228,bytes([level]));u.reg_write(UC_X86_REG_ESI,obj);u.reg_write(UC_X86_REG_EAX,obj+0x1a8);u.reg_write(UC_X86_REG_EBX,direction&0xffffffff)
            u.emu_start(0x27f8d,0x27fb6,count=30)
            assert bytes(u.mem_read(obj+0x228,1))[0]==(level+direction)%3
            difficulty_checks+=1
        u.mem_write(obj+0x228,bytes([level]));u.reg_write(UC_X86_REG_ESI,obj);u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x28153,0x2816f,count=20)
        assert struct.unpack('<I',u.mem_read(u.reg_read(UC_X86_REG_ESP),4))[0]==(0x45,0x46,0x47)[level]
        difficulty_checks+=1
    report={'passed':True,'original_text_trampoline_differential_cases':text_checks,'original_and_specialized_x87_regeneration_cases':regen_checks,
            'original_and_specialized_health_pickup_cases':pickup_checks,
            'original_title_screen20_reload_transition':True,'original_save_screen1_empty_create_existing_load':True,
            'three_level_original_menu_unchanged_cases':difficulty_checks,
            'register_flags_and_stack_compared':True,'nan_infinity_and_caps_checked':True,'hardware_tested':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
