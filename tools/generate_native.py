#!/usr/bin/env python3
"""Lift verified Xbox function CFGs into ahead-of-time C++ regions.
Requires capstone 5.x; input XBE and PC ported.h are never packaged as assets.
Unsupported instructions and unregistered calls resume the unchanged r8 engine.
"""
import argparse,collections,hashlib,json,pathlib,re,struct
import capstone
from capstone.x86 import X86_OP_REG,X86_OP_IMM,X86_OP_MEM
P=argparse.ArgumentParser();P.add_argument('xbe',type=pathlib.Path);P.add_argument('declarations',type=pathlib.Path);P.add_argument('--out',type=pathlib.Path,default=pathlib.Path(__file__).resolve().parents[1]/'source/engine/native');a=P.parse_args()
data=a.xbe.read_bytes();base=struct.unpack_from('<I',data,0x104)[0];ns,t=struct.unpack_from('<II',data,0x11c)
sections=[struct.unpack_from('<IIIII',data,t-base+56*i) for i in range(ns)]
def read(va,n):
 for fl,v,vs,ro,rs in sections:
  if v<=va and va+n<=v+rs:return data[ro+va-v:ro+va-v+n]
 raise ValueError('VA outside initialized section: '+hex(va))
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32);md.detail=True
addrs=sorted(set(int(v,16) for v in re.findall(r'F_([0-9a-f]{8})',a.declarations.read_text())))
# Seeder and a small CRT RNG are independently identified from the retail call graph.
addrs=sorted(set(addrs+[0x11ee0]))
reg32={'eax':'EAX','ecx':'ECX','edx':'EDX','ebx':'EBX','esp':'ESP','ebp':'EBP','esi':'ESI','edi':'EDI'}
reg16={k[1:]:v for k,v in reg32.items()};reg8={v:i for i,v in enumerate(['al','cl','dl','bl','ah','ch','dh','bh'])}
cc={'o':0,'no':1,'b':2,'ae':3,'e':4,'ne':5,'be':6,'a':7,'s':8,'ns':9,'p':10,'np':11,'l':12,'ge':13,'le':14,'g':15}
def u(v):return f'0x{v&0xffffffff:08x}u'
def regread(i,r):
 name=i.reg_name(r)
 if name in reg32:return 's.r['+reg32[name]+']'
 if name in reg16:return '(s.r['+reg16[name]+'] & 0xffffu)'
 if name in reg8:return '*Reg8(s,'+str(reg8[name])+')'
 raise ValueError('register '+name)
def ea(i,o):
 m=o.mem
 if m.segment and i.reg_name(m.segment)!='fs':raise ValueError('segment')
 terms=[u(m.disp)]
 if m.segment:terms.append('mem.fs')
 if m.base:terms.append(regread(i,m.base))
 if m.index:terms.append(f'({regread(i,m.index)} * {m.scale}u)')
 return '('+' + '.join(terms)+')'
def rd(i,o):
 if o.type==X86_OP_REG:return regread(i,o.reg)
 if o.type==X86_OP_IMM:return u(o.imm)
 if o.type==X86_OP_MEM:
  if o.size not in (1,2,4):raise ValueError('operand size')
  return f'NativeLd{o.size*8}(mem,{ea(i,o)})'
 raise ValueError('operand')
def wr(i,o,v):
 if o.type==X86_OP_MEM:return f'NativeSt{o.size*8}(mem,{ea(i,o)},{v});'
 name=i.reg_name(o.reg)
 if name in reg32:return f's.r[{reg32[name]}] = {v};'
 if name in reg16:return f's.r[{reg16[name]}] = (s.r[{reg16[name]}] & 0xffff0000u) | (({v}) & 0xffffu);'
 if name in reg8:return f'*Reg8(s,{reg8[name]}) = (uint8_t)({v});'
 raise ValueError('write register '+name)
def lift(i):
 m=i.mnemonic;op=i.operands;bits=op[0].size*8 if op else 32
 if any(x in i.prefix for x in (0xf0,0x67)):raise ValueError('prefix')
 if m=='mov':return wr(i,op[0],rd(i,op[1]))
 if m in ('movzx','movsx'):
  v=rd(i,op[1]);v=f'(uint32_t)(int32_t)(int{op[1].size*8}_t)({v})' if m=='movsx' else v
  return wr(i,op[0],v)
 if m=='lea':return wr(i,op[0],ea(i,op[1]))
 if m in ('add','or','adc','sbb','and','sub','xor','cmp'):
  code=['add','or','adc','sbb','and','sub','xor','cmp'].index(m)
  text=f'uint32_t v = AluOp(s,{code},{rd(i,op[0])},{rd(i,op[1])},{bits});'
  return text+(' (void)v;' if m=='cmp' else ' '+wr(i,op[0],'v'))
 if m=='test':return f'FlagsLogic(s,{rd(i,op[0])} & {rd(i,op[1])},{bits});'
 if m in ('inc','dec'):
  f='FlagsAdd' if m=='inc' else 'FlagsSub'
  return f'uint32_t cf=s.eflags & F_CF; uint32_t v={f}(s,{rd(i,op[0])},1,0,{bits}); s.eflags=(s.eflags & ~F_CF)|cf; '+wr(i,op[0],'v')
 if m in ('neg','not'):
  v=f'FlagsSub(s,0,{rd(i,op[0])},0,{bits})' if m=='neg' else f'(~({rd(i,op[0])}))'
  return wr(i,op[0],v)
 if m in ('shl','sal','shr','sar','rol','ror','rcl','rcr'):
  c={'rol':0,'ror':1,'rcl':2,'rcr':3,'shl':4,'sal':4,'shr':5,'sar':7}[m]
  return f'bool wrote=false; uint32_t v=ShiftOp(s,{c},{rd(i,op[0])},{rd(i,op[1])},{bits},&wrote); if(wrote){{'+wr(i,op[0],'v')+'}'
 if m=='imul' and len(op) in (2,3) and bits==32:
  x,y=(rd(i,op[0]),rd(i,op[1])) if len(op)==2 else (rd(i,op[1]),rd(i,op[2]))
  return wr(i,op[0],f'Imul32Op(s,{x},{y})')
 if m in ('mul','imul') and len(op)==1 and bits==32:
  return f'Grp3Fast32(s,{4 if m=="mul" else 5},{rd(i,op[0])});'
 if m in ('div','idiv') and bits==32:
  return f'if(!Grp3Div32(s,{6 if m=="div" else 7},{rd(i,op[0])})) return n;'
 if m=='cdq':return 's.r[EDX]=CdqFast(s.r[EAX],s.r[EDX],false);'
 if m=='push' and bits==32:return 'uint32_t v='+rd(i,op[0])+'; s.r[ESP]-=4; NativeSt32(mem,s.r[ESP],v);'
 if m=='pop' and bits==32:return 'uint32_t v=NativeLd32(mem,s.r[ESP]); s.r[ESP]+=4; '+wr(i,op[0],'v')
 if m.startswith('set') and m[3:] in cc:return wr(i,op[0],f'(Cond(s,{cc[m[3:]]})?1u:0u)')
 if m=='nop':return ''
 # Floating point continues to use r8's tested x87 fast/exact unit and its shadow.
 # Keeping it here preserves CW/SW/TOP/tags, nondefault rounding and exception state.
 if i.bytes[0] in range(0xd8,0xe0):
  addr=ea(i,op[0]) if op and op[0].type==X86_OP_MEM else '0'
  text=f'if(!X87Exec(s,{i.bytes[0]},{i.bytes[1]},{addr})) return n;'
  if op and op[0].type==X86_OP_MEM and (m.startswith(('fst','fnst','fist'))):text+=f' SmcBarRange({addr},{op[0].size});'
  return text
 # REP helpers count one architectural instruction, exactly as r8 does.
 if m in ('rep movsd','rep movsb','rep stosd','rep stosb'):
  return f'RepStringFast(s,{i.bytes[-1]},false);'
 raise ValueError('unsupported '+m)
entries=[];bodies=[]
for va in addrs:
 todo=[va];sites={};calls=[];unsupported=[]
 while todo:
  pc=todo.pop()
  if pc in sites or not va<=pc<va+8192:continue
  if len(sites)>=2000:break
  try:i=next(md.disasm(read(pc,15),pc,count=1),None)
  except ValueError:continue
  if i is None:continue
  sites[pc]=i
  if i.group(capstone.CS_GRP_RET):continue
  if i.group(capstone.CS_GRP_JUMP):
   if i.operands[0].type==X86_OP_IMM:todo.append(i.operands[0].imm)
   if i.mnemonic!='jmp':todo.append(pc+i.size)
  else:todo.append(pc+i.size)
 if not sites:continue
 lo=min(sites);hi=max(pc+i.size for pc,i in sites.items());span=read(lo,hi-lo)
 # FNV-1a signatures bind generated code to this exact initialized Xbox code span.
 h=14695981039346656037
 for b in span:h=((h^b)*1099511628211)&0xffffffffffffffff
 body=[f'static uint32_t Native_{va:08x}(CpuState& s,NativeMemory& mem,uint32_t budget) {{',' uint32_t n=0;',f' goto L_{va:08x};']
 def go(target):
  return f'goto L_{target:08x};' if target in sites else f's.eip={u(target)}; return n;'
 for pc,i in sorted(sites.items()):
  nxt=pc+i.size;m=i.mnemonic;op=i.operands
  body.extend([f'L_{pc:08x}:',f' s.eip={u(pc)};', ' if(n>=budget || *mem.fault || g_nativeDirty) return n;',f' {{ // {i.bytes.hex()} {m} {i.op_str}'])
  try:
   if m=='ret':
    imm=op[0].imm if op else 0
    code=f's.eip=NativeLd32(mem,s.r[ESP]); s.r[ESP]+={4+imm}u; return n+1;'
   elif m=='call':
    calls.append({'pc':pc,'target':op[0].imm if op[0].type==X86_OP_IMM else None})
    code=f'uint32_t target={rd(i,op[0])}; s.r[ESP]-=4; NativeSt32(mem,s.r[ESP],{u(nxt)}); ++n; s.eip=target; if(*mem.fault || g_nativeDirty) return n; n+=NativeInvoke(s,target,budget-n); if(s.eip!={u(nxt)}) return n; '+go(nxt)
   elif i.group(capstone.CS_GRP_JUMP):
    if m=='jmp':
     code='++n; '+(go(op[0].imm) if op[0].type==X86_OP_IMM else 's.eip='+rd(i,op[0])+'; return n;')
    elif m[1:] in cc:code=f'++n; if(Cond(s,{cc[m[1:]]})){{'+go(op[0].imm)+'} '+go(nxt)
    else:raise ValueError('unsupported branch '+m)
   else:code=lift(i)+' ++n; '+go(nxt)
  except ValueError as ex:
   unsupported.append({'pc':pc,'reason':str(ex)});code='return n; // unchanged r8 resumes here'
  body.extend([' '+code.replace('; ', ';\n '),' }'])
 body.append('}')
 bodies.append('\n'.join(body))
 entries.append({'va':va,'end':hi,'signature':f'{h:016x}','sites':len(sites),'calls':calls,'unsupported':unsupported,'leaf':not calls and not unsupported and all(not i.group(capstone.CS_GRP_JUMP) or (i.operands[0].type==X86_OP_IMM and i.operands[0].imm in sites) for i in sites.values()),'name':f'F_{va:08x}'})
a.out.mkdir(parents=True,exist_ok=True)
a.out.joinpath('generated_regions.inc').write_text('// Generated by tools/generate_native.py; included within tj::engine.\n'+'\n\n'.join(bodies)+'\nstatic NativeEntry g_nativeEntries[]={\n'+''.join(f' {{{u(e["va"])},{u(e["end"])},0x{e["signature"]}ull,&Native_{e["va"]:08x},"{e["name"]}",false,0,0,0,0}},\n' for e in entries)+'};\n')
manifest={'input_xbe_sha256':hashlib.sha256(data).hexdigest(),'pc_declared_functions':len(addrs)-1,'regions':entries,'capstone_version':capstone.__version__}
a.out.joinpath('manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print(f'Generated {len(entries)} native regions; {sum(e["leaf"] for e in entries)} complete leaf CFGs; {sum(len(e["unsupported"]) for e in entries)} unsupported sites defer to r8.')
print(collections.Counter(u['reason'] for e in entries for u in e['unsupported']))
