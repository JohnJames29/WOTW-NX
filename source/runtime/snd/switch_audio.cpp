// Xbox DirectSound/XMO semantics from PC v2.2.0, using translated guest tokens.
// A mixer feeds four aligned libnx audout buffers. Packet completion is delayed
// until an output buffer is released, then published by DoWork on the game thread.
//
// v0.90 (Switch builds): the mixer runs on its own thread (core 2). It waits for
// released audout buffers, mixes and re-queues them under the audio lock, so audio
// no longer depends on game-frame pacing and the audout IPC leaves the game thread.
// Every guest-memory access (decode, packet status writes, publish) stays on the
// game thread inside the hooks; the mixer thread touches host state only.
// The deterministic harness keeps the original game-thread pump (no host threads).
//
// v0.91: a guest stream must never run dry because the GAME THREAD was blocked
// (controller applet, file loading, long frames). The original music code treats
// DSSTREAMSTATUS_STARVED as "the song has ended" and stops the voice (0x891E0,
// 0x8B1AD). While the game thread has not reached an audio hook for kStallMs, a
// stream holds at the end of its final queued packet instead of starving, and
// resumes seamlessly when the guest feeds it again. GetStatus now reports the
// Xbox flags together (READY = can accept a packet, PLAYING, PAUSED, STARVED).
#include "runtime/snd/switch_audio.h"
#include "runtime/snd/xadpcm.h"
#include <switch.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <malloc.h>
#include <cstring>
#include <deque>
#include <vector>
#if defined(__SWITCH__) && !defined(TJ_HARNESS)
#define TJ_AUDIO_THREAD 1
#else
#define TJ_AUDIO_THREAD 0
#endif
namespace tj::snd {
namespace {
#if TJ_AUDIO_THREAD
Mutex audioLock=0;             // guards every audio object/output/completion structure
Thread mixThread;
volatile bool mixRun=false,mixLive=false,mixPaused=false;
struct Guard{Guard(){mutexLock(&audioLock);} ~Guard(){mutexUnlock(&audioLock);}};
#else
struct Guard{Guard(){}};
#endif
constexpr uint32_t kPending=0x8000000A, kFailed=0x80004005, kHookBase=0xF1000000;
enum Id:uint32_t {
 Device=128, DeviceRelease, CreateBuffer, CreateBuffer2, CreateStream, Sync, Work,
 BFormat,BData,BRegion,BLoop,BPosition,BPlay,BStop,BPause,BStatus,BCursor,BVolume,BHeadroom,BFrequency,BRelease,
 SFormat,SVolume,SHeadroom,SPause,SFlush,SFrequency,CreateFile,
 SAddRef=160,SRelease,SInfo,SStatus,SProcess,SDiscontinuity,SFlushV,
 FAddRef=176,FRelease,FInfo,FStatus,FProcess,FDiscontinuity,FFlush,FSeek,FLength,FWork
};
const AudioHook hooks[]={
 {0xACF29,Device,12,"DirectSoundCreate"},{0xA9E41,DeviceRelease,4,"DS_Release"},
 {0xACC9C,CreateBuffer,16,"DS_CreateSoundBuffer"},{0xACF70,CreateBuffer2,8,"DS_CreateBuffer"},
 {0xACFC7,CreateStream,8,"DS_CreateStream"},{0xAAD6C,Sync,4,"DS_SynchPlayback"},{0xAAEB3,Work,0,"DS_DoWork"},
 {0xAC3BD,BFormat,8,"DSB_SetFormat"},{0xAC3D9,BData,12,"DSB_SetBufferData"},
 {0xABCD0,BRegion,12,"DSB_SetPlayRegion"},{0xAAE14,BLoop,12,"DSB_SetLoopRegion"},
 {0xAAE70,BPosition,8,"DSB_SetPosition"},{0xAADBC,BPlay,16,"DSB_Play"},
 {0xAADE0,BStop,4,"DSB_Stop"},{0xAADF8,BPause,8,"DSB_Pause"},{0xAAE34,BStatus,8,"DSB_GetStatus"},
 {0xAAE50,BCursor,12,"DSB_GetPosition"},{0xAAD84,BVolume,8,"DSB_SetVolume"},
 {0xAADA0,BHeadroom,8,"DSB_SetHeadroom"},{0xABB82,BFrequency,8,"DSB_SetFrequency"},{0xA9E57,BRelease,4,"DSB_Release"},
 {0xAC3F9,SFormat,8,"DSS_SetFormat"},{0xAAE8C,SVolume,8,"DSS_SetVolume"},{0xAAE91,SHeadroom,8,"DSS_SetHeadroom"},
 {0xAAE96,SPause,8,"DSS_Pause"},{0xAAE9B,SFlush,16,"DSS_FlushEx"},{0xABCF0,SFrequency,8,"DSS_SetFrequency"},
 {0xAAEDC,CreateFile,12,"XFileCreateMediaObjectAsync"}
};
#pragma pack(push,1)
struct Format {uint16_t tag=0x69,ch=1;uint32_t rate=22050,avg=0;uint16_t align=36,bits=4,extra=2,samples=65;};
struct Packet {uint32_t data,size,completed,status,context,timestamp;};
#pragma pack(pop)
static_assert(sizeof(Format)==20 && sizeof(Packet)==24,"Xbox audio ABI");
struct Chunk {std::vector<int16_t> pcm;double pos=0;Packet packet{};uint64_t fileOffset=0;};
struct Object {
 uint32_t va=0,generation=1,refs=1,kind=0,handle=0,maxPackets=3;
 bool live=true,active=false,armed=false,paused=false,resume=false,loop=false,primed=false,flush=false;
 Format fmt{};uint32_t hz=22050,pool=0,poolSize=0,start=0,len=0,loopStart=0,loopLen=0;
 int32_t volume=0;uint32_t headroom=0,inflight=0;float gain=1;
 std::vector<int16_t> pcm;double pos=0;uint64_t filePos=0;
 std::deque<Chunk> queue;
};
struct Completion {uint32_t va,gen;Packet packet;bool bufferEnd;};
struct Output {AudioOutBuffer desc{};bool queued=false;std::vector<Completion> done;};
GuestServices svc{};std::deque<Object> objects;std::deque<Completion> completed;
Output outputs[4];bool enabled=false,initialized=false,serviceLive=false,failed=false;
uint32_t streamVtbl=0,fileVtbl=0,deviceToken=0,deviceRefs=0;uint64_t plays=0,packets=0,finished=0,mixed=0,refills=0;
uint64_t lifecycleEvents=0,flushes=0,starvations=0,holds=0,rejects=0;
volatile uint64_t guestTick=0;          // last audio hook executed by the game thread
constexpr uint64_t kStallMs=60;
bool guestStalled(){const uint64_t g=guestTick;if(!g)return false;const uint64_t now=armGetSystemTick();return now>g&&now-g>armGetSystemTickFreq()*kStallMs/1000;}
void trace(const char* event,const Object& o){
 if(o.kind!=2)return;
 if(++lifecycleEvents>512)return;
 std::printf("[music-stream] event=%s token=%08X generation=%u channels=%u hz=%u queued=%zu inflight=%u active=%u paused=%u primed=%u flush=%u\n",event,o.va,o.generation,o.fmt.ch,o.hz,o.queue.size(),o.inflight,o.active,o.paused,o.primed,o.flush);
}
uint64_t silentTick=0;size_t cursor=0;
uint32_t read32(uint32_t va){uint32_t v=0;if(va)svc.read(va,&v,4);return v;}
void put(uint32_t va,uint32_t v){if(va)svc.write(va,&v,4);}
Object* find(uint32_t va){for(auto& o:objects)if(o.live&&o.va==va)return &o;return nullptr;}
void gain(Object& o){o.gain=std::pow(10.0f,std::max(-10000.0f,std::min(0.0f,(float)o.volume-o.headroom))/2000.0f);}
void finishPacket(const Packet& p,uint32_t status,uint32_t bytes){put(p.completed,bytes);put(p.status,status);}
void flush(Object& o){
 trace("flush-complete",o);++flushes;
 o.active=o.armed=o.paused=o.resume=o.primed=false;o.pos=0;o.pcm.clear();
 for(auto& q:o.queue)finishPacket(q.packet,0,0);
 // Mixed packets still in output buffers are also released on explicit flush.
 auto retire=[&](auto& list){for(auto it=list.begin();it!=list.end();){
  if(it->va!=o.va){++it;continue;}
  if(it->gen==o.generation&&!it->bufferEnd)finishPacket(it->packet,0,0);
  it=list.erase(it); // Never let a retired completion write a reused status slot.
 }};
 for(auto& b:outputs)retire(b.done);retire(completed);
 ++o.generation;
 o.queue.clear();o.inflight=0;o.flush=false;
}
bool format(Object& o,uint32_t va){
 Format f{};if(!va||!svc.read(va,&f,18))return false;
 if(f.extra>=2&&!svc.read(va+18,&f.samples,2))return false;
 if((f.ch!=1&&f.ch!=2)||f.rate<4000||f.rate>192000)return false;
 flush(o);o.fmt=f;o.hz=f.rate;return true;
}
Object* create(uint32_t kind){
 size_t live=0;for(auto& o:objects)live+=o.live;
 if(live>=256)return nullptr;
 // Recycle host records with a new generation; guest tokens remain distinct.
 Object* o=nullptr;for(auto& old:objects)if(!old.live){uint32_t gen=old.generation+1,va=old.va;old=Object{};old.generation=gen;old.va=va;o=&old;break;}
 if(!o){objects.emplace_back();o=&objects.back();}
 if(!o->va)o->va=svc.allocate(16,16);if(!o->va){o->live=false;return nullptr;}o->kind=kind;
 put(o->va,kind==2?streamVtbl:kind==3?fileVtbl:0);put(o->va+4,0x544A534E);return o;
}
bool decode(Object& o,uint32_t va,uint32_t bytes,std::vector<int16_t>& pcm){
 if(!va||!bytes||bytes>(4u<<20))return false;
 std::vector<uint8_t> raw(bytes);if(!svc.read(va,raw.data(),bytes))return false;
 if(o.fmt.tag==0x69){uint32_t block=o.fmt.ch==2?72:36;if(bytes%block)return false;
  pcm.resize((size_t)(bytes/block)*65*o.fmt.ch);
  if(o.fmt.ch==2)XadpcmDecodeStereo(raw.data(),bytes,pcm.data());else XadpcmDecodeMono(raw.data(),bytes,pcm.data());
 }else if(o.fmt.tag==1&&o.fmt.bits==16){if(bytes%(2*o.fmt.ch))return false;pcm.resize(bytes/2);std::memcpy(pcm.data(),raw.data(),bytes);}
 else return false;return true;
}
void serviceFiles(Object* only=nullptr){for(auto& o:objects){if(!o.live||o.kind!=3||(only&&only!=&o))continue;
 while(!o.queue.empty()){auto q=std::move(o.queue.front());o.queue.pop_front();uint32_t got=0;
  int32_t st=svc.fileRead(o.handle,q.packet.data,q.packet.size,q.fileOffset,&got);
  finishPacket(q.packet,st>=0?0:kFailed,got);++finished;
 }}}
void publish(){
 for(auto& o:objects)if(o.live&&o.flush)flush(o);
 while(!completed.empty()){auto c=completed.front();completed.pop_front();Object* o=find(c.va);
  if(!o||o->generation!=c.gen)continue;
  if(c.bufferEnd){o->armed=false;o->pcm.clear();}else {finishPacket(c.packet,0,c.packet.size);if(o->inflight)--o->inflight;++finished;
   if(o->kind==2&&!o->inflight&&o->primed){++starvations;trace("drained",*o);}}
 }
}
void mix(Output& b){
 auto* dst=(int16_t*)b.desc.buffer;std::fill(dst,dst+2048,0);b.done.clear();
 float accum[2048]{}; // bounded stack scratch; no allocation in the mixer
 const bool stalled=guestStalled();bool held=false;
 for(auto& o:objects){if(!o.live||o.kind==3||!o.active||o.paused)continue;
  double step=(double)o.hz/48000.0;if(step<=0)continue;
  const auto channels=o.fmt.ch;const float volume=o.gain;
  const bool streaming=o.kind==2,looping=o.kind==1&&o.loop;
  const size_t fixedFrames=o.pcm.size()/channels;
  size_t lb=0,lf=0;
  if(looping){lb=o.loopStart/36*65;lf=o.loopLen/36*65;if(lb>=fixedFrames)lb=0;if(!lf||lb+lf>fixedFrames)lf=fixedFrames-lb;}
  for(size_t i=0;i<1024;++i){
   std::vector<int16_t>* p=nullptr;double* position=nullptr;
   if(streaming){if(o.queue.empty())break;p=&o.queue.front().pcm;position=&o.queue.front().pos;}
   else{p=&o.pcm;position=&o.pos;}
   size_t frames=streaming?p->size()/channels:fixedFrames;
   if(!frames){o.active=false;break;}
   if(*position>=frames){
    if(streaming){
     // Hold the final packet while the game thread is blocked: no false starvation.
     if(stalled&&o.queue.size()==1){held=true;break;}
     b.done.push_back({o.va,o.generation,o.queue.front().packet,false});o.queue.pop_front();--i;continue;}
    o.active=false;b.done.push_back({o.va,o.generation,{},true});break;
   }
   size_t a=(size_t)*position,n=std::min(a+1,frames-1);float frac=(float)(*position-a);
   float l=(*p)[a*channels]+frac*((*p)[n*channels]-(*p)[a*channels]);
   float r=channels==2?(*p)[a*2+1]+frac*((*p)[n*2+1]-(*p)[a*2+1]):l;
   accum[i*2]+=l*volume;accum[i*2+1]+=r*volume;*position+=step;
   if(looping){
    if(*position>=lb+lf)*position=lb+std::fmod(*position-lb,lf);
   }
  }
 }
 if(held)++holds;
 for(size_t i=0;i<2048;++i)dst[i]=(int16_t)std::max(-32768.0f,std::min(32767.0f,accum[i]));
 mixed+=1024;
}
#if TJ_AUDIO_THREAD
// Refill every released buffer. Called with audioLock held.
bool refillReleased(AudioOutBuffer* list){
 while(list){AudioOutBuffer* next=list->next;for(auto& b:outputs)if(&b.desc==list){for(auto c:b.done)completed.push_back(c);b.done.clear();mix(b);
   armDCacheFlush(b.desc.buffer,4096);b.desc.next=nullptr;Result rc=audoutAppendAudioOutBuffer(&b.desc);
   if(R_FAILED(rc)){ // output stopped underneath us: restart it once, then retry
    const Result st=audoutStartAudioOut();rc=audoutAppendAudioOutBuffer(&b.desc);
    std::printf("[snd] append failed; restart rc=%08X retry=%08X\n",st,rc);}
   if(R_FAILED(rc)){failed=true;return false;}++refills;break;}list=next;}
 return true;
}
void mixThreadMain(void*){
 unsigned idleWaits=0,recoveries=0;
 while(mixRun){
  if(mixPaused||failed){svcSleepThread(5000000ull);idleWaits=0;continue;}
  AudioOutBuffer* list=nullptr;u32 count=0;
  // Bounded wait so pause/shutdown requests are observed promptly.
  Result rc=audoutWaitPlayFinish(&list,&count,20000000ull);
  if(R_FAILED(rc)||!count||!list){
   // Four queued 21 ms buffers always release within ~90 ms while output runs. A long
   // silence means the system stopped our output (e.g. around a library applet):
   // restart it instead of leaving the game without sound.
   if(++idleWaits==25&&recoveries<64){Guard g;if(mixRun&&!mixPaused){Result r=audoutStartAudioOut();++recoveries;std::printf("[snd] output idle 500 ms; restart rc=%08X (#%u)\n",r,recoveries);}idleWaits=0;}
   continue;}
  idleWaits=0;
  Guard g;
  if(!mixRun)break;
  if(!refillReleased(list))std::printf("[snd] mixer append failed after a restart; audio stopped\n");
 }
 mixLive=false;
}
void startMixThread(){
 // audioLock is statically zero (unlocked); the caller may already hold it.
 mixRun=true;
 // Core 2 is free for applications; the game thread stays on its own core.
 Result rc=threadCreate(&mixThread,mixThreadMain,nullptr,nullptr,0x8000,0x2B,2);
 if(R_FAILED(rc))rc=threadCreate(&mixThread,mixThreadMain,nullptr,nullptr,0x8000,0x2B,-2);
 if(R_FAILED(rc)){mixRun=false;std::printf("[snd] mixer thread unavailable %08X; game-thread pump\n",rc);return;}
 rc=threadStart(&mixThread);
 if(R_FAILED(rc)){threadClose(&mixThread);mixRun=false;std::printf("[snd] mixer thread start failed %08X; game-thread pump\n",rc);return;}
 mixLive=true;
 std::printf("[snd] mixer thread running (core 2)\n");
}
void stopMixThread(){
 if(!mixLive&&!mixRun)return;
 mixRun=false;
 threadWaitForExit(&mixThread);threadClose(&mixThread);mixLive=false;
}
#endif
void startBackend(){
 if(initialized||failed)return;
 initialized=true;
 if(!enabled){silentTick=armGetSystemTick();return;}
 Result rc=audoutInitialize();if(R_FAILED(rc)){std::printf("[snd] audout init failed %08X; timed silent fallback\n",rc);enabled=false;silentTick=armGetSystemTick();return;}
 serviceLive=true;
 if(audoutGetSampleRate()!=48000||audoutGetChannelCount()!=2){std::printf("[snd] unexpected audout format; timed silent fallback\n");enabled=false;audoutExit();serviceLive=false;silentTick=armGetSystemTick();return;}
 for(auto& b:outputs){b.desc.buffer=memalign(4096,4096);if(!b.desc.buffer){failed=true;return;}b.desc.buffer_size=4096;b.desc.data_size=4096;}
 // Prime before start; the original game may spend seconds loading assets.
 for(auto& b:outputs){std::memset(b.desc.buffer,0,4096);rc=audoutAppendAudioOutBuffer(&b.desc);if(R_FAILED(rc)){failed=true;return;}b.queued=true;}
 rc=audoutStartAudioOut();if(R_FAILED(rc)){failed=true;return;}
 std::printf("[snd] audout 48000Hz stereo PCM16; four 1024-frame buffers\n");
#if TJ_AUDIO_THREAD
 startMixThread();
#endif
}
}
const AudioHook* AudioHooks(size_t* count){*count=sizeof(hooks)/sizeof(hooks[0]);return hooks;}
bool AudioInstall(GuestServices services,bool on){
 svc=services;enabled=on;deviceToken=svc.allocate(16,16);uint32_t vt=svc.allocate(68,16);if(!vt||!deviceToken)return false;streamVtbl=vt;fileVtbl=vt+28;
 for(unsigned i=0;i<7;++i)put(vt+i*4,kHookBase|(SAddRef+i));
 for(unsigned i=0;i<10;++i)put(fileVtbl+i*4,kHookBase|(FAddRef+i));
 return true;
}
static bool hostMenuPaused=false,hostMenuStoppedOutput=false;
void AudioHostMenuPause(bool paused){
 Guard g;
#if TJ_AUDIO_THREAD
 mixPaused=paused;
#endif
 if(paused==hostMenuPaused)return;
 if(paused){hostMenuPaused=true;hostMenuStoppedOutput=serviceLive&&R_SUCCEEDED(audoutStopAudioOut());}
 else {silentTick=armGetSystemTick();hostMenuPaused=false;if(hostMenuStoppedOutput){Result rc=audoutStartAudioOut();if(R_FAILED(rc)){failed=true;std::printf("[snd] resume after host menu failed %08X\n",rc);}}hostMenuStoppedOutput=false;}
}
void AudioPump(){
#if TJ_AUDIO_THREAD
 if(mixLive)return;                 // the mixer thread owns refills
 Guard g;
#endif
 if(hostMenuPaused)return;
 if(!initialized||failed)return;
 if(!enabled){uint64_t now=armGetSystemTick(),freq=armGetSystemTickFreq();uint64_t period=freq*1024/48000;
  unsigned budget=4;while(period&&now-silentTick>=period&&budget--){silentTick+=period;auto& b=outputs[cursor++%4];
   for(auto c:b.done)completed.push_back(c);b.done.clear();
   if(!b.desc.buffer){b.desc.buffer=memalign(4096,4096);if(!b.desc.buffer){failed=true;return;}}
   mix(b);
  }if(period&&now-silentTick>period*4)silentTick=now;return;
 }
 // Drain the release list without waiting. Never write guest packet fields here.
 for(unsigned poll=0;poll<4;++poll){AudioOutBuffer* list=nullptr;u32 count=0;Result rc=audoutGetReleasedAudioOutBuffer(&list,&count);
  if(R_FAILED(rc)){failed=true;std::printf("[snd] release failed %08X\n",rc);return;}if(!count||!list)break;
  while(list){AudioOutBuffer* next=list->next;for(auto& b:outputs)if(&b.desc==list){for(auto c:b.done)completed.push_back(c);b.done.clear();mix(b);
    armDCacheFlush(b.desc.buffer,4096);b.desc.next=nullptr;rc=audoutAppendAudioOutBuffer(&b.desc);if(R_FAILED(rc)){failed=true;return;}++refills;break;}list=next;}
 }
}
bool AudioDispatch(uint32_t id,const uint32_t* a,uint32_t* eax,uint32_t* bytes){
 guestTick=armGetSystemTick();
 *eax=0;*bytes=0;bool known=false;for(auto h:hooks)if(h.id==id){*bytes=h.argBytes;known=true;break;}
 if(id>=SAddRef&&id<=SFlushV){static const uint32_t sizes[]={4,4,8,8,12,4,4};*bytes=sizes[id-SAddRef];known=true;}
 if(id>=FAddRef&&id<=FWork){static const uint32_t sizes[]={4,4,8,8,12,4,4,16,8,4};*bytes=sizes[id-FAddRef];known=true;}
 if(!known)return false;
#if TJ_AUDIO_THREAD
 if(!mixLive)AudioPump();
 Guard g;
#else
 AudioPump();
#endif
 Object* o=find(a[0]);
 switch(id){
 case Device:startBackend();++deviceRefs;put(a[1],deviceToken);break;
 case DeviceRelease:if(deviceRefs)--deviceRefs;*eax=deviceRefs;break; // Child objects retain their own lifetimes.
 case CreateBuffer:case CreateBuffer2:{Object* b=create(1);put(id==CreateBuffer?a[2]:a[1],b?b->va:0);if(!b)*eax=kFailed;break;}
 case CreateStream:{Object* s=create(2);if(s){s->maxPackets=std::max(1u,std::min(64u,read32(a[0]+4)));auto f=read32(a[0]+8);if(f&&!format(*s,f)){s->live=false;s=nullptr;}if(s)trace("create",*s);}put(a[1],s?s->va:0);if(!s)*eax=kFailed;break;}
 case CreateFile:{Object* f=create(3);if(f){f->handle=a[0];f->maxPackets=std::max(1u,std::min(64u,a[1]));}put(a[2],f?f->va:0);if(!f)*eax=kFailed;break;}
 case Work:publish();serviceFiles();break;
 case FWork:publish();serviceFiles(o);break;
 case Sync:for(auto& x:objects)if(x.live&&(x.armed||x.resume)){x.active=true;x.armed=false;x.paused=false;x.resume=false;}break;
 case BFormat:case SFormat:if(o&&!format(*o,a[1]))*eax=kFailed;break;
 case BData:if(o){o->pool=a[1];o->poolSize=a[2];}break;
 case BRegion:if(o){o->start=a[1];o->len=a[2];}break;
 case BLoop:if(o){o->loopStart=a[1];o->loopLen=a[2];}break;
 case BPosition:if(o)o->pos=0;break;
 case BPlay:if(o){flush(*o);o->loop=(a[3]&1)!=0;if((uint64_t)o->start+o->len<=o->poolSize&&decode(*o,o->pool+o->start,o->len,o->pcm)){o->armed=(a[3]&4)!=0;o->active=!o->armed;++plays;}else *eax=kFailed;}break;
 case BStop:if(o)flush(*o);break;
 case BPause:case SPause:if(o){if(a[1]==1)o->paused=true;else if(a[1]==2)o->resume=true;else o->paused=false;trace(o->paused?"pause":"resume-request",*o);}break;
 case BStatus:put(a[1],o?(o->paused?2:(o->active||o->armed||!o->pcm.empty()?1:0)):0);break;
 case BCursor:put(a[1],o?(uint32_t)o->pos/65*36:0);put(a[2],o?(uint32_t)o->pos/65*36:0);break;
 case BVolume:case SVolume:if(o){o->volume=(int32_t)a[1];gain(*o);}break;
 case BHeadroom:case SHeadroom:if(o){o->headroom=std::min(10000u,a[1]);gain(*o);}break;
 case BFrequency:case SFrequency:if(o)o->hz=std::max(100u,std::min(192000u,a[1]));break;
 case SFlush:case SFlushV:if(o){o->flush=true;trace("flush-request",*o);}break;
 case BRelease:case SRelease:case FRelease:if(o){if(o->refs>1){*eax=--o->refs;break;}trace("release",*o);flush(*o);o->live=false;}break;
 case SAddRef:case FAddRef:if(o)*eax=++o->refs;break;
 case SInfo:case FInfo:if(a[1]){uint8_t info[16]{};svc.write(a[1],info,16);}break;
 case SStatus:{uint32_t st=0;
  if(o){if(o->inflight<o->maxPackets&&o->queue.size()<o->maxPackets)st|=1;          // DSSTREAMSTATUS_READY
   if(o->paused)st|=0x20000;else if(o->inflight&&o->active)st|=0x10000;             // PAUSED / PLAYING
   if(o->primed&&!o->inflight&&!o->flush)st|=0x40000;}                               // STARVED
  put(a[1],st);break;}
 case FStatus:put(a[1],2);break;
 case SProcess:case FProcess:{uint32_t pv=id==SProcess?a[1]:a[2];Packet p{};if(!o||!pv||!svc.read(pv,&p,sizeof(p))){*eax=kFailed;break;}
  if(o->inflight>=o->maxPackets||o->queue.size()>=o->maxPackets){finishPacket(p,kFailed,0);++rejects;break;}
  Chunk q;q.packet=p;put(p.status,kPending);put(p.completed,0);
  if(id==SProcess){if(!decode(*o,p.data,p.size,q.pcm)){finishPacket(p,kFailed,0);*eax=kFailed;break;}const bool start=!o->primed;o->primed=true;o->active=true;++o->inflight;++packets;if(start)trace("start",*o);else if((packets%1024)==0)trace("refill",*o);}
  else {q.fileOffset=o->filePos;o->filePos+=p.size;}
  o->queue.push_back(std::move(q));break;}
 case FFlush:if(o)flush(*o);break;
 case FSeek:if(o){o->filePos=(uint32_t)a[1];put(a[3],(uint32_t)o->filePos);}break;
 case FLength:put(a[1],0);break;
 default:break; // discontinuity does not stop already queued audio
 }
 return true;
}
void AudioShutdown(){
#if TJ_AUDIO_THREAD
 stopMixThread();
#endif
 if(serviceLive){audoutStopAudioOut();audoutExit();serviceLive=false;}
 for(auto& b:outputs){std::free(b.desc.buffer);b.desc.buffer=nullptr;b.done.clear();}
 objects.clear();completed.clear();initialized=false;failed=false;enabled=false;hostMenuPaused=hostMenuStoppedOutput=false;deviceRefs=0;cursor=0;
}
void AudioCheckpoint(uint64_t matchEpoch,uint64_t healthResets,int scene){
 Guard g;
 static uint64_t priorMatch=~0ull,priorResets=~0ull;static int priorScene=-999;
 if(priorMatch==matchEpoch&&priorResets==healthResets&&priorScene==scene)return;
 priorMatch=matchEpoch;priorResets=healthResets;priorScene=scene;
 size_t live=0,streams=0,queued=0,attached=0,stereo=0,stereoQueued=0,stereoAttached=0;
 for(const auto&o:objects)if(o.live){++live;if(o.kind==2){++streams;queued+=o.queue.size();attached+=o.inflight;if(o.fmt.ch==2){++stereo;stereoQueued+=o.queue.size();stereoAttached+=o.inflight;}}}
 size_t audible=0;for(const auto&o:objects)if(o.live&&o.kind!=3&&o.gain>0.001f)++audible;
 std::printf("[music-lifecycle] matchEpoch=%llu healthResetSerial=%llu scene=%d liveObjects=%zu streams=%zu queued=%zu inflight=%zu stereoStreams=%zu stereoQueued=%zu stereoInflight=%zu backendFailed=%u plays=%llu packets=%llu drained=%llu holds=%llu rejected=%llu audibleVoices=%zu\n",(unsigned long long)matchEpoch,(unsigned long long)healthResets,scene,live,streams,queued,attached,stereo,stereoQueued,stereoAttached,failed,(unsigned long long)plays,(unsigned long long)packets,(unsigned long long)starvations,(unsigned long long)holds,(unsigned long long)rejects,audible);
}
void AudioPrintStats(){Guard g;std::printf("[snd] plays=%llu packets=%llu completed=%llu mixed=%llu refills=%llu failed=%d lifecycle=%llu flushes=%llu drained=%llu holds=%llu rejected=%llu\n",(unsigned long long)plays,(unsigned long long)packets,(unsigned long long)finished,(unsigned long long)mixed,(unsigned long long)refills,failed,(unsigned long long)lifecycleEvents,(unsigned long long)flushes,(unsigned long long)starvations,(unsigned long long)holds,(unsigned long long)rejects);}
}
