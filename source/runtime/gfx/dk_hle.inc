// Included by main.cpp after the v0.81 GLES renderer. v0.90 deko3d submission
// for the SAME semantic draws: every early-out, texture choice, state decision
// and constant is taken exactly as draw3D()/runPushBuffer()/drawBatch() take it;
// only the vertex work moves to the GPU (mesh_vsh.glsl) and the API changes.

namespace dkhle {
using tj::gfx::DkAttrSource;
using tj::gfx::DkDrawCall;
using tj::gfx::DkMeshUniforms;
using tj::gfx::DkSpan;

uint64_t gMeshCopies=0,gMeshCopyBytes=0,gSparseMeshes=0,gCpuTriangulated=0,gPaletteCopies=0;
#if defined(TJ_HARNESS)
extern "C" void harness_dk_draw_tag(uint32_t a,uint32_t b,uint32_t c,uint32_t d);
#define DK_TAG(a,b,c,d) harness_dk_draw_tag((a),(b),(c),(d))
#else
#define DK_TAG(a,b,c,d) ((void)0)
#endif
static std::vector<uint16_t> gTri;

struct Stream { const uint8_t* base=nullptr; uint32_t stride=0; };

static uint8_t nativePrim(uint32_t prim){
    switch(prim){
    case 5:return 4;            // DkPrimitive_Triangles
    case 6:return 5;            // DkPrimitive_TriangleStrip
    case 7:case 10:return 6;    // DkPrimitive_TriangleFan (Triangulate() fans polygons too)
    default:return 0xFF;        // quads, quad strips, points/lines: v0.81 triangulation
    }
}

// Final texture/state adjustments of v0.81 drawBatch().
static void finishState(DkDrawCall& c,uint32_t tex,bool alpha,bool additive,bool depth,bool depthWrite,bool clampU,bool clampV){
    uint32_t texture=tex;
    if(gActiveTarget&&texture&&texture==gActiveTarget->texture)texture=0;
    if(texture&&isNpotTexture(texture))clampU=clampV=true;
    c.texture=texture;
    c.blend=(alpha||additive)?(additive?2:1):0;
    c.depthTest=depth;c.depthWrite=depthWrite;c.clampU=clampU;c.clampV=clampV;
}

// Copies the referenced vertex range of every stream into the GPU upload ring and
// submits the draw with a native topology whenever the GPU has one.
static bool submitMesh(uint32_t prim,uint32_t count,const uint16_t* indices,uint32_t indexBias,uint32_t first,
                       const Stream* streams,uint32_t nStreams,DkDrawCall& c,uint32_t knownMin=~0u,uint32_t knownMax=0){
    const uint16_t* idx=indices;uint32_t lo=first,hi=first+count-1;int32_t vertexOffset=0;bool sparse=false;
    if(indices){
        uint32_t mn=knownMin,mx=knownMax;
        if(mn>mx)tj::platform::IndexMinMax(indices,count,&mn,&mx);
        lo=mn+indexBias;hi=mx+indexBias;
        const uint32_t span=mx-mn+1;
        sparse=span>4096&&span>4*count;
        if(!sparse)vertexOffset=-(int32_t)mn;
        else{gVertexReuse.Build(indices,count);idx=gVertexReuse.reference.data();++gSparseMeshes;}
    }
    c.numBuffers=nStreams;
    for(uint32_t s=0;s<nStreams;++s){
        const uint32_t stride=streams[s].stride;
        if(!sparse){
            const size_t bytes=(size_t)(hi-lo+1)*stride;
            DkSpan span=tj::gfx::DkAlloc(bytes,16);if(!span.cpu)return false;
            std::memcpy(span.cpu,streams[s].base+(size_t)lo*stride,bytes);
            c.bufAddr[s]=span.gpu;c.bufSize[s]=(uint32_t)bytes;gMeshCopyBytes+=bytes;
        }else{
            const auto& src=gVertexReuse.source;const size_t bytes=src.size()*(size_t)stride;
            DkSpan span=tj::gfx::DkAlloc(bytes,16);if(!span.cpu)return false;
            uint8_t* out=(uint8_t*)span.cpu;
            for(size_t k=0;k<src.size();++k)std::memcpy(out+k*stride,streams[s].base+((size_t)src[k]+indexBias)*stride,stride);
            c.bufAddr[s]=span.gpu;c.bufSize[s]=(uint32_t)bytes;gMeshCopyBytes+=bytes;
        }
        c.bufStride[s]=stride;
    }
    ++gMeshCopies;
    const uint8_t native=nativePrim(prim);
    if(native!=0xFF){
        c.prim=native;
        if(indices){
            DkSpan ib=tj::gfx::DkAlloc((size_t)count*2,16);if(!ib.cpu)return false;
            std::memcpy(ib.cpu,idx,(size_t)count*2);
            c.indexed=true;c.indexAddr=ib.gpu;c.count=count;c.vertexOffset=vertexOffset;
        }else{c.indexed=false;c.count=count;c.firstVertex=0;}
    }else{
        // Same triangle lists v0.81 produced (quads, quad strips, point/line prims).
        if(tj::platform::Triangulate(prim,count,gTri,indices?idx:nullptr)<3)return true;
        DkSpan ib=tj::gfx::DkAlloc(gTri.size()*2,16);if(!ib.cpu)return false;
        std::memcpy(ib.cpu,gTri.data(),gTri.size()*2);
        c.prim=4;c.indexed=true;c.indexAddr=ib.gpu;c.count=(uint32_t)gTri.size();c.vertexOffset=indices?vertexOffset:0;
        ++gCpuTriangulated;
    }
    tj::gfx::DkDraw(c);++gRealDraws;
    return true;
}

static void fillUniforms(DkMeshUniforms& u,float ox,float oy,float oz,float us,float vs,int32_t flags){
    std::memcpy(u.m,&g_vsc[100][0],sizeof u.m);
    u.origin[0]=ox;u.origin[1]=oy;u.origin[2]=oz;u.origin[3]=0;
    u.uvScale[0]=us;u.uvScale[1]=vs;u.uvScale[2]=g_vsc[116][0];u.uvScale[3]=-g_vsc[117][1];
    std::memcpy(u.L1,g_vsc[136],16);std::memcpy(u.C1,g_vsc[137],16);
    std::memcpy(u.L2,g_vsc[138],16);std::memcpy(u.C2,g_vsc[139],16);std::memcpy(u.A,g_vsc[135],16);
    u.flags[0]=flags;u.flags[1]=u.flags[2]=u.flags[3]=0;
}

// deko3d draw3D(): identical guest-state reads and early-outs; GPU vertex work.
static void draw3D(uint32_t prim,uint32_t count,uint32_t startVertex,uint32_t idxVa,uint32_t upVa,uint32_t upStride){
    tj::timing::Scope renderPhase(tj::timing::RenderPrep);
    HostPhaseTimer timer(gRenderHostTicks);
    if(count<3||count>65535)return;const ShaderRec*sr=findShader(g_curVS);if(!sr||sr->posOff<0)return;bool particle=isParticle(sr);
    uint32_t cm=1;guestRead(0xA65CC,&cm,4);if(cm==0)return;
    uint32_t vdata=0,stride=0;if(upVa){vdata=normGpu(upVa);stride=upStride?upStride:(uint32_t)sr->stride;}else{if(!gCurVB||!guestRead(gCurVB+4,&vdata,4))return;vdata=normGpu(vdata);stride=gCurStride?gCurStride:(uint32_t)sr->stride;}if(!vdata||!stride)return;
    auto fits=[&](int off,unsigned bytes){return off<0||((uint64_t)(unsigned)off+bytes<=stride);};
    if(!fits(sr->posOff,12)||!fits(sr->normOff,12)||!fits(sr->uvOff,8)||!fits(sr->uv2Off,8)||!fits(sr->colorOff,4)||!fits(sr->boneRegOff,8)||!fits(sr->boneWtOff,4))return;
    const uint16_t*indices=nullptr;if(idxVa){idxVa=normGpu(idxVa);indices=(const uint16_t*)GuestPtrRawConst(idxVa,(size_t)count*2);if(GuestMemoryFaultPending()||!indices)return;}
    uint32_t baseV=(indices&&!upVa)?gBaseVertex:0,maxVi=0,minIdx=~0u,maxIdx=0;
    if(indices){tj::platform::IndexMinMax(indices,count,&minIdx,&maxIdx);maxVi=maxIdx;if((uint64_t)maxVi+baseV>0xFFFFFFFFull)return;maxVi+=baseV;}
    else{if((uint64_t)startVertex+count-1>0xFFFFFFFFull)return;maxVi=startVertex+count-1;}
    const uint8_t*vbase=(const uint8_t*)GuestPtrRawConst(vdata,((size_t)maxVi+1)*stride);if(GuestMemoryFaultPending()||!vbase)return;
    const uint32_t tex=resolveResourceTexture(gStageTex[0],gStagePal[0]);float us=1,vs=1;if(gLastTexLinear&&!particle){us=1.0f/gLastTexW;vs=1.0f/gLastTexH;}
    gMeshReferences+=count;
    const bool skinned=sr->boneRegOff>=0&&sr->boneWtOff>=0;
    const float* L1=g_vsc[136],*C1=g_vsc[137],*L2=g_vsc[138],*C2=g_vsc[139],*A=g_vsc[135];(void)L1;(void)L2;
    const bool lightNormals=skinned&&sr->normOff>=0&&(C1[0]||C1[1]||C1[2]||C2[0]||C2[1]||C2[2]||A[0]||A[1]||A[2]);
    const float ox=particle?0:g_vsc[126][0],oy=particle?0:g_vsc[126][1],oz=particle?0:g_vsc[126][2];
    int32_t flags=0;
    if(skinned)flags|=tj::gfx::MeshSkinned;
    if(lightNormals)flags|=tj::gfx::MeshLight;
    if(particle)flags|=tj::gfx::MeshParticle;
    if(sr->uvOff>=0)flags|=tj::gfx::MeshUV;
    if(sr->colorOff>=0)flags|=tj::gfx::MeshColor;
    if(particle&&sr->uv2Off>=0)flags|=tj::gfx::MeshUV2;
    static DkMeshUniforms u;fillUniforms(u,ox,oy,oz,us,vs,flags);
    DkDrawCall c;c.vs=tj::gfx::Vs::Mesh;c.uniforms=&u;
    auto attr=[&](tj::gfx::MeshAttr a,int off){if(off>=0){c.attr[a].present=true;c.attr[a].buffer=0;c.attr[a].offset=(uint16_t)off;}};
    attr(tj::gfx::AttrPos,sr->posOff);attr(tj::gfx::AttrUV,sr->uvOff);attr(tj::gfx::AttrColor,sr->colorOff);
    if(lightNormals)attr(tj::gfx::AttrNormal,sr->normOff);
    if(skinned){attr(tj::gfx::AttrBones,sr->boneRegOff);attr(tj::gfx::AttrWeights,sr->boneWtOff);
        // v0.90: one palette snapshot per (constant-register version, frame). Every
        // writer of g_vsc bumps gVscVersion, so an unchanged version is identical data.
        static uint64_t paletteVersion=0,paletteFrame=~0ull,paletteGpu=0;
        const uint64_t frame=tj::gfx::DkFrameSerial();
        if(paletteVersion!=gVscVersion||paletteFrame!=frame||!paletteGpu){
            DkSpan p=tj::gfx::DkAlloc(sizeof g_vsc,256);if(!p.cpu)return;std::memcpy(p.cpu,g_vsc,sizeof g_vsc);
            paletteVersion=gVscVersion;paletteFrame=frame;paletteGpu=p.gpu;++gPaletteCopies;
        }
        c.paletteAddr=paletteGpu;gSkinDecoded+=count;}
    if(particle&&sr->uv2Off>=0)attr(tj::gfx::AttrUV2,sr->uv2Off);
    uint32_t zw=1,dst=0x303,au=1,av=1;guestRead(0xA65C0,&zw,4);guestRead(0xA65BC,&dst,4);guestRead(0xA62C0,&au,4);guestRead(0xA62C4,&av,4);
    finishState(c,tex,true,dst==1,true,zw!=0,au==3,av==3);
    DK_TAG(gStageTex[0],sr->fn,(uint32_t)flags|(zw<<8)|((dst&0xFFFF)<<16),count|(1u<<24));
#if defined(TJ_HARNESS)
    {   // HARNESS_MESHLOG_TEX=<guest texture object>: that texture's mesh draws (source, colours)
        static const long logTex=[]{const char* e=std::getenv("HARNESS_MESHLOG_TEX");return e?std::strtol(e,nullptr,0):-1;}();
        if(logTex>=0&&(logTex==0||gStageTex[0]==(uint32_t)logTex)&&sr->colorOff>=0&&count<=12&&(long)gSwapCount==2796){
            uint32_t tdata=0,tfmt=0;guestRead(gStageTex[0]+4,&tdata,4);guestRead(gStageTex[0]+12,&tfmt,4);
            std::printf("[meshlog] f=%u tex=%08X data=%08X fmt=%08X gl=%u fn=%08X vdata=%08X stride=%u colorOff=%d start=%u count=%u idx=%08X colours",gSwapCount,gStageTex[0],tdata,tfmt,tex,sr->fn,vdata,stride,sr->colorOff,startVertex,count,idxVa);
            for(uint32_t i=0;i<count&&i<12;++i){const uint32_t vi=indices?indices[i]+baseV:startVertex+i;uint32_t c=0;guestRead(vdata+vi*stride+(uint32_t)sr->colorOff,&c,4);std::printf(" %u:%08X",vi,c);}
            std::printf("\n");}
    }
#endif
    const Stream stream{vbase,stride};
    submitMesh(prim,count,indices,baseV,startVertex,&stream,1,c,minIdx,maxIdx);
    if(!skinned&&!particle)gGpuClipVertices+=count;
}

// deko3d half of runPushBuffer()'s flush: the same streams, indices and state.
static void pushbufferDraw(uint32_t prim,const std::vector<uint16_t>& idx,const uint8_t* pbase,uint32_t stride,
                           const uint8_t* ubase,uint32_t uStride,const uint8_t* cbase,uint32_t cStride,
                           uint32_t tex,uint32_t zwrite,uint32_t dst,uint32_t minIdx,uint32_t maxIdx){
    float ox=g_vsc[126][0],oy=g_vsc[126][1],oz=g_vsc[126][2];
    int32_t flags=0;if(ubase)flags|=tj::gfx::MeshUV;if(cbase)flags|=tj::gfx::MeshColor;
    static DkMeshUniforms u;fillUniforms(u,ox,oy,oz,1,1,flags);
    DkDrawCall c;c.vs=tj::gfx::Vs::Mesh;c.uniforms=&u;
    Stream streams[3];uint32_t n=0;
    streams[n]={pbase,stride};c.attr[tj::gfx::AttrPos]={true,(uint8_t)n,0};++n;
    if(ubase){streams[n]={ubase,uStride};c.attr[tj::gfx::AttrUV]={true,(uint8_t)n,0};++n;}
    if(cbase){streams[n]={cbase,cStride};c.attr[tj::gfx::AttrColor]={true,(uint8_t)n,0};++n;}
    finishState(c,tex,true,dst==1,true,zwrite!=0,false,false);
    DK_TAG(tex,0,(uint32_t)flags|(zwrite<<8)|((dst&0xFFFF)<<16),(uint32_t)idx.size()|(2u<<24));
    gMeshReferences+=idx.size();
    submitMesh(prim,(uint32_t)idx.size(),idx.data(),0,0,streams,n,c,minIdx,maxIdx);
    ++gPbDraws;gGpuClipVertices+=idx.size();
}

// deko3d drawBatch() for CPU-prepared RenderVertex data (UI, host menus).
static void drawRv(const RVertex* v,size_t vertices,const std::vector<uint16_t>& idx,uint32_t tex,bool alpha,bool additive,
                   bool depth,bool depthWrite,bool clampU,bool clampV){
    if(!vertices||idx.size()<3)return;
    const uint64_t vb=tj::gfx::DkGpuAddrOf(v);if(!vb)return;
    DkSpan ib=tj::gfx::DkAlloc(idx.size()*2,16);if(!ib.cpu)return;
    std::memcpy(ib.cpu,idx.data(),idx.size()*2);
    DkDrawCall c;c.vs=tj::gfx::Vs::Rv;c.prim=4;c.indexed=true;c.indexAddr=ib.gpu;c.count=(uint32_t)idx.size();
    c.numBuffers=1;c.bufAddr[0]=vb;c.bufSize[0]=(uint32_t)(vertices*sizeof(RVertex));c.bufStride[0]=sizeof(RVertex);
    finishState(c,tex,alpha,additive,depth,depthWrite,clampU,clampV);
    DK_TAG(tex,g_curVS,(alpha?1u:0u)|(additive?2u:0u)|(depthWrite?0x100u:0u),(uint32_t)idx.size()|(3u<<24));
    tj::gfx::DkDraw(c);++gRealDraws;
}

static RVertex* beginVertices(size_t vertices){
    DkSpan s=tj::gfx::DkAlloc(vertices*sizeof(RVertex),16);
    return (RVertex*)s.cpu;
}
} // namespace dkhle
