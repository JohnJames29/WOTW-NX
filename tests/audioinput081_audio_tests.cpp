// Compile the complete production bridge, with only Horizon and guest services
// replaced by deterministic boundaries. No original assets are embedded.
#ifndef WOTW_AUDIO_TEST_SOURCE
#define WOTW_AUDIO_TEST_SOURCE "../source/runtime/snd/switch_audio.cpp"
#endif
#include WOTW_AUDIO_TEST_SOURCE
#include <cassert>
#include <array>
namespace {
std::vector<uint8_t> ram(16u<<20);uint32_t bump=0x100000;
std::deque<AudioOutBuffer*> device;unsigned budget=0,starts=0,stops=0;
uint64_t ticks=0,pcmBlocks=0,nonzeroBlocks=0;
bool rd(uint32_t p,void*d,size_t n){if(p>ram.size()||n>ram.size()-p)return false;std::memcpy(d,ram.data()+p,n);return true;}
bool wr(uint32_t p,const void*d,size_t n){if(p>ram.size()||n>ram.size()-p)return false;std::memcpy(ram.data()+p,d,n);return true;}
uint32_t alloc(uint32_t n,uint32_t a){bump=(bump+a-1)&~(a-1);auto p=bump;bump+=n;assert(bump<ram.size());return p;}
int32_t file(uint32_t,uint32_t p,uint32_t n,uint64_t off,uint32_t* got){for(uint32_t i=0;i<n;++i)ram[p+i]=uint8_t(i+off);*got=n;return 0;}
void p32(uint32_t p,uint32_t v){assert(wr(p,&v,4));}uint32_t g32(uint32_t p){uint32_t v=0;if(!rd(p,&v,4))std::abort();return v;}
uint32_t api(uint32_t id,std::initializer_list<uint32_t> v={}){uint32_t a[8]{},eax=0,bytes=0;std::copy(v.begin(),v.end(),a);assert(tj::snd::AudioDispatch(id,a,&eax,&bytes));return eax;}
}
extern "C" {
void* memalign(size_t,size_t n){return std::malloc(n);} // DMA alignment is a Horizon boundary here.
uint64_t armGetSystemTick(){return ticks;}uint64_t armGetSystemTickFreq(){return 48000;}
Result audoutInitialize(){return 0;}void audoutExit(){device.clear();}
unsigned audoutGetSampleRate(){return 48000;}unsigned audoutGetChannelCount(){return 2;}
Result audoutStartAudioOut(){++starts;return 0;}Result audoutStopAudioOut(){++stops;return 0;}
void armDCacheFlush(void*,size_t){}
Result audoutAppendAudioOutBuffer(AudioOutBuffer*b){
 assert(std::find(device.begin(),device.end(),b)==device.end());device.push_back(b);
 ++pcmBlocks;const auto*p=(const int16_t*)b->buffer;bool audible=false;for(unsigned i=0;i<2048;++i)audible|=p[i]!=0;nonzeroBlocks+=audible;return 0;
}
Result audoutGetReleasedAudioOutBuffer(AudioOutBuffer**p,u32*n){*p=nullptr;*n=0;if(budget&&!device.empty()){--budget;*p=device.front();device.pop_front();(*p)->next=nullptr;*n=1;}return 0;}
}
int main(int argc,char**){
 using namespace tj::snd;
 assert(AudioInstall({rd,wr,alloc,file},true));assert(!api(128,{0,0x10000,0}));
 Format f;f.tag=1;f.ch=2;f.rate=48000;f.align=4;f.bits=16;f.extra=0;
 wr(0x10100,&f,sizeof f);uint32_t desc[]={0,3,0x10100,0,0};wr(0x10200,desc,sizeof desc);
 assert(!api(132,{0x10200,0x10004}));const auto token=g32(0x10004);auto* obj=find(token);assert(obj);
 // Use the same representative cadence as the owned-XADPCM replay: 64 stereo
 // blocks decode to 4,160 frames. Actual guest packet sizes can vary by track.
 // Smaller artificial packets can legitimately underrun a
 // four-buffer output pipeline before their completion is returned.
 std::array<int16_t,8320> pcm;for(unsigned i=0;i<pcm.size();++i)pcm[i]=int16_t(1000+i%1000);wr(0x20000,pcm.data(),sizeof pcm);
 auto submit=[&](unsigned i){Packet p{0x20000,sizeof pcm,0x11000+i*8,0x11004+i*8,0,0};wr(0x12000+i*24,&p,sizeof p);assert(!api(164,{token,0x12000+i*24,0}));assert(g32(p.status)==kPending);};
 auto tick=[&](){budget=1;ticks+=1024;AudioPump();assert(!api(134));};
 if(argc>1){
  submit(0);assert(!api(153,{token,0,0,1}));assert(!api(134));api(163,{token,0x10008});auto status=g32(0x10008);
  submit(0);api(129,{g32(0x10000)});bool alive=obj->active&&obj->inflight;
  std::printf("{\"probe\":true,\"status_after_completed_flush\":%u,\"temporary_device_release_keeps_child\":%s}\n",status,alive?"true":"false");AudioShutdown();return 0;
 }
 unsigned resets=0;
 for(unsigned match=0;match<24;++match)for(unsigned round=0;round<5;++round){
  assert(!api(153,{token,0,0,1}));assert(!api(134));assert(!obj->primed&&!obj->inflight&&obj->queue.empty());
  assert(!api(163,{token,0x10008}));assert((g32(0x10008)&0x40000)==0&&(g32(0x10008)&1)); // no false EOF (STARVED) on re-arm; v0.91: READY for packets
  for(unsigned i=0;i<3;++i)submit(i);
  for(unsigned frame=0;frame<24;++frame){
   tick();for(unsigned i=0;i<3;++i)if(g32(0x11004+i*8)!=kPending)submit(i);
  }
  auto queued=obj->queue.size();auto position=obj->queue.empty()?0:obj->queue.front().pos;
  assert(!api(152,{token,1}));for(unsigned i=0;i<3;++i)tick();
  assert(obj->paused&&obj->queue.size()==queued&&(obj->queue.empty()||obj->queue.front().pos==position));
  assert(!api(152,{token,2}));assert(!api(133,{0}));assert(!obj->paused);
  AudioHostMenuPause(true);auto before=pcmBlocks;for(unsigned i=0;i<3;++i)tick();assert(pcmBlocks==before);AudioHostMenuPause(false);
  // Releasing a temporary DirectSound interface must not silence child voices.
  assert(!api(128,{0,0x1000c,0}));api(129,{g32(0x1000c)});assert(obj->active&&obj->inflight);
  // A flushed output completion may not later write into a reused packet slot.
  assert(!api(153,{token,0,0,1}));assert(!api(134));p32(0x11004,0x12345678);
  for(unsigned i=0;i<6;++i)tick();assert(g32(0x11004)==0x12345678);++resets;
 }
 // 256 seconds of continuously replenished output; no per-frame playback
 // restart. The guest producer is modeled, not a complete original song loop.
 for(unsigned i=0;i<3;++i)submit(i);
 auto audibleBefore=nonzeroBlocks;
 for(unsigned block=0;block<12000;++block){tick();for(unsigned i=0;i<3;++i)if(g32(0x11004+i*8)!=kPending)submit(i);}
 assert(nonzeroBlocks-audibleBefore>=11996&&obj->inflight<=3&&obj->queue.size()<=3);
 // Release/recreate across stage/menu changes must reuse bounded host records.
 for(unsigned i=0;i<300;++i){assert(!api(161,{token}));assert(!api(132,{0x10200,0x10004}));assert(g32(0x10004)==token);}
 assert(objects.size()==1&&device.size()==4&&nonzeroBlocks>1000);
 assert(!api(161,{token}));AudioShutdown();assert(objects.empty()&&completed.empty()&&device.empty());
 assert(AudioInstall({rd,wr,alloc,file},true));assert(!api(128,{0,0x10000,0}));AudioShutdown();
 std::printf("{\"passed\":true,\"modeled_matches\":24,\"round_reset_cycles\":%u,\"long_stream_output_blocks\":12000,\"long_stream_seconds\":256,\"stream_recreations\":300,\"nonzero_output_blocks\":%llu,\"false_eof_after_flush\":false,\"stale_completion_writes\":false,\"device_release_preserves_streams\":true,\"physical_audio_verified\":false}\n",resets,(unsigned long long)nonzeroBlocks);
}
