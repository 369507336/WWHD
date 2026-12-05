// (this fork, test build) The hit trace (hittrace_switch.h).
#include "hittrace_switch.h"

#include <switch.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../gx2/gx2.h"
#include "../runtime.h"
#include "debug_server.h"
#include "guest_addr.h"
#include "host.h"

namespace hittrace {
namespace {

// dScnPly_ply_c::pauseTimer / nextPauseTimer (s8; mods/item_ring.h: while pauseTimer is not 0 the scene's step
// holds, every actor and the camera; cc_at_check 025192A8 writes nextPauseTimer = attack power + 1 on a hit)
const uint32_t kPauseTimer = GD(0x101EACB6);
const uint32_t kNextPauseTimer = GD(0x101EACB7);

// the tick counter in ns, as gfx/deko/dk.h now_ns (thread tick counts are in the same ticks)
uint64_t ticks_ns(uint64_t ticks) {
#ifdef __SWITCH2__
    return ticks * 32;
#else
    return ticks * 625 / 12;
#endif
}
uint64_t now_ns() {
    uint64_t ticks;
    asm volatile("mrs %0, cntpct_el0" : "=r"(ticks));
    return ticks_ns(ticks);
}
uint64_t thread_ticks() {
    u64 t = 0;
    if (R_FAILED(svcGetInfo(&t, InfoType_ThreadTickCount, CUR_THREAD_HANDLE, UINT64_MAX)))
        svcGetInfo(&t, InfoType_ThreadTickCountDeprecated, CUR_THREAD_HANDLE, UINT64_MAX);
    return t;
}

// game thread totals, read at each present
std::atomic<uint64_t> g_mainTicks{0}, g_passes{0}, g_steps{0}, g_held{0}, g_hits{0};
std::atomic<int> g_hitMax{0};     // the largest new pause value since the last present (exchanged to 0 there)
std::atomic<int> g_pauseNow{0};   // pauseTimer after the last logic step

struct Row {
    uint32_t tUs, dtUs, renderUs, mainUs;
    uint16_t passes, steps, held, hits, hitMax, pause;
    uint32_t draws, uploads, uploadKiB, uploadUs, translations, dkshLoads, shaderUs;
    uint32_t fsCalls, fsUs, fsKiB, voices;
    uint64_t buttons;
};
std::vector<Row> g_rows;  // render thread while recording; read after g_done
std::atomic<int> g_want{0};
std::atomic<bool> g_done{false}, g_armed{false};
std::atomic<uint64_t> g_t0{0};  // the first recorded present (ns)

std::mutex g_opensMu;
std::vector<std::pair<uint32_t, std::string>> g_opens;  // (us since g_t0, the game's path) while recording

void file_opened(const char* path) {
    const uint64_t t0 = g_t0.load(std::memory_order_relaxed);
    if (!t0 || g_want.load(std::memory_order_relaxed) <= 0) return;
    const uint64_t t = now_ns();
    std::lock_guard<std::mutex> lk(g_opensMu);
    if (g_opens.size() < 2000) g_opens.emplace_back(uint32_t(t > t0 ? (t - t0) / 1000 : 0), path);
}

debugsrv::Reply command(const debugsrv::Args& a) {
    const std::string what = a.empty() ? "" : a[0];
    if (what != "rec" || a.size() < 2) return debugsrv::err("usage: hittrace rec N (1..12000 presented frames)");
    const int n = atoi(a[1].c_str());
    if (n < 1 || n > 12000) return debugsrv::err("usage: hittrace rec N (1..12000 presented frames)");
    if (g_armed.exchange(true)) return debugsrv::err("a recording is running");
    g_rows.clear();
    g_rows.reserve(size_t(n));
    {
        std::lock_guard<std::mutex> lk(g_opensMu);
        g_opens.clear();
    }
    g_t0 = 0;
    g_done = false;
    fs_set_open_observer(file_opened);
    g_want = n;  // the render thread starts at its next present
    LOG("[hittrace] recording %d frames", n);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(n / 20 + 30);
    while (!g_done.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const bool done = g_done.load(std::memory_order_acquire);
    g_want = 0;
    fs_set_open_observer(nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));  // a present in flight finishes its row
    if (!done) {
        g_armed = false;
        LOG("[hittrace] timed out after %zu frames", g_rows.size());
        return debugsrv::err("recording timed out (is the game presenting frames?)");
    }
    std::string out =
        "# t_us dt_us render_us main_us passes steps held hits hit_max pause draws uploads upload_kib upload_us "
        "translations dksh_loads shader_us fs_calls fs_us fs_kib voices buttons\n";
    char line[256];
    for (const Row& r : g_rows) {
        snprintf(line, sizeof line, "%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %llx\n", r.tUs, r.dtUs,
                 r.renderUs, r.mainUs, r.passes, r.steps, r.held, r.hits, r.hitMax, r.pause, r.draws, r.uploads,
                 r.uploadKiB, r.uploadUs, r.translations, r.dkshLoads, r.shaderUs, r.fsCalls, r.fsUs, r.fsKiB, r.voices,
                 (unsigned long long)r.buttons);
        out += line;
    }
    {
        std::lock_guard<std::mutex> lk(g_opensMu);
        for (const auto& o : g_opens) {
            snprintf(line, sizeof line, "# open %u %s\n", o.first, o.second.c_str());
            out += line;
        }
    }
    LOG("[hittrace] recorded %zu frames", g_rows.size());
    g_armed = false;
    return debugsrv::ok(out);
}

}  // namespace

void game_frame(Cpu*, bool logicNext) {
    static uint64_t last = 0;
    static bool logicDone = false;  // the pass that just ended ran a logic step
    static int pausePrev = 0;
    const uint64_t t = thread_ticks();
    if (last) g_mainTicks.fetch_add(t - last, std::memory_order_relaxed);
    last = t;
    g_passes.fetch_add(1, std::memory_order_relaxed);
    if (logicDone) {
        const int pause = int(int8_t(ld8(kPauseTimer))), next = int(int8_t(ld8(kNextPauseTimer)));
        g_steps.fetch_add(1, std::memory_order_relaxed);
        if (pause != 0) g_held.fetch_add(1, std::memory_order_relaxed);
        // a hit: a value waiting in nextPauseTimer, or the timer taken up again (a new value moved in this step)
        const int fresh = next > 0 ? next : (pause > 0 && pause >= pausePrev ? pause : 0);
        if (fresh > 0) {
            g_hits.fetch_add(1, std::memory_order_relaxed);
            int m = g_hitMax.load(std::memory_order_relaxed);
            while (fresh > m && !g_hitMax.compare_exchange_weak(m, fresh, std::memory_order_relaxed)) {}
        }
        g_pauseNow.store(pause, std::memory_order_relaxed);
        pausePrev = next > 0 ? next + 1 : pause;  // a waiting value is moved in next step: not a second hit then
    }
    logicDone = logicNext;
}

void present(uint64_t /*nowNs*/, uint64_t draws, uint64_t uploads, uint64_t uploadBytes, uint64_t uploadNs,
             uint64_t translations, uint64_t dkshLoads, uint64_t shaderNs) {
    static uint64_t lastNs = 0, lastWait = 0, lastMain = 0, lastPasses = 0, lastSteps = 0, lastHeld = 0, lastHits = 0;
    static uint64_t lastDraws = 0, lastUploads = 0, lastUploadBytes = 0, lastUploadNs = 0, lastTrans = 0, lastDksh = 0,
                    lastShaderNs = 0, lastFsCalls = 0, lastFsNs = 0, lastFsBytes = 0, lastVoices = 0;
    static PadState pad;
    static bool padReady = false;
    const uint64_t now = now_ns();
    const uint64_t wait = gx2::render_thread_wait_ns();
    const uint64_t mainTicks = g_mainTicks.load(std::memory_order_relaxed);
    const uint64_t passes = g_passes.load(std::memory_order_relaxed), steps = g_steps.load(std::memory_order_relaxed);
    const uint64_t held = g_held.load(std::memory_order_relaxed), hits = g_hits.load(std::memory_order_relaxed);
    uint64_t fsCalls = 0, fsNs = 0;
    fs_stats(fsCalls, fsNs);
    const uint64_t fsBytes = fs_read_bytes(), voices = ax_voices_acquired();
    const int want = g_want.load(std::memory_order_relaxed);
    const int hitMax = g_hitMax.exchange(0, std::memory_order_relaxed);
    if (want > 0 && lastNs) {
        if (!padReady) {
            padInitializeDefault(&pad);
            padReady = true;
        }
        padUpdate(&pad);
        if (!g_t0.load(std::memory_order_relaxed)) g_t0 = lastNs;
        auto c16 = [](uint64_t v) { return uint16_t(std::min<uint64_t>(v, 65535)); };
        auto c32 = [](uint64_t v) { return uint32_t(std::min<uint64_t>(v, 0xFFFFFFFFull)); };
        // the renderer's counters start again from 0 at its periodic stats: then the new count is the delta
        auto d = [](uint64_t cur, uint64_t last) { return cur >= last ? cur - last : cur; };
        Row r{};
        const uint64_t dt = now - lastNs, waited = wait - lastWait;
        r.tUs = c32((now - g_t0.load(std::memory_order_relaxed)) / 1000);
        r.dtUs = c32(dt / 1000);
        r.renderUs = c32((dt > waited ? dt - waited : 0) / 1000);
        r.mainUs = c32(ticks_ns(mainTicks - lastMain) / 1000);
        r.passes = c16(passes - lastPasses);
        r.steps = c16(steps - lastSteps);
        r.held = c16(held - lastHeld);
        r.hits = c16(hits - lastHits);
        r.hitMax = uint16_t(hitMax);
        r.pause = uint16_t(std::max(0, g_pauseNow.load(std::memory_order_relaxed)));
        r.draws = c32(d(draws, lastDraws));
        r.uploads = c32(d(uploads, lastUploads));
        r.uploadKiB = c32(d(uploadBytes, lastUploadBytes) >> 10);
        r.uploadUs = c32(d(uploadNs, lastUploadNs) / 1000);
        r.translations = c32(d(translations, lastTrans));
        r.dkshLoads = c32(d(dkshLoads, lastDksh));
        r.shaderUs = c32(d(shaderNs, lastShaderNs) / 1000);
        r.fsCalls = c32(fsCalls - lastFsCalls);
        r.fsUs = c32((fsNs - lastFsNs) / 1000);
        r.fsKiB = c32((fsBytes - lastFsBytes) >> 10);
        r.voices = c32(voices - lastVoices);
        r.buttons = padGetButtons(&pad);
        g_rows.push_back(r);
        if (g_want.fetch_sub(1) == 1) g_done.store(true, std::memory_order_release);
    }
    lastNs = now, lastWait = wait, lastMain = mainTicks, lastPasses = passes, lastSteps = steps, lastHeld = held,
    lastHits = hits, lastDraws = draws, lastUploads = uploads, lastUploadBytes = uploadBytes, lastUploadNs = uploadNs,
    lastTrans = translations, lastDksh = dkshLoads, lastShaderNs = shaderNs, lastFsCalls = fsCalls, lastFsNs = fsNs,
    lastFsBytes = fsBytes, lastVoices = voices;
}

void register_commands() {
    debugsrv::add_command("hittrace", "hittrace rec N        (test) N presented frames: times, logic steps, the game's pause "
                                      "timer, uploads, shaders, file reads, voices, buttons", command);
}

}  // namespace hittrace
