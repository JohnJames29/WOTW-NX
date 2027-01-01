#pragma once
#include <cstdint>
#include <cstddef>
using Result=uint32_t;using u32=uint32_t;
#define R_FAILED(r) ((r)!=0)
#define R_SUCCEEDED(r) ((r)==0)
struct AudioOutBuffer {AudioOutBuffer*next=nullptr;void*buffer=nullptr;uint64_t buffer_size=0,data_size=0;};
extern "C" {
uint64_t armGetSystemTick();uint64_t armGetSystemTickFreq();
void* memalign(size_t,size_t);
Result audoutInitialize();void audoutExit();unsigned audoutGetSampleRate();unsigned audoutGetChannelCount();
Result audoutAppendAudioOutBuffer(AudioOutBuffer*);Result audoutStartAudioOut();Result audoutStopAudioOut();
Result audoutGetReleasedAudioOutBuffer(AudioOutBuffer**,u32*);void armDCacheFlush(void*,size_t);
}
