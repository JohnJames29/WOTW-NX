"""Production streaming mixer/packet lifecycle during actual profile UI frames.
Replay uses private CottClub XADPCM packets, the original front-end music asset.
The packet producer, audio device, GLES, keyboard and files are modeled boundaries;
this is not a full original title-loop emulation or audible Switch test.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from corrective081b_profile_tests import Profiles
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *

def replay(path,payload,overlay):
    s=Profiles(path);e=s.e;u=s.u;services=0x7700000000;u.mem_map(services,0x100000)
    guestheap=0x600000;hostheap=services+0x10000;budget=0;releaseindex=0;desc=[];pcm=[];starts=stops=0
    def audio_service(u,at,size,name):
        nonlocal guestheap,hostheap,budget,releaseindex,starts,stops
        x=[u.reg_read(UC_ARM64_REG_X0+i) for i in range(4)];r=0
        if name=='read':u.mem_write(x[1],bytes(u.mem_read(e.RAM+x[0]-0x10000,x[2])));r=1
        elif name=='write':u.mem_write(e.RAM+x[0]-0x10000,bytes(u.mem_read(x[1],x[2])));r=1
        elif name=='alloc':guestheap=(guestheap+x[1]-1)&~(x[1]-1);r=guestheap;guestheap+=x[0]
        elif name=='file':raise AssertionError('no audio file service expected in packet replay')
        elif name=='memalign':hostheap=(hostheap+x[0]-1)&~(x[0]-1);r=hostheap;hostheap+=x[1]
        elif name=='audoutGetSampleRate':r=48000
        elif name=='audoutGetChannelCount':r=2
        elif name=='audoutStartAudioOut':starts+=1
        elif name=='audoutStopAudioOut':stops+=1
        elif name=='audoutAppendAudioOutBuffer':
            if x[0] not in desc:desc.append(x[0])
            else:
                address=struct.unpack('<Q',u.mem_read(x[0]+8,8))[0];pcm.append(bytes(u.mem_read(address,4096)))
        elif name=='audoutGetReleasedAudioOutBuffer':
            address=desc[releaseindex%4] if budget else 0
            if budget:budget-=1;releaseindex+=1
            u.mem_write(x[0],struct.pack('<Q',address));u.mem_write(x[1],struct.pack('<I',int(address!=0)))
        u.reg_write(UC_ARM64_REG_X0,r);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    for i,name in enumerate(['read','write','alloc','file']):
        at=services+i*4;u.hook_add(UC_HOOK_CODE,audio_service,user_data=name,begin=at,end=at)
    for name in ['memalign','audoutInitialize','audoutGetSampleRate','audoutGetChannelCount','audoutStartAudioOut','audoutStopAudioOut','audoutAppendAudioOutBuffer','audoutGetReleasedAudioOutBuffer','__cxa_atexit']:
        if name=='__cxa_atexit' and name not in e.symbols:continue
        at=e.symbol(name);u.hook_add(UC_HOOK_CODE,audio_service,user_data=name,begin=at,end=at)
    e.call(e.BASE+e.symbols['_GLOBAL__sub_I__ZN2tj3snd10AudioHooksEPm'][0])
    u.mem_write(e.CPU+0x800,struct.pack('<4Q',*[services+i*4 for i in range(4)]));assert e.call(e.symbol('12AudioInstall'),e.CPU+0x800,1)
    dispatch=e.symbol('_ZN2tj3snd13AudioDispatchEjPKjPjS3_');args=e.CPU+0x900
    def api(id,*v):
        u.mem_write(args,struct.pack('<8I',*(list(v)+[0]*(8-len(v)))));assert e.call(dispatch,id,args,e.CPU+0xa00,e.CPU+0xa04)
        assert struct.unpack('<I',u.mem_read(e.CPU+0xa00,4))[0]==0
    api(128,0,0x18000,0)
    fmt=struct.pack('<HHIIHHHH',0x69,2,48000,54000,72,4,2,65);s.write(0x19000,fmt)
    s.put(0x19100,'4I',0,3,0x19000,0);api(132,0x19100,0x18004);token=s.get(0x18004,'I')
    submitted=0;offset=0;packetsize=72*64;statuses=[]
    def producer():
        nonlocal submitted,offset
        api(134) # actual DoWork publishes only completed output packets
        pending=sum(s.get(0x30000+i*32+28,'I')==0x8000000a for i in range(3))
        for i in range(3):
            at=0x30000+i*32
            if s.get(at+28,'I')==0x8000000a:continue
            b=payload[offset:offset+packetsize];assert len(b)==packetsize;offset+=packetsize
            address=0x40000+i*0x10000;s.write(address,b);s.put(at,'6I',address,len(b),at+24,at+28,0,0)
            api(164,token,at,0);assert s.get(at+28,'I')==0x8000000a;submitted+=1
    producer()
    for frame in range(256):
        if overlay:
            if frame==20:
                e.call(e.symbol('openProfileOverlay'),0);assert s.byte('gProfileOverlayE')
            if frame==120:s.callback('Music kept')
            s.frame(8 if frame==70 else 1 if frame==200 else 0)
        budget=1;producer();e.call(e.symbol('AudioPumpEv'))
        statuses.append(tuple(s.get(0x30000+i*32+28,'I') for i in range(3)))
    assert starts==1 and stops==0 and len(pcm)==256 and submitted>30
    assert all(any(b) for b in pcm), 'stream ran dry or was paused'
    assert not s.byte('gProfileOverlayE')
    return {'pcm':hashlib.sha256(b''.join(pcm)).hexdigest(),'statuses':statuses,'submitted':submitted,'buffers':len(pcm),'starts':starts,'stops':stops,'draws':s.draws}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--candidate',type=Path,required=True);p.add_argument('--music',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    data=a.music.read_bytes();reference=replay(a.candidate,data,False);profile=replay(a.candidate,data,True)
    assert all(reference[k]==profile[k] for k in ('pcm','statuses','submitted','buffers','starts','stops')) and profile['draws']>150
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'music_asset_sha256':hashlib.sha256(data).hexdigest(),'production_output_buffers':profile['buffers'],'pcm_samples_compared':profile['buffers']*2048,'pcm_and_packet_status_identical_with_profiles':True,'stream_packets_submitted':profile['submitted'],'backend_starts':profile['starts'],'backend_stops':profile['stops'],'profile_frames_including_async_rename':profile['draws'],'scope':__doc__,'physical_audio_or_complete_title_loop_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
