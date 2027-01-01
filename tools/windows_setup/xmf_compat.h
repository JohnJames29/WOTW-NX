#pragma once
#include "patch_core.h"
#include <cstdint>
namespace wotw_setup {
struct XmfInfo {
    std::uint32_t instances, objects, materials, textures;
    std::uint32_t ixmf, oxmf, rxmf, txmf, fxmf;
};
XmfInfo inspect_xmf(const Bytes& bytes);
Bytes convert_retail_arena(const Bytes& bytes, const Bytes& kitchen);
}
