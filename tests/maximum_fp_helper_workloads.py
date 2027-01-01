"""Direct x87 helper differential/count test, not a frame-time benchmark."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE

def run(path):
    e=setup(path);u=e.uc;u.hook_del(e.counter_hook);e.counter_hook=u.hook_add(UC_HOOK_CODE,e._instruction)
    results=[]
    for n in [4,8,16,32,64]:
        cpu=bytearray(276);struct.pack_into('<H',cpu,40,0x027f);struct.pack_into('<H',cpu,48,0xffff)
        u.mem_write(e.CPU,bytes(cpu));e.call(e.BASE+e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0],e.CPU+40)
        u.mem_write(e.RAM+0x20000,struct.pack('<f',1.25))
        u.mem_write(e.RAM+0x30000,b'\0'*256)
        desc=b'';eas=b''
        for i in range(n):
            op,rm,kind=[(0xd9,6,1),(0xd8,0xe,3),(0xd8,6,4),(0xd9,0x1f,2)][i%4]
            desc+=struct.pack('<IBBBB',0x10000+i*2,op,rm,1,kind)
            eas+=struct.pack('<I',0x40000 if i%4==3 else 0x30000)
        u.mem_write(e.CPU+0x3000,desc);u.mem_write(e.CPU+0x3800,eas)
        retired=e.call(e.BASE+e.symbols['_ZN2tj6engine11X87FastRunNERNS0_8CpuStateEPKNS0_7X87DescEiPKj'][0],e.CPU,e.CPU+0x3000,n,e.CPU+0x3800)
        instructions=e.count
        e.call(e.BASE+e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],e.CPU+40)
        state=bytes(u.mem_read(e.CPU,276))+bytes(u.mem_read(e.RAM+0x30000,256))
        assert retired==n,(n,retired)
        results.append({'n':n,'retired':retired,'arm64_instructions':instructions,'state_sha256':hashlib.sha256(state).hexdigest()})
    return results

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();x=run(a.baseline);y=run(a.candidate)
    for old,new in zip(x,y):assert old['state_sha256']==new['state_sha256'] and old['retired']==new['retired'],(old,new)
    report={'passed':True,'baseline':x,'candidate':y,'switch_performance_measured':False}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
