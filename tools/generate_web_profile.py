#!/usr/bin/env python3
"""Generate compatible loaded-section metadata from an already verified owned XBE.

This is not an automatic new-revision support tool. Validate new code addresses
and hooks before changing the reference executable. No game bytes are exported.
"""
import argparse,hashlib,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
import prepare_game,platform_wording
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--xbe',type=Path,required=True);p.add_argument('--web-dir',type=Path,default=ROOT/'web');a=p.parse_args()
 b=prepare_game.original_xbe(a.xbe.read_bytes());u=lambda p:struct.unpack_from('<I',b,p)[0];base=u(0x104);sections=[]
 for i in range(u(0x11c)):
  q=u(0x120)-base+i*56;flags,va,virtual,offset,length=struct.unpack_from('<5I',b,q)
  sections.append(dict(flags=flags,va=va,virtual=virtual,offset=offset,length=length,sha256=hashlib.sha256(b[offset:offset+length]).hexdigest()))
 text={'table':prepare_game.TABLE,'stride':255,'records':227,'languages':6,'plusRecords':list(prepare_game.PLUS_RECORDS),
       'titleTokens':[[l,row,b[prepare_game.TABLE+(l*227+row)*255:prepare_game.TABLE+(l*227+row+1)*255].split(b'\0')[0].find(b'START')] for l in range(6) for row in [0,110]],
       'platformRules':[[l,i,x.decode('latin1'),y.decode('latin1')] for l,i,x,y in platform_wording.TEXT_REPLACEMENTS]}
 prepared=bytearray(prepare_game.patched_xbe(b,'switch'))
 for lang,row,pos in text['titleTokens']:
  if pos>=0:
   at=prepare_game.TABLE+(lang*227+row)*255;raw=bytes(prepared[at:at+255]).split(b'\0')[0]
   raw=b'PRESS + / A' if lang==0 else raw.replace(b'+',b'+ / A')
   prepared[at:at+255]=raw.ljust(255,b'\0')
 profile={'base':base,'entry':u(0x128),'thunk':u(0x158),'sections':sections,'text':text,
          'namePatches':[dict(offset=p,original=x.decode().rstrip('\0'),legacy=y.decode().rstrip('\0')) for p,x,y in prepare_game.NAME_PATCHES],
          'preparedSha':hashlib.sha256(prepared).hexdigest(),
          'description':'Verified loaded Xbox sections/layout; unused header metadata may differ. Different loaded code/data requires port validation.'}
 (a.web_dir/'compatibility.json').write_text(json.dumps(profile,indent=2)+'\n');print('Wrote metadata/signatures only; no game bytes')
if __name__=='__main__':main()
