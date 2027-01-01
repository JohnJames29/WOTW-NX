#!/usr/bin/env python3
"""Pin a rebuilt unified runtime into the local web installer; never publishes."""
import argparse,hashlib,json,shutil,struct,subprocess,os
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--nro',type=Path,required=True);p.add_argument('--elf',type=Path,required=True);p.add_argument('--web-dir',type=Path,default=ROOT/'web');p.add_argument('--devkitpro',type=Path,default=Path('C:/devkitPro' if os.name=='nt' else os.environ.get('DEVKITPRO','/opt/devkitpro')));a=p.parse_args()
 sdk=str(a.devkitpro).replace('\\','/')
 if os.name=='nt' and len(sdk)>3 and sdk[0]=='/' and sdk[1].isalpha() and sdk[2]=='/':a.devkitpro=Path(sdk[1]+':'+sdk[2:])
 data=a.nro.read_bytes()
 if len(data)<128 or data[16:20]!=b'NRO0':raise ValueError('Invalid NRO')
 asset=struct.unpack_from('<I',data,24)[0]
 if asset+56>len(data) or data[asset:asset+4]!=b'ASET':raise ValueError('Missing NRO asset metadata')
 offset=struct.unpack_from('<Q',data,asset+24)[0];nacp=asset+offset
 if nacp+0x4000>len(data) or data[nacp+0x3060:nacp+0x3070].split(b'\0')[0]!=b'1.0.0':raise ValueError('The web installer requires version 1.0.0')
 if data[nacp+0x200:nacp+0x300].split(b'\0')[0]!=b'JohnJames29':raise ValueError('The web installer requires publisher JohnJames29')
 target=a.web_dir/'payload';target.mkdir(parents=True,exist_ok=True)
 ext='.exe' if os.name=='nt' else ''
 elf=target/'wotw_nx.elf';control=target/'control.nacp';control.write_bytes(data[nacp:nacp+0x4000])
 subprocess.run([str(a.devkitpro/('devkitA64/bin/aarch64-none-elf-strip'+ext)),'--strip-debug','-o',str(elf),str(a.elf)],check=True)
 # Native preflight proves the ELF, metadata and cover recreate the approved NRO.
 probe=target/'runtime-preflight.tmp'
 try:
  subprocess.run([str(a.devkitpro/('tools/bin/elf2nro'+ext)),str(elf),str(probe),'--nacp='+str(control),'--icon='+str(ROOT/'assets/public_icon.jpg')],check=True)
  if probe.read_bytes()!=data:raise ValueError('The compiled ELF does not recreate the supplied validated NRO')
 finally:
  if probe.exists():probe.unlink()
 files=[]
 sources=[('elf',elf,'wotw_nx.elf'),('nacp',control,'control.nacp'),('icon',ROOT/'assets/public_icon.jpg','icon.jpg'),('config',ROOT/'wotw.ini','wotw.ini')]+[(s,ROOT/f'assets/switch_controls/{s}.dds',s+'.dds') for s in ['A','B','X','Y','DPAD']]
 for name,source,filename in sources:
  destination=target/filename
  if source.resolve()!=destination.resolve():shutil.copyfile(source,destination)
  b=destination.read_bytes();files.append({'name':name,'path':'payload/'+filename,'bytes':len(b),'sha256':hashlib.sha256(b).hexdigest()})
 release={'version':'1.0.0','publisher':'JohnJames29','channel':'release','installerRevision':2,'ready':True,'runtime':{'buildMethod':'elf-to-nro','bytes':len(data),'sha256':hashlib.sha256(data).hexdigest()},'files':files}
 out=a.web_dir/'release.json';temp=out.with_suffix('.json.tmp');temp.write_text(json.dumps(release,indent=2)+'\n');temp.replace(out)
 print('Pinned verified ELF/NACP/cover inputs for the browser NRO build; no publication or deployment performed')
if __name__=='__main__':main()
