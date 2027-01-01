"""Owned x86 combat selector/animation commit and original front-end factory.
No retail bytes are distributed. Factory constructors, allocator and resource
initialization are explicit boundaries; actual selection/table writes execute.
This verifies engine state transitions, not a complete gameplay simulation.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from unicorn import Uc,UC_ARCH_X86,UC_MODE_32,UC_HOOK_CODE,UcError
from unicorn.x86_const import *
from capstone import Cs,CS_ARCH_X86,CS_MODE_32

class Original:
    stack=0x3200000;stop=0x3300000;master=0x2000000;fe=0x2100000;actor=0x2200000;desc=0x2400000
    def __init__(self,image):
        self.image=image;self.u=Uc(UC_ARCH_X86,UC_MODE_32);self.u.mem_map(0,0x3400000);self.u.mem_write(0x10000,image[0x10000:])
        self.p(0x15c470c,'I',self.master);self.p(self.master+0x4d4,'I',self.fe)
        self.p(self.actor+0x84c,'I',self.desc);self.p(self.actor+0x834,'I',self.master+0x4e0)
        self.p(self.actor+0x848,'I',0x2700000);self.p(0x2700000,'I',0)
        self.run(0x3780a,0x37830)
    def p(self,a,f,*v):self.u.mem_write(a,struct.pack('<'+f,*v))
    def g(self,a,f='I'):return struct.unpack('<'+f,self.u.mem_read(a,struct.calcsize('<'+f)))[0]
    def run(self,a,end=None,args=(),ecx=None):
        end=self.stop if end is None else end
        for r in (UC_X86_REG_EAX,UC_X86_REG_EDX,UC_X86_REG_EBX,UC_X86_REG_EBP,UC_X86_REG_ESI,UC_X86_REG_EDI):self.u.reg_write(r,0)
        self.u.reg_write(UC_X86_REG_ECX,self.actor if ecx is None else ecx);self.u.reg_write(UC_X86_REG_ESP,self.stack)
        self.p(self.stack,'I'*(1+len(args)),self.stop,*args);self.u.emu_start(a,end,count=200000)
        assert self.u.reg_read(UC_X86_REG_EIP)==end,hex(self.u.reg_read(UC_X86_REG_EIP))
        return self.u.reg_read(UC_X86_REG_EAX)
    def select(self,state,command,clock=0,character=0):
        self.p(self.actor+0x4ca8,'B',state);self.p(self.actor+0x4c90,'f',clock);self.p(self.desc+3,'B',character)
        return self.run(0x38190,args=(command&0xffffffff,command>>32,255))&255
    def commit(self,state):
        self.p(self.actor+0x4ca0,'I',0)
        self.run(0x39780,0x39c94,args=(state,))
        assert self.g(self.actor+0x4ca8,'B')==state
    def factory(self,tournament):
        self.p(self.fe+0x508,'B',tournament);allocated=0x2800000
        ctor=[]
        for i in Cs(CS_ARCH_X86,CS_MODE_32).disasm(self.image[0x1fd80:0x203a8],0x1fd80):
            if i.mnemonic=='call' and i.op_str.startswith('0x'):
                target=int(i.op_str,16)
                if target not in (0x8bcc0,0x1da30):ctor.append(target)
        def ret(n=0,result=None):
            sp=self.u.reg_read(UC_X86_REG_ESP);r=self.g(sp);self.u.reg_write(UC_X86_REG_ESP,sp+4+n);self.u.reg_write(UC_X86_REG_EIP,r)
            if result is not None:self.u.reg_write(UC_X86_REG_EAX,result)
        def boundary(uc,at,size,data):
            nonlocal allocated
            if at==0x8bcc0:
                ptr=allocated;allocated+=(self.g(self.u.reg_read(UC_X86_REG_ESP)+4)+15)&~15;ret(result=ptr)
            elif at==0x1da30:ret(4)
            elif at==0x2700000:ret()
            elif at in ctor:
                obj=self.u.reg_read(UC_X86_REG_ECX);self.p(obj,'I',0x2700100);ret(result=obj)
        hooks=[self.u.hook_add(UC_HOOK_CODE,boundary,begin=at,end=at) for at in set(ctor+[0x8bcc0,0x1da30,0x2700000])]
        self.p(0x2700100,'6I',*([0x2700000]*6));self.run(0x1fd80,0x203a8,args=(0,0),ecx=self.fe)
        for h in hooks:self.u.hook_del(h)
        return [i for i in range(22) if self.g(self.fe+4+i*4)]
    def enter(self,screen):
        self.p(self.fe+0x60,'I',screen);self.u.reg_write(UC_X86_REG_EBP,self.fe);self.u.reg_write(UC_X86_REG_ESP,self.stack)
        entries=[]
        def called(uc,at,size,data):
            entries.append(uc.reg_read(UC_X86_REG_ECX));sp=uc.reg_read(UC_X86_REG_ESP);uc.reg_write(UC_X86_REG_ESP,sp+4);uc.reg_write(UC_X86_REG_EIP,self.g(sp))
        h=self.u.hook_add(UC_HOOK_CODE,called,begin=0x2700000,end=0x2700000)
        try:
            self.u.emu_start(0x1d46d,0x1d47e,count=100)
            assert self.u.reg_read(UC_X86_REG_EIP)==0x1d47e
            return entries
        finally:self.u.hook_del(h)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--image',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    r=Original(a.image.read_bytes());windows=commits=0
    r.p(r.master+0x4e0+0x7074,'B',1)
    for char in range(11):
        for first,second,third,command,offset in [(0,1,2,8,0),(3,4,5,16,2)]:
            threshold=r.g(0x175140+char*10+offset,'B')
            assert r.select(9,command,character=char)==first;r.commit(first);commits+=1
            for state,want in [(first,second),(second,third)]:
                assert r.select(state,command,max(0,threshold-1),char)==255;windows+=1
                assert r.select(state,command,threshold,char)==want;r.commit(want);commits+=1
    for state,command,want in [(9,4,0xc),(0xc,0x400000000,0xd),(0xd,8,0x1c),(0xd,16,0x1d),(9,0x400,0x10),(0x11,0x1000,9),(9,0x10000,0x3a)]:
        assert r.select(state,command)==want;r.commit(want);commits+=1
    weaponWindows=0
    for state,command,want in [(0x1e,0x20,0x1f),(0x1f,0x20,0x20),(0x21,0x40,0x22),(0x22,0x40,0x23),(0x24,0x80,0x25),(0x25,0x80,0x26)]:
        assert r.select(state,command,8)==255
        assert r.select(state,command,9)==255
        assert r.select(state,command,9.125)==want;r.commit(want);commits+=1;weaponWindows+=1
    assert r.factory(1)==[13,16,17]
    r.u.mem_unmap(0,0x10000) # Match the production guest window's null guard.
    try:r.enter(4);raise AssertionError('stale tournament factory should reproduce null access')
    except UcError:assert r.u.reg_read(UC_X86_REG_EIP)==0x1d477
    r.u.mem_map(0,0x10000)
    assert r.factory(0)==list(range(22));r.u.mem_unmap(0,0x10000);assert len(r.enter(4))==1
    report={'passed':True,'owned_image_sha256':hashlib.sha256(a.image.read_bytes()).hexdigest(),'original_combo_window_checks':windows,'original_animation_state_commits':commits,
        'character_classes':11,'original_weapon_continuation_windows':weaponWindows,'stale_tournament_factory_screens':[13,16,17],'ordinary_factory_screens':22,'null_read_reproduced_eip':'0001D477','correct_factory_enters_main_menu':True,
        'full_challenge_completion_or_combat_balance_verified':False,'physical_switch_verified':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
