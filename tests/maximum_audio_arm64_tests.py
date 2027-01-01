"""Execute production ARM64 mixer/API with mocked guest-memory/heap services."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *
def exercise(path):
    e=setup(path);u=e.uc;u.hook_del(e.counter_hook)
    u.mem_map(0x7500000000,4096);guestHeap=0xa0000
    # The only C++ lifetime registration is irrelevant in a bounded emulator.
    def done(u,addr,size,data):u.reg_write(UC_ARM64_REG_X0,0);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    if '__cxa_atexit' in e.symbols:
        addr=e.BASE+e.symbols['__cxa_atexit'][0];u.hook_add(UC_HOOK_CODE,done,begin=addr,end=addr)
    def service(u,address,size,data):
        nonlocal guestHeap
        x=[u.reg_read(UC_ARM64_REG_X0+i) for i in range(5)];kind=(address-0x7500000000)//4;result=1
        if kind==0:u.mem_write(x[1],bytes(u.mem_read(e.RAM+x[0]-0x10000,x[2])))
        elif kind==1:u.mem_write(e.RAM+x[0]-0x10000,bytes(u.mem_read(x[1],x[2])))
        elif kind==2:guestHeap=(guestHeap+x[1]-1)&~(x[1]-1);result=guestHeap;guestHeap+=x[0]
        else:raise AssertionError('unexpected audio file I/O')
        u.reg_write(UC_ARM64_REG_X0,result);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    u.hook_add(UC_HOOK_CODE,service,begin=0x7500000000,end=0x750000000c)
    e.call(e.BASE+e.symbols['_GLOBAL__sub_I__ZN2tj3snd10AudioHooksEPm'][0])
    u.mem_write(e.CPU+0x100,struct.pack('<4Q',*[0x7500000000+i*4 for i in range(4)]))
    e.call(e.symbol('12AudioInstall'),e.CPU+0x100,0)
    output=e.symbol('7outputsE');u.mem_write(output+8,struct.pack('<Q',e.CPU+0x6000))
    args=e.CPU+0x300;dispatch=e.BASE+next(v[0] for n,v in e.symbols.items() if n.startswith('_ZN2tj3snd13AudioDispatchE'));mix=e.symbol('3mixERN')
    def guest(addr,data):u.mem_write(e.RAM+addr-0x10000,data)
    def call(id,*values):
        u.mem_write(args,struct.pack('<8I',*(list(values)+[0]*(8-len(values)))))
        assert e.call(dispatch,id,args,e.CPU+0x400,e.CPU+0x404)==1
    hashes=[];checks=0;count=0
    for scenario in range(12):
        tokens=[]
        for voice in range(1+scenario%4):
            channels=1+(scenario+voice)%2;hz=[11025,22050,32000,44100,48000,96000][(scenario+voice)%6]
            call(130,0,0,0x17000);token=struct.unpack('<I',u.mem_read(e.RAM+0x7000,4))[0];tokens.append(token)
            fmt=struct.pack('<HHIIHHHH',1,channels,hz,hz*channels*2,channels*2,16,0,65);guest(0x16000,fmt)
            call(135,token,0x16000)
            frames=65*(3+voice+scenario%5);values=[((i*7919+scenario*43+voice*137)%65536)-32768 for i in range(frames*channels)]
            payload=struct.pack('<'+'h'*len(values),*values);addr=0x20000+voice*0x10000;guest(addr,payload)
            call(136,token,addr,len(payload));call(137,token,0,len(payload));call(138,token,36*(voice%2),36*(1+scenario%4))
            call(145,token,0xffffffff-100*voice);call(140,token,0,0,scenario%2)
        for block in range(4):
            e.count=0;counter=u.hook_add(UC_HOOK_CODE,e._instruction)
            e.call(mix,output);count+=e.count;u.hook_del(counter)
            pcm=bytes(u.mem_read(e.CPU+0x6000,4096));statuses=[]
            for token in tokens:
                call(143,token,0x18000);call(144,token,0x18004,0x18008)
                statuses.append(bytes(u.mem_read(e.RAM+0x8000,12)))
            hashes.append(hashlib.sha256(pcm+b''.join(statuses)).hexdigest());checks+=1
        for token in tokens:call(148,token)
    return hashes,checks,count
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True);a=p.parse_args()
    old,checks,oldCount=exercise(a.baseline);new,other,newCount=exercise(a.candidate);assert old==new and checks==other
    r={'passed':True,'production_arm64_mixed_blocks':checks,'pcm_samples_compared':checks*2048,'pcm_and_guest_status_cursor_equal':True,
       'baseline_arm64_instructions':oldCount,'candidate_arm64_instructions':newCount,
       'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),'switch_audio_output_or_fps_measured':False,
       'execution':'Actual production AudioInstall/AudioDispatch/mix in Unicorn, real PCM decode/resample/loop/gain/completion code; guest read/write/allocator and host heap/lifetime APIs stubbed. No audout/GPU/OS playback.'}
    Path(a.report).write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r))
if __name__=='__main__':main()
