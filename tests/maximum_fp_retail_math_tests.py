"""Replay original retail math routines, using user-supplied XBE bytes.

This executes original instruction streams in both actual ARM64 engines. Inputs
are controlled vectors/matrices, not a captured match. No copyrighted game bytes
are stored in the report or source, and instruction counts are not Switch FPS.
"""
import argparse,hashlib,json,random,struct
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8

def symbol(e,name):return e.BASE+e.symbols[name][0]

def load(e,data):
    base=struct.unpack_from('<I',data,0x104)[0];n,table=struct.unpack_from('<II',data,0x11c)
    for i in range(n):
        flags,va,vs,offset,size=struct.unpack_from('<5I',data,table-base+56*i)
        if 0x10000<=va and va+size<=0x210000:e.uc.mem_write(e.RAM+va-0x10000,data[offset:offset+size])
    e.call(e.symbol('EngineSetExecRange'),0x10000,0x20000)

def execute(e,entry,values,cw):
    u=e.uc;e.call(e.symbol('GuestMemoryClearFault'))
    e.call(symbol(e,'_ZN2tj6engine22X87FastInvalidateImageEPKh'),e.CPU+40)
    cpu=bytearray(276);ptr=0x1d0000
    regs=[ptr,ptr,ptr+256,ptr,0x1f0000,ptr,ptr,ptr]
    struct.pack_into('<10I',cpu,0,*regs,entry,2)
    struct.pack_into('<H',cpu,40,cw);struct.pack_into('<H',cpu,48,0xffff)
    u.mem_write(e.CPU,bytes(cpu))
    raw=b''.join(struct.pack('<f',v) for v in values)
    u.mem_write(e.RAM+ptr-0x10000,(raw*32)[:1024])
    u.mem_write(e.RAM+0x1e0000,struct.pack('<4I',0x18000,ptr,ptr+256,ptr+512))
    u.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
    e.call(symbol(e,'_ZN2tj6engine3RunERNS0_8CpuStateEjm'),e.CPU,0x18000,10000)
    count=e.count;rr=bytes(u.mem_read(e.CPU+0x2000,24));kind,addr,detail=struct.unpack_from('<III',rr)
    assert kind==0,(hex(entry),kind,hex(addr),hex(detail))
    e.call(symbol(e,'_ZN2tj6engine17X87FastFlushImageEPh'),e.CPU+40)
    state=bytes(u.mem_read(e.CPU,276))+bytes(u.mem_read(e.RAM+ptr-0x10000,1024))+rr
    return state,count,struct.unpack_from('<Q',rr,16)[0]

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--xbe',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();data=Path(a.xbe).read_bytes();old=setup(a.baseline);new=setup(a.candidate)
    for e in [old,new]:
        load(e,data)
        # Count the real helper/dispatcher work as well as generated code. Run
        # each call once cold, then count only its identical warm invocation.
        e.uc.hook_del(e.counter_hook);e.counter_hook=e.uc.hook_add(UC_HOOK_CODE,e._instruction)
    rng=random.Random(0x544f4d34)
    inputs=[[1.0,2.0,3.0,4.0]*4,[0.0]*16,[1e-37,-1e-37,0.0,1.0]*4]
    inputs += [[rng.uniform(-100,100) for _ in range(16)] for _ in range(30)]
    rows=[];n=0
    # Recognizable length/normalization, cross-product and matrix-vector code;
    # addresses come from the existing verified retail native-region inventory.
    for entry in [0x111f0,0x11220,0x11260,0x112b0,0x112f0]:
        baseTotal=newTotal=0;steps=0;digest=hashlib.sha256()
        for cw in [0x027f,0x017f,0x037f,0x067f,0x0a7f,0x0e7f]:
            for values in inputs:
                execute(old,entry,values,cw);execute(new,entry,values,cw)
                x,xc,xs=execute(old,entry,values,cw);y,yc,ys=execute(new,entry,values,cw)
                assert x==y and xs==ys,(hex(entry),cw,values,[(i,a,b) for i,(a,b) in enumerate(zip(x,y)) if a!=b][:15])
                n+=1;digest.update(y)
                if cw==0x027f:baseTotal+=xc;newTotal+=yc;steps+=xs
        rows.append({'entry':hex(entry),'cases':len(inputs)*6,'normal_cw_guest_steps':steps,
            'normal_cw_baseline_arm64_instructions':baseTotal,'normal_cw_candidate_arm64_instructions':newTotal,
            'result_sha256':digest.hexdigest()})
        print(rows[-1],flush=True)
    report={'passed':True,'cases':n,'routines':rows,'xbe_sha256':hashlib.sha256(data).hexdigest(),
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
        'switch_performance_measured':False,'description':__doc__}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n')
if __name__=='__main__':main()
