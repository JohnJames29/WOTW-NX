"""Actual ARM64 nonblocking profiles/title and native applet wrapper.
HID, inline keyboard, GLES and file services are modeled. Real ProfileStore,
activation, metadata, difficulty loading and title/neutral gates execute.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from corrective081b_io import Files
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *

class Profiles:
    def __init__(self,path):
        self.e=e=setup(path);self.u=u=e.uc;u.hook_del(e.counter_hook)
        u.mem_map(e.RAM+0x200000,0x3e00000);e.call(e.symbol('EngineSetGuestWindow'),0x10000,e.RAM,0x4000000)
        self.files=Files(e);self.profiles=self.files.profiles();self.players=e.symbol('L8gPlayersE')
        self.master=0x2000000;self.fe=0x2100000;self.title=0x2200000
        self.put(0x184661,'B',3);self.put(0x15c470c,'I',self.master);self.put(self.master+0x4d4,'I',self.fe)
        self.put(self.fe+0x54,'I',self.title);self.put(self.title+0xe8,'I',100);self.put(self.title+0xf9,'B',1);self.put(self.fe,'I',20)
        self.defaults=bytes(range(0x74));self.write(0x16a0d0,self.defaults)
        u.mem_write(e.symbol('L14gProfilesReadyE'),b'\1');u.mem_write(e.symbol('L9gPadReadyE'),b'\1')
        for name,v in [('L7gSceneWE',640),('L7gSceneHE',360),('L11gDefaultFboE',17)]:u.mem_write(e.symbol(name),struct.pack('<I',v))
        self.views=[];self.draws=0;self.paired=[];self.refresh=False;self.keyboard_state=1;self.keyboard_error=0;self.keyboard_launches=0;self.keyboard_closed=0
        names=['padUpdate','padInitializeWithMask','configureNativeMenu','DrawHostMenu','glGetIntegerv','glBindFramebuffer','glViewport','hidLaShowControllerSupportForSystem','swkbdInlineCreate','swkbdInlineLaunchForLibraryApplet','swkbdInlineSetDecidedEnterCallback','swkbdInlineSetDecidedCancelCallback','swkbdInlineSetInputText','swkbdInlineMakeAppearArg','swkbdInlineAppear','swkbdInlineUpdate','swkbdInlineClose']
        for name in names:
            at=e.symbol(name);u.hook_add(UC_HOOK_CODE,self.service,user_data=name,begin=at,end=at)
        self.pad(0,1)
    def write(self,at,b):self.u.mem_write(self.e.RAM+at-0x10000,b)
    def put(self,at,f,*v):self.write(at,struct.pack('<'+f,*v))
    def get(self,at,f):return struct.unpack('<'+f,self.u.mem_read(self.e.RAM+at-0x10000,struct.calcsize('<'+f)))[0]
    def byte(self,name):return self.u.mem_read(self.e.symbol(name),1)[0]
    def pad(self,port,kind,mask=0):
        self.u.mem_write(self.players+port*56+4,struct.pack('<II',kind,1));self.u.mem_write(self.players+port*56+16,struct.pack('<Q',mask));self.u.mem_write(self.players+port*56+32,bytes(16))
    def service(self,u,at,size,name):
        x=[u.reg_read(UC_ARM64_REG_X0+i) for i in range(5)];r=0
        if name=='padUpdate' and self.refresh and self.players<=x[0]<self.players+224:self.pad((x[0]-self.players)//56,(8,16,1,4)[(x[0]-self.players)//56])
        elif name=='configureNativeMenu':r=1
        elif name=='DrawHostMenu':self.draws+=1;r=1
        elif name=='glGetIntegerv':u.mem_write(x[1],struct.pack('<4i',0,0,1280,720) if x[0]==0xba2 else struct.pack('<i',23))
        elif name=='glViewport':self.views.append(tuple(x[:4]))
        elif name=='hidLaShowControllerSupportForSystem':
            arg=bytes(u.mem_read(x[1],5));assert arg[0]==1 and arg[2:]==b'\1\1\1' and x[2]==0
            self.paired.append(arg[1]);u.mem_write(x[0],struct.pack('<b3xI',arg[1],0))
        elif name=='swkbdInlineLaunchForLibraryApplet':assert x[1:3]==[1,1];self.keyboard_launches+=1
        elif name=='swkbdInlineUpdate':u.mem_write(x[1],struct.pack('<I',self.keyboard_state));r=self.keyboard_error
        elif name=='swkbdInlineClose':self.keyboard_closed+=1
        u.reg_write(UC_ARM64_REG_X0,r);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    def packet(self):
        self.e.call(self.e.symbol('fillXInputEjj'),0x1000,0x90000);return self.get(0x90004,'H')
    def frame(self,mask=0,kind=1):
        self.pad(0,kind,mask);self.e.call(self.e.symbol('drawProfileOverlayFrame'))
    def callback(self,text=None):
        if text is None:self.e.call(self.e.symbol('profileNameCanceled'))
        else:
            self.u.mem_write(self.e.CPU+0x5000,text.encode()+b'\0');self.e.call(self.e.symbol('profileNameAccepted'),self.e.CPU+0x5000,0)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--candidate',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    s=Profiles(a.candidate);e=s.e;u=s.u;checks=0
    for ps in (False,True):
        u.mem_write(e.symbol('10gPs2LayoutE'),bytes([ps]))
        for kind,correct,wrong in [(1,1<<10 if ps else 1,2 if ps else 1<<10),(4,1<<10 if ps else 1,2 if ps else 1<<10),(8,1<<11 if ps else 1<<15,1<<12 if ps else 1<<11),(16,1<<10 if ps else 1<<2,1 if ps else 1<<10)]:
            s.put(s.fe,'B',4);s.pad(0,kind);s.packet();s.put(s.fe,'B',20)
            s.pad(0,kind,wrong);assert s.packet()==0 and not s.byte('gProfileOverlayE')
            s.pad(0,kind,correct);assert s.packet()==0 and s.byte('gProfileOverlayE')
            assert s.packet()==0
            s.frame(0,kind)
            confirm=(2 if ps else 1);raw={(8,1):1<<15,(8,2):1<<12,(16,1):1<<2,(16,2):1}[kind,confirm] if kind in (8,16) else confirm
            s.frame(raw,kind);assert not s.byte('gProfileOverlayE')
            assert s.packet()==0
            s.pad(0,kind);assert s.packet()==16 and s.packet()==0
            assert bytes(u.mem_read(e.RAM+0x16a1f8-0x10000,0x74))==s.defaults
            checks+=6
    assert s.views and all(v==(0,0,640,360) for v in s.views[::2]) and all(v==(0,0,1280,720) for v in s.views[1::2])
    u.mem_write(e.symbol('10gPs2LayoutE'),b'\0');s.pad(0,1);s.packet();e.call(e.symbol('openProfileOverlay'),0)
    s.frame(8);s.callback('Renamed');s.frame();assert s.files.string(s.profiles+72)=='Renamed'
    s.frame(1<<15);s.frame();s.frame(1<<15);s.frame();s.frame(1)
    s.callback();s.frame();assert not u.mem_read(s.profiles+64+2*48,1)[0]
    s.frame(1);s.callback('Third');s.frame();assert not s.byte('gProfileOverlayE') and s.files.string(s.profiles+64+2*48+8)=='Third'
    assert struct.unpack('<i',u.mem_read(s.profiles+256,4))[0]==2
    assert s.keyboard_launches==1 and s.keyboard_closed==0
    s.pad(0,1);s.packet();e.call(e.symbol('openProfileOverlay'),0);before=dict(s.files.files);s.keyboard_error=0x1234;s.frame();assert s.files.files==before
    s.frame(2);assert not s.byte('gProfileOverlayE') and s.keyboard_closed==0
    assert not s.paired # title/profiles must never launch controller pairing
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'production_title_input_checks':checks,'ps_title_requires_plus':True,'switch_title_requires_a':True,'all_full_paired_sideways_controllers':True,'profiles_nonblocking_and_neutral_before_start':True,'profile_create_rename_select_and_keyboard_cancel':True,'keyboard_failure_preserves_existing_data':True,'original_scene_viewport_640x360_and_restoration':True,'title_profiles_never_launch_pairing':True,'physical_applet_radio_keyboard_verified':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
