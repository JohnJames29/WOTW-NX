"""Owned x86 resource parser + original bulk collector + production page allocator.
This replays resource lifetimes, NOT complete Tom/Jerry Challenge gameplay.
Read callbacks use checked bulk copies; post-load GPU table setup is a boundary.
No original bytes, game images or asset fixtures are exported.
"""
import argparse,hashlib,json,struct,subprocess
from pathlib import Path
from unicorn import UC_HOOK_CODE,UC_HOOK_MEM_INVALID,UcError
from unicorn.x86_const import *
from expert081_original_tests import Original
class Allocator:
    def __init__(self,driver):
        self.p=subprocess.Popen([str(driver.resolve())],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
    def call(self,op,*args):
        self.p.stdin.write(' '.join(map(str,(op,*args)))+'\n');self.p.stdin.flush()
        line=self.p.stdout.readline();assert line,'allocator driver ended';return list(map(int,line.split()))
    def allocate(self,n,align=4096,owner=0,epoch=0):return self.call('A',n,align,owner,epoch)[0]
    def free(self,a):assert self.call('F',a)[0],hex(a)
    def stats(self):return dict(zip(['capacity','allocated','peak','live','free','largest','allocs','frees','badFrees'],self.call('S')))
    def close(self):self.p.stdin.close();assert self.p.wait(timeout=10)==0
class Replay(Original):
    def __init__(self,image,allocator):
        super().__init__(image);self.a=allocator;self.epoch=0
        self.u.mem_map(0x3400000,0x10000000-0x3400000)
        self.u.mem_map(0xF0010000,0x1000);self.u.mem_unmap(0,0x10000)
        self.p(0x15CA7E0,'I',0x194B0);self.p(0x15CA7E4,'I',0x8BD00);self.p(0xF6AA8,'I',0x1400000)
        self.p(0xEE118,'I',0xF0010166);self.p(0xEE088,'I',0xF0010171)
        self.source=b'';self.pos=0;self.loads=0;self.geometry_prefixes=0;self.kernel_allocs=0;self.kernel_frees=0
        self.allow_assert=False;self.assertions=0;self.fault=None
        self.u.hook_add(UC_HOOK_CODE,self.boundary)
        self.u.hook_add(UC_HOOK_MEM_INVALID,self.invalid)
    def invalid(self,u,access,address,size,value,data):
        self.fault={'eip':f'{u.reg_read(UC_X86_REG_EIP):08X}','address':address,'size':size};return False
    def ret(self,n=0,value=None):
        sp=self.u.reg_read(UC_X86_REG_ESP);r=self.g(sp);self.u.reg_write(UC_X86_REG_ESP,sp+4+n);self.u.reg_write(UC_X86_REG_EIP,r)
        if value is not None:self.u.reg_write(UC_X86_REG_EAX,value)
    def boundary(self,u,at,size,data):
        sp=u.reg_read(UC_X86_REG_ESP)
        if at==0x16940:
            dst=self.g(sp+4);n=self.g(sp+8)
            if not dst:return # execute original REP and capture its real null read/write
            assert self.pos+n<=len(self.source)
            u.mem_write(dst,self.source[self.pos:self.pos+n]);self.pos+=n
            self.p(0x18465C,'I',0x6800000+self.pos);self.ret(value=n)
        elif at==0xF0010166:
            n=self.g(sp+4);align=self.g(sp+16) or 4096
            self.kernel_allocs+=1;self.ret(20,self.a.allocate(n,align,self.g(sp),self.epoch))
        elif at==0xF0010171:
            p=self.g(sp+4)&0x0FFFFFFF
            if p:self.a.free(p);self.kernel_frees+=1
            self.ret(4,0)
        elif at in (0x79AF0,0x7C580,0x241B0):self.ret(value=0) # hardware fixups / diagnostic formatting
        elif at==0x7456B:self.ret(4) # production CRT's FS-free SetLastError shim
        elif at==0x930D0:
            self.assertions+=1
            if not self.allow_assert:raise AssertionError(('unexpected original assertion',self.label,hex(self.g(sp)),self.pos,self.a.stats()))
            self.ret()
    def load(self,p):
        self.label=p.name;self.source=p.read_bytes();self.pos=0
        assert len(self.source)<=16<<20
        self.u.mem_write(0x6800000,self.source);self.p(0x18465C,'I',0x6800000)
        self.run(0x79EE0,args=(0x2900000,0x16940,0))
        if p.suffix.upper()=='.XBD':assert 0<self.pos<=len(self.source);self.geometry_prefixes+=1
        else:assert self.pos==len(self.source),(p.name,self.pos,len(self.source))
        self.loads+=1
    def unload(self):
        self.run(0x8BD60);assert self.g(0x164CC50)==0
        self.run(0x19545,0x1954F);self.run(0x195A0)
        # Palette-slot reset from the original graphics phase initialization.
        # FE and arena roots belong to different phases, never one combined scene.
        self.run(0x7D3BD,0x7D3C7)
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('image','assets','driver','report'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--cycles',type=int,default=24);a=p.parse_args()
    files={f.relative_to(a.assets).as_posix().upper():f for f in a.assets.rglob('*') if f.is_file()}
    image=a.image.read_bytes();alloc=Allocator(a.driver);replay=Replay(image,alloc);checkpoints=[];seen=set()
    arenas=['CABIN','WILDWEST','SHIP','SCRAP','KITCHEN','ISLAND','BANQUET','LAB','HAUNTED','BUILDING','HELL','MARKET']
    for cycle in range(a.cycles):
        replay.epoch=cycle+1
        front=['GFX/FE/LEVEL.XMF','GFX/FE/FE.XMF','GFX/FE/REDWAR.XMF','GFX/FE/WARTITLE.XMF']
        arena=arenas[cycle%len(arenas)]
        paths = [n for n in sorted(files) if n.startswith('GFX/'+arena+'/') and n.endswith('.XMF')]
        for character in ('TOM','JERRY'):
            paths += ['GFX/CAST/'+character+'/'+character+'.XBD','GFX/CAST/'+character+'/'+character+'P.XBD']
        for label,phase in [('front-end',front),(arena,paths)]:
            for name in phase:
                if name not in files:continue
                replay.load(files[name]);seen.add(name)
            loaded=alloc.stats();replay.unload();after=alloc.stats()
            assert after['allocated']==after['live']==0 and after['largest']==after['capacity']==64<<20
            checkpoints.append({'cycle':cycle+1,'phase':label,'loaded':loaded,'after_original_bulk_free':after})
    # Controlled memory pressure with the exact real front-end payload. This
    # proves capacity isolation and the original assertion-to-null-copy path;
    # 24 MiB is an explicit fixture, not an invented physical live-set trace.
    charged_bridge=alloc.allocate(32<<20);fixture=alloc.allocate(24<<20);assert charged_bridge and fixture
    replay.allow_assert=True
    try:replay.load(files['GFX/FE/LEVEL.XMF']);raise AssertionError('old pressure fixture did not fail')
    except UcError:pass
    assert replay.assertions and replay.fault['eip']=='00016957' and replay.fault['address']==0,replay.fault
    before=alloc.stats();alloc.free(charged_bridge);replay.allow_assert=False;replay.p(0x15C4684,'I',0)
    replay.load(files['GFX/FE/LEVEL.XMF']);replay.unload();alloc.free(fixture);after=alloc.stats()
    assert after['allocated']==0 and after['badFrees']==0
    alloc.close()
    report={'passed':True,'cycles':a.cycles,'owned_resource_loads':replay.loads,'xbd_geometry_prefixes_only':replay.geometry_prefixes,'unique_resources':len(seen),'original_bulk_collector': '0008BD60',
        'original_parser':'00079EE0','resource_copy':'00016940','gpu_alloc_dispatch':'0007C4D0 -> 0008BD00 -> 00095800 -> MmAllocateContiguousMemoryEx',
        'kernel_allocs':replay.kernel_allocs,'kernel_frees':replay.kernel_frees,'checkpoints':checkpoints,
        'pressure_fixture':{'explicit_live_fixture_bytes':24<<20,'old_port_charge':32<<20,'matching_null_fault':replay.fault,'before':before,'after':after,'same_original_asset_load_succeeds_with_isolated_bridge':True},
        'source_image_sha256':hashlib.sha256(image).hexdigest(),'allocator_driver_sha256':hashlib.sha256(a.driver.read_bytes()).hexdigest(),
        'tracked_source_sha256':{n:hashlib.sha256((Path(__file__).resolve().parents[1]/n).read_bytes()).hexdigest() for n in ['source/runtime/platform/range_allocator.h','tests/stability081_allocator_driver.cpp','tests/stability081_original_memory_tests.py']},
        'complete_challenge_gameplay_emulated':False,'actual_hardware_peak_or_fragmentation_proven':False,'physical_switch_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps({k:v for k,v in report.items() if k!='checkpoints'}))
if __name__=='__main__':main()
