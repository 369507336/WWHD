// (this fork, 2026-12-03) the controller-lost pause (controller_lost_switch.h)
#include "controller_lost_switch.h"

#include <switch.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>

#include "../runtime.h"
#include "input_switch.h"

namespace controller_lost {
namespace {
std::mutex g_mu;
std::condition_variable g_cv;
std::atomic<bool> g_want{false};  // the host asks the game's thread to hold
bool g_held = false;              // the game's thread is held (g_mu)
std::atomic<bool> g_mute{false}, g_holding{false};
std::atomic<int> g_test{0};  // a test request (ctrlscreen): version << 8 | mode << 4 | flag1 << 2 | single << 1 | 1

constexpr uint64_t kLostNs = 1'000'000'000ull;    // no controller for this long
constexpr uint64_t kSettleNs = 2'000'000'000ull;  // after a dock / undock or a return to the front: no screen

uint64_t now_ns() { return armTicksToNs(armGetSystemTick()); }

// read when first needed: the [dev] section is applied after the static initialisers
bool enabled() {
    static const bool on = [] {
        const char* e = std::getenv("WWHD_CONTROLLER_PAUSE");
        const bool v = !e || std::atoi(e) != 0;  // on by default (a player fix); 0 turns it off
        LOG("[controller] controller-lost pause %s (WWHD_CONTROLLER_PAUSE)", v ? "on" : "off");
        return v;
    }();
    return on;
}

// the system's controller applet once, as libnx's hidLaShowControllerSupport launches it (applet 0x0C, private arg
// then the arg) but with the private arg's flag1 as asked (the pause sets it: see host_tick), each step's result
// logged: libnx folds a cancelled, abnormal or unexpected exit and the applet's own result word into one code
// (0x5D59). version 0: libnx's choice for this system (8 on 11.0.0+).
Result show_screen(int version, bool single, bool flag1 = false, int mode = 0) {
    HidLaControllerSupportArg arg;
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_min = 1;
    arg.hdr.player_count_max = 1;
    arg.hdr.enable_single_mode = single ? 1 : 0;  // one player: handheld, a Joy-Con pair or a Pro Controller
    HidLaControllerSupportArgPrivate priv{};
    priv.private_size = sizeof priv;
    priv.arg_size = sizeof arg;
    priv.flag1 = flag1 ? 1 : 0;
    priv.mode = u8(mode);  // 0 ShowControllerSupport, 1 the strap guide (tests)
    priv.controller_support_caller = HidLaControllerSupportCaller_Application;
    u32 styles = 0;
    HidNpadJoyHoldType hold = HidNpadJoyHoldType_Vertical;
    const Result rs = hidGetSupportedNpadStyleSet(&styles), rh = hidGetNpadJoyHoldType(&hold);
    priv.npad_style_set = styles;
    priv.npad_joy_hold_type = hold;
    const u32 la_version = version > 0 ? u32(version) : hosversionAtLeast(11, 0, 0) ? 8 : 7;
    LOG("[controller] controller applet: mode %d, flag1 %d, version %u, single mode %d, style set 0x%x (rc 0x%x), hold type %d (rc 0x%x), "
        "arg %zu bytes, system %u.%u.%u", mode, int(flag1), la_version, int(single), styles, rs, int(hold), rh, sizeof arg,
        HOSVER_MAJOR(hosversionGet()), HOSVER_MINOR(hosversionGet()), HOSVER_MICRO(hosversionGet()));
    AppletHolder h;
    Result rc = appletCreateLibraryApplet(&h, AppletId_LibraryAppletController, LibAppletMode_AllForeground);
    if (R_FAILED(rc)) {
        LOG("[controller] controller applet: create failed, rc 0x%x", rc);
        return rc;
    }
    LibAppletArgs common;
    libappletArgsCreate(&common, la_version);
    libappletArgsSetPlayStartupSound(&common, false);
    const char* step = "args";
    if (R_SUCCEEDED(rc = libappletArgsPush(&common, &h)) && (step = "private arg", true) &&
        R_SUCCEEDED(rc = libappletPushInData(&h, &priv, sizeof priv)) && (step = "arg", true) &&
        R_SUCCEEDED(rc = libappletPushInData(&h, &arg, sizeof arg)) && (step = "start", true) &&
        R_SUCCEEDED(rc = appletHolderStart(&h))) {
        const uint64_t t0 = now_ns();
        appletHolderJoin(&h);
        const LibAppletExitReason reason = appletHolderGetExitReason(&h);
        HidLaControllerSupportResultInfoInternal out{};
        size_t got = 0;
        const Result ro = libappletPopOutData(&h, &out, sizeof out, &got);
        LOG("[controller] controller applet ended after %.2f s: exit reason %d (0 normal, 1 cancelled, 2 abnormal, "
            "10 unexpected); reply rc 0x%x, %zu bytes, players %d, id %u, result word 0x%x",
            (now_ns() - t0) / 1e9, int(reason), ro, got, int(out.info.player_count), out.info.selected_id, out.res);
        rc = reason != LibAppletExitReason_Normal || R_FAILED(ro) || out.res
                 ? MAKERESULT(Module_Libnx, LibnxError_LibAppletBadExit) : 0;
    } else
        LOG("[controller] controller applet: %s failed, rc 0x%x", step, rc);
    appletHolderClose(&h);
    return rc;
}

// the system's controller screen until a controller is connected; false if it could not be shown (or was left
// without a controller)
bool ask(bool (*connected_now)(), int version, bool single, bool flag1, int mode) {
    for (int tries = 0; tries < 10; tries++) {
        const Result rc = show_screen(version, single, flag1, mode);
        // the controller the screen connected shows up within a moment
        for (int i = 0; i < 50; i++) {
            if (connected_now()) return true;
            svcSleepThread(10'000'000ll);
        }
        if (R_FAILED(rc)) return false;  // never a frozen game without a screen
    }
    return false;
}

// pause the game at its frame boundary, mute it, show the screen, run again; false if the screen failed
bool pause_and_ask(bool (*connected_now)(), int version, bool single, bool flag1 = false, int mode = 0) {
    g_holding = true;
    g_mute = true;
    bool held;
    {
        std::unique_lock<std::mutex> lk(g_mu);
        g_want.store(true, std::memory_order_release);
        held = g_cv.wait_for(lk, std::chrono::milliseconds(250), [] { return g_held; });
    }
    if (!held) LOG("[controller] the game's thread did not reach its frame boundary in 250 ms: the screen opens anyway");
    input::stop_rumble();
    const uint64_t t0 = now_ns();
    const bool ok = ask(connected_now, version, single, flag1, mode);
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_want.store(false, std::memory_order_release);
    }
    g_cv.notify_all();
    g_mute = false;
    g_holding = false;
    LOG("[controller] the game runs again after %.1f s (%s)", (now_ns() - t0) / 1e9,
        ok ? "a controller is connected" : "no controller; the screen is not shown again until one connects");
    return ok;
}
}  // namespace

bool muted() { return g_mute.load(std::memory_order_relaxed); }
bool holding() { return g_holding.load(std::memory_order_relaxed); }
void test_request(int version, bool single, bool flag1, int mode) {
    g_test = version << 8 | (mode & 15) << 4 | (flag1 ? 4 : 0) | (single ? 2 : 0) | 1;
}

void game_frame() {
    if (!g_want.load(std::memory_order_acquire)) return;
    BlockingScope b;  // the emulated core is given up while held (as GX2DrawDone)
    std::unique_lock<std::mutex> lk(g_mu);
    g_held = true;
    g_cv.notify_all();
    g_cv.wait(lk, [] { return !g_want.load(std::memory_order_acquire); });
    g_held = false;
}

bool host_tick(bool connected, bool blocked, bool (*connected_now)()) {
    static uint64_t lost_since = 0, settle_until = 0;
    static bool given_up = false;  // the screen failed: not again until a controller has been connected
    static AppletOperationMode mode = appletGetOperationMode();
    static bool focused = true;
    // a test (debug command ctrlscreen): the same pause and screen now, whatever is connected
    if (const int t = g_test.exchange(0)) {
        LOG("[controller] test: the pause and the controller screen");
        pause_and_ask(connected_now, t >> 8, (t & 2) != 0, (t & 4) != 0, (t >> 4) & 15);
        settle_until = now_ns() + kSettleNs;
        lost_since = 0;
        return true;
    }
    const uint64_t t = now_ns();
    // a handheld / docked change, or the game back in front (HOME menu, sleep), drops the controllers for a moment
    if (const AppletOperationMode m = appletGetOperationMode(); m != mode) mode = m, settle_until = t + kSettleNs;
    const bool f = appletGetFocusState() == AppletFocusState_InFocus;
    if (f && !focused) settle_until = t + kSettleNs;
    focused = f;
    if (connected) given_up = false;
    if (connected || blocked || !focused || t < settle_until || given_up || !enabled()) {
        lost_since = 0;
        return false;
    }
    if (!lost_since) {
        lost_since = t;
        return false;
    }
    if (t - lost_since < kLostNs) return false;
    lost_since = 0;
    LOG("[controller] no controller for 1 s: the game pauses, the system's controller screen opens");
    // flag1 set: without it (libnx's application call, hidLaShowControllerSupport) the applet ends at once with its
    // "cancelled" word (2), before it draws (3 Dec 2026, system 20.0.0 under kaiHEN, versions 8 to 10 alike)
    if (!pause_and_ask(connected_now, 0, true, true)) given_up = true;
    // the screen gave the game back to the front: no new attempt straight away
    settle_until = now_ns() + kSettleNs;
    return true;
}
bool pause_on() { return enabled(); }  // (Changes tab)
}  // namespace controller_lost
