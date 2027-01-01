#!/usr/bin/env python3
"""Pin a rebuilt unified runtime into the local web installer; never publishes."""
import argparse,hashlib,json,shutil,struct
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--nro',type=Path,required=True);p.add_argument('--web-dir',type=Path,default=ROOT/'web');a=p.parse_args()
 data=a.nro.read_bytes()
 if len(data)<128 or data[16:20]!=b'NRO0':raise ValueError('Invalid NRO')
 asset=struct.unpack_from('<I',data,24)[0]
 if asset+56>len(data) or data[asset:asset+4]!=b'ASET':raise ValueError('Missing NRO asset metadata')
 offset=struct.unpack_from('<Q',data,asset+24)[0];nacp=asset+offset
 if nacp+0x3070>len(data) or data[nacp+0x3060:nacp+0x3070].split(b'\0')[0]!=b'1.0.0':raise ValueError('The web installer requires version 1.0.0')
 if data[nacp+0x200:nacp+0x300].split(b'\0')[0]!=b'JohnJames29':raise ValueError('The web installer requires publisher JohnJames29')
 target=a.web_dir/'payload';target.mkdir(parents=True,exist_ok=True)
 files=[]
 sources=[('runtime',a.nro,'wotw_nx.nro'),('config',ROOT/'wotw.ini','wotw.ini')]+[(s,ROOT/f'assets/switch_controls/{s}.dds',s+'.dds') for s in ['A','B','X','Y','DPAD']]
 for name,source,filename in sources:
  destination=target/filename
  if source.resolve()!=destination.resolve():shutil.copyfile(source,destination)
  b=destination.read_bytes();files.append({'name':name,'path':'payload/'+filename,'bytes':len(b),'sha256':hashlib.sha256(b).hexdigest()})
 release={'version':'1.0.0','publisher':'JohnJames29','channel':'release','ready':True,'files':files}
 out=a.web_dir/'release.json';temp=out.with_suffix('.json.tmp');temp.write_text(json.dumps(release,indent=2)+'\n');temp.replace(out)
 print('Pinned unified 1.0.0 payload; no publication or deployment performed')
if __name__=='__main__':main()
