"""r25 differential geometry replay, including real XMF3 world meshes and full Tom.

Generated fixture bytes belong to the user's game and stay outside release trees.
Animation matrices and NV2A packets are controlled test inputs, not a match capture.
"""
import argparse,hashlib,json,os,struct,subprocess,inspect
from pathlib import Path
import maximum_geometry_replay as base

ROOT=Path(__file__).resolve().parents[1]


def meshes(path):
    b=path.read_bytes()
    if b[:3]!=b'XMF' or b[3] not in b'123':return []
    u=lambda o:struct.unpack_from('<I',b,o)[0]
    h=lambda o:struct.unpack_from('<H',b,o)[0]
    version=b[3]-48;prefix=0x34;ix=0x30 if version==1 else prefix+u(0x30)
    ox=ix+u(0x1c);fx=ox+u(0x20)+u(0x24)+u(0x28)+(0 if u(0x14)==0xabcd else u(0x18))
    assert b[ox:ox+4]==b'OXMF' and b[fx:fx+4]==b'FXMF'
    result=[];sizes=[0,12,8,12,12,4,4,4,4,8,12,0,4,8,4,6]
    for obj in range(u(8)):
        ob=ox+4+obj*0x4c;part=ox+u(ob)
        ib=(ox if version==1 else prefix)+u(ob+8)
        if version>=2:ib=ox+u(ib+4)
        words=ox+u(ib+4)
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
            lo=min(ix);hi=max(ix);first=u(p+0x44)
            # XMF3's high bit marks the pushbuffer path, not a negative VB base.
            # Resolve actual vertex windows through that path's declaration base.
            if version>=2 and first&0x80000000:first=u(di+8)
            elif first&0x80000000:first-=1<<32
            vb=fx+u(ox+u(di+4)+4);begin=vb+(first+lo)*stride;end=vb+(first+hi+1)*stride
            assert 0<=begin<end<=len(b),(str(path),obj,pi,begin,end,len(b))
            result.append((obj,pi,stride,offs,b[begin:end],struct.pack('<'+'H'*n,*(i-lo for i in ix))))
    return result


def namespace(text,name,reference,header):
    common=base.COMMON+'\nstatic uint64_t gTextureRequests=0,gTextureCacheHits=0;\n'
    if reference:common=common.replace('tj::platform::VertexReuse gVertexReuse','r24_reference::VertexReuse gVertexReuse')
    vertex='using RVertex='+('r25_reference' if reference else 'tj::platform')+'::RenderVertex;\n'
    canonical='static void canonical(const RVertex&p,std::vector<uint32_t>&v){for(int i=0;i<6;i++){uint32_t b;memcpy(&b,(const float*)&p+i,4);v.push_back(b);}for(int i=0;i<4;i++){float f=((p.rgba>>(i*8))&255)/255.0f;uint32_t b;memcpy(&b,&f,4);v.push_back(b);}}\n'
    funcs=['fillRawTransform(','sameDrawState(','beginDrawVertices(','drawBatch(','triangulate(','makeRV(','drawUI(','draw3D(','runPushBuffer(']
    body='\n'.join(base.function(text,n) for n in funcs)
    if reference:body=body.replace('tj::platform::Triangulate','r25_reference::Triangulate').replace('tj::platform::MakeRenderVertex','r25_reference::MakeRenderVertex')
    return 'namespace '+name+' {\n'+vertex+canonical+common+body+'}\n'


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline-root',type=Path,required=True);p.add_argument('--assets',type=Path,required=True)
    p.add_argument('--compiler',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--devkitpro',type=Path);p.add_argument('--all-arenas',action='store_true')
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
    gfx=a.assets/'GFX';paths=[gfx/'CAST/TOM/tom.XBD',gfx/'CAST/TOM/tomp.XBD']
    paths+=sorted(gfx.glob('CAST/*/*.XBD'))
    for arena in (sorted(p for p in gfx.iterdir() if p.is_dir()) if a.all_arenas else [gfx/'CABIN',gfx/'KITCHEN']):paths+=sorted(arena.glob('*.xmf'))
    paths=list(dict.fromkeys(p for p in paths if p.is_file()));records=[];manifest=[]
    for path in paths:
        for obj,part,stride,offs,vb,ib in meshes(path):
            records.append(struct.pack('<I7iIII',stride,*offs,len(vb),len(ib)//2,len(vb)+len(ib))+vb+ib)
            manifest.append({'asset':str(path.relative_to(a.assets)),'asset_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'xmf_version':path.read_bytes()[3]-48,'object':obj,'part':part,'stride':stride,'references':len(ib)//2,'vertex_window':len(vb)//stride})
    fixture=a.out/'owned-geometry-fixtures.bin';fixture.write_bytes(struct.pack('<I',len(records))+b''.join(records))
    head='''#include <algorithm>\n#include <array>\n#include <cassert>\n#include <chrono>\n#include <cmath>\n#include <cstdint>\n#include <cstring>\n#include <fstream>\n#include <iostream>\n#include <vector>\n#include "runtime/platform/vertex_reuse.h"\n#include "runtime/platform/render_geometry.h"\n#include "runtime/platform/static_geometry.h"\n#include "runtime/platform/index_packets.h"\n#include "runtime/platform/pushbuffer_texture_memo.h"\nnamespace tj::timing{enum{RenderPrep};struct Scope{Scope(int){}};}\nstruct HostPhaseTimer{HostPhaseTimer(uint64_t&){}};\nstruct Fixture{uint32_t stride,indexOffset,count;std::array<int,7>off;std::vector<uint8_t>data;};\n'''
    old=(a.baseline_root/'source/main.cpp').read_text();new=(ROOT/'source/main.cpp').read_text()
    old_reuse=(a.baseline_root/'source/runtime/platform/vertex_reuse.h').read_text().replace('#pragma once','').replace('namespace tj::platform {','namespace r24_reference {')
    old_geometry=(a.baseline_root/'source/runtime/platform/render_geometry.h').read_text().replace('#pragma once','').replace('namespace tj::platform {','namespace r25_reference {')
    bodies=head+old_reuse+old_geometry+namespace(old,'old',True,old_geometry)+namespace(new,'now',False,None)
    # Both sides are r25 packed vertices. The baseline snapshot's helpers are used
    # for its side; candidate changes cannot accidentally alter the reference.
    driver=base.DRIVER.replace('"baseline_vertex_bytes\\\":40','"baseline_vertex_bytes\\\":28')
    cabin=[i for i,m in enumerate(manifest) if m['asset'].replace('\\','/').upper()=='GFX/CABIN/CABIN.XMF']
    kitchen=[i for i,m in enumerate(manifest) if m['asset'].replace('\\','/').upper()=='GFX/KITCHEN/KITCHEN.XMF']
    assert cabin and kitchen
    arena_bench=r'''
 auto arenaBench=[&](bool candidate,const std::vector<size_t>&indices){double best=1e99;volatile uint64_t sink=0;old::init(all[indices[0]],0);now::init(all[indices[0]],0);
 for(int run=0;run<4;run++){auto start=std::chrono::steady_clock::now();for(int frame=0;frame<100;frame++)for(size_t j:indices){const auto&x=all[j];
 if(candidate){now::capture=false;now::init(x,0,false);now::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);sink+=now::gFrameVertices.size();now::flushDrawQueue();}
 else{old::capture=false;old::init(x,0,false);old::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);sink+=old::gFrameVertices.size();old::flushDrawQueue();}}
 best=std::min(best,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/100);}assert(sink);return best;};
 const std::vector<size_t>cabinIndices={CABIN},kitchenIndices={KITCHEN};
 double cabinOld=arenaBench(false,cabinIndices),cabinNew=arenaBench(true,cabinIndices),kitchenOld=arenaBench(false,kitchenIndices),kitchenNew=arenaBench(true,kitchenIndices);
 '''.replace('CABIN',','.join(map(str,cabin))).replace('KITCHEN',','.join(map(str,kitchen)))
    driver=driver.replace(' auto bench=[&]',arena_bench+' auto bench=[&]')
    needle=r'<<",\"baseline_vertex_bytes\":28'
    assert needle in driver
    driver=driver.replace(needle,r'<<",\"cabin_world_baseline_host_ms\":"<<cabinOld<<",\"cabin_world_candidate_host_ms\":"<<cabinNew<<",\"kitchen_world_baseline_host_ms\":"<<kitchenOld<<",\"kitchen_world_candidate_host_ms\":"<<kitchenNew<<",\"baseline_vertex_bytes\":28')
    cpp=a.out/'polish_geometry_replay.cpp';cpp.write_text(bodies+driver)
    exe=a.out/'polish_geometry_replay.exe';env=dict(os.environ);env['PATH']=str(a.compiler.parent)+';'+env.get('PATH','')
    subprocess.run([str(a.compiler),'-O3','-std=c++17','-I'+str(ROOT/'source'),str(cpp),'-o',str(exe)],env=env,check=True)
    run=subprocess.run([str(exe),str(fixture)],env=env,capture_output=True,text=True)
    if run.returncode:raise RuntimeError(run.stdout+run.stderr+'\nExit '+str(run.returncode))
    print(run.stdout,end='',flush=True);report=json.loads(run.stdout.splitlines()[-1]);report['baseline_vertex_bytes']=28
    report.update({'baseline':'r25 hardware-tested renderer','switch_measurements':False,'real_asset_parts':manifest,'workload':'Actual source-extracted draw3D/UI/PB/batching, full Tom and real XMF1/2/3 geometry. Controlled matrices and constructed PB packets; no captured simulation/animation/GLES execution.',
        'baseline_main_sha256':hashlib.sha256((a.baseline_root/'source/main.cpp').read_bytes()).hexdigest(),'candidate_main_sha256':hashlib.sha256((ROOT/'source/main.cpp').read_bytes()).hexdigest()})
    if a.devkitpro:
        a.arm_mesh_indices=[0,1,7,8,cabin[0],max(cabin,key=lambda i:manifest[i]['references']),kitchen[0],max(kitchen,key=lambda i:manifest[i]['references'])]
        code=inspect.getsource(base.arm64_check).replace('for mesh_index in [0,1,7,8]:','for mesh_index in a.arm_mesh_indices:')
        ns=dict(base.__dict__);exec(code,ns)
        report['arm64_differential']=ns['arm64_check'](a,bodies,records)
        for case in report['arm64_differential']['cases']:
            case['fixture_index']=case.pop('tom_part');case['asset']=manifest[case['fixture_index']]['asset'];case['part']=manifest[case['fixture_index']]['part']
        print('ARM64 cases passed',flush=True)
    (a.out/'geometry-replay.json').write_text(json.dumps(report,indent=2)+'\n')


if __name__=='__main__':main()
