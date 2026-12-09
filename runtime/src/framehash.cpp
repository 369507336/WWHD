// (this fork, 10 Dec 2026) framehash: see framehash.h
#include "framehash.h"
#include "runtime.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <vector>

namespace framehash {
namespace {
std::atomic<bool> g_wanted{false};
std::atomic<bool> g_done{false};
std::mutex g_mu;
std::vector<uint32_t> g_tiles;  // (g_mu) frame-major
uint32_t g_want = 0, g_frames = 0, g_held = 0, g_noPicture = 0, g_w = 0, g_h = 0;
bool g_running = false;
}  // namespace

bool start(uint32_t n) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_running) return false;
    g_want = std::clamp<uint32_t>(n, 3, kMaxFrames);
    g_tiles.assign(size_t(g_want) * kTiles, 0);
    g_frames = g_held = g_noPicture = g_w = g_h = 0;
    g_running = true;
    g_done.store(false, std::memory_order_release);
    g_wanted.store(true, std::memory_order_release);
    LOG("[framehash] started: the next %u presented frames, %ux%u tiles", g_want, kGridX, kGridY);
    return true;
}

bool wanted() { return g_wanted.load(std::memory_order_relaxed); }

void add(const uint32_t* tiles, uint32_t w, uint32_t h, bool held) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_running || g_frames >= g_want) return;
    if (!tiles) {  // no picture to read back: the frame is not counted
        g_noPicture++;
        return;
    }
    std::copy(tiles, tiles + kTiles, g_tiles.begin() + size_t(g_frames) * kTiles);
    g_w = w, g_h = h;
    g_held += held;
    if (++g_frames == g_want) {
        g_wanted.store(false, std::memory_order_relaxed);
        g_done.store(true, std::memory_order_release);
    }
}

bool done() { return g_done.load(std::memory_order_acquire); }

std::string finish() {
    std::lock_guard<std::mutex> lock(g_mu);
    g_wanted.store(false, std::memory_order_relaxed);
    if (!g_running) return "framehash: no run";
    g_running = false;
    std::string r = analyse(g_tiles.data(), g_frames, g_w, g_h, g_held);
    if (g_frames < g_want) r += " (stopped early: " + std::to_string(g_frames) + " of " + std::to_string(g_want) + ")";
    if (g_noPicture) r += "; " + std::to_string(g_noPicture) + " presents without a picture";
    g_tiles.clear();
    g_tiles.shrink_to_fit();
    LOG("[framehash] %s", r.c_str());
    return r;
}

std::string analyse(const uint32_t* t, uint32_t frames, uint32_t w, uint32_t h, uint32_t held) {
    char buf[256];
    if (frames < 3) {
        snprintf(buf, sizeof buf, "framehash: %u frames, too few to compare", frames);
        return buf;
    }
    auto at = [&](uint32_t f, uint32_t i) { return t[size_t(f) * kTiles + i]; };
    std::vector<uint32_t> perTile(kTiles, 0);
    uint64_t odd1 = 0, odd2 = 0, moved = 0;
    uint32_t frames1 = 0, frames2 = 0, worst = 0, worstFrame = 0;
    for (uint32_t f = 1; f < frames; f++) {
        uint32_t here1 = 0, here2 = 0;
        for (uint32_t i = 0; i < kTiles; i++) {
            const uint32_t a = at(f - 1, i), b = at(f, i);
            if (a == b) continue;
            moved++;
            // one frame: A B A
            if (f + 1 < frames && at(f + 1, i) == a) {
                here1++;
                perTile[i]++;
                continue;
            }
            // two frames: A B B A or A B C A (counted at the first odd frame)
            if (f + 2 < frames && at(f + 2, i) == a && at(f + 1, i) != a) {
                here2++;
                perTile[i]++;
            }
        }
        odd1 += here1, odd2 += here2;
        frames1 += here1 != 0, frames2 += here2 != 0;
        if (here1 + here2 > worst) worst = here1 + here2, worstFrame = f;
    }
    const double movedShare = 100.0 * double(moved) / (double(frames - 1) * kTiles);
    snprintf(buf, sizeof buf,
             "framehash: %u frames (%ux%u, %ux%u tiles, %u late); one-frame flicker %llu tiles in %u frames; "
             "two-frame %llu tiles in %u frames; moving %.1f%% of tiles a frame; worst frame %u (%u tiles)",
             frames, w, h, kGridX, kGridY, held, (unsigned long long)odd1, frames1, (unsigned long long)odd2, frames2,
             movedShare, worstFrame, worst);
    std::string r = buf;
    // where: the tiles that flickered most (column, row from the top left), up to 8
    std::vector<uint32_t> order(kTiles);
    for (uint32_t i = 0; i < kTiles; i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](uint32_t x, uint32_t y) { return perTile[x] > perTile[y]; });
    std::string top;
    for (uint32_t k = 0; k < 8 && perTile[order[k]]; k++) {
        snprintf(buf, sizeof buf, "%s(%u,%u) %u", top.empty() ? "" : ", ", order[k] % kGridX, order[k] / kGridX,
                 perTile[order[k]]);
        top += buf;
    }
    r += top.empty() ? "; no tile flickered" : "; most: " + top;
    return r;
}

}  // namespace framehash
