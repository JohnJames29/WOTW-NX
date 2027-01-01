"""Register reviewed face-button instructions; then run ARM64 input validation."""
import argparse
import hashlib
import json
import struct
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
LEGACY={'name':'r19-r20-r21','size':7131136,
 'ps2_sha':'76caa27681e574a85c8d74f0245e3beefba28a463f043d73a72d357b943bcbe7',
 'switch_sha':'b5f43281608867fd85eaabb6a85e81bebafa4e06109a78355d2d1f09551779e3',
 'patches':[[0x17c84,0xd3400026,0xd3410426],[0x17c88,0x13010420,0x13000020],
            [0x17c9c,0xd3430c26,0xd3420826],[0x17cac,0xd3420826,0xd3430c26]]}
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--name',default='r23-baseline-restoration');p.add_argument('--runtime',type=Path,required=True)
 p.add_argument('--face-offsets',nargs=4,type=lambda x:int(x,0),required=True)
 p.add_argument('--face-words',nargs=8,type=lambda x:int(x,0),help='Reviewed ps2,switch instruction pairs when compiler register allocation changes')
 args=p.parse_args()
 b=args.runtime.read_bytes();size=struct.unpack_from('<I',b,24)[0];assert b[16:20]==b'NRO0' and size<len(b)
 words=[args.face_words[i:i+2] for i in range(0,8,2)] if args.face_words else [old[1:] for old in LEGACY['patches']]
 patches=[[offset,*pair] for offset,pair in zip(args.face_offsets,words)];other=bytearray(b)
 for offset,ps2,switch in patches:
  assert struct.unpack_from('<I',b,offset)[0]==switch,(hex(offset),'instruction mismatch')
  struct.pack_into('<I',other,offset,ps2)
 current={'name':args.name,'size':size,'ps2_sha':hashlib.sha256(other[:size]).hexdigest(),
          'switch_sha':hashlib.sha256(b[:size]).hexdigest(),'patches':patches}
 profiles=[current]
 for old in json.loads((ROOT/'assets/runtime_profiles.json').read_text())+[LEGACY]:
  if old['switch_sha'] not in {p['switch_sha'] for p in profiles}:profiles.append(old)
 (ROOT/'assets/runtime_profiles.json').write_text(json.dumps(profiles,indent=2)+'\n')
 header='#pragma once\n#include <cstddef>\n#include <cstdint>\nnamespace wotw_setup {\n'
 header+='struct FacePatch { std::size_t offset; std::uint32_t ps2, nintendo; };\n'
 for profile,prefix in [(current,''),(LEGACY,'LEGACY_')]:
  header+=f'inline constexpr std::size_t {prefix}PROGRAM_SIZE = {profile["size"]};\n'
  for style in ('ps2','switch'):header+=f'inline constexpr const char* {prefix}{style.upper()}_PROGRAM_SHA = "{profile[style+"_sha"]}";\n'
  header+=f'inline constexpr FacePatch {prefix}FACE_PATCHES[] = {{\n'
  header+=''.join(f'    {{0x{o:X}, 0x{p:X}, 0x{s:X}}},\n' for o,p,s in profile['patches'])+'};\n'
 header+='struct RuntimeProfile { std::size_t size; const char *ps2Sha,*switchSha; FacePatch patches[4]; };\n'
 header+='inline constexpr RuntimeProfile RUNTIME_PROFILES[] = {\n'
 for profile in profiles:
  header+=f'    {{{profile["size"]}, "{profile["ps2_sha"]}", "{profile["switch_sha"]}", {{'
  header+=','.join(f'{{0x{o:X},0x{p:X},0x{s:X}}}' for o,p,s in profile['patches'])+'}},\n'
 header+='};\n'
 (ROOT/'tools/windows_setup/runtime_controls.h').write_text(header+'}\n')
 (ROOT/'runtime/retained-runtime.nro').write_bytes(b);print(json.dumps(current))
if __name__=='__main__':main()
