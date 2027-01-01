#pragma once
#include <algorithm>
#include <cstdint>
namespace tj::platform {
enum class BootStep : unsigned {Cover,Profiles,Executable,Validated,Memory,Image,Kernel,Execution,GuestRuntime,GuestFrame};
struct BootProgress {
    unsigned completed=0;
    bool Complete(BootStep step){const unsigned n=std::min(9u,(unsigned)step);if(n<=completed)return false;completed=n;return true;}
    float Fraction()const{return completed/9.f;}
};
struct IntroHandoff {
    bool active=false;uint64_t baseline=0;
    void Begin(uint64_t draws){active=true;baseline=draws;}
    void Rebase(uint64_t draws){if(active)baseline=draws;}
    bool Cover(uint64_t draws){if(draws!=baseline)active=false;return active;}
    void End(){active=false;}
};
}
