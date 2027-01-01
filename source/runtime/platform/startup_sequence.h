#pragma once
#include <cstddef>
#include <cstdint>
#include "../assets/xmf_texture.h"

namespace tj::platform {
// No renderer, filesystem, input or global state: identical decoder in PC tests
// and the Switch startup player. Stored frames are lossless deltas of the HTML.
class StartupSequence {
public:
    bool Open(const uint8_t* data, size_t bytes);
    bool Advance(uint32_t elapsedMs, bool* changed);
    const assets::DecodedTexture& Image() const { return image_; }
    uint32_t DurationMs() const { return duration_; }
    uint32_t FramesDecoded() const { return decoded_; }
    const char* Error() const { return error_; }
private:
    bool Fail(const char* reason) { error_=reason; return false; }
    bool Frame(const uint8_t* record);
    const uint8_t* data_=nullptr;
    size_t bytes_=0, next_=24;
    uint32_t count_=0, decoded_=0, duration_=0;
    assets::DecodedTexture image_;
    const char* error_="not opened";
};
}
