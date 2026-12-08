// (hd-textures, local test branch) HD 2D art: replacement images for the game's 2D textures (layouts, fonts), read
// from sdmc:/switch/wwhd/hd2d/2x/ or hd2d/4x/ (<key>.dds or .png) and uploaded in place of the guest texture, at their
// own size and mips. The key is the runtime's own level-0 content hash (surfaces.cpp fnv() over the level's guest bytes,
// surfSize long), printed as 16 lower-case hex digits; the offline tools compute it from the game files
// (upscale\HASH.md, outside this repository). A pack holds the texture's own channels (before its component selectors).
// Off by default; the menu offers 2x and 4x only when their folder holds replacements (gfxsw::hd2d_pack_files).
// (v0.5.0 trial) A pack's "3d" subfolder (hd2d/2x/3d, hd2d/4x/3d) holds 3D world textures by the same key, each with
// its own full mip chain: "HD world textures (trial)", a choice of its own (off by default, 2x or 4x; settings key
// switchHd2d3d, debug command hd2d3d 0|2|4 live), apart from the 2D art's.
// Memory: replacements shown count against a budget (WWHD_HD2D_BUDGET_MB, [dev], default 1024) and need the heap's
// spare memory; one that does not fit keeps the original texture, and the log says so ("[hd2d] no room").
#pragma once
#include <deko3d.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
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
    int scale = 0;  // the pack it came from (2 or 4)
    uint32_t w = 0, h = 0;
    std::vector<Level> levels;
    std::vector<uint8_t> data;
};

enum class Look { None, Pending, Ready };

int mode();            // 0 off, 2 or 4: the 2D art's pack
int mode3d();          // 0 off, 2 or 4: the world textures' pack (its 3d subfolder)
bool on();             // either is on
uint32_t epoch();      // changes when the option changes (textures are checked again)
// key in the pack: Ready (out set), Pending (loading on the loader thread: ask again later), None (no replacement, or
// it failed to load). Render thread.
Look lookup(uint64_t key, std::shared_ptr<const Image>& out);
bool settled(uint64_t key);  // a Pending key has finished loading (or failed)
// (v0.5.0 trial) the pack this key's replacement comes from with today's choices: 0 none, 2 or 4 (a world texture from
// the world textures' pack, any other from the 2D art's). A replacement shown from another pack is looked up again.
// No lock.
int pack_for(uint64_t key);
// GPU memory: room() before a replacement's image is made (bytes: its size); false logs the fallback and the key is
// not tried again until the option changes. shown/dropped keep the total of the replacements' images.
bool room(uint64_t key, size_t bytes, uint32_t gw, uint32_t gh);
void refuse(uint64_t key, uint32_t gw, uint32_t gh, size_t bytes, const char* why);  // the same fallback, for another reason
void shown(size_t bytes);
void dropped(size_t bytes);
bool active();         // on, or a replacement still shown
// (quit to the loader) the loader thread ends: it is told to stop, finishes the file it is reading, and is waited for
// up to timeout_ms. true: no loader thread left (or none was started). From then on lookup() returns None.
// Why: kaiHEN's loader parks a thread a program leaves behind, inside the process the next program runs in; this one
// waited on a condition variable in the old program's memory (the crash on the debug restart, 5 Dec 2026)
bool stop(int timeout_ms);
std::string status();  // one line: mode, replacements shown and their memory, peak, fallbacks, loader cache
// the log of hits and misses (each key once, capped; textures with mips apart, their own cap); fmt: the guest's GX2
// format
void hit(uint64_t key, uint32_t gw, uint32_t gh, uint32_t fmt, const Image& im);
void miss(uint64_t key, uint32_t gw, uint32_t gh, uint32_t fmt, uint32_t mips);
// (v0.5.0) a lookup not made: the surface remembers that these level-0 bytes have no replacement in this epoch
// (surfaces.cpp, Surface::hdNone); counted for the status line ("known misses skipped")
void skipped();
// (8 Dec 2026, the world tour crash) the replacement-image guards in surfaces.cpp and draw.cpp: a texture being
// uploaded is not evicted by its own new image's allocation; a replaced texture is put back to the original before
// the GPU writes it (a render target or copy destination at its address, size and format); a draw does not keep the
// view of an image its upload just replaced. On by default; debug "hd2dguard 0" puts back the old behaviour, for the
// reproduction's A/B only (not saved)
bool guard();
void set_guard(bool on);

}  // namespace gfxdk::hd2d
