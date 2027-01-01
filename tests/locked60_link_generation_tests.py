"""Actual ARM64 JIT differential for carried page-generation proofs.

Guest instruction/state/SMC/budget coverage, not Switch timings. Metadata checks
also verify that eligible links really bind body while denied links keep code.
"""
import argparse,hashlib,json,struct,sys
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8

JIT=0x7200000000
class Runner:
 def __init__(self,path):
  self.e=setup(path);self.u=self.e.uc;self.u.hook_del(self.e.counter_hook)
  self.e.call(self.e.symbol('EngineSetExecRange'),0x10000,0x210000);self.e.call(self.e.symbol('EngineSetJit'),1)
 def counter(self,name):
  try:return int.from_bytes(self.u.mem_read(self.e.symbol(name),8),'little')
  except AssertionError:return 0
 def clear(self):
  self.e.call(self.e.symbol('GuestMemoryClearFault'));self.u.mem_write(self.e.RAM,bytes(0x200000))
  self.e.call(self.e.symbol('EngineInvalidateCode'),0x10000,0x200000)
 def install(self,va,code,invalidate=True):
  self.u.mem_write(self.e.RAM+va-0x10000,code)
  if invalidate:self.e.call(self.e.symbol('EngineInvalidateCode'),va,len(code))
 def state(self,entry=0x10000,loops=32,eax=0,edx=0x30000,flags=0x202):
  self.e.call(self.e.symbol('GuestMemoryClearFault'))
  raw=bytearray(276);struct.pack_into('<10I',raw,0,eax,loops,edx,0,0x1f0000,0,0x30000,0x40000,entry,flags)
  struct.pack_into('<H',raw,40,0x027f);struct.pack_into('<H',raw,48,0xffff)
  self.e.call(self.e.BASE+self.e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0],self.e.CPU+40)
  self.u.mem_write(self.e.CPU,bytes(raw));self.u.mem_write(self.e.RAM+0x1e0000,struct.pack('<I',0x18000))
 def run(self,budget=100000,count=False):
  self.u.reg_write(UC_ARM64_REG_X8,self.e.CPU+0x2000)
  hook=self.u.hook_add(UC_HOOK_CODE,self.e._instruction) if count else None
  self.e.call(self.e.BASE+self.e.symbols['_ZN2tj6engine3RunERNS0_8CpuStateEjm'][0],self.e.CPU,0x18000,budget)
  instructions=self.e.count
  if hook is not None:self.u.hook_del(hook)
  rr=bytes(self.u.mem_read(self.e.CPU+0x2000,24))
  self.e.call(self.e.BASE+self.e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],self.e.CPU+40)
  return bytes(self.u.mem_read(self.e.CPU,276))+bytes(self.u.mem_read(self.e.RAM,0x200000))+rr,instructions
 def block(self,entry):
  base=int.from_bytes(self.u.mem_read(self.e.symbol('g_blkE'),8),'little');slot=((entry*2654435761)&0xffffffff)>>16
  for way in range(2):
   addr=base+(slot*2+way)*48;data=bytes(self.u.mem_read(addr,48))
   if int.from_bytes(data[:4],'little')==entry:return addr,data
  return None,None
 def compile_only(self,entry):
  self.u.mem_write(self.e.CPU+32,struct.pack('<I',entry))
  return self.e.call(self.e.BASE+self.e.symbols['_ZN2tj6engine3jit7JitStepERNS0_8CpuStateEjmmPjS4_'][0],self.e.CPU,0,0,0,self.e.CPU+0x3000,self.e.CPU+0x3004)
 def proof(self):
  return struct.unpack('<QQQ',self.u.mem_read(self.e.symbol('g_jitLinkReqE'),24))

def jump(src,dst):return b'\xe9'+struct.pack('<i',((dst-src-5+0x80000000)&0xffffffff)-0x80000000)
def main():
 p=argparse.ArgumentParser(description=__doc__)
 for k in ['baseline','candidate','report']:p.add_argument('--'+k,type=Path,required=True)
 a=p.parse_args();old,new=Runner(a.baseline),Runner(a.candidate);pairs=[old,new];n=0;digest=hashlib.sha256();rows=[]
 def equal(label,budget=100000,count=False):
  nonlocal n
  x,xc=old.run(budget,count);y,yc=new.run(budget,count);assert x==y,(label,[(i,a,b) for i,(a,b) in enumerate(zip(x,y)) if a!=b][:20])
  n+=1;digest.update(y);return xc,yc
 def prepare(programs,**kw):
  for r in pairs:
   r.clear()
   for va,code in programs:r.install(va,code)
   r.state(**kw)
 # Same-page pure chain and transitive loops; final RET may read guest stack.
 pure=bytes.fromhex('83c001 eb00 49 75f8 c3')
 prepare([(0x10000,pure)]);before=new.counter('g_linkSharedProofsE');equal('pure-cold')
 shared=new.counter('g_linkSharedProofsE')-before;assert shared>=2,shared
 for loops in [1,2,32,40000]:
  for r in pairs:r.state(loops=loops)
  xc,yc=equal('pure-warm',count=True);rows.append({'case':'pure_loop','iterations':loops,'baseline_arm64':xc,'candidate_arm64':yc})
 for budget in [0,1,2,3,4,7,17,63,64,65,127,128]:
  for r in pairs:r.state(loops=32)
  equal('budget-'+str(budget),budget)
 # Uncovered successor page, including a target spanning two pages.
 for target in [0x11000,0x10fff]:
  prepare([(0x10000,jump(0x10000,target)),(target,bytes.fromhex('b878563412 c3'))])
  before=new.counter('g_linkSharedProofsE');refused=new.counter('g_linkProofRefusalsE');equal('uncovered-cold')
  assert new.counter('g_linkSharedProofsE')==before
  assert new.counter('g_linkProofRefusalsE')>refused
  for r in pairs:r.state()
  equal('uncovered-warm')
 # A two-page pure carrier may cover a one-page successor.
 prepare([(0x10ffc,bytes.fromhex('b801000000')+jump(0x11001,0x11020)),(0x11020,bytes.fromhex('40 c3'))],entry=0x10ffc)
 before=new.counter('g_linkSharedProofsE');equal('two-page-superset');assert new.counter('g_linkSharedProofsE')>before
 # Memory, FP, helper and indirect-source forms are deliberately excluded.
 cases={'memory_read':bytes.fromhex('8b06'),'memory_write':bytes.fromhex('8906'),
        'integer_helper':bytes.fromhex('0fafc3'),'fp':bytes.fromhex('d9e8 ddd8'),
        'narrow_inc':bytes.fromhex('6640'),'narrow_mov':bytes.fromhex('66b80100')}
 for name,body in cases.items():
  prepare([(0x10000,body+jump(0x10000+len(body),0x10040)),(0x10040,bytes.fromhex('b807000000 c3'))])
  before=new.counter('g_linkSharedProofsE');equal('excluded-'+name);assert new.counter('g_linkSharedProofsE')==before,name
 # Later-generated helper on the untaken JCC branch must zero an earlier proof.
 prepare([(0x10000,bytes.fromhex('741e')+jump(0x10002,0xf1000000)),(0x10020,bytes.fromhex('b809000000 c3'))],flags=0x242)
 before=new.counter('g_linkSharedProofsE');refused=new.counter('g_linkProofRefusalsE');equal('late-helper-veto')
 assert new.counter('g_linkSharedProofsE')==before and new.counter('g_linkProofRefusalsE')>refused
 prepare([(0x10000,bytes.fromhex('ba40000100 ffe2')),(0x10040,bytes.fromhex('b809000000 c3'))])
 before=new.counter('g_linkSharedProofsE');equal('dynamic-checked');assert new.counter('g_linkSharedProofsE')==before
 # A source read fault exits before any successor, and no proof is published.
 prepare([(0x10000,bytes.fromhex('8b02')+jump(0x10002,0x10040)),(0x10040,b'\xc3')],edx=0xfffffffc)
 before=new.counter('g_linkSharedProofsE');equal('faulting-read');assert new.counter('g_linkSharedProofsE')==before
 # Warm a shared link, then modify its code page through a REAL guest store.
 for alias in [False,True]:
  prepare([(0x10000,jump(0x10000,0x10020)),(0x10020,bytes.fromhex('b801000000 c3'))]);equal('smc-warm')
  for r in pairs:
   address=0x80010021 if alias else 0x10021
   writer=b'\xc7\x05'+struct.pack('<II',address,0x76543210)+jump(0x1200a,0x10000)
   r.install(0x12000,writer);r.state(entry=0x12000)
  equal('smc-alias' if alias else 'smc-canonical')
  assert int.from_bytes(new.u.mem_read(new.e.CPU,4),'little')==0x76543210
 # Generation changes between a cold request and its later patch must prevent
 # sharing even when all page identities match.
 prepare([(0x10000,jump(0x10000,0x10020)),(0x10020,bytes.fromhex('b801000000 c3'))]);equal('pending-request',1)
 request=new.proof();assert request[0] and request[2],request
 for r in pairs:r.install(0x10021,struct.pack('<I',0x1234))
 before=new.counter('g_linkSharedProofsE');equal('pending-old-generation');assert new.counter('g_linkSharedProofsE')==before
 # Evict only the source Block record using real hash conflicts; its already
 # linked emitted image remains reachable through predecessor P.
 prepare([(0x10000,bytes.fromhex('40')+jump(0x10001,0x10020)),(0x10020,bytes.fromhex('83c002 c3')),(0x10040,jump(0x10040,0x10000))],entry=0x10040)
 equal('eviction-warm');assert new.block(0x10000)[0] is not None
 wanted=((0x10000*2654435761)&0xffffffff)>>16
 conflicts=[va for va in range(0x20000,0x200000) if ((va*2654435761)&0xffffffff)>>16==wanted][:4]
 assert len(conflicts)==4
 for r in pairs:
  for va in conflicts:r.install(va,b'\xc3');assert r.compile_only(va)==0
  assert r.block(0x10000)[0] is None,'source record not evicted'
  r.state(entry=0x10040)
 equal('evicted-image-reachable')
 # Cache reset clears the full request tuple and all executable link pointers.
 for r in pairs:
  r.e.call(r.e.symbol('EngineSetExecRange'),0x10000,0x210000);r.e.call(r.e.symbol('EngineSetJit'),1)
 assert new.proof()==(0,0,0),new.proof()
 result={'passed':True,'cases':n,'pure_shared_links_confirmed':shared,'source_record_eviction_real_hash_conflicts':list(map(hex,conflicts)),
   'state_and_full_2mib_ram_and_retirement_fault_equal':True,'workloads':rows,'switch_performance_measured':False,
   'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
   'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'description':__doc__}
 a.report.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)
if __name__=='__main__':main()
