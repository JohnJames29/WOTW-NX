// Decode FONT.xmf with the same texture decoder shipped in the working NRO.
#include "runtime/assets/xmf_texture.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

static uint32_t word(const std::vector<uint8_t>& data, size_t pos) {
    if (pos + 4 > data.size()) throw std::runtime_error("Short XMF");
    uint32_t value; std::memcpy(&value, data.data() + pos, 4); return value;
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(input)), {});
    if (data.size() < 56 || std::memcmp(data.data(), "XMF1", 4)) return 3;
    const size_t count = word(data, 12), tx = 56 + word(data, 36);
    const size_t ids = tx + word(data, 40), pixels = ids + 4 + count * 8;
    if (std::memcmp(data.data() + tx, "TXMF", 4) || std::memcmp(data.data() + pixels, "FXMF", 4)) return 4;
    std::filesystem::create_directories(argv[2]);
    for (size_t i = 0; i < count; ++i) {
        const size_t entry = tx + 4 + i * 16, hdr = tx + word(data, entry + 4);
        std::string name((const char*)data.data() + entry + 12, 4);
        const uint32_t format = word(data, hdr + 12);
        size_t offset = pixels + word(data, hdr + 4);
        int w = 1 << ((format >> 20) & 15), h = 1 << ((format >> 24) & 15);
        const int fmt = (format >> 8) & 255, mips = (format >> 16) & 15;
        for (int mip = 0; mip < mips; ++mip) {
            std::vector<uint32_t> rgba((size_t)w * h);
            if (offset >= data.size() || !tj::assets::DecodeXboxTextureInto(fmt, data.data() + offset, data.size() - offset, nullptr, w, h, rgba.data())) return 5;
            const auto path = std::filesystem::path(argv[2]) / (name + "_" + std::to_string(mip) + ".rgba");
            std::ofstream output(path, std::ios::binary);
            output.write((const char*)&w, 4); output.write((const char*)&h, 4);
            for (uint32_t p : rgba) {
                const uint8_t c[] = {(uint8_t)(p >> 16), (uint8_t)(p >> 8), (uint8_t)p, (uint8_t)(p >> 24)};
                output.write((const char*)c, 4);
            }
            if (!output) return 6;
            std::printf("%s mip%d %dx%d format=%02X offset=%zx\n", name.c_str(), mip, w, h, fmt, offset);
            offset += (size_t)((w + 3) / 4) * ((h + 3) / 4) * (fmt == 0x0c ? 8 : 16);
            w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1;
        }
    }
}
