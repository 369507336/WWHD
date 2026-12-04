// (hd-textures, local test branch) HD 2D art: replacement images for the game's 2D textures (layouts, fonts), read
// from sdmc:/switch/wwhd/hd2d/<key>.png or .dds and uploaded in place of the guest texture, at their own size and mips.
// The key is the runtime's own level-0 content hash (surfaces.cpp fnv() over the level's guest bytes, surfSize long),
// printed as 16 lower-case hex digits; the offline tools compute it from the game files (upscale\HASH.md, outside this
// repository). A pack holds the texture's own channels (before its component selectors) at any size.
// Off by default; the menu offers it only when the folder holds replacements (gfxsw::hd2d_pack_files).
#pragma once
#include <deko3d.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace gfxdk::hd2d {

struct Level {
    size_t offset = 0, bytes = 0, rowBytes = 0;  // in Image::data; bytes per row of texels or 4x4 blocks
    uint32_t w = 0, h = 0, rows = 0;              // texels; rows of texels or blocks
};
// a decoded replacement: every level ready to copy (an uncompressed PNG gets its mips made by a 2x2 box filter)
struct Image {
    DkImageFormat unorm = DkImageFormat_None, srgb = DkImageFormat_None;  // srgb: None when the format has no sRGB twin
    bool compressed = false;
    uint32_t w = 0, h = 0;
    std::vector<Level> levels;
    std::vector<uint8_t> data;
};

enum class Look { None, Pending, Ready };

bool on();             // the option is on and the folder holds replacements
uint32_t epoch();      // changes when the option changes (textures are checked again)
// key in the pack: Ready (out set), Pending (loading on the loader thread: ask again later), None (no replacement, or
// it failed to load). Render thread.
Look lookup(uint64_t key, std::shared_ptr<const Image>& out);
bool settled(uint64_t key);  // a Pending key has finished loading (or failed)
// the log of hits and misses (each key once, capped); fmt: the guest's GX2 format
void hit(uint64_t key, uint32_t gw, uint32_t gh, uint32_t fmt, const Image& im);
void miss(uint64_t key, uint32_t gw, uint32_t gh, uint32_t fmt, uint32_t mips);

}  // namespace gfxdk::hd2d
