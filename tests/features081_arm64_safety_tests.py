"""Actual ARM64 native-code invalidation and host-menu audio pause boundaries."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_retail_math_tests import load
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *

def main():
    p=argparse.ArgumentParser();p.add_argument('--candidate',type=Path,required=True);p.add_argument('--xbe',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    e=setup(a.candidate);u=e.uc;u.hook_del(e.counter_hook);load(e,a.xbe.read_bytes());e.call(e.symbol('EngineSetExecRange'),0x10000,0xf5000)
    def native_pickup():
        cpu=bytearray(276);struct.pack_into('<I',cpu,4,0x1d0000);struct.pack_into('<I',cpu,16,0x1f0000);struct.pack_into('<I',cpu,32,0x46120);struct.pack_into('<H',cpu,40,0x37f);struct.pack_into('<H',cpu,48,0xffff)
        u.mem_write(e.CPU,bytes(cpu));u.mem_write(e.RAM+0x1c0024,struct.pack('<f',95.));u.mem_write(e.RAM+0x1e0000,struct.pack('<II',0x18000,10))
        e.call(e.symbol('GuestMemoryClearFault'))
        return e.call(e.symbol('12NativeInvoke'),e.CPU,0x46120,1000)
    e.call(e.symbol('EngineNativeConfigure'),1);assert native_pickup()>0
    assert struct.unpack('<f',u.mem_read(e.RAM+0x1c0024,4))[0]==100.
    old=bytes(u.mem_read(e.RAM+0x46120-0x10000,5));u.mem_write(e.RAM+0x46120-0x10000,b'\xe9\0\0\0\0')
    e.call(e.symbol('EngineInvalidateCode'),0x46120,5);assert native_pickup()==0
    # Configure after installing patches must also reject the old pretranslated
    # pickup region; its native implementation must never bypass the new cap.
    e.call(e.symbol('EngineNativeConfigure'),1);assert native_pickup()==0
    u.mem_write(e.RAM+0x46120-0x10000,old);e.call(e.symbol('EngineInvalidateCode'),0x46120,5);e.call(e.symbol('EngineNativeConfigure'),1)
    assert native_pickup()>0
    calls={'stop':0,'start':0,'release':0}
    def service(u,at,size,data):
        calls[data]+=1;assert data!='release','AudioPump must not touch audout while paused'
        u.reg_write(UC_ARM64_REG_X0,0);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    for name,kind in [('audoutStopAudioOut','stop'),('audoutStartAudioOut','start'),('audoutGetReleasedAudioOutBuffer','release')]:
        addr=e.symbol(name);u.hook_add(UC_HOOK_CODE,service,user_data=kind,begin=addr,end=addr)
    live=e.symbol('L11serviceLiveE');u.mem_write(live,b'\1')
    pause=e.symbol('AudioHostMenuPause');pump=e.symbol('AudioPumpEv')
    snapshots={}
    for n,(at,size) in e.symbols.items():
        if 'tj3snd' in n and (n.endswith('objectsE') or n.endswith('outputsE')):snapshots[at]=bytes(u.mem_read(e.BASE+at,size))
    assert snapshots
    e.call(pause,1);e.call(pause,1)
    for _ in range(100):e.call(pump)
    assert calls=={'stop':1,'start':0,'release':0}
    e.call(pause,0);e.call(pause,0);assert calls=={'stop':1,'start':1,'release':0}
    for at,expected in snapshots.items():assert bytes(u.mem_read(e.BASE+at,len(expected)))==expected
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'pretranslated_pickup_hook_invalidation':True,'patch_before_or_after_native_configure':True,'audio_pause_resume_idempotent':True,'paused_pumps_without_audio_service_calls':100,'audio_voice_and_buffer_state_preserved':True,'execution':'Actual production ARM64 in Unicorn; audout services stubbed','horizon_or_audio_output_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
