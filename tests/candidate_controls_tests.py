"""Execute the complete compiled input platform hook, stubbing only padUpdate.

This checks gamepad translation/packets/connection changes, not wireless pairing.
"""
import argparse
import json
import struct
from pathlib import Path
from arm64_elf import ArmElf
from runtime_controls_tests import expected_state
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--switch-elf',required=True);p.add_argument('--ps2-elf',required=True);p.add_argument('--report',required=True)
    args=p.parse_args();cases=0;connection_cycles=0
    import sys
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
    from runtime_controls import FACE_PATCHES
    source=(Path(__file__).resolve().parents[1]/'source/main.cpp').read_text(encoding='utf-8-sig')
    enums=source.split('enum PlatformHook:uint32_t{',1)[1].split('};',1)[0].split(',')
    hookid=[s.split('=')[0] for s in enums].index('H_XGetState')+1
    for style,path in [('switch',args.switch_elf),('ps2',args.ps2_elf)]:
        e=ArmElf(path);u=e.uc;u.hook_del(e.counter_hook)
        if style=='ps2':
            for offset,ps2,switch in FACE_PATCHES:
                assert struct.unpack('<I',u.mem_read(e.BASE+offset,4))[0]==switch
                u.mem_write(e.BASE+offset,struct.pack('<I',ps2))
        def pad_update(u,addr,size,data):u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
        addr=e.symbol('padUpdate');u.hook_add(UC_HOOK_CODE,pad_update,begin=addr,end=addr)
        players=e.symbol('L8gPlayersE');entry=e.symbol('L14platformEscapeERN2tj6engine8CpuStateE')
        for port in range(4):u.mem_write(players+port*56+8,struct.pack('<I',1))
        previous=[None]*4;packets=[0]*4
        for port in range(4):
            axes=(-32768+port,32767-port,-12345+port,23456-port)
            u.mem_write(players+port*56+32,struct.pack('<4i',*axes))
            for mask in range(65536):
                u.mem_write(players+port*56+16,struct.pack('<Q',mask))
                state=bytearray(276);struct.pack_into('<I',state,16,0x80000);struct.pack_into('<I',state,32,hookid)
                u.mem_write(e.CPU,bytes(state));u.mem_write(e.RAM+0x70000,struct.pack('<III',0x18000,0x1000+port,0x90000))
                assert e.call(entry,e.CPU)==1
                result=bytes(u.mem_read(e.RAM+0x80000,24));want=expected_state(mask,style,axes)
                if previous[port]!=want:packets[port]+=1;previous[port]=want
                assert result==struct.pack('<I',packets[port])+want,(style,port,mask,result.hex())
                cpu=bytes(u.mem_read(e.CPU,40));assert struct.unpack_from('<I',cpu,0)[0]==0 and struct.unpack_from('<I',cpu,16)[0]==0x8000c
                cases+=1
            print('PASS',style,'slot',port+1,'all 65536 masks',flush=True)
        for port in range(4):
            # A disconnected controller must not write a packet; reconnecting
            # the same slot must accept fresh axes/buttons and advance its packet.
            u.mem_write(players+port*56+8,struct.pack('<I',0));u.mem_write(e.RAM+0x80000,b'\xa5'*24)
            state=bytearray(276);struct.pack_into('<I',state,16,0x80000);struct.pack_into('<I',state,32,hookid);u.mem_write(e.CPU,bytes(state))
            u.mem_write(e.RAM+0x70000,struct.pack('<III',0x18000,0x1000+port,0x90000));assert e.call(entry,e.CPU)==1
            assert struct.unpack('<I',u.mem_read(e.CPU,4))[0]==1167 and bytes(u.mem_read(e.RAM+0x80000,24))==b'\xa5'*24
            u.mem_write(players+port*56+8,struct.pack('<I',1));u.mem_write(players+port*56+16,struct.pack('<Q',0))
            u.mem_write(e.CPU,bytes(state));assert e.call(entry,e.CPU)==1
            axes=(-32768+port,32767-port,-12345+port,23456-port);want=expected_state(0,style,axes)
            assert bytes(u.mem_read(e.RAM+0x80000,24))==struct.pack('<I',packets[port]+1)+want
            connection_cycles+=1
    report={'passed':True,'button_states_tested':cases,'styles':['switch','ps2'],'slots':4,
            'execution':'Complete recommended candidate ARM64 platformEscape input hook in Unicorn, both reversible mappings; only padUpdate OS input polling stubbed',
            'axes_packets_guest_stack_and_disconnect_checked':True,'disconnect_reconnect_cycles':connection_cycles,
            'switch_pairing_hardware_tested':False,'switch_performance_measured':False}
    Path(args.report).write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report),flush=True)


if __name__=='__main__':main()
