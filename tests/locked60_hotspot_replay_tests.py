"""Replay original user-reported hot routines with controlled, explicit fixtures.

This is original executable code through production ARM64, not a captured match.
All mapped guest RAM, CPU/FPU, fault/retirement and host FP status are compared.
Partial routines stop at stated original branch boundaries; no code is replaced.
"""
import argparse,hashlib,json,random,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_retail_math_tests import load,symbol
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8,UC_ARM64_REG_FPCR,UC_ARM64_REG_FPSR

def fixture(kind,values,alias):
    ram=bytearray(0x50000)
    def put(va,fmt,*args):struct.pack_into(fmt,ram,va-0x1b0000,*args)
    a,b,c,out=0x1d0000,0x1d0100,0x1d0200,0x1d0400
    sp=0x1f0000;regs=[a,b,c,out,sp,0,a,b];stop=0x18000;window=(0x10000,0xa0000)
    if kind=='plane_line_intersection':
        entry=0x6efe0
        put(a,'<4f',*values[:4]);put(b,'<3f',*values[4:7]);put(c,'<3f',*values[7:10])
        result=[out,a,b,c][alias];t=result+12 if alias==0 else result
        put(sp,'<6I',stop,a,b,c,result,t)
    elif kind=='triangle_2d_containment':
        entry=0x122c0;regs[6]=a;regs[7]=b
        put(a,'<6f',*values[:6]);put(b,'<2f',*values[6:8]);put(sp,'<I',stop)
    elif kind=='vertex_interpolation_loop_body':
        entry=0x862ed;stop=0x863a6;window=(entry,stop)
        result=[out,a,b][alias%3];record=c;weights=c+0x100
        regs=[result,record,a,0,sp,0,0,0]
        put(a,'<3f',*values[:3]);put(b,'<3f',*values[3:6])
        put(record,'<H',1);put(record+4,'<I',b);put(weights+0x4c,'<f',values[6])
        put(sp+0x84,'<I',weights)
    elif kind=='plane_candidate_dot_block':
        entry=0x12a04;stop=0x12a5a;window=(entry,stop)
        regs=[c,0,0,0,sp,0,b,0]
        put(c+8,'<I',a);put(a,'<4f',*values[:4]);put(b+8,'<3f',*values[4:7]);put(sp+0x28,'<I',0)
    elif kind=='grouped_record_intersection':
        # Full original caller plus both original callees, not a rewritten
        # collision formula. A byte-counted group table owns0x44-byte records.
        entry=0x6f070;groups,records=divmod(alias,5)
        put(a,'<B',groups);put(b,'<3f',*values[:3])
        for group in range(groups):
            data=a+0x1000+group*0x1000
            put(a+4+group*8,'<II',records,data)
            for record in range(records):
                at=data+record*0x44;h=(record-1)*0.5+group*0.25
                put(at,'<4f',0.,1.,0.,-h)
                put(at+0x10,'<9f',-5.,h,-5.,5.,h,-5.,0.,h,5.)
                put(at+0x34,'<3f',0.,1.,0.)
        put(sp,'<6I',stop,a,b,out,out+0x10,out+0x20)
    else:raise ValueError(kind)
    return ram,regs,entry,stop,window

def execute(e,kind,values,cw,sw=0,alias=0,budget=10000,prime=True):
    u=e.uc;ram,regs,entry,stop,window=fixture(kind,values,alias)
    if getattr(e,'hot_window',None)!=window:
        e.call(e.symbol('EngineSetExecRange'),*window);e.hot_window=window
    e.call(e.symbol('GuestMemoryClearFault'))
    e.call(symbol(e,'_ZN2tj6engine22X87FastInvalidateImageEPKh'),e.CPU+40)
    cpu=bytearray(276);struct.pack_into('<10I',cpu,0,*regs,entry,0x202)
    struct.pack_into('<HHHHH',cpu,40,cw,0,0,0,0xffff);u.mem_write(e.CPU,bytes(cpu))
    if prime:
        # Establish the existing owner using original helpers, without counting
        # initialization as part of the warmed routine. The stale popped 1.0
        # remains observable and is compared on both engines.
        helper=symbol(e,'_ZN2tj6engine7X87ExecERNS0_8CpuStateEhhj')
        e.call(helper,e.CPU,0xd9,0xe8,0);e.call(helper,e.CPU,0xdd,0xd8,0)
    u.mem_write(e.CPU+44,struct.pack('<H',sw));u.mem_write(e.RAM+0x1a0000,bytes(ram))
    u.reg_write(UC_ARM64_REG_FPCR,0);u.reg_write(UC_ARM64_REG_FPSR,0)
    u.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
    e.call(symbol(e,'_ZN2tj6engine3RunERNS0_8CpuStateEjm'),e.CPU,stop,budget)
    count=e.count;result=bytes(u.mem_read(e.CPU+0x2000,24));fp=(u.reg_read(UC_ARM64_REG_FPCR),u.reg_read(UC_ARM64_REG_FPSR))
    e.call(symbol(e,'_ZN2tj6engine17X87FastFlushImageEPh'),e.CPU+40)
    state=bytes(u.mem_read(e.CPU,276))+result
    return state,bytes(u.mem_read(e.RAM,0x200000)),fp,count,struct.unpack_from('<Q',result,16)[0]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['baseline','candidate','xbe','report']:p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--record-traversal',action='store_true',help='Full grouped-record caller and original nested geometric routines')
    a=p.parse_args();old,new=setup(a.baseline),setup(a.candidate);raw=a.xbe.read_bytes()
    for e in [old,new]:
        load(e,raw);e.uc.hook_del(e.counter_hook);e.counter_hook=e.uc.hook_add(UC_HOOK_CODE,e._instruction)
    rng=random.Random(0x862ed);vectors=[[1.,0.,0.,-1.,0.,2.,3.,1.,0.,0.],
        [0.,1.,0.,0.,-2.,-3.,1.,0.,-1.,0.],[0.]*10,
        [1e-37,-1e-37,1e-37,0.,2.,3.,4.,1e-37,1e-37,1e-37]]
    vectors += [[rng.uniform(-4,4) for _ in range(10)] for _ in range(8)]
    rows=[];total=0;digest=hashlib.sha256()
    kinds=['grouped_record_intersection'] if a.record_traversal else ['plane_line_intersection','triangle_2d_containment','vertex_interpolation_loop_body','plane_candidate_dot_block']
    if a.record_traversal:
        vectors=[[0.,3.,0.]+[0.]*7,[0.,-2.,0.]+[0.]*7,[20.,3.,20.]+[0.]*7,[1.,0.25,-1.]+[0.]*7]
    for kind in kinds:
        before=after=steps=0;cases=0;exits={}
        for cw in [0x027f,0x017f,0x037f,0x067f,0x0a7f,0x0e7f]:
            for i,values in enumerate(vectors):
                aliases=list(range(20)) if kind=='grouped_record_intersection' else [0,1,2,3] if kind=='plane_line_intersection' else [0,1,2] if kind=='vertex_interpolation_loop_body' else [0]
                for alias in aliases:
                    kw=dict(sw=0x20 if i&1 else 0,alias=alias)
                    execute(old,kind,values,cw,**kw);execute(new,kind,values,cw,**kw)
                    x=execute(old,kind,values,cw,**kw);y=execute(new,kind,values,cw,**kw)
                    assert x[:3]==y[:3] and x[4]==y[4],(kind,cw,i,alias,'state/memory/hostFP/retirement')
                    cases+=1;total+=1;digest.update(y[0]);digest.update(y[1])
                    exit_kind=struct.unpack_from('<I',y[0],276)[0];exits[str(exit_kind)]=exits.get(str(exit_kind),0)+1
                    if cw==0x027f:
                        before+=x[3];after+=y[3];steps+=y[4]
                        if kind=='grouped_record_intersection' and i==0 and alias==9:
                            assert y[0][0]==1,'The accepted multi-record path must execute'
                            assert struct.unpack_from('<f',y[1],0x1d0420-0x10000)[0]==2.,'Independent nearest positive plane fixture'
        # Short/exact budgets and cold-owner initialization preserve stepwise
        # fault/state behavior instead of assuming the whole function completes.
        for budget in [1,2,3,7,16,32,64]:
            for prime in [False,True]:
                x=execute(old,kind,vectors[0],0x027f,budget=budget,prime=prime)
                y=execute(new,kind,vectors[0],0x027f,budget=budget,prime=prime)
                assert x[:3]==y[:3] and x[4]==y[4],(kind,budget,prime)
                cases+=1;total+=1;digest.update(y[0])
        rows.append({'workload':kind,'cases':cases,'normal_cw_baseline_arm64_instructions':before,
            'normal_cw_candidate_arm64_instructions':after,'normal_cw_guest_steps':steps,'exit_kinds':exits,
            'physical_gameplay_invocation_frequency':None})
        print(json.dumps(rows[-1]),flush=True)
    result={'passed':True,'cases':total,'workloads':rows,'full_guest_ram_cpu_fpu_fpcr_fpsr_fault_retirement_equal':True,
        'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'xbe_sha256':hashlib.sha256(raw).hexdigest(),
        'state_sha256':digest.hexdigest(),'switch_performance_measured':False,
        'engine_static_startup':'Production engine constructors and parity verification through ArmElf',
        'limits':'User-reported actual hotspot addresses, original code, controlled fixtures and warm JIT/FPU owner. Full grouped-record caller/callees when selected; otherwise two complete routines and two bounded fragments. No full match, measured hardware execution time, inferred invocation census or Switch FPS.'}
    a.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')

if __name__=='__main__':main()
