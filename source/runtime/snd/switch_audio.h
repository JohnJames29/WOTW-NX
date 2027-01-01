#pragma once
#include <cstddef>
#include <cstdint>
namespace tj::snd {
struct GuestServices {
    bool (*read)(uint32_t,void*,size_t);
    bool (*write)(uint32_t,const void*,size_t);
    uint32_t (*allocate)(uint32_t,uint32_t);
    int32_t (*fileRead)(uint32_t,uint32_t,uint32_t,uint64_t,uint32_t*);
};
struct AudioHook { uint32_t va, id, argBytes; const char* name; };
const AudioHook* AudioHooks(size_t* count);
bool AudioInstall(GuestServices services,bool enabled);
bool AudioDispatch(uint32_t id,const uint32_t* args,uint32_t* eax,uint32_t* argBytes);
void AudioPump(); // nonblocking, game-thread-owned; no guest writes here
void AudioHostMenuPause(bool paused); // retain voices, packets and cursor positions
void AudioShutdown();
void AudioPrintStats();
void AudioCheckpoint(uint64_t matchEpoch,uint64_t healthResets,int scene); // health reset serial is not a round count
}
