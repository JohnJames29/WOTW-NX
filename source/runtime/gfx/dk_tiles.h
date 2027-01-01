#pragma once
// v0.92: level-0 block height (log2 GOBs) that the copy engine and the texture unit
// agree on, for a 2D image `h` rows high.
//
// deko3d 0.5.0 picks a 2D image's block height from 1.5x its height
// (dkImageLayoutInitialize: 8 rows -> two GOBs) and programs the copy engine with that
// block height for level 0 (ImageInfo::fromImageView adjusts only levels > 0), while
// the GPU texture unit shrinks a block that is taller than the level - the same
// reduction deko3d's own calcLevelOffset applies to every level. Images 6..8 rows high
// were therefore written with 2-GOB blocks and sampled with 1-GOB blocks, so every
// second 16-texel column showed unrelated memory: the 64x8 held-item power bar on
// Switch. Passing this value as DkImageFlags_CustomTileSize makes all three agree;
// for every other height it equals deko3d's own choice.
#include <cstdint>
namespace tj::gfx {
inline uint32_t DekoDefaultTileH(uint32_t h) {          // dkImageLayoutInitialize (pickTileSize)
    const uint32_t gobs = (h + h / 2 + 7) / 8;
    return gobs >= 16 ? 4u : gobs >= 8 ? 3u : gobs >= 4 ? 2u : gobs >= 2 ? 1u : 0u;
}
inline uint32_t ShrinkTileH(uint32_t t, uint32_t h) {  // deko3d adjustTileSize(shift, 8, h)
    while (t && (8u << (t - 1)) >= h) --t;
    return t;
}
inline uint32_t Level0TileH(uint32_t h) { return ShrinkTileH(DekoDefaultTileH(h), h); }
}
