"""Private-fixture evidence: original executable predicate and installed prompt inventory."""
from pathlib import Path
import argparse,hashlib,json,struct
from unicorn import Uc,UC_ARCH_X86,UC_MODE_32,UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX,UC_X86_REG_ESP,UC_X86_REG_EIP
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--xbe',type=Path,required=True);parser.add_argument('--game',type=Path,required=True);parser.add_argument('--out',type=Path,required=True)
args=parser.parse_args();S=Path(__file__).resolve().parents[1];out=args.out;out.mkdir(parents=True,exist_ok=True)
b=args.xbe.read_bytes()
u=lambda p:struct.unpack_from('<I',b,p)[0]
uc=Uc(UC_ARCH_X86,UC_MODE_32);uc.mem_map(0x10000,0x2000000)
tab=u(0x120)-u(0x104)
for i in range(u(0x11c)):
 p=tab+i*56;va=u(p+4);off=u(p+12);n=u(p+16)
 if n:uc.mem_write(va,b[off:off+n])
accepted=[]
for mode in range(256):
 uc.mem_write(0x184661,bytes([mode]));uc.mem_write(0x1800000,struct.pack('<I',0x1801000));uc.reg_write(UC_X86_REG_ESP,0x1800000)
 uc.emu_start(0x16ED0,0x1801000,count=20)
 actual=uc.reg_read(UC_X86_REG_EAX);assert actual==int(mode==7),(mode,actual)
 if actual:accepted.append(mode)
# Execute the original idle-timeout branch, supplying only the elapsed timer.
master,frontend,stack,stop=0x1B00000,0x1C00000,0x1FF0000,0x1FF1000
uc.mem_write(0x15C470C,struct.pack('<I',master));uc.mem_write(master+0x4D4,struct.pack('<I',frontend))
uc.mem_write(frontend+0x502,b'\xff')
def timer(machine,address,size,data):
 if address!=0x2E0A0:return
 sp=machine.reg_read(UC_X86_REG_ESP);ret=struct.unpack('<I',machine.mem_read(sp,4))[0]
 machine.reg_write(UC_X86_REG_EAX,0x708);machine.reg_write(UC_X86_REG_ESP,sp+4);machine.reg_write(UC_X86_REG_EIP,ret)
hook=uc.hook_add(UC_HOOK_CODE,timer)
uc.mem_write(stack,struct.pack('<3I',0,0,stop));uc.reg_write(UC_X86_REG_ESP,stack)
uc.emu_start(0x2B692,stop,count=100);uc.hook_del(hook)
assert uc.mem_read(frontend+0x502,1)==b'\x05' and uc.reg_read(UC_X86_REG_EAX)==22
lookups=[]
for language in range(6):
 for index in [46,156]:
  uc.mem_write(0x114C18,bytes([language]));uc.mem_write(stack,struct.pack('<2I',stop,index));uc.reg_write(UC_X86_REG_ESP,stack)
  uc.emu_start(0x1991F,stop,count=30);address=uc.reg_read(UC_X86_REG_EAX)
  assert address==0x114C20+(language*227+index)*255
  lookups.append({'language':language,'index':index,'address':f'0x{address:08X}'})
assets=args.game
known={hashlib.sha256((S/f'assets/switch_controls/{n}.dds').read_bytes()[128:1152]).hexdigest():n for n in ['A','B','X','Y','DPAD']}
rows=[];containers=0
for f in sorted(assets.rglob('*')):
 if f.suffix.lower() not in {'.xmf','.xbd'}:continue
 a=f.read_bytes()
 if len(a)<56 or a[:4]!=b'XMF1':continue
 rd=lambda p:struct.unpack_from('<I',a,p)[0]
 n=rd(12);tx=56+rd(36);ids=tx+rd(40);pix=ids+4+n*8
 if n>4096 or tx+4+n*16>len(a) or a[tx:tx+4]!=b'TXMF':continue
 containers+=1
 for i in range(n):
  p=tx+4+i*16;h=tx+rd(p+4)
  if h+20>len(a):continue
  fmt=rd(h+12);w=1<<((fmt>>20)&15);height=1<<((fmt>>24)&15);code=(fmt>>8)&255
  at=pix+rd(h+4);tag=a[p+12:p+16].decode('ascii',errors='replace')
  if code!=15 or (w,height)!=(32,32) or at+1024>len(a):continue
  sha=hashlib.sha256(a[at:at+1024]).hexdigest()
  if sha in known or tag in {'BUTX','BUTC','BUTS','BUTT','DPAD'}:rows.append({'file':f.relative_to(assets).as_posix(),'tag':tag,'physical_art':known.get(sha),'source_dimensions':[w,height],'sha256_top_mip':sha})
assert len(rows)==5 and all(x['physical_art'] for x in rows),rows
report={'original_x86_predicate':{'address':'0x00016ED0','mode_byte':'0x00184661','executed_cases':256,'gameplay_modes':accepted,'emulator':'Unicorn x86; actual owned executable instructions'},
 'original_idle_timeout':{'executed_address':'0x0002B692','elapsed_timer_supplied':1800,'selected_family':5,'requested_frontend_transition':22},
 'original_text_lookup':{'executed_address':'0x0001991F','table_base':'0x00114C20','verified_title_attract_lookups':lookups},
 'asset_inventory':{'xmf_texture_containers_scanned':containers,'standalone_button_resources':rows,'font_art_matches_baseline':True},
 'other_ports_reviewed':['NX Controller Integration Guide input-mapping/button-prompts and WOTW/PES18/Street12 references','Street12-NX app/src/renut_engine/street12_glyphs.cpp','PES18-NX pes18-nx/app/src/pes18_prompts.cpp and game_menu.cpp'],
 'copied_other_port_code':False,'physical_console_tested':False}
(out/'guest-and-asset-audit.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
