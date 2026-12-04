// (hd-textures, local test branch) HD 2D art: the pack folder, the loader thread and the hit/miss log (hd2d.h).
// surfaces.cpp upload_surface asks lookup() with each 2D texture's level-0 key and uploads a Ready image instead.
#include "hd2d.h"

#include <dirent.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "gfx/switch_renderer.h"
#include "runtime.h"

// a private copy of stb_image (PNG only, static functions): mods/guest_png.cpp's copy caps images at 2048 pixels
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#include "../../../third_party/stb/stb_image.h"

namespace gfxdk::hd2d {
namespace {

const char* const kDir = "sdmc:/switch/wwhd/hd2d";
constexpr size_t kCacheBytes = size_t(96) << 20;  // decoded images kept in CPU memory (re-uploads after eviction)
constexpr int kLogHits = 300, kLogMisses = 400;

std::atomic<bool> g_on{false};
std::atomic<uint32_t> g_epoch{1};

struct Pack {
    std::once_flag scanned;
    std::unordered_map<uint64_t, bool> files;  // key -> .dds (else .png)
} g_pack;

void scan() {
    std::call_once(g_pack.scanned, [] {
        DIR* d = opendir(kDir);
        if (!d) {
            LOG("[hd2d] no pack folder (%s): HD 2D art unavailable", kDir);
            return;
        }
        size_t png = 0, dds = 0, other = 0;
        while (dirent* e = readdir(d)) {
            const char* n = e->d_name;
            const size_t len = strlen(n);
            uint64_t key = 0;
            bool ok = len == 20 && n[16] == '.';
            for (size_t i = 0; ok && i < 16; i++) {
                const char c = n[i];
                const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                if (v < 0) ok = false;
                key = key << 4 | uint64_t(v < 0 ? 0 : v);
            }
            const bool isDds = ok && strcmp(n + 16, ".dds") == 0, isPng = ok && strcmp(n + 16, ".png") == 0;
            if (!isDds && !isPng) {
                other++;
                continue;
            }
            auto it = g_pack.files.find(key);
            if (it == g_pack.files.end() || isDds) g_pack.files[key] = isDds;  // (both: the DDS)
            (isDds ? dds : png)++;
        }
        closedir(d);
        LOG("[hd2d] pack %s: %zu replacements (%zu PNG, %zu DDS; %zu other files ignored)", kDir, g_pack.files.size(), png,
            dds, other);
    });
}

// ---------------------------------------------------------------- decoding
bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) {
        fclose(f);
        return false;
    }
    out.resize(size_t(n));
    const bool ok = fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

bool decode_png(const std::vector<uint8_t>& file, Image& im, std::string& why) {
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load_from_memory(file.data(), int(file.size()), &w, &h, &n, 4);
    if (!px) {
        why = stbi_failure_reason() ? stbi_failure_reason() : "PNG";
        return false;
    }
    im.unorm = DkImageFormat_RGBA8_Unorm;
    im.srgb = DkImageFormat_RGBA8_Unorm_sRGB;
    im.compressed = false;
    im.w = uint32_t(w);
    im.h = uint32_t(h);
    // the whole chain: level 0, then each half (2x2 box; an odd edge repeats its last texel)
    size_t total = 0;
    for (uint32_t lw = im.w, lh = im.h;; lw = std::max(lw / 2, 1u), lh = std::max(lh / 2, 1u)) {
        total += size_t(lw) * lh * 4;
        if (lw == 1 && lh == 1) break;
    }
    im.data.resize(total);
    memcpy(im.data.data(), px, size_t(w) * h * 4);
    stbi_image_free(px);
    size_t off = 0;
    uint32_t lw = im.w, lh = im.h;
    for (;;) {
        Level L;
        L.offset = off;
        L.w = lw;
        L.h = lh;
        L.rows = lh;
        L.rowBytes = size_t(lw) * 4;
        L.bytes = L.rowBytes * lh;
        im.levels.push_back(L);
        off += L.bytes;
        if (lw == 1 && lh == 1) break;
        const uint32_t nw = std::max(lw / 2, 1u), nh = std::max(lh / 2, 1u);
        const uint8_t* s = im.data.data() + L.offset;
        uint8_t* d = im.data.data() + off;
        for (uint32_t y = 0; y < nh; y++)
            for (uint32_t x = 0; x < nw; x++) {
                const uint32_t x0 = std::min(2 * x, lw - 1), x1 = std::min(2 * x + 1, lw - 1);
                const uint32_t y0 = std::min(2 * y, lh - 1), y1 = std::min(2 * y + 1, lh - 1);
                for (int c = 0; c < 4; c++)
                    d[(size_t(y) * nw + x) * 4 + c] =
                        uint8_t((s[(size_t(y0) * lw + x0) * 4 + c] + s[(size_t(y0) * lw + x1) * 4 + c] +
                                 s[(size_t(y1) * lw + x0) * 4 + c] + s[(size_t(y1) * lw + x1) * 4 + c] + 2) / 4);
            }
        lw = nw;
        lh = nh;
    }
    return true;
}

uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// DDS: DX10 (RGBA8, BC1-BC5, BC7) or the legacy DXT1/DXT3/DXT5/ATI1/ATI2/BC4U/BC5U and 32-bit RGBA; its own mips
bool decode_dds(const std::vector<uint8_t>& f, Image& im, std::string& why) {
    if (f.size() < 128 || memcmp(f.data(), "DDS ", 4) != 0) {
        why = "not a DDS";
        return false;
    }
    const uint8_t* h = f.data() + 4;
    const uint32_t height = rd32(h + 8), width = rd32(h + 12), mipCount = std::max(rd32(h + 24), 1u);
    const uint32_t pfFlags = rd32(h + 76), fourcc = rd32(h + 80), bits = rd32(h + 84), rmask = rd32(h + 88);
    size_t off = 128;
    uint32_t blockBytes = 0;  // 0: RGBA8
    auto cc = [](const char* s) { return uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24; };
    im.srgb = DkImageFormat_None;
    if ((pfFlags & 0x4) && fourcc == cc("DX10")) {
        if (f.size() < 148) {
            why = "short DX10 header";
            return false;
        }
        const uint32_t dxgi = rd32(f.data() + 128);
        off = 148;
        switch (dxgi) {
        case 28: case 29: im.unorm = DkImageFormat_RGBA8_Unorm; im.srgb = DkImageFormat_RGBA8_Unorm_sRGB; break;
        case 71: case 72: im.unorm = DkImageFormat_RGBA_BC1; im.srgb = DkImageFormat_RGBA_BC1_sRGB; blockBytes = 8; break;
        case 74: case 75: im.unorm = DkImageFormat_RGBA_BC2; im.srgb = DkImageFormat_RGBA_BC2_sRGB; blockBytes = 16; break;
        case 77: case 78: im.unorm = DkImageFormat_RGBA_BC3; im.srgb = DkImageFormat_RGBA_BC3_sRGB; blockBytes = 16; break;
        case 80: im.unorm = DkImageFormat_R_BC4_Unorm; blockBytes = 8; break;
        case 83: im.unorm = DkImageFormat_RG_BC5_Unorm; blockBytes = 16; break;
        case 98: case 99: im.unorm = DkImageFormat_RGBA_BC7_Unorm; im.srgb = DkImageFormat_RGBA_BC7_Unorm_sRGB; blockBytes = 16; break;
        default:
            why = "DXGI format " + std::to_string(dxgi);
            return false;
        }
    } else if (pfFlags & 0x4) {
        if (fourcc == cc("DXT1")) { im.unorm = DkImageFormat_RGBA_BC1; im.srgb = DkImageFormat_RGBA_BC1_sRGB; blockBytes = 8; }
        else if (fourcc == cc("DXT3")) { im.unorm = DkImageFormat_RGBA_BC2; im.srgb = DkImageFormat_RGBA_BC2_sRGB; blockBytes = 16; }
        else if (fourcc == cc("DXT5")) { im.unorm = DkImageFormat_RGBA_BC3; im.srgb = DkImageFormat_RGBA_BC3_sRGB; blockBytes = 16; }
        else if (fourcc == cc("ATI1") || fourcc == cc("BC4U")) { im.unorm = DkImageFormat_R_BC4_Unorm; blockBytes = 8; }
        else if (fourcc == cc("ATI2") || fourcc == cc("BC5U")) { im.unorm = DkImageFormat_RG_BC5_Unorm; blockBytes = 16; }
        else {
            why = "DDS fourcc";
            return false;
        }
    } else if (bits == 32 && rmask == 0xFF) {
        im.unorm = DkImageFormat_RGBA8_Unorm;
        im.srgb = DkImageFormat_RGBA8_Unorm_sRGB;
    } else {
        why = "DDS pixel format (only RGBA8 with R in the low byte, BC1-5 and BC7)";
        return false;
    }
    im.compressed = blockBytes != 0;
    im.w = width;
    im.h = height;
    size_t pos = 0;
    uint32_t lw = width, lh = height;
    for (uint32_t i = 0; i < mipCount; i++) {
        Level L;
        L.w = lw;
        L.h = lh;
        L.rows = im.compressed ? (lh + 3) / 4 : lh;
        L.rowBytes = im.compressed ? size_t((lw + 3) / 4) * blockBytes : size_t(lw) * 4;
        L.bytes = L.rowBytes * L.rows;
        L.offset = pos;
        pos += L.bytes;
        im.levels.push_back(L);
        if (lw == 1 && lh == 1) break;
        lw = std::max(lw / 2, 1u);
        lh = std::max(lh / 2, 1u);
    }
    if (off + pos > f.size()) {
        why = "DDS shorter than its levels";
        return false;
    }
    im.data.assign(f.begin() + ptrdiff_t(off), f.begin() + ptrdiff_t(off + pos));
    return true;
}

// ---------------------------------------------------------------- the loader thread and the cache
struct Loader {
    std::mutex m;
    std::condition_variable cv;
    std::deque<uint64_t> queue;
    std::unordered_set<uint64_t> pending, failed;
    std::list<uint64_t> lru;  // most recent first
    struct Entry {
        std::shared_ptr<const Image> img;
        std::list<uint64_t>::iterator at;
    };
    std::unordered_map<uint64_t, Entry> cache;
    size_t bytes = 0;
    bool started = false;
} L;

void loader_main() {
    for (;;) {
        uint64_t key;
        bool isDds;
        {
            std::unique_lock<std::mutex> lk(L.m);
            L.cv.wait(lk, [] { return !L.queue.empty(); });
            key = L.queue.front();
            L.queue.pop_front();
            isDds = g_pack.files[key];
        }
        char name[64];
        snprintf(name, sizeof name, "%s/%016llx.%s", kDir, (unsigned long long)key, isDds ? "dds" : "png");
        auto im = std::make_shared<Image>();
        std::vector<uint8_t> file;
        std::string why;
        bool ok = read_file(name, file);
        if (!ok) why = "cannot read";
        else ok = isDds ? decode_dds(file, *im, why) : decode_png(file, *im, why);
        if (ok && (im->w == 0 || im->h == 0 || im->w > 16384 || im->h > 16384 || im->levels.empty())) {
            ok = false;
            why = "size";
        }
        std::lock_guard<std::mutex> lk(L.m);
        L.pending.erase(key);
        if (!ok) {
            L.failed.insert(key);
            LOG("[hd2d] %016llx: not loaded (%s): the original stays", (unsigned long long)key, why.c_str());
            continue;
        }
        L.lru.push_front(key);
        L.bytes += im->data.size();
        L.cache[key] = {std::move(im), L.lru.begin()};
        while (L.bytes > kCacheBytes && L.lru.size() > 1) {  // (an image in use keeps its data until its upload ends)
            const uint64_t old = L.lru.back();
            L.lru.pop_back();
            auto it = L.cache.find(old);
            L.bytes -= it->second.img->data.size();
            L.cache.erase(it);
        }
    }
}

// the log, each key once
std::mutex g_logM;
std::unordered_set<uint64_t> g_hitKeys, g_missKeys;
uint64_t g_hits = 0, g_misses = 0;

}  // namespace

bool on() { return g_on.load(std::memory_order_relaxed); }
uint32_t epoch() { return g_epoch.load(std::memory_order_relaxed); }

Look lookup(uint64_t key, std::shared_ptr<const Image>& out) {
    if (!on()) return Look::None;
    std::lock_guard<std::mutex> lk(L.m);
    if (!g_pack.files.count(key)) return Look::None;
    if (auto it = L.cache.find(key); it != L.cache.end()) {
        L.lru.splice(L.lru.begin(), L.lru, it->second.at);
        out = it->second.img;
        return Look::Ready;
    }
    if (L.failed.count(key)) return Look::None;
    if (L.pending.insert(key).second) {
        if (!L.started) {
            L.started = true;
            std::thread(loader_main).detach();  // (waits on its queue for the rest of the session)
        }
        L.queue.push_back(key);
        L.cv.notify_one();
    }
    return Look::Pending;
}

bool settled(uint64_t key) {
    std::lock_guard<std::mutex> lk(L.m);
    return !L.pending.count(key);
}

void hit(uint64_t key, uint32_t gw, uint32_t gh, uint32_t fmt, const Image& im) {
    std::lock_guard<std::mutex> lk(g_logM);
    g_hits++;
    if (g_hitKeys.insert(key).second && g_hitKeys.size() <= size_t(kLogHits))
        LOG("[hd2d] hit %016llx: %ux%u fmt 0x%X -> %ux%u, %zu levels%s%s", (unsigned long long)key, gw, gh, fmt, im.w, im.h,
            im.levels.size(), im.compressed ? ", compressed" : "",
            g_hitKeys.size() == size_t(kLogHits) ? " (no more hit lines)" : "");
}

void miss(uint64_t key, uint32_t gw, uint32_t gh, uint32_t fmt, uint32_t mips) {
    std::lock_guard<std::mutex> lk(g_logM);
    g_misses++;
    if (g_missKeys.insert(key).second && g_missKeys.size() <= size_t(kLogMisses))
        LOG("[hd2d] miss %016llx: %ux%u fmt 0x%X, %u levels (unique hits %zu, misses %zu)%s", (unsigned long long)key, gw, gh,
            fmt, mips, g_hitKeys.size(), g_missKeys.size(),
            g_missKeys.size() == size_t(kLogMisses) ? " (no more miss lines)" : "");
}

}  // namespace gfxdk::hd2d

// ---------------------------------------------------------------- the menu's side (gfx/switch_renderer.h)
namespace gfxsw {
bool hd2d() { return gfxdk::hd2d::on(); }
void set_hd2d(bool on) {
    gfxdk::hd2d::scan();
    on = on && !gfxdk::hd2d::g_pack.files.empty();
    if (gfxdk::hd2d::g_on.exchange(on) != on) {
        gfxdk::hd2d::g_epoch.fetch_add(1);
        LOG("[hd2d] HD 2D art %s", on ? "on" : "off");
    }
}
int hd2d_pack_files() {
    gfxdk::hd2d::scan();
    return int(gfxdk::hd2d::g_pack.files.size());
}
}  // namespace gfxsw
