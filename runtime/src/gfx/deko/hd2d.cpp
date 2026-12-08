// (hd-textures, local test branch) HD 2D art: the pack folders, the loader thread, the memory budget and the hit/miss
// log (hd2d.h).
// surfaces.cpp upload_surface asks lookup() with each 2D texture's level-0 key and uploads a Ready image instead.
#include "hd2d.h"

#include <dirent.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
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

constexpr size_t kCacheBytes = size_t(96) << 20;  // decoded images kept in CPU memory (re-uploads after eviction)
constexpr size_t kSpareBytes = size_t(256) << 20;  // heap that must stay free after a replacement's image
constexpr int kLogHits = 300, kLogMisses = 400, kLogMisses3d = 300, kLogFallbacks = 100;  // (3d: textures with mips)

std::atomic<int> g_mode{0};
std::atomic<uint32_t> g_epoch{1};

// (v0.5.0 trial) HD world textures: 0 off (the default), 2 or 4: the pack whose "3d" subfolder is used, chosen apart
// from the 2D art's (g_mode)
std::atomic<int> g_mode3d{0};

// a pack file's flags: kDds (else .png); k3d: in the pack's "3d" subfolder (v0.5.0 trial: 3D world textures, with
// their own mips), used by the world textures' choice (g_mode3d), not the 2D art's
constexpr uint8_t kDds = 1, k3d = 2;

struct Pack {
    int scale = 0;
    std::string dir;
    std::once_flag scanned;
    std::unordered_map<uint64_t, uint8_t> files;  // key -> kDds | k3d (written once by scan, read-only after)
    size_t files3d = 0;
} g_packs[2]{{2, "sdmc:/switch/wwhd/hd2d/2x"}, {4, "sdmc:/switch/wwhd/hd2d/4x"}};

Pack& pack_of(int scale) { return g_packs[scale == 4 ? 1 : 0]; }

// one folder's <key>.dds / <key>.png into pk.files (a key already there keeps its entry: the main folder wins)
bool scan_dir(Pack& pk, const std::string& dir, uint8_t flag, size_t& png, size_t& dds, size_t& other) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    while (dirent* e = readdir(d)) {
        const char* n = e->d_name;
        const size_t len = strlen(n);
        if (!strcmp(n, ".") || !strcmp(n, "..") || !strcmp(n, "3d")) continue;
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
        auto it = pk.files.find(key);
        if (it == pk.files.end()) {
            pk.files[key] = uint8_t((isDds ? kDds : 0) | flag);
            if (flag & k3d) pk.files3d++;
        } else if (isDds && (it->second & k3d) == flag) {
            it->second |= kDds;  // (both in one folder: the DDS)
        }
        (isDds ? dds : png)++;
    }
    closedir(d);
    return true;
}

void scan(Pack& pk) {
    std::call_once(pk.scanned, [&pk] {
        size_t png = 0, dds = 0, other = 0;
        if (!scan_dir(pk, pk.dir, 0, png, dds, other)) {
            LOG("[hd2d] no %dx pack (%s)", pk.scale, pk.dir.c_str());
            return;
        }
        const bool sub = scan_dir(pk, pk.dir + "/3d", k3d, png, dds, other);
        LOG("[hd2d] %dx pack %s: %zu replacements (%zu PNG, %zu DDS; %zu other files ignored); 3d folder (world "
            "textures): %s", pk.scale, pk.dir.c_str(), pk.files.size(), png, dds, other,
            sub ? (std::to_string(pk.files3d) + " of them").c_str() : "none");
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
// every request carries the epoch it was made in: a result for an older one (the option changed meanwhile) is dropped
struct Request {
    uint64_t key;
    uint32_t epoch;
    int scale;
};
struct Loader {
    std::mutex m;
    std::condition_variable cv;
    std::deque<Request> queue;
    std::unordered_set<uint64_t> pending, failed;
    std::list<uint64_t> lru;  // most recent first
    struct Entry {
        std::shared_ptr<const Image> img;
        std::list<uint64_t>::iterator at;
    };
    std::unordered_map<uint64_t, Entry> cache;
    size_t bytes = 0;
    bool started = false;
    bool stop = false;  // (quit) the thread ends at its next wait
    std::thread thread;
} L;
std::atomic<bool> g_loaderEnded{false};  // set as the loader thread's last step

void loader_main() {
    for (;;) {
        Request rq;
        bool isDds, in3d;
        {
            std::unique_lock<std::mutex> lk(L.m);
            L.cv.wait(lk, [] { return L.stop || !L.queue.empty(); });
            if (L.stop) break;
            rq = L.queue.front();
            L.queue.pop_front();
            if (rq.epoch != g_epoch.load()) continue;  // (the option changed: the queue was emptied, a late one)
            auto it = pack_of(rq.scale).files.find(rq.key);
            const uint8_t fl = it != pack_of(rq.scale).files.end() ? it->second : 0;
            isDds = fl & kDds;
            in3d = fl & k3d;
        }
        const uint64_t key = rq.key;
        char name[112];
        snprintf(name, sizeof name, "%s%s/%016llx.%s", pack_of(rq.scale).dir.c_str(), in3d ? "/3d" : "",
                 (unsigned long long)key, isDds ? "dds" : "png");
        auto im = std::make_shared<Image>();
        im->scale = rq.scale;
        std::vector<uint8_t> file;
        std::string why;
        bool ok = false;
        try {  // (no memory for the file or its decoding: the original stays)
            ok = read_file(name, file);
            if (!ok) why = "cannot read";
            else ok = isDds ? decode_dds(file, *im, why) : decode_png(file, *im, why);
        } catch (const std::bad_alloc&) {
            ok = false;
            why = "no memory to load it";
        }
        if (ok && (im->w == 0 || im->h == 0 || im->w > 16384 || im->h > 16384 || im->levels.empty())) {
            ok = false;
            why = "size";
        }
        std::lock_guard<std::mutex> lk(L.m);
        if (rq.epoch != g_epoch.load()) continue;  // the option changed while it loaded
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
    g_loaderEnded.store(true, std::memory_order_release);
}

// the log, each key once
std::mutex g_logM;
std::unordered_set<uint64_t> g_hitKeys, g_missKeys, g_missKeys3d;
uint64_t g_hits = 0, g_misses = 0;
std::atomic<uint64_t> g_skipped{0};  // (v0.5.0) lookups saved by the surfaces' "not in the pack" memory

// the replacements' images on the GPU (render thread)
size_t g_gpuBytes = 0, g_gpuPeak = 0, g_gpuCount = 0;
uint64_t g_fallbacks = 0;

size_t budget() {
    static const size_t b = [] {
        const char* e = getenv("WWHD_HD2D_BUDGET_MB");
        const long mb = e && *e ? strtol(e, nullptr, 10) : 1024;
        LOG("[hd2d] memory budget for the replacements' images: %ld MiB (WWHD_HD2D_BUDGET_MB)", mb);
        return size_t(std::max(mb, 16L)) << 20;
    }();
    return b;
}

// the pack a key's replacement comes from with these choices (0: none): a world texture (a pack's 3d folder) from the
// world textures' pack, any other from the 2D art's. (The files maps are written once by scan, before either choice
// can name that pack; read-only since.)
int pack_for(uint64_t key, int m, int m3) {
    if (m3) {
        const auto& f = pack_of(m3).files;
        if (const auto it = f.find(key); it != f.end() && (it->second & k3d)) return m3;
    }
    if (m) {
        const auto& f = pack_of(m).files;
        if (const auto it = f.find(key); it != f.end() && !(it->second & k3d)) return m;
    }
    return 0;
}

// a new mode (L.m held): the loader's queue, pending, failed and cached images belong to the old one
void reset_loader() {
    L.queue.clear();
    L.pending.clear();
    L.failed.clear();
    L.cache.clear();
    L.lru.clear();
    L.bytes = 0;
}

}  // namespace

std::atomic<bool> g_guard{true};  // (8 Dec 2026) hd2d.h guard()
bool guard() { return g_guard.load(std::memory_order_relaxed); }
void set_guard(bool on) {
    g_guard.store(on, std::memory_order_relaxed);
    LOG("[hd2d] replacement-image guards %s", on ? "on" : "OFF (the old behaviour, for a reproduction)");
    log_flush();
}

int mode() { return g_mode.load(std::memory_order_relaxed); }
int mode3d() { return g_mode3d.load(std::memory_order_relaxed); }
bool on() { return mode() != 0 || mode3d() != 0; }
uint32_t epoch() { return g_epoch.load(std::memory_order_relaxed); }

Look lookup(uint64_t key, std::shared_ptr<const Image>& out) {
    if (!on()) return Look::None;
    std::lock_guard<std::mutex> lk(L.m);
    if (L.stop) return Look::None;  // (quitting: no new work, no new thread)
    // (read again under the lock: set_hd2d / set_hd2d_3d change a choice, the epoch and the cache together)
    const int m = pack_for(key, mode(), mode3d());
    if (!m) return Look::None;
    if (auto it = L.cache.find(key); it != L.cache.end()) {
        L.lru.splice(L.lru.begin(), L.lru, it->second.at);
        out = it->second.img;
        return Look::Ready;
    }
    if (L.failed.count(key)) return Look::None;
    if (L.pending.insert(key).second) {
        if (!L.started) {
            L.started = true;
            L.thread = std::thread(loader_main);  // (waits on its queue until stop() at the quit)
        }
        L.queue.push_back({key, g_epoch.load(), m});
        L.cv.notify_one();
    }
    return Look::Pending;
}

int pack_for(uint64_t key) { return pack_for(key, mode(), mode3d()); }

bool stop(int timeout_ms) {
    bool started;
    {
        std::lock_guard<std::mutex> lk(L.m);
        L.stop = true;
        L.queue.clear();
        started = L.started;
    }
    L.cv.notify_all();
    if (!started) return true;
    // (a file being read is finished first: at most a few MiB from the SD card)
    for (int waited = 0; !g_loaderEnded.load(std::memory_order_acquire) && waited < timeout_ms; waited += 10)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!g_loaderEnded.load(std::memory_order_acquire)) return false;
    if (L.thread.joinable()) L.thread.join();  // (it has returned: the join only collects it)
    return true;
}

bool settled(uint64_t key) {
    std::lock_guard<std::mutex> lk(L.m);
    return !L.pending.count(key);
}

bool room(uint64_t key, size_t bytes, uint32_t gw, uint32_t gh) {
    const char* why = nullptr;
    if (g_gpuBytes + bytes > budget()) why = "over the budget";
    else if (void* probe = malloc(bytes + kSpareBytes)) free(probe);  // (the image may need a new heap chunk)
    else why = "not enough free memory";
    if (!why) return true;
    refuse(key, gw, gh, bytes, why);
    return false;
}

void refuse(uint64_t key, uint32_t gw, uint32_t gh, size_t bytes, const char* why) {
    g_fallbacks++;
    {
        std::lock_guard<std::mutex> lk(L.m);
        L.failed.insert(key);  // (until the option changes)
    }
    if (g_fallbacks <= uint64_t(kLogFallbacks))
        LOG("[hd2d] no room for %016llx (%ux%u, its %dx image %zu KiB): %s; the original stays (%zu shown, %zu MiB of "
            "%zu)%s", (unsigned long long)key, gw, gh, mode(), bytes >> 10, why, g_gpuCount, g_gpuBytes >> 20,
            budget() >> 20, g_fallbacks == uint64_t(kLogFallbacks) ? " (no more of these lines)" : "");
}

void shown(size_t bytes) {
    g_gpuBytes += bytes;
    g_gpuCount++;
    g_gpuPeak = std::max(g_gpuPeak, g_gpuBytes);
}

void dropped(size_t bytes) {
    g_gpuBytes -= std::min(bytes, g_gpuBytes);
    if (g_gpuCount) g_gpuCount--;
}

bool active() { return on() || g_gpuCount; }

std::string status() {
    size_t cached, pending;
    {
        std::lock_guard<std::mutex> lk(L.m);
        cached = L.bytes;
        pending = L.pending.size();
    }
    const int m3 = mode3d();
    char b[352];
    snprintf(b, sizeof b, "%s: %zu replacements shown, %.1f MiB (peak %.1f, budget %zu); fallbacks %llu; loading %zu; "
             "loader cache %.1f MiB; hits %llu, misses %llu, known misses skipped %llu; world textures %s (%zu files)",
             mode() ? (mode() == 4 ? "4x" : "2x") : "off", g_gpuCount, double(g_gpuBytes) / 1048576.0,
             double(g_gpuPeak) / 1048576.0, budget() >> 20, (unsigned long long)g_fallbacks, pending,
             double(cached) / 1048576.0, (unsigned long long)g_hits, (unsigned long long)g_misses,
             (unsigned long long)g_skipped.load(std::memory_order_relaxed), m3 ? (m3 == 4 ? "4x" : "2x") : "off",
             m3 ? pack_of(m3).files3d : size_t(0));
    return b;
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
    // textures with mips (the 3D world's) are logged apart, with their own cap: the 2D art's lines stay as they were
    const bool mipped = mips > 1;
    auto& keys = mipped ? g_missKeys3d : g_missKeys;
    const size_t cap = size_t(mipped ? kLogMisses3d : kLogMisses);
    if (keys.insert(key).second && keys.size() <= cap)
        LOG("[hd2d] miss %016llx: %ux%u fmt 0x%X, %u levels (unique hits %zu, misses %zu%s)%s", (unsigned long long)key, gw,
            gh, fmt, mips, g_hitKeys.size(), keys.size(), mipped ? " with mips" : "",
            keys.size() == cap ? (mipped ? " (no more miss lines with mips)" : " (no more miss lines)") : "");
}

void skipped() { g_skipped.fetch_add(1, std::memory_order_relaxed); }

}  // namespace gfxdk::hd2d

// ---------------------------------------------------------------- the menu's side (gfx/switch_renderer.h)
namespace gfxsw {
namespace {
gfxdk::hd2d::Pack& scanned(int scale) {  // (each folder read once, on first use)
    auto& pk = gfxdk::hd2d::pack_of(scale);
    gfxdk::hd2d::scan(pk);
    return pk;
}
}  // namespace
int hd2d() { return gfxdk::hd2d::mode(); }
void set_hd2d(int scale) {
    scale = scale == 2 || scale == 4 ? scale : 0;
    if (scale && scanned(scale).files.empty()) scale = 0;
    {
        std::lock_guard<std::mutex> lk(gfxdk::hd2d::L.m);  // (the loader and lookup see all three change at once)
        if (gfxdk::hd2d::g_mode.load() == scale) return;
        gfxdk::hd2d::g_epoch.fetch_add(1);  // every texture is checked again: the new pack's image, or the original
        gfxdk::hd2d::g_mode.store(scale);
        gfxdk::hd2d::reset_loader();
    }
    // (8 Dec 2026) written out at once: the last line before a crash shows whether the switch was reached
    LOG("[hd2d] HD 2D art %s (epoch %u)", scale ? (scale == 4 ? "4x" : "2x") : "off", gfxdk::hd2d::epoch());
    log_flush();
}
int hd2d_pack_files(int scale) { return int(scanned(scale == 4 ? 4 : 2).files.size()); }
std::string hd2d_status() { return gfxdk::hd2d::status(); }
// (v0.5.0 trial) HD world textures (the packs' 3d subfolders), apart from the 2D art: 0 off, 2 or 4; live, every
// texture is checked again (a world texture on screen goes to the new pack's image, or back to the original)
int hd2d_3d() { return gfxdk::hd2d::mode3d(); }
void set_hd2d_3d(int scale) {
    scale = scale == 2 || scale == 4 ? scale : 0;
    if (scale && !scanned(scale).files3d) scale = 0;
    {
        std::lock_guard<std::mutex> lk(gfxdk::hd2d::L.m);
        if (gfxdk::hd2d::g_mode3d.load() == scale) return;
        gfxdk::hd2d::g_epoch.fetch_add(1);
        gfxdk::hd2d::g_mode3d.store(scale);
        gfxdk::hd2d::reset_loader();
    }
    LOG("[hd2d] HD world textures (trial) %s (epoch %u)", scale ? (scale == 4 ? "4x" : "2x") : "off", gfxdk::hd2d::epoch());
    log_flush();  // (8 Dec 2026) at once, as set_hd2d's
}
int hd2d_pack_3d_files(int scale) { return int(scanned(scale == 4 ? 4 : 2).files3d); }
bool hd2d_guard() { return gfxdk::hd2d::guard(); }
void set_hd2d_guard(bool on) { gfxdk::hd2d::set_guard(on); }
}  // namespace gfxsw
