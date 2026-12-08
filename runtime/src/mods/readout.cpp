// (this fork) Read-only measurements for the debug server (readout.h). Nothing here writes game memory.
#include "readout.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "guest_addr.h"
#include "guest_heap_query.h"
#include "mods.h"
#include "runtime.h"

namespace mods::readout {
namespace {
constexpr uint32_t kStyles = 0x1004487C, kStyleSize = 0x84, kStyleCount = 145;
// dCamera_c fields (followCamera 025028B8 in build/gen: it writes the globe at +0x3C and the eye at +0x50 from
// the centre at +0x44 and the globe; camera.cpp's traces read +0x40/+0x42 as the angles and +0x514 as the style)
constexpr uint32_t kRadius = 0x3C, kAngleV = 0x40, kAngleU = 0x42, kCentre = 0x44, kEye = 0x50, kStyle = 0x514,
                   kPull = 0x510;

std::atomic<int> g_cameraSteps{0};
std::atomic<uint64_t> g_cameraStart{0};

struct Snap {
    float r = 0, centre[3] = {}, eye[3] = {};
    int v = 0, u = 0;
};
Snap g_before;  // the game thread only
bool g_haveBefore = false;

float f32at(uint32_t a) { return u32_as_f32(ld32(a)); }
Snap snap(uint32_t cam) {
    Snap s;
    s.r = f32at(cam + kRadius);
    s.v = int16_t(ld16(cam + kAngleV));
    s.u = int16_t(ld16(cam + kAngleU));
    for (int i = 0; i < 3; i++) s.centre[i] = f32at(cam + kCentre + 4 * i), s.eye[i] = f32at(cam + kEye + 4 * i);
    return s;
}
float dist(const Snap& s) {
    const float dx = s.eye[0] - s.centre[0], dy = s.eye[1] - s.centre[1], dz = s.eye[2] - s.centre[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
bool readable(uint32_t a, uint32_t n) { return a >= 0x10000000u && a + n <= 0x50000000u && !(a & 3); }

void style_text(uint32_t style, char (&name)[5], uint32_t& engine, float& d0, float& d1) {
    std::memset(name, 0, sizeof name);
    engine = ~0u, d0 = d1 = 0;
    if (style >= kStyleCount) {
        std::snprintf(name, sizeof name, "----");
        return;
    }
    const uint32_t row = GD(kStyles) + style * kStyleSize;
    for (int i = 0; i < 4; i++) {
        const char ch = char(ld8(row + i));
        name[i] = ch >= 32 && ch < 127 ? ch : '?';
    }
    engine = ld32(row + 4);
    d0 = f32at(row + 0x30), d1 = f32at(row + 0x34);
}

// ---- heaps
std::mutex g_heapMutex;
std::string g_heapReply;
std::atomic<int> g_heapAsk{0};     // 1: one sample wanted
std::atomic<int> g_heapWatch{0};   // steps left to watch
uint64_t g_heapSerial = 0;          // replies made (under the mutex)
std::array<uint32_t, 5> g_low{};

uint32_t call_on_copy(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args) {
    Cpu probe = *c;
    return guest_call(&probe, fn, args);
}
std::string heap_line(Cpu* c, bool watch) {
    static const char* const names[5] = {"archive", "game", "zelda", "command", "actor"};
    const uint32_t getters[4] = {GC(0x025E3268), GC(0x025E2FBC), GC(0x025EE048), GC(0x025EE060)};
    uint32_t heap[5] = {};
    for (int i = 0; i < 4; i++) heap[i] = call_on_copy(c, getters[i], {});
    heap[4] = ld32(GD(0x1018CA3C));
    const uint32_t play = GD(0x1046F0B0);
    char stage[9] = {};
    std::memcpy(stage, mem::ptr(play + 0x5134), 8);
    const uint32_t link = ld32(play + 0x5B34);
    const int room = readable(link, 0x330) && ld16(link + 0xE) == 0xA8 ? int(int8_t(ld8(link + 0x326))) : -1;
    char out[640];
    int at = std::snprintf(out, sizeof out, "heaps at %s room %d:", stage[0] ? stage : "-", room);
    for (int i = 0; i < 5; i++) {
        uint32_t largest = 0, total = 0, size = 0;
        if (guest_heap::readable(heap[i], 0x10)) {
            largest = guest_heap::free_size(c, heap[i], call_on_copy);
            size = guest_heap::size(c, heap[i], call_on_copy);
            total = call_on_copy(c, GC(0x027EC1FC), {heap[i]});
        }
        char low[32] = {};
        if (watch) {
            g_low[i] = std::min(g_low[i], total);
            std::snprintf(low, sizeof low, ", lowest %u", g_low[i] >> 10);
        }
        if (at < int(sizeof out))
            at += std::snprintf(out + at, sizeof out - at, " %s %u KiB free (largest block %u, size %u%s)%s", names[i],
                                total >> 10, largest >> 10, size >> 10, low, i < 4 ? ";" : "");
    }
    return out;
}
}  // namespace

void request_camera(int steps) {
    g_cameraStart.store(step(), std::memory_order_relaxed);
    g_cameraSteps.store(std::max(0, steps), std::memory_order_relaxed);
    LOG("[readout] camera: %d logic steps from step %llu", steps, (unsigned long long)step());
    log_flush();
}

std::string request_heaps(int watch_steps) {
    uint64_t serial;
    {
        std::lock_guard<std::mutex> lock(g_heapMutex);
        serial = g_heapSerial;
    }
    if (watch_steps > 0) {
        g_low.fill(~0u);
        g_heapWatch.store(watch_steps, std::memory_order_relaxed);
    }
    g_heapAsk.store(1, std::memory_order_release);
    for (int i = 0; i < 200; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::lock_guard<std::mutex> lock(g_heapMutex);
        if (g_heapSerial != serial) return g_heapReply;
    }
    g_heapAsk.store(0, std::memory_order_relaxed);
    return "";
}

void camera_before(Cpu*, uint32_t dcam) {
    g_haveBefore = false;
    if (g_cameraSteps.load(std::memory_order_relaxed) <= 0 || !readable(dcam, 0x600)) return;
    g_before = snap(dcam);
    g_haveBefore = true;
}

void camera_after(Cpu* c, uint32_t dcam) {
    // heaps (any step in play)
    const int watch = g_heapWatch.load(std::memory_order_relaxed);
    if (g_heapAsk.exchange(0, std::memory_order_acquire) || (watch > 0 && watch % 15 == 0)) {
        const std::string line = heap_line(c, watch > 0);
        LOG("[readout] %s", line.c_str());
        std::lock_guard<std::mutex> lock(g_heapMutex);
        g_heapReply = line;
        g_heapSerial++;
    }
    if (watch > 0) g_heapWatch.store(watch - 1, std::memory_order_relaxed);

    // camera
    const int left = g_cameraSteps.load(std::memory_order_relaxed);
    if (left <= 0 || !g_haveBefore || !readable(dcam, 0x600)) return;
    g_cameraSteps.store(left - 1, std::memory_order_relaxed);
    const Snap a = snap(dcam);
    const uint32_t style = ld32(dcam + kStyle);
    char name[5];
    uint32_t engine;
    float d0, d1;
    style_text(style, name, engine, d0, d1);
    const bool pulled = (ld32(dcam + kPull) & 0x80080u) != 0;
    LOG("[readout] cam step %llu style %u %s engine %d (table %.0f/%.0f; camera distance %s %.2fx) | engine: r %.1f "
        "V %d U %d centre %.1f %.1f %.1f eye %.1f %.1f %.1f (eye-centre %.1f) | after bump: r %.1f eye %.1f %.1f %.1f "
        "(eye-centre %.1f)%s",
        (unsigned long long)step(), style, name, int(engine), d0, d1, camera_distance_on() ? "on" : "off",
        camera_distance_factor(), g_before.r, g_before.v, g_before.u, g_before.centre[0], g_before.centre[1],
        g_before.centre[2], g_before.eye[0], g_before.eye[1], g_before.eye[2], dist(g_before), a.r, a.eye[0], a.eye[1],
        a.eye[2], dist(a), pulled ? " PULLED" : "");
    if (left == 1) {
        LOG("[readout] camera: done");
        log_flush();
    }
}
}  // namespace mods::readout
