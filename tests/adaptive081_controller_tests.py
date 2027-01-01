"""Execute production assignment, pairing wrapper AND linked libnx packing code.
Only HID snapshots and Horizon applet service/storage boundaries are modeled.
This cannot prove which UI HOS displays, radio pairing or physical sleep/resume.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('candidate','report'):p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();e=setup(a.candidate);u=e.uc;u.hook_del(e.counter_hook)
    players=e.symbol('L8gPlayersE');hand=e.symbol('L12gHandheldPadE')
    mode=0;sources=[None]*5;packets=[];events=[];common=[];failure=0;reply_error=0
    def service(u,at,size,name):
        x=[u.reg_read(UC_ARM64_REG_X0+i) for i in range(5)];r=0
        if name=='padUpdate':
            i=4 if x[0]==hand else (x[0]-players)//56
            assert i in range(5)
            blob=bytearray(56);s=sources[i]
            if s:
                blob[3]=int(i==4);struct.pack_into('<II',blob,4,s[0],1)
                struct.pack_into('<Q',blob,16,s[1]);struct.pack_into('<4i',blob,32,*s[2])
            u.mem_write(x[0],bytes(blob))
        elif name=='appletGetOperationMode':r=mode
        elif name=='hidGetSupportedNpadStyleSet':u.mem_write(x[0],struct.pack('<I',31))
        elif name=='hidGetNpadJoyHoldType':u.mem_write(x[0],struct.pack('<I',1))
        elif name=='appletCreateLibraryApplet':
            assert x[1:3]==[0xc,0];events.append('create');r=failure
        elif name=='libappletArgsPush':common.append(bytes(u.mem_read(x[0],32)));events.append('common')
        elif name=='libappletPushInData':packets.append(bytes(u.mem_read(x[1],x[2])));events.append('input')
        elif name=='libappletStart':events.append('start')
        elif name=='libappletPopOutData':
            assert x[2]==12;u.mem_write(x[1],struct.pack('<b3xII',1,0,reply_error));events.append('result')
        elif name=='appletHolderClose':events.append('close')
        elif name=='appletGetThemeColorType':r=0
        u.reg_write(UC_ARM64_REG_X0,r);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    for name in ('padUpdate','appletGetOperationMode','hidGetSupportedNpadStyleSet','hidGetNpadJoyHoldType','appletCreateLibraryApplet','libappletArgsPush','libappletPushInData','libappletStart','libappletPopOutData','appletHolderClose','appletGetThemeColorType'):
        at=e.BASE+e.symbols[name][0];u.hook_add(UC_HOOK_CODE,service,user_data=name,begin=at,end=at)
    e.call(e.symbol('hosversionSet'),23<<24)
    def input_(style,buttons=0):return (style,buttons,(0,0,0,0))
    def sample(slot):
        source=struct.unpack('<4b',u.mem_read(e.symbol('L16gControllerSlotsE'),4))[slot]
        if source<0:return (0,0),0
        at=hand if source==4 else players+source*56
        return struct.unpack('<II',u.mem_read(at+4,8)),struct.unpack('<Q',u.mem_read(at+16,8))[0]
    def assignment(expected):
        mask=e.call(e.symbol('connectedControllers'));assert mask==sum(1<<i for i,s in enumerate(expected) if s is not None)
        for slot,s in enumerate(expected):
            data,b=sample(slot);assert bool(data[1])==(s is not None)
            if s is not None:assert (data[0],b)==(sources[s][0],sources[s][1]),(slot,s,data,b)
    def pairing(slots,humans,minimum,maximum,single,ok=True):
        packets.clear();events.clear();common.clear()
        # Execute the real original-mode transition hook. Main-menu entry is
        # unconditional; a confirmed multi-human setup reconfigures single mode.
        fe=0x40000;setup_=0x50000;next_=11
        state=bytearray(276);struct.pack_into('<I',state,20,fe)
        if slots==2 or humans>1 and single==0 and sources[4]:
            next_=16;u.mem_write(e.RAM+fe-0x10000,struct.pack('<I',11))
            u.mem_write(e.RAM+fe+0x30-0x10000,struct.pack('<I',setup_));u.mem_write(e.RAM+fe+0x508-0x10000,b'\1')
            for i in range(4):u.mem_write(e.RAM+setup_+0x2dd8+i*0x84-0x10000,bytes([0 if i<humans else 1 if i<slots else 2]))
        else:u.mem_write(e.RAM+fe-0x10000,struct.pack('<I',4))
        struct.pack_into('<I',state,0,next_);struct.pack_into('<II',state,32,106,2);u.mem_write(e.CPU,bytes(state))
        u.mem_write(e.symbol('L18gFeatureTrampolineE')+26*4,struct.pack('<I',0x18000))
        assert e.call(e.symbol('L14platformEscapeERN2tj6engine8CpuStateE'),e.CPU)==1
        result=struct.unpack('<I',u.mem_read(e.CPU,4))[0];assert (result==next_)==ok
        if failure:assert events==['create'];return
        assert events==['create','common','input','input','start','result','close']
        assert struct.unpack_from('<III',common[0])==(1,32,8)
        assert common[0][16]==0
        assert len(packets)==2 and len(packets[0])==20 and len(packets[1])==0x430
        assert struct.unpack('<II4BII',packets[0])==(20,0x430,0,1,0,0,31,1)
        assert packets[1][:7]==bytes([minimum,maximum,1,1,1,single,0])
    # Attached handheld is valid alone; another No1 is independently P2.
    sources[4]=input_(2,1);assignment([4,None,None,None]);pairing(4,0,1,1,1)
    sources[0]=input_(1,2);assignment([4,0,None,None]);pairing(4,2,0,3,0)
    sources[1]=input_(8,4);sources[2]=input_(16,8);sources[3]=input_(4,16);assignment([4,0,1,2])
    # Undocked wireless = tabletop; undocked alone never implies Handheld.
    sources[4]=None;assignment([0,1,2,3]);pairing(4,4,1,4,0)
    mode=1;assignment([0,1,2,3]);pairing(2,2,1,2,0);assignment([0,1,None,None])
    # Reconnect/style changes are removals/reinsertions with neutral input gates.
    sources[0]=None;assignment([None,1,None,None]);sources[0]=input_(4,32);assignment([0,1,None,None])
    assert bytes(u.mem_read(e.symbol('gAfterPairingNeutralE'),4))==b'\1'*4
    sources[:]=[None]*5;assignment([None]*4);mode=0;sources[4]=input_(2);assignment([4,None,None,None])
    # Cancel and service denial preserve playable capacity and close any created holder.
    reply_error=1;pairing(4,0,1,1,1,False);reply_error=0;assignment([4,None,None,None])
    failure=0xd401;pairing(4,0,1,1,1,False)
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'actual_linked_libnx_hos23_packet':{'id':12,'foreground':0,'version':8,'flag0':0,'flag1':1,'mode':0},'handheld_single_and_mixed_assignments':True,'tabletop_not_inferred_from_dock':True,'docked_two_and_four_capacity':True,'cancel_and_create_failure':True,'no_cross_slot_input':True,'exact_visual_pairing_screen_verified':False,'physical_radio_sleep_and_detachment_verified':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
