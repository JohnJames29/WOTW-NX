"""Execute the integrated ARM64 input hook; Horizon input acquisition is stubbed.

This verifies production mapping/guest packets/slot changes, not radio or applets.
"""
import argparse, hashlib, json, struct, sys
from pathlib import Path
from arm64_elf import ArmElf
from runtime_controls_tests import expected_state as raw_expected_state
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from runtime_controls import FACE_PATCHES

def expected_state(mask,style,axes):
    keep=mask&~((1<<6)|(1<<7)|(1<<8)|(1<<9))
    if mask&(1<<6):keep|=1<<6
    if mask&(1<<7):keep|=1<<9
    if mask&0x300==0x300:keep|=1<<7
    return raw_expected_state(keep,style,axes)

def oriented(mask,kind,axes):
    if kind not in (8,16):return mask,axes
    clamp=lambda n:max(-32768,min(32767,n))
    left=kind==8;stick=4 if left else 5;sl=24 if left else 26;sr=sl+1
    out=(1<<4) if mask&(1<<stick) else 0
    source=(15,12,14,13) if left else (2,0,3,1)
    for dest,bit in enumerate(source):
        if mask&(1<<bit):out|=1<<dest
    if mask&(1<<sr):out|=1<<7
    if mask&(1<<sl) and mask&(1<<sr):out=(out&~(1<<7))|0x300
    if mask&(1<<(11 if left else 10)):out|=1<<10
    lx,ly,rx,ry=axes
    return out,(clamp(-ly),clamp(lx),0,0) if left else (clamp(ry),clamp(-rx),0,0)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--candidate',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    total=0;extra=0
    enum=(ROOT/'source/main.cpp').read_text(encoding='utf-8-sig').split('enum PlatformHook:uint32_t{')[1].split('};')[0].split(',')
    ids={s.split('=')[0]:i+1 for i,s in enumerate(enum)}
    for style in ('switch','ps2'):
        e=ArmElf(a.candidate);u=e.uc;u.hook_del(e.counter_hook)
        if style=='ps2':
            for offset,ps2,nintendo in FACE_PATCHES:
                assert struct.unpack('<I',u.mem_read(e.BASE+offset,4))[0]==nintendo
                u.mem_write(e.BASE+offset,struct.pack('<I',ps2))
        def os_return(u,at,size,data):u.reg_write(UC_ARM64_REG_X0,0);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
        for name in ('padUpdate','printf','iprintf','puts'):
            if name in e.symbols:
                address=e.BASE+e.symbols[name][0];u.hook_add(UC_HOOK_CODE,os_return,begin=address,end=address)
        players=e.symbol('L8gPlayersE');hand=e.symbol('L12gHandheldPadE');entry=e.symbol('L14platformEscapeERN2tj6engine8CpuStateE')
        def pad(port,kind,mask=0,axes=(0,0,0,0),connected=True,handheld=False):
            at=hand if handheld else players+port*56
            u.mem_write(at+3,bytes([int(handheld)]))
            u.mem_write(at+4,struct.pack('<II',kind,1 if connected else 0));u.mem_write(at+16,struct.pack('<Q',mask));u.mem_write(at+32,struct.pack('<4i',*axes))
        def invoke(name,*args):
            state=bytearray(276);struct.pack_into('<I',state,16,0x80000);struct.pack_into('<I',state,32,ids[name]);u.mem_write(e.CPU,bytes(state))
            u.mem_write(e.RAM+0x70000,struct.pack('<'+'I'*(len(args)+1),0x18000,*args))
            assert e.call(entry,e.CPU)==1
            return struct.unpack('<I',u.mem_read(e.CPU,4))[0]
        def read(port):
            assert invoke('H_XGetState',0x1000+port,0x90000)==0
            return bytes(u.mem_read(e.RAM+0x80000,24))
        for port in range(4):pad(port,1)
        for port in range(4):read(port) # source-epoch neutral gate
        for port in range(4):
            axes=(-32768+port,32767-port,-12345+port,23456-port);initial=read(port);previous=initial[4:];number=struct.unpack('<I',initial[:4])[0]
            for mask in range(65536):
                pad(port,1,mask,axes);result=read(port);want=expected_state(mask,style,axes)
                if previous!=want:number+=1;previous=want
                assert result==struct.pack('<I',number)+want,(style,port,mask,result.hex(),want.hex())
                total+=1
            print('PASS',style,'full controller',port+1,'65536 masks',flush=True)
        for kind in (8,16):
            axes=(12345,-32768,-32768,23456)
            pad(0,kind);read(0) # neutral after style transition
            for mask in range(65536):
                pad(0,kind,mask,axes);result=read(0);b,v=oriented(mask,kind,axes)
                assert result[4:]==expected_state(b,style,v),(style,kind,mask,result.hex())
                total+=1
            for mask in (1<<24,1<<25,1<<26,1<<27,(1<<24)|(1<<4),(1<<25)|(1<<4),(1<<26)|(1<<5),(1<<27)|(1<<5)):
                pad(0,kind,0);u.mem_write(e.symbol('gControllerEpochE'),struct.pack('<I',1000+extra));read(0)
                pad(0,kind,mask,axes);b,v=oriented(mask,kind,axes);assert read(0)[4:]==expected_state(b,style,v);extra+=1
            print('PASS',style,'sideways',kind,'65536 masks and SL/SR modifiers',flush=True)
        # Four mixed independent pads; no cross-slot face/stick data.
        for port,kind in enumerate((8,16,1,4)):pad(port,kind)
        for port in range(4):read(port)
        for port,kind in enumerate((8,16,1,4)):
            axes=(1000+port,-2000-port,3000+port,-4000-port);mask=(1<<port)|(1<<24)|(1<<26)
            pad(port,kind,mask,axes)
        for port,kind in enumerate((8,16,1,4)):
            axes=(1000+port,-2000-port,3000+port,-4000-port);mask=(1<<port)|(1<<24)|(1<<26);b,v=oriented(mask,kind,axes)
            assert read(port)[4:]==expected_state(b,style,v);extra+=1
        for port in range(4):
            prior=struct.unpack('<I',read(port)[:4])[0];pad(port,1,connected=False);u.mem_write(e.RAM+0x80000,b'\xa5'*24)
            assert invoke('H_XGetState',0x1000+port,0x90000)==1167 and bytes(u.mem_read(e.RAM+0x80000,24))==b'\xa5'*24
            pad(port,1);now=read(port);assert struct.unpack('<I',now[:4])[0]==prior+1;extra+=1
        # Attached Handheld is P1; an independent wireless No1 becomes P2.
        pad(0,1);pad(0,2,handheld=True);read(0);read(1)
        pad(0,1,1);pad(0,2,2,(10,20,30,40),handheld=True)
        assert read(0)[4:]==expected_state(2,style,(10,20,30,40))
        assert read(1)[4:]==expected_state(1,style,(0,0,0,0))
        pad(0,2,connected=False,handheld=True)
        for port in range(4):pad(port,1)
        for port in range(4):read(port)
        # Actual XGetDeviceChanges after a pairing epoch removes all prior slots,
        # then inserts current assignments exactly once (including reassignment).
        u.mem_write(e.symbol('L12gReassignOldE'),struct.pack('<I',15));u.mem_write(e.symbol('L16gPendingReassignE'),b'\1')
        assert invoke('H_XChanges',0,0x90100,0x90104)==1
        assert bytes(u.mem_read(e.RAM+0x80100,8))==struct.pack('<II',0,15)
        assert invoke('H_XChanges',0,0x90100,0x90104)==1
        assert bytes(u.mem_read(e.RAM+0x80100,8))==struct.pack('<II',15,0)
        assert invoke('H_XChanges',0,0x90100,0x90104)==0
        extra+=5
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'compiled_input_button_states':total,'additional_connection_mapping_checks':extra,'slots':4,'layouts':['switch','ps2'],'execution':'Actual production ARM64 platformEscape/fillXInput in Unicorn; padUpdate and stdio boundaries stubbed','sideways_left_right':True,'handheld_no_duplicate':True,'reassignment_remove_insert':True,'wireless_and_applet_hardware_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report),flush=True)
if __name__=='__main__':main()
