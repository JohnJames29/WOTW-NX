"""Original sound-bank startup loader through production M2 and deliberate M1.
Owned DSSTDFX is a private input. File-size/read callbacks, guest allocation and
the Xbox effects-download service are boundaries; not a full cold game boot.
"""
import argparse,hashlib,json,re,struct
from pathlib import Path
from corrective081b_live_bridge_tests import Rig
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','image','trampolines','native-log','bank','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();image=a.image.read_bytes();tramp=a.trampolines.read_bytes();bank=a.bank.read_bytes();meta=json.loads(re.search(r'BRIDGE_MAP (.*)',a.native_log.read_text()).group(1));rows=[]
    for native in (True,False):
        r=Rig(a.candidate,image,tramp,meta,native);e=r.e;u=r.u;allocated=0x2800000;calls=[]
        def service(u,at,size,data):
            nonlocal allocated
            state=u.reg_read(UC_ARM64_REG_X0);pc=struct.unpack('<I',u.mem_read(state+32,4))[0]
            assert pc&0xffff0000==0xf3000000,hex(pc)
            sp=struct.unpack('<I',u.mem_read(state+16,4))[0];ret=r.g(sp,'I');id=pc&0xffff;result=0
            if id==1:result=len(bank);calls.append('size')
            elif id==2:r.write(r.g(sp+8,'I'),bank);result=1;calls.append('read')
            elif id==3:result=allocated;allocated+=(r.g(sp+4,'I')+63)&~63
            elif id==4:pass
            else:raise AssertionError(id)
            u.mem_write(state,struct.pack('<I',result));u.mem_write(state+16,struct.pack('<I',sp+4));u.mem_write(state+32,struct.pack('<I',ret))
            u.reg_write(UC_ARM64_REG_X0,1);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
        # This loader invokes only file/allocator callbacks and effects download.
        # It does not use the other feature bridge endpoints in Rig.
        # A separate callable service address avoids stacking two callback hooks.
        host=0x7800000000;u.mem_map(host,4096)
        u.hook_add(UC_HOOK_CODE,service,begin=host,end=host);e.call(e.symbol('EngineSetHostEscape'),host)
        for at,id in [(0x16bf0,1),(0x16e20,2),(0x8bcc0,3),(0x8bcf0,4)]:
            target=0xf3000000|id;r.write(at,b'\xe9'+struct.pack('<I',(target-at-5)&0xffffffff))
        r.write(0xaad45,bytes.fromhex('31c0 c21400'))
        payload_hash=[]
        for launch in range(12):
            before=allocated;r.p(r.stack+4,'3I',0xf2404,0x16e20,0x16bf0)
            result=r.run(0x8b920)[0];assert result==0
            copied=bytes(u.mem_read(e.RAM+before-0x10000,len(bank)));assert copied==bank;payload_hash.append(hashlib.sha256(copied).hexdigest())
            assert not e.call(e.symbol('GuestMemoryFaultPending'))
        assert calls==['size','read']*12
        rows.append({'mode':'M2' if native else 'deliberate D401 M1','original_startup_bank_loads':12,'identical_read_payload_sha256':payload_hash[0],'guest_faults':0})
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'runs':rows,'scope':__doc__,'physical_restart_crash_cause_proven':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
