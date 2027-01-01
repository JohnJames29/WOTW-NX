"""Differential replay of actual draw3D/UI/batching source using owned XMF meshes.

This is a host CPU test. GLES calls, guest simulation and animation playback are
not emulated. Real vertex/index bytes are used with controlled matrix states.
Generated fixtures contain game data and must not be included in a release.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess

ROOT=Path(__file__).resolve().parents[1]


def function(text,name):
    at=text.index(name);start=text.rfind('\n',0,at)+1
    brace=text.index('{',at);depth=1;end=brace+1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]+'\n'


def meshes(path):
    b=path.read_bytes()
    if b[:4]!=b'XMF1':return []
    u=lambda o:struct.unpack_from('<I',b,o)[0]
    h=lambda o:struct.unpack_from('<H',b,o)[0]
    s=lambda o:struct.unpack_from('<i',b,o)[0]
    ox=0x30+u(0x1c);fx=ox+u(0x20)+u(0x24)+u(0x28)+(0 if u(0x14)==0xabcd else u(0x18))
    assert b[ox:ox+4]==b'OXMF' and b[fx:fx+4]==b'FXMF'
    result=[]
    sizes=[0,12,8,12,12,4,4,4,4,8,12,0,4,8,4,6]
    for obj in range(u(8)):
        ob=ox+4+obj*0x4c;part=ox+u(ob);ib=ox+u(ob+8);words=ox+u(ib+4)
        for pi in range(h(ob+4)):
            p=part+pi*0x54;n=u(p+8)+u(p+12)
            if not h(p+0x14) or n<3 or n>65535:continue
            di=ox+u(p+0x40);offs=[-1]*7;stride=0;valid=True
            for t in range(16):
                tok=u(di+0x10+t*4)
                if tok==11:break
                if tok in (1,3):slot=0 if offs[0]<0 else 1
                elif tok==4:slot=1
                elif tok==2:slot=2 if offs[2]<0 else 3
                elif tok==13:slot=5
                elif tok==14:slot=6
                elif tok in (5,7):slot=4
                else:valid=False;break
                offs[slot]=stride;stride+=sizes[tok]
            if not valid or offs[0]<0 or not stride:continue
            ix=list(struct.unpack_from('<'+'H'*n,b,words+u(p+0x10)*2))
            lo=min(ix);hi=max(ix);base=s(p+0x44);vb=fx+u(ox+u(di+4)+4)
            begin=vb+(base+lo)*stride;end=vb+(base+hi+1)*stride
            assert 0<=begin<end<=len(b),(path.name,obj,pi,begin,end,len(b))
            result.append((path.name,obj,pi,stride,offs,b[begin:end],struct.pack('<'+'H'*n,*(i-lo for i in ix))))
    return result


COMMON=r'''
using GLuint=uint32_t;
struct ShaderRec{uint32_t handle=0,fn=0;int stride=0,posOff=-1,uvOff=-1,colorOff=-1,uv2Off=-1,normOff=-1,boneRegOff=-1,boneWtOff=-1;};
static ShaderRec shader;
static struct{bool meshReuse=true,optimize=true;}gConfig;
static float g_vsc[304][4]{},g_psc[16][4]{};
static uint32_t g_curVS=1,gCurVB=0x8000,gCurStride=0,gBaseVertex=0,gStageTex[4]{},gStagePal[4]{};
static uint32_t gRProg=1,gWhiteTex=17;
struct Target{uint32_t texture=19;};static Target target,*gActiveTarget=nullptr;
static uint64_t gMeshReferences=0,gMeshDecoded=0,gSkinDecoded=0,gGpuClipVertices=0,gMergedDraws=0,gSegmentMerged=0,gRenderHostTicks=0,gPbDraws=0;
static bool gLastTexLinear=false;static int gLastTexW=64,gLastTexH=32;
static const std::vector<uint8_t>*memory=nullptr;
static bool fault=false,particle=false,flat=false,ui=false,capture=true;
static uint32_t colorMask=1,zwrite=1,dst=0x303,wrapU=1,wrapV=1;
static tj::platform::VertexReuse gVertexReuse;
static std::vector<RVertex>gDrawVertices,gFrameVertices;
static std::vector<uint16_t>gDrawIndices,gFrameIndices,gPushIndices;
struct QueuedDraw{uint32_t vbOfs=0,ibOfs=0,vCount=0,iCount=0;GLuint texture=0;uint8_t alpha=0,additive=0,depth=0,depthWrite=0,clampU=0,clampV=0,raw3D=0;float raw[19]{};};
static std::vector<QueuedDraw>gFrameDraws;
static constexpr size_t kFrameVbCapBytes=4u<<20,kFrameIbCapBytes=2u<<20;
static std::vector<uint32_t>captured;
static uint32_t normGpu(uint32_t x){return x&0x7fffffffu;}
static bool GuestMemoryFaultPending(){return fault;}
static const void*GuestPtrRawConst(uint32_t x,size_t n){if(x<0x10000||x-0x10000>memory->size()||n>memory->size()-(x-0x10000)){fault=true;return nullptr;}return memory->data()+x-0x10000;}
static void*GuestPtrRaw(uint32_t x,size_t n){return const_cast<void*>(GuestPtrRawConst(x,n));}
static bool guestRead(uint32_t x,void*out,size_t n){uint32_t v=0;
 if(x==gCurVB+4)v=0x10000;else if(x==0xA65CC)v=colorMask;else if(x==0xA65C0)v=zwrite;else if(x==0xA65BC)v=dst;
 else if(x==0xA62C0)v=wrapU;else if(x==0xA62C4)v=wrapV;else if(x==0xA65A4)v=0;
 else {const void*p=GuestPtrRawConst(x,n);if(!p)return false;memcpy(out,p,n);return true;}
 memcpy(out,&v,n);return true;}
static const ShaderRec*findShader(uint32_t){return &shader;}
static bool isParticle(const ShaderRec*){return particle;}
static bool isUi(const ShaderRec*){return ui;}
static uint32_t techFn(uint32_t x){return flat&&x==0x17E980?shader.fn:0xf0000000u+x;}
static GLuint resolveResourceTexture(uint32_t,uint32_t){return 21;}
static GLuint resolveRawTexture(uint32_t,uint32_t,uint32_t){return 21;}
static bool isNpotTexture(GLuint x){return x==21&&gLastTexLinear;}
static void flushDrawQueue(bool=false){
 if(capture)for(const auto&q:gFrameDraws)for(uint32_t j=0;j<q.iCount;j++){
  const auto&p=gFrameVertices[q.vbOfs/sizeof(RVertex)+gFrameIndices[q.ibOfs/2+j]];
  canonical(p,captured);captured.push_back(q.texture);
  captured.push_back(q.alpha|(q.additive<<1)|(q.depth<<2)|(q.depthWrite<<3)|(q.clampU<<4)|(q.clampV<<5)|(q.raw3D<<6));
  if(q.raw3D)for(float v:q.raw){uint32_t bits;memcpy(&bits,&v,4);captured.push_back(bits);}
 }
 gFrameVertices.clear();gFrameIndices.clear();gFrameDraws.clear();gSegmentMerged=0;
}
static void clipPoint(float x,float y,float z,float out[4]){float p[4]={x,y,z,1};for(int r=0;r<4;++r)out[r]=g_vsc[100+r][0]*p[0]+g_vsc[100+r][1]*p[1]+g_vsc[100+r][2]*p[2]+g_vsc[100+r][3];}
static uint32_t packTint(const float*c){auto q=[](float f){int v=(int)(f*255.0f+0.5f);return(uint32_t)(v<0?0:v>255?255:v);};return(q(c[3])<<24)|(q(c[0])<<16)|(q(c[1])<<8)|q(c[2]);}
static void init(const Fixture& f,int flags,bool initializeMatrices=true){
 memory=&f.data;shader={1,1,(int)f.stride,f.off[0],f.off[2],f.off[4],f.off[3],f.off[1],f.off[5],f.off[6]};
 gCurStride=f.stride;gBaseVertex=0;gConfig.meshReuse=!(flags&1);gConfig.optimize=!(flags&2);particle=flags&4;
 gLastTexLinear=flags&8;zwrite=!(flags&16);dst=(flags&32)?1:0x303;wrapU=(flags&64)?3:1;wrapV=(flags&128)?3:1;
 colorMask=!(flags&256);gActiveTarget=(flags&512)?&target:nullptr;fault=false;captured.clear();
 gFrameVertices.clear();gFrameIndices.clear();gFrameDraws.clear();
 if(!initializeMatrices)return;
 for(int i=0;i<304;i++)for(int j=0;j<4;j++)g_vsc[i][j]=((i*13+j*7)%31-15)*0.03125f;
 if(flags&1024)for(int i:{135,137,139})for(int j=0;j<4;j++)g_vsc[i][j]=0;
 for(int i=0;i<16;i++)for(int j=0;j<4;j++)g_psc[i][j]=0.625f;
}
'''


def namespace(text,name,new):
    if new:
        vertex='using RVertex=tj::platform::RenderVertex;\n'
        canon='static void canonical(const RVertex&p,std::vector<uint32_t>&v){for(int i=0;i<6;i++){uint32_t b;memcpy(&b,(const float*)&p+i,4);v.push_back(b);}for(int i=0;i<4;i++){float f=((p.rgba>>(i*8))&255)/255.0f;uint32_t b;memcpy(&b,&f,4);v.push_back(b);}}\n'
    else:
        vertex='struct RVertex { float x,y,z,w,u,v,r,g,b,a; };\n'
        canon='static void canonical(const RVertex&p,std::vector<uint32_t>&v){for(int i=0;i<10;i++){uint32_t b;memcpy(&b,(const float*)&p+i,4);v.push_back(b);}}\n'
    funcs=['fillRawTransform(','sameDrawState(']
    if new:funcs+=['beginDrawVertices(']
    funcs+=['drawBatch(','triangulate(','makeRV(','drawUI(','draw3D(','runPushBuffer(']
    common=COMMON if new else COMMON.replace('tj::platform::VertexReuse gVertexReuse','r24_reference::VertexReuse gVertexReuse')
    result='namespace '+name+' {\n'+vertex+canon+common
    if not new:result+=function(text,'unpackColor(')
    result+='\n'.join(function(text,fn) for fn in funcs)
    return result+'}\n'


DRIVER=r'''
int main(int argc,char**argv){assert(argc==2);std::ifstream f(argv[1],std::ios::binary);auto rd=[&](){uint32_t n;f.read((char*)&n,4);assert(f);return n;};
 std::vector<Fixture>all;uint32_t n=rd();for(uint32_t i=0;i<n;i++){Fixture x;x.stride=rd();for(auto&o:x.off)o=(int32_t)rd();x.indexOffset=rd();x.count=rd();x.data.resize(rd());f.read((char*)x.data.data(),x.data.size());assert(f);all.push_back(std::move(x));}
 size_t checks=0,referenceVertices=0;
 for(const auto&x:all)for(int flags:{0,1,2,3,4,8,12,16,32,64,128,256,512,1024,1025,1032}){
  old::capture=now::capture=true;old::init(x,flags);now::init(x,flags);
  for(int draw=0;draw<3;draw++){old::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);now::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);}
  old::flushDrawQueue();now::flushDrawQueue();
  if(old::captured!=now::captured){size_t at=0;while(at<std::min(old::captured.size(),now::captured.size())&&old::captured[at]==now::captured[at])++at;std::cerr<<"Mismatch fixture="<<checks/16<<" flags="<<flags<<" word="<<at<<" old="<<(at<old::captured.size()?old::captured[at]:0)<<" new="<<(at<now::captured.size()?now::captured[at]:0)<<"\n";return 2;}
  assert(old::fault==now::fault);++checks;referenceVertices+=old::captured.size()/((flags&4)?12:31);
 }
 // Covers malformed declarations, guest index/VB bounds, empty draw and overflow.
 for(const auto&x:all){for(int test=0;test<9;test++){
  old::init(x,0);now::init(x,0);uint32_t count=x.count,idx=0x10000+x.indexOffset,up=0,stride=0;
  if(test==0)old::shader.posOff=now::shader.posOff=x.stride-4;
  if(test==1)old::shader.boneWtOff=now::shader.boneWtOff=x.stride;
  if(test==2)idx=0x0ffff000;
  if(test==3)count=65536;
  if(test==4)count=2;
  if(test==5)old::gBaseVertex=now::gBaseVertex=0xffffffffu;
  if(test==6){up=0x0ffff000;stride=x.stride;}
  if(test==7){idx=0;count=6;}
  if(test==8){up=0x10000;stride=x.stride;}
  old::draw3D(5,count,0,idx,up,stride);now::draw3D(5,count,0,idx,up,stride);old::flushDrawQueue();now::flushDrawQueue();
  assert(old::captured==now::captured&&old::fault==now::fault);++checks;
 }}
 // Skin guard boundaries, missing influences and non-normalized byte weights.
 for(int pattern=0;pattern<8;pattern++)for(int flags:{0,1024}){
  Fixture x=all[0];assert(x.off[5]>=0&&x.off[6]>=0);
  for(size_t at=0;at<x.indexOffset;at+=x.stride)for(int bone=0;bone<4;bone++){
   const uint16_t values[]={0xcdcd,(uint16_t)-97,(uint16_t)-96,(uint16_t)-95,0,205,206,32767};
   uint16_t r=values[(pattern+bone)%8];uint8_t w=pattern==0?0:pattern==1?1:pattern==2?255:(uint8_t)(17+bone*61);
   memcpy(x.data.data()+at+x.off[5]+bone*2,&r,2);x.data[at+x.off[6]+bone]=w;
  }
  old::init(x,flags);now::init(x,flags);old::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);now::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);old::flushDrawQueue();now::flushDrawQueue();assert(old::captured==now::captured&&old::fault==now::fault);++checks;
 }
 // Exercise the real NV2A parser with actual mesh bytes, all primitive forms,
 // packed/single/range index packets and invalid guest spans. No static cache.
 for(size_t fixture=0;fixture<all.size();fixture+=std::max<size_t>(1,all.size()/12))for(int mode=0;mode<12;mode++){
  Fixture x=all[fixture];std::vector<uint32_t>pb;
  auto packet=[&](uint32_t method,const std::vector<uint32_t>&pay){assert(pay.size()<=2047);pb.push_back((uint32_t)(pay.size()<<18)|method);pb.insert(pb.end(),pay.begin(),pay.end());};
  std::vector<uint32_t>addr(16),fmt(16);addr[0]=0x10000+x.off[0];fmt[0]=(x.stride<<8)|0x32;
  if(x.off[2]>=0){addr[1]=0x10000+x.off[2];fmt[1]=(x.stride<<8)|0x22;}
  if(x.off[4]>=0){addr[2]=0x10000+x.off[4];fmt[2]=(x.stride<<8)|0x40;}
  if(mode==10)addr[0]=0x0ffff000;
  if(mode==11)fmt[0]=(4<<8)|0x32;
  packet(0x1720,addr);packet(0x1760,fmt);packet(0x035C,{1});packet(0x0348,{mode&1?1u:0x303u});
  uint32_t primitive[]={5,6,8,9,7};packet(0x17FC,{primitive[mode%5]});std::vector<uint32_t>pay;
  const uint8_t*indices=x.data.data()+x.indexOffset;
  if(mode%3==0){for(uint32_t i=0;i<x.count;i+=2){uint32_t v=0;memcpy(&v,indices+i*2,std::min<uint32_t>(4,(x.count-i)*2));pay.push_back(v);if(pay.size()==2047){packet(0x1800,pay);pay.clear();}}if(!pay.empty())packet(0x1800,pay);}
  else {for(uint32_t i=0;i<x.count;i++){uint16_t v;memcpy(&v,indices+i*2,2);pay.push_back(v);if(pay.size()==2047){packet(mode%3==1?0x1808:0x1810,pay);pay.clear();}}if(!pay.empty())packet(mode%3==1?0x1808:0x1810,pay);}
  packet(0x17FC,{0});pb.push_back(0);uint32_t desc=((uint32_t)x.data.size()+3)&~3u,data=desc+16,size=(uint32_t)pb.size()*4;
  x.data.resize(data+size);uint32_t descriptor[]={0,data+0x10000,0,size};memcpy(x.data.data()+desc,descriptor,16);memcpy(x.data.data()+data,pb.data(),size);
  old::init(x,mode&1);now::init(x,mode&1);old::runPushBuffer(desc+0x10000,0);now::runPushBuffer(desc+0x10000,0);old::flushDrawQueue();now::flushDrawQueue();assert(old::captured==now::captured&&old::fault==now::fault);++checks;
 }
 // A long segment exceeds both vertex-stream and draw-count flush boundaries.
 {auto&x=all[0];old::init(x,0);now::init(x,0);for(int i=0;i<1100;i++){old::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);now::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);}old::flushDrawQueue();now::flushDrawQueue();assert(old::captured==now::captured);++checks;}
 // UI FVF and shader paths, alpha/color endpoints and normalized linear UVs.
 {Fixture x;x.stride=24;x.data.resize(24*12);x.off={0,-1,12,-1,16,-1,-1};for(int i=0;i<12;i++){float p[6]={(float)i*.03125f,(float)(12-i)*.0625f,.25f,.75f,.875f,1};memcpy(x.data.data()+i*24,p,24);uint32_t c=(i*23u<<24)|(i*19u<<16)|(i*17u<<8)|(i*13u);memcpy(x.data.data()+i*24+16,&c,4);}
  for(int mode=0;mode<8;mode++){old::init(x,mode&1?8:0);now::init(x,mode&1?8:0);old::ui=now::ui=true;old::flat=now::flat=mode&2;old::g_curVS=now::g_curVS=(mode&4)?0:1;old::drawUI(8,12,0x10000,24);now::drawUI(8,12,0x10000,24);old::flushDrawQueue();now::flushDrawQueue();assert(old::captured==now::captured);++checks;}old::g_curVS=now::g_curVS=1;
 }
 auto bench=[&](bool candidate,int rounds){double best=1e99;volatile uint64_t sink=0;old::init(all[0],0);now::init(all[0],0);for(int run=0;run<5;run++){auto start=std::chrono::steady_clock::now();for(int frame=0;frame<rounds;frame++)for(int player=0;player<4;player++)for(size_t j=0;j<std::min<size_t>(9,all.size());j++){auto&x=all[j];if(candidate){now::capture=false;now::init(x,0,false);now::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);sink+=now::gFrameVertices.size();now::flushDrawQueue();}else{old::capture=false;old::init(x,0,false);old::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);sink+=old::gFrameVertices.size();old::flushDrawQueue();}}double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/rounds;best=std::min(best,ms);}assert(sink);return best;};
 // Run in alternating order to reduce warmup/thermal order bias.
 double a=bench(false,100),b=bench(true,100),c=bench(true,100),d=bench(false,100);
 std::cout<<"{\"passed\":true,\"mesh_parts\":"<<all.size()<<",\"differential_checks\":"<<checks<<",\"reference_vertex_comparisons\":"<<referenceVertices<<",\"baseline_host_ms\":"<<(a+d)/2<<",\"candidate_host_ms\":"<<(b+c)/2<<",\"baseline_vertex_bytes\":40,\"candidate_vertex_bytes\":28}"<<std::endl;
}
'''

ARM_DRIVER=r'''
extern "C" void GeometryModuleAnchor(){}
extern "C" void EngineSetGuestWindow(uint32_t,void*,size_t){}
static size_t resultWords=0;
extern "C" uint64_t GeometryReplayRun(uint32_t candidate,const void*bytes,size_t size,uint32_t stride,const int32_t*offs,uint32_t indexOffset,uint32_t count,uint32_t flags){
 Fixture x;x.stride=stride;x.indexOffset=indexOffset;x.count=count;memcpy(x.off.data(),offs,28);x.data.assign((const uint8_t*)bytes,(const uint8_t*)bytes+size);
 if(candidate){now::capture=true;now::init(x,flags);now::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);now::flushDrawQueue();resultWords=now::captured.size();return (uint64_t)now::captured.data();}
 old::capture=true;old::init(x,flags);old::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);old::flushDrawQueue();resultWords=old::captured.size();return (uint64_t)old::captured.data();
}
extern "C" size_t GeometryReplayWords(){return resultWords;}
int main(){return 0;}
'''


def arm64_check(a,source,records):
    from arm64_elf import ArmElf
    from unicorn import UC_HOOK_CODE
    from unicorn.arm64_const import UC_ARM64_REG_X0,UC_ARM64_REG_X30,UC_ARM64_REG_PC
    arm_source=a.out/'maximum_geometry_arm64.cpp'
    arm_source.write_text(source.replace('static void draw3D(','__attribute__((noinline,noclone)) static void draw3D(')+ARM_DRIVER)
    elf=a.out/'maximum_geometry_arm64.elf';cc=a.devkitpro/'devkitA64/bin/aarch64-none-elf-g++.exe'
    cmd=[str(cc),'-g','-O3','-std=gnu++17','-fno-exceptions','-fno-rtti','-ffunction-sections','-fdata-sections',
         '-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-fPIE','-D__SWITCH__',
         '-I'+str(ROOT/'source'),'-I'+str(a.devkitpro/'libnx/include'),'-specs='+str(a.devkitpro/'libnx/switch.specs'),
         str(arm_source),'-Wl,--gc-sections,--undefined=EngineSetGuestWindow,--undefined=GeometryReplayRun,--undefined=GeometryReplayWords',
         '-L'+str(a.devkitpro/'libnx/lib'),'-lnx','-lm','-o',str(elf)]
    built=subprocess.run(cmd,env=dict(os.environ,DEVKITPRO=a.devkitpro.as_posix()),capture_output=True,text=True)
    if built.returncode:raise RuntimeError(built.stdout+built.stderr)
    e=ArmElf(elf);u=e.uc;heap=0x7400000000;u.mem_map(heap,128<<20);allocations={}
    u.hook_del(e.counter_hook)
    phase={'entry':0,'return':0,'start':0,'count':0}
    def count_instruction(u,addr,size,data):
        e.count+=1
        if addr==phase['entry']:
            phase['start']=e.count;phase['return']=u.reg_read(UC_ARM64_REG_X30)
        elif addr==phase['return']:
            phase['count']=e.count-phase['start'];phase['return']=0
    u.hook_add(UC_HOOK_CODE,count_instruction)
    services={e.BASE+e.symbols[n][0]:n for n in ['malloc','calloc','realloc','free','_malloc_r','_calloc_r','_realloc_r','_free_r','rmutexLock','rmutexUnlock','__cxa_guard_acquire','__cxa_guard_release','printf','iprintf','fflush','puts','__syscall_getreent'] if n in e.symbols}
    def hook(u,addr,size,data):
        nonlocal heap
        name=services[addr];result=0
        if name in ('malloc','calloc','realloc','_malloc_r','_calloc_r','_realloc_r'):
            shift=int(name.startswith('_'));op=name.strip('_').split('_')[0]
            x0=u.reg_read(UC_ARM64_REG_X0+shift);x1=u.reg_read(UC_ARM64_REG_X0+shift+1)
            n=x1 if op=='realloc' else x0*x1 if op=='calloc' else x0
            result=heap;heap+=(n+15)&~15;assert heap<0x7408000000
            if op=='realloc' and x0:u.mem_write(result,bytes(u.mem_read(x0,min(n,allocations[x0]))))
            allocations[result]=n
        elif name=='__syscall_getreent':result=e.CPU+0x1000
        elif name=='__cxa_guard_acquire':result=1
        elif name=='__cxa_guard_release':u.mem_write(u.reg_read(UC_ARM64_REG_X0),b'\1')
        u.reg_write(UC_ARM64_REG_X0,result);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    for addr in services:u.hook_add(UC_HOOK_CODE,hook,begin=addr,end=addr)
    results=[]
    # Both front and rear Tom mesh parts, lit/unlit, indexed reuse off/on, particles.
    for mesh_index in [0,1,7,8]:
        record=records[mesh_index];stride,*fields=struct.unpack_from('<I7iIII',record)
        offs=fields[:7];index_offset,count,size=fields[7:];payload=record[44:]
        assert len(payload)==size
        for flags in [0,1,4,8,1024]:
            states=[];counts=[];decode_counts=[]
            for candidate in [0,1]:
                phase['entry']=e.symbol('_ZN3'+('now' if candidate else 'old')+'L6draw3DE');phase['count']=0
                u.mem_write(e.RAM,payload);u.mem_write(e.CPU+0x4000,struct.pack('<7i',*offs))
                out=e.call(e.symbol('GeometryReplayRun'),candidate,e.RAM,len(payload),stride,e.CPU+0x4000,index_offset,count,flags)
                counts.append(e.count);decode_counts.append(phase['count']);assert phase['count']>0
                words=e.call(e.symbol('GeometryReplayWords'))
                states.append(bytes(u.mem_read(out,words*4)))
            assert states[0]==states[1],(mesh_index,flags)
            results.append({'tom_part':mesh_index,'flags':flags,'baseline_arm64_instructions':counts[0],'candidate_arm64_instructions':counts[1],'baseline_draw_arm64_instructions':decode_counts[0],'candidate_draw_arm64_instructions':decode_counts[1],'canonical_words':len(states[0])//4,'state_sha256':hashlib.sha256(states[0]).hexdigest()})
    return {'passed':True,'cases':results,'elf_sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),'execution':'Actual devkitA64 GCC compiled draw3D/batching and real Tom vertex/index data under Unicorn; allocator/OS/log APIs stubbed; includes canonical-output capture cost; not cycles or Switch FPS.'}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline-root',type=Path,required=True);p.add_argument('--assets',type=Path,required=True)
    p.add_argument('--compiler',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--devkitpro',type=Path)
    p.add_argument('--all-arenas',action='store_true',help='Include every top-level arena XMF, including world and damage meshes')
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
    paths=list(a.assets.glob('GFX/CAST/TOM/tomp.XBD'))
    paths+=sorted(a.assets.glob('GFX/CAST/*/*p.XBD'))
    paths+=list(a.assets.glob('GFX/KITCHEN/OBJECTS.xmf'))
    if a.all_arenas:
        paths+=sorted(a.assets.glob('GFX/*/*.xmf'))
    paths=list(dict.fromkeys(paths));assert paths
    records=[];manifest=[]
    for path in paths:
        for name,obj,part,stride,offs,vb,ib in meshes(path):
            records.append(struct.pack('<I7iIII',stride,*offs,len(vb),len(ib)//2,len(vb)+len(ib))+vb+ib)
            manifest.append({'asset':str(path.relative_to(a.assets)),'asset_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'object':obj,'part':part,'stride':stride,'references':len(ib)//2,'vertex_window':len(vb)//stride})
    fixture=a.out/'owned-geometry-fixtures.bin';fixture.write_bytes(struct.pack('<I',len(records))+b''.join(records))
    head='''#include <algorithm>\n#include <array>\n#include <cassert>\n#include <chrono>\n#include <cmath>\n#include <cstdint>\n#include <cstring>\n#include <fstream>\n#include <iostream>\n#include <vector>\n#include "runtime/platform/vertex_reuse.h"\n#include "runtime/platform/render_geometry.h"\nnamespace tj::timing{enum{RenderPrep};struct Scope{Scope(int){}};}\nstruct HostPhaseTimer{HostPhaseTimer(uint64_t&){}};\nstruct Fixture{uint32_t stride,indexOffset,count;std::array<int,7>off;std::vector<uint8_t>data;};\n'''
    old=(a.baseline_root/'source/main.cpp').read_text();new=(ROOT/'source/main.cpp').read_text()
    old_reuse=(a.baseline_root/'source/runtime/platform/vertex_reuse.h').read_text()
    old_reuse=old_reuse.replace('#pragma once','').replace('namespace tj::platform {','namespace r24_reference {')
    bodies=head+old_reuse+namespace(old,'old',False)+namespace(new,'now',True)
    source=a.out/'maximum_geometry_replay.cpp';source.write_text(bodies+DRIVER)
    exe=a.out/'maximum_geometry_replay.exe'
    env=dict(os.environ);env['PATH']=str(a.compiler.parent)+';'+env['PATH']
    subprocess.run([str(a.compiler),'-O3','-std=c++17','-I'+str(ROOT/'source'),str(source),'-o',str(exe)],env=env,check=True)
    result=subprocess.run([str(exe),str(fixture)],env=env,capture_output=True,text=True)
    if result.returncode:raise RuntimeError(result.stdout+result.stderr+'\nExit '+str(result.returncode))
    print(result.stdout,end='');report=json.loads(result.stdout.splitlines()[-1]);report.update({'workload':'Source-extracted actual draw3D/UI/batching and owned meshes; controlled matrices, CPU only. Four copies of Tom parts per benchmark frame.','all_available_arena_xmf_included':a.all_arenas,'switch_measurements':False,'real_asset_parts':manifest,'gpu_color_limitation':'CPU UNORM conversion matches all checked colors; native GLES normalized attribute conversion and pixel output require physical Switch validation.',
        'baseline_main_sha256':hashlib.sha256((a.baseline_root/'source/main.cpp').read_bytes()).hexdigest(),
        'candidate_main_sha256':hashlib.sha256((ROOT/'source/main.cpp').read_bytes()).hexdigest(),
        'baseline_and_candidate_use_their_respective_vertex_reuse_headers':True,
        'generated_replay_source_sha256':hashlib.sha256(source.read_bytes()).hexdigest()})
    if a.devkitpro:
        report['arm64_differential']=arm64_check(a,bodies,records)
        print('ARM64 differential:',len(report['arm64_differential']['cases']),'cases passed',flush=True)
    (a.out/'geometry-replay.json').write_text(json.dumps(report,indent=2)+'\n')


if __name__=='__main__':main()
