// Targeting trim shares its table write with camera modes 1 and 3. Record provenance
// there, then change only the Vista height operand in CalcTrimSize. Scripted trim,
// forced trim and all other modes continue through the original instructions.
#include "mods.h"
#include "targeting_letterbox.h"
#include "runtime.h"
#include "guest_addr.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <vector>

extern "C" void f_02515280_orig(Cpu*);
extern "C" void f_024FBF9C_orig(Cpu*);

namespace {
std::atomic<bool> enabled{[]{const char* e = std::getenv("WWHD_TARGET_LETTERBOX"); return !e || std::atoi(e) != 0;}()};
uint32_t normal_camera = 0;
uint64_t normal_step = ~0ull;
// (local) the camera whose trim normal play's targeting write set last (modes 1 and 2, size 1), kept until another
// write replaces it: an explicit or event trim, or the same table write with another size. (normal_camera above holds
// only within the step of that write, and the trim is not written again every step while targeting continues.)
uint32_t targeting_trim_camera = 0;
uint32_t g_trim_camera = 0;  // (local) the camera of the last trim calculation
// (local, 2026-12-02) the camera whose size-2 trim a removed launch set; kept while that trim stays (size 2, mode 10 or
// 11), cleared when it changes or an explicit or event trim replaces it (targeting_letterbox.h suppress_launch)
uint32_t launch_trim_camera = 0;
mods::targeting_letterbox::Context context(uint32_t camera) {
    const uint32_t play = GD(0x1046F0B0);
    const uint32_t attention = play + 0x5804;
    const uint8_t lock_state = ld8(attention + 0x18);
    const uint32_t target = ld32(camera + 0x12C);
    const uint32_t count = ld32(attention + 0xD4), index = ld32(attention + 0xD8);
    const uint32_t selected_pid = count <= 8 && index < count
        ? ld32(attention + 0x54 + index * 16 + 12) : UINT32_MAX;
    // Mode 2 also follows a returning boomerang or a forced camera target. Require
    // the actual selected lock-on actor, not just a non-null camera target and
    // state 2 (whose native LockonTruth additionally requires a live target).
    const bool selected = target && (lock_state == 1 || lock_state == 2) &&
        selected_pid != UINT32_MAX && selected_pid == ld32(target + 4);
    const uint32_t mode = ld32(camera + 0x13C);
    return {ld32(camera + 0x600), mode,
            ld8(play + 0x5292) != 0,
            ld32(play + 0x52E4) != 0 || (ld32(camera + 0x510) & 0x20000000u) != 0,
            ld8(play + 0x5CEA) != 0,
            selected,
            targeting_trim_camera == camera,  // (local: the provenance kept, was normal_camera within its step)
            lock_state == 1 || lock_state == 2,  // (local) targeting now
            // (local) the aim and launch bars, as defaultTriming decides them (player 0's status; no forced trim)
            static_cast<int32_t>(ld32(camera + 0x604)) < 0 &&
                mods::targeting_letterbox::aim_bars(mode, ld32(play + 0x5CD8)),
            static_cast<int32_t>(ld32(camera + 0x604)) < 0 &&
                mods::targeting_letterbox::launch_bars(mode, ld32(play + 0x5CD8)),
            launch_trim_camera == camera && (mode == 10 || mode == 11),
            // (local, 2026-12-04) Link's item scene (targeting_letterbox.h item_scene; play +0x5B34: Link)
            mods::targeting_letterbox::item_scene(ld32(camera + 0x510), ld32(camera + 0x414), ld32(camera + 0x410),
                                                  ld32(play + 0x5B34) ? ld32(ld32(play + 0x5B34) + 4) : 0)};
}
// (local, 2026-12-01) bars the mod leaves (mod on, bars of trim size 1 or 2, not removed): camera mode and flags, once
// per change, so a new case is easy to name. Cutscenes and events show here too (event 1 or scripted 1).
void log_kept(uint32_t camera, const mods::targeting_letterbox::Context& state) {
    static uint64_t last = ~0ull;
    const uint32_t play = GD(0x1046F0B0), status0 = ld32(play + 0x5CD8);
    const int32_t force = static_cast<int32_t>(ld32(camera + 0x604));
    const uint64_t key = uint64_t(ld32(camera + 0x414) & 0xFF) << 56 | uint64_t(state.size & 0xFF) << 48 | uint64_t(state.mode & 0xFFFF) << 32 |
                         uint64_t(status0 & (mods::targeting_letterbox::kAimStatus | mods::targeting_letterbox::kLaunchStatus)) << 8 |
                         state.event | state.scripted << 1 | state.minigame << 2 | state.attention << 3 | state.normal_write << 4 |
                         (force >= 0) << 5;
    if (key == last) return;
    last = key;
    // (local, 2026-12-10) and the scripted camera's type and requester (Link's or not), to name a new item scene
    const uint32_t link = ld32(play + 0x5B34);
    LOG("[letterbox] bars kept: trim size %u, camera mode %u, player status0 %08X status1 %08X, event %u scripted %u "
        "minigame %u attention %u targeting write %u, forced trim %d, camera type %02X by Link %u",
        state.size, state.mode, status0, ld32(play + 0x5CDC), state.event, state.scripted, state.minigame, state.attention,
        state.normal_write, force, ld32(camera + 0x414),
        link != 0 && ld32(camera + 0x410) == ld32(link + 4));
}
}
namespace mods {
bool letterbox_while_targeting() { return enabled.load(std::memory_order_relaxed); }
void set_letterbox_while_targeting(bool on) { enabled.store(on, std::memory_order_relaxed); }
// (local) The camera's own sound for the letterbox shift (heard when the right stick moves the camera while targeting)
// is muted with the bars: the sound the trim code starts at 024FF014 (through an mDoAud start wrapper, interp.cpp),
// whenever the same rule that removes the bars holds (targeting_letterbox.h targeting_bars) and the bars are off.
bool letterbox_mute_se(int fn, Cpu* c) {
    if (fn == 0 || letterbox_while_targeting() || !g_trim_camera) return false;
    // the camera's letterbox shift sound only (its call in the trim code); everything else plays
    if (c->lr - 4 != GC(0x024FF014)) return false;
    const auto state = context(g_trim_camera);
    return targeting_letterbox::targeting_bars(state) || targeting_letterbox::suppress_launch(false, state);
}
}
using namespace mods;
namespace {
// Headless integration aid, matching the other timed camera/input test controls.
void test_toggle() {
    struct Toggle { double at; bool on; };
    static const auto toggles = [] {
        std::vector<Toggle> result;
        const char* e = std::getenv("WWHD_TEST_TARGET_LETTERBOX");
        while (e && *e) {
            double at; int on, n = 0;
            if (std::sscanf(e, "%lf:%d%n", &at, &on, &n) != 2 || (on != 0 && on != 1)) break;
            result.push_back({at, on != 0}); e += n;
            if (*e != ',') break;
            ++e;
        }
        return result;
    }();
    static size_t next = 0;
    while (next < toggles.size() && game_time() >= toggles[next].at) {
        set_letterbox_while_targeting(toggles[next].on);
        trace("trim toggle: time %.6f enabled %u", game_time(), toggles[next].on);
        ++next;
    }
}
}
// Explicit scripted trim requests and normal-play default trim are separate paths.
// Keep the original calls and their register/memory results intact while measuring.
extern "C" void hook_02515280(Cpu* c) {
    normal_camera = 0;
    if (c->r[3] == targeting_trim_camera) targeting_trim_camera = 0;  // (local) a scripted trim replaces it
    if (c->r[3] == launch_trim_camera) launch_trim_camera = 0;
    if (trace_on() && c->r[4] == 1) {
        const uint32_t camera = c->r[3];
        trace("trim explicit: caller %08X camera %08X mode %u event %u target %08X height %.6f",
              c->lr - 4, camera, ld32(camera + 0x13C), ld8(GD(0x1046F0B0) + 0x5292),
              ld32(camera + 0x12C), ldf32(camera + 0x5FC));
    }
    f_02515280_orig(c);
}
extern "C" void hook_024FBF9C(Cpu* c) {
    test_toggle();
    normal_camera = 0;
    const uint32_t camera = c->r[3];
    const uint32_t caller = c->lr - 4;
    const int32_t force = static_cast<int32_t>(ld32(camera + 0x604));
    f_024FBF9C_orig(c);
    if (trace_on()) {
        trace("trim default: caller %08X camera %08X mode %u event %u target %08X force %d size %u height %.6f",
              caller, camera, ld32(camera + 0x13C), ld8(GD(0x1046F0B0) + 0x5292),
              ld32(camera + 0x12C), force, ld32(camera + 0x600), ldf32(camera + 0x5FC));
    }
}

extern "C" void site_024FF8C0(Cpu* c) {
    g_trim_camera = c->r[31];  // (local) the camera whose trim is computed (letterbox_mute_se)
    // (local) the trim is no longer Vista: targeting is over, and its provenance ends (suppress_any_target)
    if (c->r[31] == targeting_trim_camera && ld32(c->r[31] + 0x600) != 1) targeting_trim_camera = 0;
    // (local) the launch's size 2 is gone (another size, or the camera left modes 10 and 11)
    if (c->r[31] == launch_trim_camera) {
        const uint32_t mode = ld32(c->r[31] + 0x13C);
        if (ld32(c->r[31] + 0x600) != 2 || (mode != 10 && mode != 11)) launch_trim_camera = 0;
    }
    if (!trace_on()) return;
    const uint32_t camera = c->r[31];
    const auto state = context(camera);
    trace("trim calc: camera %08X mode %u event %u scripted %u minigame %u target %u normal %u size %u height %.6f",
          camera, state.mode, state.event, state.scripted, state.minigame, state.target,
          state.normal_write, state.size, ldf32(camera + 0x5FC));
}

static void event_trim(Cpu* c) {
    normal_camera = 0;
    if (c->r[31] == targeting_trim_camera) targeting_trim_camera = 0;  // (local) an event trim replaces it
    if (c->r[31] == launch_trim_camera) launch_trim_camera = 0;
    if (trace_on() && c->r[5] == 1) trace("trim event VISTA: camera %08X mode %u event %u",
        c->r[31], ld32(c->r[31] + 0x13C), ld8(GD(0x1046F0B0) + 0x5292));
}
extern "C" void site_024FF4C0(Cpu* c) { event_trim(c); }
extern "C" void site_024FF4E4(Cpu* c) { event_trim(c); }


// Immediately before the shared table-result store. The native force/player gates
// have already passed. Mode 2 is native lock-on; mode 1 is attention without a target.
extern "C" void site_024FC080(Cpu* c) {
    const uint32_t mode = ld32(c->r[31] + 0x13C);
    if (c->r[3] == 1 && mode == 2) {
        normal_camera = c->r[31];
        normal_step = step();
    }
    // (local) any targeting (mode 1: L held without a lock; mode 2: lock-on) setting the Vista trim; another size from
    // the same write ends it
    if (c->r[3] == 1 && (mode == 1 || mode == 2)) targeting_trim_camera = c->r[31];
    else if (c->r[31] == targeting_trim_camera) targeting_trim_camera = 0;
}
// (local, 2026-12-01) Before size-2 target - old height (f12 = camera +0x7A8; the event and 101D6010 checks before it
// already passed): the grappling hook's launch bars (targeting_letterbox.h launch_bars). Default-on changes nothing.
extern "C" void site_024FF93C(Cpu* c) {
    const uint32_t camera = c->r[31];
    const auto state = context(camera);
    const bool suppressed = targeting_letterbox::suppress_launch(letterbox_while_targeting(), state);
    // (local, 2026-12-04) Link's item scenes (targeting_letterbox.h suppress_item_scene)
    const bool item = !suppressed && targeting_letterbox::suppress_item_scene(letterbox_while_targeting(), state);
    if (suppressed || item) c->f[12].ps0 = c->f[12].ps1 = 0.0;
    if (item) {
        // once per scene: a gap of more than one logic step since the last call starts a new one (first 20)
        static uint64_t last_step = ~0ull;
        static unsigned logged = 0;
        const uint64_t now = step();
        if ((last_step == ~0ull || now > last_step + 1) && logged < 20) {
            ++logged;
            LOG("[letterbox] item scene bars removed: camera type %02X, camera mode %u, player status1 %08X",
                ld32(camera + 0x414), state.mode, ld32(GD(0x1046F0B0) + 0x5CDC));
        }
        last_step = now;
    }
    // (local) a removed launch's size 2 stays removed while it stays in place (hanging or swinging on the grapple)
    if (suppressed && state.launch) launch_trim_camera = camera;
    else if (!suppressed && camera == launch_trim_camera) launch_trim_camera = 0;
    static uint32_t last = ~0u;
    const uint32_t status0 = ld32(GD(0x1046F0B0) + 0x5CD8);
    const uint32_t now = suppressed ? (state.mode << 24 | (status0 & (targeting_letterbox::kAimStatus | targeting_letterbox::kLaunchStatus))) : 0;
    if (now != last) {
        last = now;
        if (now) LOG("[letterbox] launch bars removed: camera mode %u, player status0 %08X", now >> 24, status0);
    }
    if (!letterbox_while_targeting() && !suppressed && !item) log_kept(camera, state);
}
// Before Vista target - old height. Default-on does not change a guest register or byte.
extern "C" void site_024FF980(Cpu* c) {
    const uint32_t camera = c->r[31];
    const auto state = context(camera);
    // (local) any targeting, not only a locked-on target (targeting_letterbox.h suppress_any_target)
    const bool suppressed = targeting_letterbox::suppress_any_target(letterbox_while_targeting(), state);
    if (suppressed) {
        c->f[11].ps0 = c->f[11].ps1 = 0.0;
    }
    // (local) the aim bars removed: which mode and aim, once per change (what else shares the trigger)
    {
        static uint32_t last = ~0u;
        const uint32_t now = suppressed && state.aim ? (state.mode << 24 | (ld32(GD(0x1046F0B0) + 0x5CD8) & targeting_letterbox::kAimStatus)) : 0;
        if (now != last) {
            last = now;
            if (now) LOG("[letterbox] aim bars removed: camera mode %u, aim status %05X", now >> 24, now & 0xFFFFFF);
        }
    }
    if (!letterbox_while_targeting() && state.size == 1 && !suppressed) log_kept(camera, state);
    // (local) the bars stay while it looks like targeting: say why, once per change (event, scripted or minigame)
    if (!letterbox_while_targeting() && state.size == 1 && !suppressed &&
        (state.normal_write || state.attention || state.mode == 12)) {
        static uint32_t last = ~0u;
        const uint32_t why = state.event | state.scripted << 1 | state.minigame << 2 | state.attention << 3 |
                             (state.mode & 0xFF) << 8;
        if (why != last) {
            last = why;
            LOG("[letterbox] bars kept while targeting: event %u scripted %u minigame %u attention %u mode %u",
                state.event, state.scripted, state.minigame, state.attention, state.mode);
        }
    }
    if (trace_on()) trace("trim vista: camera %08X mode %u event %u scripted %u target %u normal %u suppressed %u height %.6f",
        camera, state.mode, state.event, state.scripted, state.target, state.normal_write, suppressed,
        ldf32(camera + 0x5FC));
    normal_camera = 0;
}
