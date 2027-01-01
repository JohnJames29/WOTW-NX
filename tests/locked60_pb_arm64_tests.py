"""Complete production pushbuffer parsing on owned mesh arrays in ARM64 replay.
No GLES, GPU, complete match, clock or Switch timing is modeled.
"""
import argparse,inspect,json,hashlib,struct
from pathlib import Path
import maximum_geometry_replay as m
p=argparse.ArgumentParser(description=__doc__)
for k in ['replay_source','fixture','manifest','order_source','out','devkitpro']:
 p.add_argument('--'+k.replace('_','-'),type=Path,required=True)
a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
s=a.replay_source.read_text();s=s[:s.index('int main(int argc,char**argv)')]
o=a.order_source.read_text();s+=o[o.index('static uint32_t appendPB('):o.index('int main(int argc,char**argv)')]
s=s.replace('static void runPushBuffer(','__attribute__((noinline,noclone)) static void runPushBuffer(')
driver=m.ARM_DRIVER.replace('x.data.assign((const uint8_t*)bytes,(const uint8_t*)bytes+size);','x.data.assign((const uint8_t*)bytes,(const uint8_t*)bytes+size);uint32_t pb=appendPB(x,0);')
driver=driver.replace('draw3D(6,x.count,0,0x10000+x.indexOffset,0,0)','runPushBuffer(pb,0)')
manifest=json.loads(a.manifest.read_text())['real_asset_parts']
indices=[0,1,7,8]
for asset in ['GFX/CABIN/CABIN.XMF','GFX/WILDWEST/WEST.XMF','GFX/SHIP/SHIP.XMF','GFX/KITCHEN/KITCHEN.XMF']:
 group=[i for i,x in enumerate(manifest) if x['asset'].replace('\\','/').upper()==asset]
 assert group,asset
 indices.append(max(group,key=lambda i:manifest[i]['references']))
raw=a.fixture.read_bytes();n=struct.unpack_from('<I',raw)[0];records=[];at=4
for i in range(n):
 size=struct.unpack_from('<I',raw,at+40)[0];records.append(raw[at:at+44+size]);at+=44+size
assert at==len(raw)
source=inspect.getsource(m.arm64_check)
source=source.replace("[0,1,7,8]",repr(indices)).replace('[0,1,4,8,1024]','[0,1,4]')
source=source.replace("L6draw3DE","L13runPushBufferE")
g=dict(m.__dict__);g['ARM_DRIVER']=driver;exec(source,g)
r=g['arm64_check'](a,s,records)
r['description']=__doc__;r['fixture_indices']=indices
r['source_input_sha256']=hashlib.sha256(a.replay_source.read_bytes()).hexdigest()
for row in r['cases']:row['fixture']=row.pop('tom_part')
(a.out/'pb-arm64.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r),flush=True)
