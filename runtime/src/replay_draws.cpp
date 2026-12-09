// (this fork, 9 Dec 2026) Replayed draws on in-between frames: see replay_draws.h. Ported from upstream
// ZeldaWWHDRecomp v0.6.1 runtime/src/cheapib/cheapib.cpp (modes 8 and 1; no B1/B2 Vulkan replay, no verify/census,
// no stage 2) and cheapib_shadow.cpp / shadow_views.h (#745, #748), MIT. Upstream's decomp port points became
// function hooks here (tools/recomp/hooks_perf.txt): fpcDw_Handler 025DE37C, collectJobs 027C1848, drawView 027C1AD8.
#include "replay_draws.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "guest_addr.h"
#include "ppc.h"
#include "runtime.h"

namespace interp {
uint64_t logic_steps();
}

namespace replay_draws {
namespace {

// HD's agl::RenderQueueManager (sGraphicsRenderer, data 101F95D0): its u16 flags at +0x1078. 0x200: update (027C106C)
// runs no layer jobs (the dependency graph's execute 0) and drawView (027C1AD8) calls the submitted commands again
// (drawRenderView rebuild 0); update clears it (& 0xFDEF).
constexpr uint32_t kRendererPtr = 0x101F95D0;
constexpr uint32_t kManagerFlags = 0x1078;
constexpr uint16_t kReplayFlag = 0x200;

int clamp_mode(int m) { return m == 1 || m == 8 ? m : 0; }
int initial_mode() {
    const char* e = getenv("WWHD_REPLAY_DRAWS");
    const int m = e && *e ? clamp_mode(atoi(e)) : 0;
    if (m) LOG("[replaydraws] WWHD_REPLAY_DRAWS=%d (test only): %s", m,
               m == 8 ? "ceiling, in-betweens repeat the logic frame" : "stage 1, the camera and the models patched");
    return m;
}

struct State {
    int mode = -1;               // (-1: not read yet)
    std::atomic<int> request{-1};
    bool in_frame = false;
    bool replay = false;         // the current (or last) frame is a replayed in-between
    bool have_logic = false;     // a logic pass with interpolation on drew in this mode
    std::atomic<bool> flag_set{false};  // after a replayed frame, until the next pass entry: the painter replays
    bool shadow = true;
    // counters (per report)
    uint64_t passes[3] = {};     // logic, in-between drawn in full, in-between replayed
    uint64_t steps = 0;
    std::atomic<uint64_t> skipped_draws{0}, skipped_jobs{0}, replayed_views{0};
} g;

uint32_t manager() {
    const uint32_t m = ld32(GD(kRendererPtr));
    return m >= 0x10000000 && m < 0x50000000 ? m : 0;
}
void set_replay_flag() {
    if (const uint32_t m = manager()) st16(m + kManagerFlags, ld16(m + kManagerFlags) | kReplayFlag);
}
void clear_replay_flag() {
    if (const uint32_t m = manager()) st16(m + kManagerFlags, ld16(m + kManagerFlags) & ~kReplayFlag);
}

void maybe_report() {
    if (++g.steps % 300) return;
    LOG("[replaydraws] mode %d per 300 steps: passes logic %llu, in-between full %llu, replayed %llu; draws skipped %llu, "
        "layer-job collections skipped %llu, views replayed %llu", g.mode, (unsigned long long)g.passes[0],
        (unsigned long long)g.passes[1], (unsigned long long)g.passes[2], (unsigned long long)g.skipped_draws.load(),
        (unsigned long long)g.skipped_jobs.load(), (unsigned long long)g.replayed_views.load());
    if (g.mode == 1) LOG("[replaydraws] %s", shadow_report().c_str());
    memset(g.passes, 0, sizeof g.passes);
    g.skipped_draws = 0;
    g.skipped_jobs = 0;
    g.replayed_views = 0;
}

}  // namespace

bool skip_draw_now() {
    if (!g.in_frame || !g.replay) return false;
    g.skipped_draws.fetch_add(1, std::memory_order_relaxed);
    return true;
}
bool painter_replay_now() {
    if (!g.flag_set.load(std::memory_order_acquire)) return false;
    return true;
}
void count_painter(bool view) { (view ? g.replayed_views : g.skipped_jobs).fetch_add(1, std::memory_order_relaxed); }

int mode() {
    if (g.mode < 0) g.mode = initial_mode();
    return g.mode;
}
bool stage1() { return mode() == 1; }
void request(int m) { g.request.store(clamp_mode(m)); }
void set_shadow(int on) { g.shadow = on != 0; }
std::string describe() {
    const int r = g.request.load();
    return "replaydraws " + std::to_string(mode()) + (r >= 0 ? " (" + std::to_string(r) + " from the next logic pass)" : "") +
           ", shadow prepass " + (g.shadow ? "on" : "off") +
           " (0 off, 8 ceiling: in-betweens repeat the logic frame, 1 stage 1: camera and models patched; test only)";
}

void pass_entry() {
    if (g.flag_set.load(std::memory_order_relaxed)) {
        clear_replay_flag();
        g.flag_set.store(false, std::memory_order_release);
    }
}

void frame_begin(bool hold, bool interp) {
    if (!hold) {  // (a mode change starts at a logic pass)
        const int r = g.request.exchange(-1);
        if (r >= 0 && r != mode()) {
            g.mode = r;
            g.have_logic = false;
            LOG("[replaydraws] mode %d from step %llu", r, (unsigned long long)interp::logic_steps());
        }
    }
    if (!on()) {
        g.replay = false;
        return;
    }
    g.replay = hold && interp && g.have_logic;
    g.passes[!hold ? 0 : g.replay ? 2 : 1]++;
    if (g.replay) set_replay_flag();  // (update, in the frame: no layer jobs)
    g.in_frame = true;
}

void frame_end(bool hold, bool interp) {
    g.in_frame = false;
    if (!on()) return;
    if (!hold) {
        g.have_logic = interp;
        maybe_report();
    }
    if (g.replay) {
        set_replay_flag();  // (update cleared it; drawView calls the submitted commands again)
        g.flag_set.store(true, std::memory_order_release);
    }
}

bool replaying() { return g.replay && g.in_frame; }

// ---- the HD shadow prepass on replayed in-betweens (upstream cheapib_shadow.cpp, shadow_views.h; #745, #748)
//
// The HD shadow layer (hdLayerShadow_c, drawShadowPass 02736C10) paints in its layer job: pass 0 fits the cascades to
// the camera, fills the shadow environment block and renders the shadow maps; pass 2 fills the screen-space shadow
// prepass's uniforms (ShadowPrePass::updateUniforms 0278FF3C, the layer's renderer +0x15D4): the camera's view and
// projection, and the cascade matrices times the view. A replayed in-between runs no layer job, so its depth (drawn
// with this pass's camera) would be looked up with the logic pass's view: the shadows would move with the camera
// within a step and jump back at the next logic pass. The shadow maps and the environment block are world-space: they
// stay the logic pass's. A replayed in-between whose layer view differs from the one the prepass uniforms hold runs
// drawShadowPass's pass 2 again (a render info with mPass 2), with the logic pass's uniform halves set for the call
// (ShadowPrePass::swapBuffers, per-frame child 10, flips them on every pass) and put back after it.
namespace {
constexpr uint32_t kDrawShadowPass = 0x02736C10;
constexpr uint32_t kDefaultView = 0x104A2098;  // sLayerShadowDefaultView
constexpr uint32_t kPrePass = 0x15D4, kFrameCount = 0x1CC, kFrames = 0x1D0, kFrameSize = 0x1970;
constexpr uint32_t kBuffers = 3, kBufferSize = 0x1C, kCpuData = 4, kMaxFrames = 2;
constexpr uint32_t kViewPtr = 0x48, kFlags = 0x50, kOwnView = 0x84;
constexpr uint32_t kViewWords = 12;  // hdLayerMatrix_c: a 3x4 view matrix
using View = std::array<uint32_t, kViewWords>;

uint32_t layer_view(uint32_t layer) {
    const uint32_t flags = ld32(layer + kFlags), view_ptr = ld32(layer + kViewPtr);
    if ((flags & 0xC0) == 0xC0) return layer + kOwnView;
    return view_ptr ? view_ptr : GD(kDefaultView);
}
View view_of(uint32_t layer) {
    View out;
    memcpy(out.data(), ppc_ptr(layer_view(layer)), sizeof out);
    return out;
}

struct Halves {
    uint32_t frames = 0, n = 0;
    uint32_t cpu[kMaxFrames][kBuffers] = {};
};
Halves read_halves(uint32_t layer) {
    Halves h;
    const uint32_t pp = layer + kPrePass, frames = ld32(pp + kFrames), n = ld32(pp + kFrameCount);
    if (frames < 0x10000000 || frames >= 0x50000000 || n == 0) return h;
    h.frames = frames;
    h.n = n < kMaxFrames ? n : kMaxFrames;
    for (uint32_t f = 0; f < h.n; f++)
        for (uint32_t b = 0; b < kBuffers; b++) h.cpu[f][b] = ld32(frames + f * kFrameSize + b * kBufferSize + kCpuData);
    return h;
}
void write_halves(const Halves& h) {
    for (uint32_t f = 0; f < h.n; f++)
        for (uint32_t b = 0; b < kBuffers; b++) st32(h.frames + f * kFrameSize + b * kBufferSize + kCpuData, h.cpu[f][b]);
}

struct Layer {
    uint32_t layer = 0;
    uint64_t step = ~0ull;  // the logic step of the paint that filled the prepass uniforms
    View view{};
    Halves halves;
};
struct Shadow {
    std::mutex mu;  // (the layers paint on the HD render threads)
    std::vector<Layer> layers;
    uint64_t noted = 0, passes = 0, same = 0, stale = 0, reruns = 0, swapped = 0;
    double us = 0;
} s;
constexpr size_t kMaxLayers = 8;
}  // namespace

bool shadow_on() { return stage1() && g.shadow; }

void shadow_note(uint32_t layer, uint32_t pass) {
    if (pass != 2 || !shadow_on()) return;
    const View v = view_of(layer);
    const Halves h = read_halves(layer);
    const uint64_t step = interp::logic_steps();
    std::lock_guard<std::mutex> lk(s.mu);
    Layer* l = nullptr;
    for (Layer& x : s.layers)
        if (x.layer == layer) l = &x;
    if (!l) {
        if (s.layers.size() >= kMaxLayers) s.layers.clear();
        s.layers.push_back({});
        l = &s.layers.back();
        l->layer = layer;
    }
    l->step = step;
    l->view = v;
    l->halves = h;
    s.noted++;
}

void shadow_rerun(Cpu* c) {
    if (!shadow_on()) return;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<Layer> todo;
    {
        std::lock_guard<std::mutex> lk(s.mu);
        s.passes++;
        const uint64_t step = interp::logic_steps();
        for (const Layer& l : s.layers) {
            if (l.step != step) { s.stale++; continue; }
            if (view_of(l.layer) == l.view) { s.same++; continue; }
            todo.push_back(l);
        }
    }
    if (todo.empty()) return;
    Cpu cc = *c;
    const uint32_t info = ((cc.r[1] - 0x100) & ~0x3Fu);  // guest scratch below the stack pointer: the render info
    cc.r[1] = info - 0x100;
    uint64_t swapped = 0;
    for (const Layer& l : todo) {
        const Halves now = read_halves(l.layer);
        const Halves& logic = l.halves;
        const bool swap = now.frames == logic.frames && now.n == logic.n && memcmp(now.cpu, logic.cpu, sizeof now.cpu) != 0;
        if (swap) {  // (swapBuffers ran since: the logic pass's halves for the call)
            write_halves(logic);
            swapped++;
        }
        for (uint32_t k = 0; k < 0x20; k += 4) st32(info + k, 0);
        st32(info, 2);  // hdFilterRenderInfo_c::mPass
        guest_call(&cc, kDrawShadowPass, {l.layer, info});  // (through interp_fx's hook: noted with this view)
        if (swap) {
            write_halves(now);
            std::lock_guard<std::mutex> lk(s.mu);  // (the note keeps the logic pass's halves for the next in-between)
            for (Layer& x : s.layers)
                if (x.layer == l.layer) x.halves = logic;
        }
    }
    std::lock_guard<std::mutex> lk(s.mu);
    s.reruns += todo.size();
    s.swapped += swapped;
    s.us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
}

std::string shadow_report() {
    std::lock_guard<std::mutex> lk(s.mu);
    char b[320];
    snprintf(b, sizeof b, "shadow prepass: %llu replayed passes, %llu layers painted again (%.1f us each; into the logic "
             "pass's swapped halves %llu), %llu with the view unchanged, %llu not painted in the step; %llu paints noted",
             (unsigned long long)s.passes, (unsigned long long)s.reruns, s.reruns ? s.us / s.reruns : 0.0,
             (unsigned long long)s.swapped, (unsigned long long)s.same, (unsigned long long)s.stale,
             (unsigned long long)s.noted);
    s.noted = s.passes = s.same = s.stale = s.reruns = s.swapped = 0;
    s.us = 0;
    return b;
}

}  // namespace replay_draws

// ---- the hooks (tools/recomp/hooks_perf.txt)
// fpcDw_Handler (025DE37C, called once a frame from fpcM_Management 025DF948): every process's Draw. Skipped on a
// replayed in-between (the caller does not use its result).
extern "C" void f_025DE37C_orig(Cpu* c);
extern "C" void hook_025DE37C(Cpu* c) {
    if (replay_draws::on() && replay_draws::skip_draw_now()) return;
    f_025DE37C_orig(c);
}
// agl::RenderQueueManager::collectJobs (027C1848): no layer jobs while the painter replays
extern "C" void f_027C1848_orig(Cpu* c);
extern "C" void hook_027C1848(Cpu* c) {
    if (replay_draws::painter_replay_now()) {
        replay_draws::count_painter(false);
        return;
    }
    f_027C1848_orig(c);
}
// agl::RenderQueueManager::drawView (027C1AD8): while the painter replays, the manager's flag 0x200 for the call (the
// game's own "call the submitted commands again"); update, which runs before it in the painter, cleared it
extern "C" void f_027C1AD8_orig(Cpu* c);
extern "C" void hook_027C1AD8(Cpu* c) {
    if (!replay_draws::painter_replay_now()) {
        f_027C1AD8_orig(c);
        return;
    }
    replay_draws::count_painter(true);
    const uint32_t m = c->r[3];
    const uint16_t before = ld16(m + 0x1078);
    st16(m + 0x1078, before | 0x200);
    f_027C1AD8_orig(c);
    if (!(before & 0x200)) st16(m + 0x1078, ld16(m + 0x1078) & ~0x200);
}
