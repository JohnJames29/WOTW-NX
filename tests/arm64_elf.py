"""Minimal loader for devkitA64 static PIE validation; does not emulate Horizon."""
import struct
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import *


class ArmElf:
    BASE=0x7100000000
    CPU=0x500000000
    RAM=0x600000000
    STACK=0x700000000
    STOP=0x7fff000000
    def __init__(self,path):
        b=Path(path).read_bytes()
        assert b[:5]==b'\x7fELF\x02'
        phoff,shoff=struct.unpack_from('<QQ',b,32)
        phsz,phn,shsz,shn,shstr=struct.unpack_from('<HHHHH',b,54)
        sections=[struct.unpack_from('<IIQQQQIIQQ',b,shoff+i*shsz) for i in range(shn)]
        names=b[sections[shstr][4]:sections[shstr][4]+sections[shstr][5]]
        self.sections={}
        for s in sections:
            name=names[s[0]:].split(b'\0',1)[0].decode()
            self.sections[name]=s
        self.symbols={}
        for s in sections:
            if s[1]!=2:continue
            strings=sections[s[6]]
            strings=b[strings[4]:strings[4]+strings[5]]
            for at in range(s[4],s[4]+s[5],s[9]):
                n,info,other,idx,value,size=struct.unpack_from('<IBBHQQ',b,at)
                if idx and n:self.symbols[strings[n:].split(b'\0',1)[0].decode()]=(value,size)
        self.uc=Uc(UC_ARCH_ARM64,UC_MODE_ARM)
        loads=[struct.unpack_from('<IIQQQQQQ',b,phoff+i*phsz) for i in range(phn)]
        loads=[p for p in loads if p[0]==1]
        lo=min(p[3] for p in loads)&~4095
        hi=(max(p[3]+p[6] for p in loads)+4095)&~4095
        self.uc.mem_map(self.BASE+lo,hi-lo)
        for p in loads:self.uc.mem_write(self.BASE+p[3],b[p[2]:p[2]+p[5]])
        for name,s in self.sections.items():
            if s[1]==4:
                for at in range(s[4],s[4]+s[5],24):
                    address,info,addend=struct.unpack_from('<QQq',b,at)
                    assert (info&0xffffffff)==1027,hex(info)
                    self.uc.mem_write(self.BASE+address,struct.pack('<Q',self.BASE+addend))
            if s[1]==19:
                address=0
                for at in range(s[4],s[4]+s[5],8):
                    value=struct.unpack_from('<Q',b,at)[0]
                    if not value&1:
                        address=value
                        old=struct.unpack('<Q',self.uc.mem_read(self.BASE+address,8))[0]
                        self.uc.mem_write(self.BASE+address,struct.pack('<Q',old+self.BASE))
                        address+=8
                    else:
                        for i in range(63):
                            if value&(1<<(i+1)):
                                atp=self.BASE+address+i*8
                                old=struct.unpack('<Q',self.uc.mem_read(atp,8))[0]
                                self.uc.mem_write(atp,struct.pack('<Q',old+self.BASE))
                        address+=63*8
        for address,size in [(self.CPU,65536),(self.RAM,0x200000),(self.STACK,0x40000),(self.STOP,4096)]:
            self.uc.mem_map(address,size)
        self.count=0
        self.counter_hook=self.uc.hook_add(UC_HOOK_CODE,self._instruction)
        # These two production engine constructors only initialize owned static
        # data. Execute them as normal startup does; loading ELF segments alone
        # leaves the parity table zeroed and makes flag differentials incomplete.
        # UI/GLES/libstdc++/audio startup is deliberately outside this CPU harness.
        self.startup_constructors=[]
        for name in ['_GLOBAL__sub_I__ZN2tj6engine12g_instrTotalE',
                     '_GLOBAL__sub_I__ZN2tj6engine17X87FastFlushImageEPh']:
            if name in self.symbols:
                self.call(self.BASE+self.symbols[name][0])
                self.startup_constructors.append(name)
        self.parity_initialized=False
        parity='_ZN2tj6engine12_GLOBAL__N_1L8g_parityE'
        if parity in self.symbols:
            expected=bytes(1-(value.bit_count()&1) for value in range(256))
            assert bytes(self.uc.mem_read(self.BASE+self.symbols[parity][0],256))==expected
            self.parity_initialized=True
        self.call(self.symbol('EngineSetGuestWindow'),0x10000,self.RAM,0x200000)

    def _instruction(self,uc,address,size,data):
        self.count+=1

    def symbol(self,substring):
        matches=[v for n,v in self.symbols.items() if substring in n]
        if len(matches)>1:
            matches=[v for n,v in self.symbols.items() if n.endswith(substring)]
        assert len(matches)==1,(substring,len(matches))
        return self.BASE+matches[0][0]

    def call(self,address,*args):
        uc=self.uc
        for i,value in enumerate(args):uc.reg_write(UC_ARM64_REG_X0+i,value)
        uc.reg_write(UC_ARM64_REG_SP,self.STACK+0x3ff00)
        uc.reg_write(UC_ARM64_REG_X30,self.STOP)
        uc.reg_write(UC_ARM64_REG_CPACR_EL1,3<<20)
        self.count=0
        uc.emu_start(address,self.STOP,count=20000000)
        assert uc.reg_read(UC_ARM64_REG_PC)==self.STOP,hex(uc.reg_read(UC_ARM64_REG_PC))
        return uc.reg_read(UC_ARM64_REG_X0)
