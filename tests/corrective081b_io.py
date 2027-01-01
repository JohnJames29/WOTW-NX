"""File-service boundary for ARM64 tests; atomic filesystem tested natively."""
import struct
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *

class Files:
    def __init__(self,e):
        self.e=e;self.u=e.uc;self.files={};self.handles={};self.next=0x7600000000
        self.u.mem_map(self.next,0x10000);self.write_ok=True;self.hooks=[]
        for name in ['fopen','fread','fwrite','fgetc','ferror','fclose','fseek','ftell','AtomicWriteFile','RecoverAtomicFile']:self.intercept(e.BASE+e.symbols[name][0] if name in e.symbols else e.symbol(name),name)
        for name,value in e.symbols.items():
            if name.startswith('_ZNSt10filesystem') and any(s in name for s in ('6status','8is_empty','18create_directories')):self.intercept(e.BASE+value[0],name)
    def cstr(self,at):return bytes(self.u.mem_read(at,2048)).split(b'\0')[0].decode()
    def string(self,at):
        p,n=struct.unpack('<QQ',self.u.mem_read(at,16));return bytes(self.u.mem_read(p,n)).decode()
    def sso(self,at,text):
        b=text.encode();assert len(b)<=15;self.u.mem_write(at,struct.pack('<QQ',at+16,len(b))+b+b'\0'*(16-len(b)))
    def profiles(self):
        p=self.e.symbol('9gProfilesE');self.sso(p,'_PROFILES');self.sso(p+32,'')
        for i in range(4):
            at=p+64+i*48;self.u.mem_write(at,bytes(48));self.u.mem_write(at,bytes([i!=2]));self.sso(at+8,'Player '+str(i+1) if i!=2 else '')
        self.u.mem_write(p+256,struct.pack('<i',-1));return p
    def intercept(self,at,name):self.hooks.append(self.u.hook_add(UC_HOOK_CODE,self.service,user_data=name,begin=at,end=at))
    def service(self,u,at,size,name):
        x=[u.reg_read(UC_ARM64_REG_X0+i) for i in range(5)];r=0
        if name=='AtomicWriteFile':
            if self.write_ok:self.files[self.string(x[0])]=bytes(u.mem_read(x[1],x[2]))
            r=int(self.write_ok)
        elif name=='RecoverAtomicFile':
            p=self.string(x[0]);r=int(p in self.files)
            if not r and p+'.previous' in self.files:self.files[p]=self.files[p+'.previous'];r=1
        elif name=='fopen':
            p=self.cstr(x[0]);mode=self.cstr(x[1])
            if p in self.files or mode.startswith('w'):
                self.next+=16;r=self.next;self.handles[r]=[p,0]
                if mode.startswith('w'):self.files[p]=b''
        elif name in ('fread','fwrite'):
            h=self.handles[x[3]];n=x[1]*x[2]
            if name=='fread':
                b=self.files[h[0]][h[1]:h[1]+n];u.mem_write(x[0],b);h[1]+=len(b);r=len(b)//x[1] if x[1] else 0
            else:
                b=bytes(u.mem_read(x[0],n));old=self.files[h[0]];self.files[h[0]]=old[:h[1]]+b+old[h[1]+n:];h[1]+=n;r=x[2]
        elif name=='fgetc':
            h=self.handles[x[0]];b=self.files[h[0]];r=b[h[1]] if h[1]<len(b) else 0xffffffff;h[1]+=int(r!=0xffffffff)
        elif name=='fseek':
            h=self.handles[x[0]];h[1]=(0 if x[2]==0 else h[1] if x[2]==1 else len(self.files[h[0]]))+x[1]
        elif name=='ftell':r=self.handles[x[0]][1]
        elif name=='fclose':self.handles.pop(x[0])
        elif name.startswith('_ZNSt10filesystem'):
            u.mem_write(x[1],bytes(4));r=0xffffffff if '6status' in name else 1
        u.reg_write(UC_ARM64_REG_X0,r);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
