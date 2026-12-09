// The game's debug server commands (debug_switch.h). The client is tools/switch/wwhd_debug.py; docs/debug-server.md.
#include "debug_switch.h"

#include <switch.h>

#include <arpa/inet.h>
#include <dirent.h>
#include <malloc.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "../build_info.h"
#include "../gfx/switch_renderer.h"
#include "../gfx/deko/frame_pacing.h"
#include "../game_clock.h"
namespace gx2 { extern uint32_t g_render_thread_handle; }  // (gx2_core.cpp: rtcores)
#include "../mods/mods.h"
#include "../interp.h"  // (2026-12-09) the shadow triage commands
#include "../mods/warps.h"
#include "../runtime.h"
#include "../overlay/hostui.h"
#include "debug_server.h"
#include "cores_switch.h"
#include "prepare_graphics_switch.h"
#include "shader_scan_switch.h"
#include "background_shaders_switch.h"
#include "audio_guard_switch.h"
#include "thread_sampler.h"
#include "bench_switch.h"
#include "../framehash.h"  // (10 Dec 2026)
#include "hittrace_switch.h"
#include "controller_lost_switch.h"
#ifdef WWHD_PGO_GEN
namespace pgo { void register_commands(); }
#endif  // (this fork) the performance test
#include "shader_wait_switch.h"
#include "host.h"
#include "settings_switch.h"
#include "mods/readout.h"  // (this fork) camprobe, heaps
#include "minus_map_switch.h"  // (this fork) mapstate

namespace render { uint64_t frame_count(); }
namespace envlight { void request(int mode); std::string describe(); }  // (this fork, option B) interp_envlight.cpp
#include "../replay_draws.h"  // (this fork, 9 Dec) replayed draws on in-between frames
namespace threads { std::string fast_send(int mode); }  // (this fork, campaign D) threads.cpp
namespace interp { std::string fast_interp_cmd(int mode); }  // (this fork, campaign F) interp.cpp
namespace interp { std::string docked_vrr_cmd(int mode); }  // (local, 2026-12-05) interp.cpp
extern "C" int wwhd_fast_psq;                                    // (this fork, campaign G) espresso_fp.c
extern "C" unsigned long long wwhd_fast_psq_n[2], wwhd_fast_psq_bad[2];
extern "C" int wwhd_fast_mtx;                                    // (this fork, campaign C) ppc_mtx.c
extern "C" unsigned long long wwhd_fast_mtx_n[1], wwhd_fast_mtx_bad[1], wwhd_fast_mtx_diff[1];

#ifdef WWHD_HEAP_CENSUS
namespace heap_census {
void register_commands();
}
#endif

extern "C" {
extern int __system_argc;
extern char** __system_argv;
}

namespace debug_switch {
namespace {
std::atomic<bool> g_quit{false};
int g_port = 0;
bool g_running = false;
constexpr int kPort = 6543;

std::string ip_text() {
    in_addr a;
    a.s_addr = uint32_t(gethostid());  // libnx: the console's address on the network (nifm), network order
    return inet_ntoa(a);
}

bool game_running() { return render::frame_count() > 0; }  // guest memory and the game's data are there

// battery charge, charger and mode (psm), e.g. "72%, on battery, handheld": to know before a long test on the console
std::string power_text() {
    static const bool psm = R_SUCCEEDED(psmInitialize());
    u32 percent = 0;
    PsmChargerType charger = PsmChargerType_Unconnected;
    if (!psm || R_FAILED(psmGetBatteryChargePercentage(&percent)) || R_FAILED(psmGetChargerType(&charger))) return "unknown";
    return std::to_string(percent) + "%, " + (charger == PsmChargerType_Unconnected ? "on battery" : "charging") + ", " +
           (appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld");
}

debugsrv::Reply info(const debugsrv::Args&) {
    char b[640];
    AppletType type = appletGetAppletType();
    snprintf(b, sizeof b,
             "version %s (%s)\nframe %llu\nstage %s\nheap never used %zu MiB\nbattery %s\nrunning as %s\naddress %s:%d\n",
             build::version(), build::commit(), (unsigned long long)render::frame_count(),
             game_running() ? mods::current_stage().c_str() : "-", heap_never_used_mib(), power_text().c_str(),
             type == AppletType_Application ? "application (the HOME menu forwarder: reload works)"
                                            : "applet (hbmenu: reload does not work, use quit and nxlink)",
             ip_text().c_str(), g_port);
    return debugsrv::ok(b);
}

debugsrv::Reply warps(const debugsrv::Args&) {
    std::string out;
    int i = 0;
    char b[160];
    auto add = [&](const mods::Warp& w) {
        snprintf(b, sizeof b, "%3d  %-8s room %2d point %3d  %s\n", i++, w.stage, w.room, w.point, w.label ? w.label : "");
        out += b;
    };
    for (const mods::Warp& w : mods::kMainWarps) add(w);
    for (const mods::Warp& w : mods::kAllWarps) add(w);
    return debugsrv::ok(out);
}

debugsrv::Reply warp(const debugsrv::Args& a) {
    if (a.empty()) return debugsrv::err("usage: warp <number from warps> | warp <stage> [room] [point]");
    if (!game_running()) return debugsrv::err("the game has not started yet");
    const int mainCount = int(sizeof mods::kMainWarps / sizeof mods::kMainWarps[0]);
    const int allCount = int(sizeof mods::kAllWarps / sizeof mods::kAllWarps[0]);
    char* end;
    const long n = strtol(a[0].c_str(), &end, 10);
    std::string stage;
    int room = 0, point = 0;
    if (*end == 0 && a.size() == 1) {
        if (n < 0 || n >= mainCount + allCount) return debugsrv::err("no warp number " + a[0] + " (warps lists them)");
        const mods::Warp& w = n < mainCount ? mods::kMainWarps[n] : mods::kAllWarps[n - mainCount];
        stage = w.stage, room = w.room, point = w.point;
    } else {
        stage = a[0];
        if (stage.size() > 7) return debugsrv::err("a stage name has 7 characters at most");
        if (a.size() > 1) room = atoi(a[1].c_str());
        if (a.size() > 2) point = atoi(a[2].c_str());
    }
    LOG("[debug] warp to %s room %d point %d requested", stage.c_str(), room, point);
    mods::request_warp(stage.c_str(), room, point);
    return debugsrv::ok("warp to " + stage + " room " + std::to_string(room) + " point " + std::to_string(point) +
                        " requested (it happens once a file is loaded and no other scene change is pending)");
}

void remove_dir(const std::string& dir) {
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d))
            if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) remove((dir + "/" + e->d_name).c_str());
        closedir(d);
    }
    rmdir(dir.c_str());
}

// "shot [game]": the next frame's pictures through the renderer's capture (gfx/deko/dk_capture.h), sent and deleted
debugsrv::Reply shot(const debugsrv::Args& a) {
    if (!game_running()) return debugsrv::err("the renderer has not presented a frame yet");
    const bool game = !a.empty() && a[0] == "game";
    const uint64_t before = gfxsw::pictures_done_frame();
    const uint64_t first = gfxsw::request_pictures();
    uint64_t done = 0;
    for (int i = 0; i < 400; i++) {  // 20 s: the PNG writer is a background thread
        done = gfxsw::pictures_done_frame();
        if (done != before && done >= first) break;
        done = 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!done) return debugsrv::err("no capture within 20 s (is the game presenting frames?)");
    const std::string n = std::to_string(done);
    const std::string dir = host::config_dir() + "/captures/" + n;
    debugsrv::Reply r;
    r.file = dir + "/frame_" + n + (game ? ".png" : "_window.png");
    r.after = [dir] { remove_dir(dir); };
    return r;
}

debugsrv::Reply reload(const debugsrv::Args&) {
    // (local, unattended restart) under kaiHEN the game runs inside the host title (Ocarina of Time, Hyrule Warriors):
    // appletRestartProgram there restarts the host title, which then starts as itself unless R is held. The loader's
    // next-load starts this NRO again instead (deploy, perf_test.py and the overnight runner need no hands)
    if (envHasNextLoad()) {
        debugsrv::Reply r = debugsrv::ok("restarting: the homebrew loader starts the NRO from the SD card again");
        r.after = [] {
            if (!relaunch_through_loader("wwhd debug reload")) LOG("[debug] reload: the loader's next-load failed");
        };
        return r;
    }
    if (appletGetAppletType() != AppletType_Application)
        return debugsrv::err("reload needs the HOME menu forwarder (running from hbmenu: quit, then nxlink or hbmenu)");
    debugsrv::Reply r = debugsrv::ok("restarting: the forwarder loads the NRO from the SD card again");
    r.after = [] {
        LOG("[debug] reload: the program restarts (appletRestartProgram)");
        log_flush();
        debugsrv::stop();
        static const char arg[] = "wwhd debug reload";
        const Result rc = appletRestartProgram(arg, sizeof arg);
        // (on success the system ends this process)
        LOG("[debug] reload failed: appletRestartProgram rc 0x%x", rc);
    };
    return r;
}

// "prepare start|stop|status": the Prepare graphics sweep (prepare_graphics_switch.h)
debugsrv::Reply prepare(const debugsrv::Args& a) {
    const std::string what = a.empty() ? "status" : a[0];
    if (what == "start") {
        const std::string why = prepare_graphics::start();
        return why.empty() ? debugsrv::ok("prepare graphics: started") : debugsrv::err(why);
    }
    if (what == "stop") {
        prepare_graphics::stop();
        return debugsrv::ok("prepare graphics: stopping after the current place");
    }
    const std::string st = prepare_graphics::status();
    return debugsrv::ok(st.empty() ? "prepare graphics: not running" : st);
}

// "scanbench": shader_scan over the game's files, in a thread (the result in the log: [scan])
debugsrv::Reply scanbench(const debugsrv::Args&) {
    std::thread([] {
        shader_scan::Stats st;
        const auto progs = shader_scan::scan(config::game_dir, st);
        LOG("[scan] %zu files (%.0f MB read in %.1f s), %zu archives, %zu shaders, %zu distinct; %.0f MB inflated in "
            "%.1f s; total %.1f s", st.files, st.bytesRead / 1048576.0, st.readSeconds, st.archives, st.shaders,
            st.distinct, st.bytesInflated / 1048576.0, st.inflateSeconds, st.totalSeconds);
    }).detach();
    return debugsrv::ok("scan started: see the log ([scan])");
}

// "bgshaders [start]": background shaders (background_shaders_switch.h)
debugsrv::Reply bgshaders(const debugsrv::Args& a) {
    if (!a.empty() && a[0] == "start") {
        const std::string why = background_shaders::start();
        return why.empty() ? debugsrv::ok("background shaders: started") : debugsrv::err(why);
    }
    return debugsrv::ok("background shaders: " + (background_shaders::status().empty() ? std::string("not started")
                                                                                       : background_shaders::status()));
}

// "bloom [0|1]" / "blur [0|1]": the Switch tab's Bloom and Distance blur (gfxsw::set_bloom, set_distance_blur), not saved
debugsrv::Reply bloom(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_bloom(a[0] != "0");
    return debugsrv::ok(std::string("bloom ") + (gfxsw::bloom() ? "on" : "off"));
}
// "res [scale] [dynamic 0|1]" (test): the internal resolution while the game runs (0.5..2, as the menu's
// resolution: gfxsw::set_resolution_profile), from the next frame; not saved (the menu, a dock / undock or the
// next start put the saved profile back). Dynamic resolution stays as the mode's profile has it unless given
debugsrv::Reply res(const debugsrv::Args& a) {
    static float s_scale = 0.0f;  // what "res" last set (0: none yet, the saved profile's)
    static int s_dyn = -1;
    const switch_settings::ResProfile saved = switch_settings::res_profile(switch_settings::active_mode());
    if (!a.empty()) {
        char* end = nullptr;
        const float f = strtof(a[0].c_str(), &end);
        if (end == a[0].c_str() || *end || f < 0.5f || f > 2.0f) return debugsrv::err("res: a scale from 0.5 to 2");
        s_scale = f;
        if (a.size() > 1) s_dyn = a[1] != "0";
        const bool dyn = s_dyn < 0 ? saved.dynamic : s_dyn != 0;
        gfxsw::set_resolution_profile(s_scale, dyn);
        LOG("[debug] internal resolution %.2f, dynamic resolution %s (debug server; not saved)", s_scale, dyn ? "on" : "off");
    }
    const float want = s_scale > 0 ? s_scale : saved.scale;
    const bool dyn = s_dyn < 0 ? saved.dynamic : s_dyn != 0;
    char buf[96];
    snprintf(buf, sizeof buf, "res %.2f (in use %.2f, dynamic resolution %s)", want, gfxsw::dynamic_res_scale(),
             dyn ? "on" : "off");
    return debugsrv::ok(buf);
}
// (local, item 7 phase 2) "upscaler [0-2]": the Video tab's upscaler (Stretch, FSR 1, SGSR), not saved
debugsrv::Reply upscaler(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_upscaler(atoi(a[0].c_str()));
    static const char* const kNames[] = {"stretch", "fsr", "sgsr"};
    return debugsrv::ok(std::string("upscaler ") + kNames[std::clamp(gfxsw::upscaler(), 0, 2)]);
}
// "fxaa [0|1]": the Picture tab's edge smoothing (gfxsw::set_fxaa), not saved (a known picture change for lockstep.py)
debugsrv::Reply fxaa(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_fxaa(a[0] != "0");
    return debugsrv::ok(std::string("fxaa ") + (gfxsw::fxaa() ? "on" : "off"));
}
// (local, 2026-12-07) "vibrance [0-100]": the Picture tab's Vibrance in percent, live, not saved (A/B, screenshots)
debugsrv::Reply vibrance_cmd(const debugsrv::Args& a) {
    gfxsw::PictureGrade g = gfxsw::picture_grade_now();
    if (!a.empty()) {
        g.vibrance = std::clamp(float(atof(a[0].c_str())) / 100.0f, 0.0f, 1.0f);
        gfxsw::set_picture_grade(g);
    }
    return debugsrv::ok("vibrance " + std::to_string(int(g.vibrance * 100.0f + 0.5f)) + "%");
}
// (local, item 7) "sharpen [0-3]": the Picture tab's sharpening (off, Low, Medium, High), not saved
debugsrv::Reply sharpen(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_sharpen_level(atoi(a[0].c_str()));
    return debugsrv::ok("sharpen " + std::to_string(gfxsw::sharpen_level()));
}
debugsrv::Reply blur(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_distance_blur(a[0] != "0");
    return debugsrv::ok(std::string("blur ") + (gfxsw::distance_blur() ? "on" : "off"));
}

// "pacing [0|1]": frame pacing mode (gfx/deko/frame_pacing.h, #23): 1 swap interval the game's (the default),
// 0 swap interval 1 (as before); not saved
// "clockrate [1-4]": the game clock's rate as the fast forward mod sets it (timebase::set_clock_rate): the
// sessions after a fast forward, reproduced without a dialogue
debugsrv::Reply clockrate(const debugsrv::Args& a) {
    if (!a.empty()) timebase::set_clock_rate(unsigned(atoi(a[0].c_str())));
    return debugsrv::ok("clockrate " + std::to_string(game_clock::rate()) + (game_clock::shifted() ? " (shifted)" : ""));
}

// "targetmemo2 [0|1]", "fixedmemo [0|1]", "vtxident [0|1]": the draw-memo round's switches (gfx/deko dk_draw.h; the
// Switch tab's Debug section has them too): on by default, not saved; each change is logged with its frame
debugsrv::Reply draw_opt_reply(const char* name, int opt, const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_draw_opt(opt, a[0] != "0");
    return debugsrv::ok(std::string(name) + (gfxsw::draw_opt(opt) ? " 1" : " 0"));
}
debugsrv::Reply targetmemo2(const debugsrv::Args& a) { return draw_opt_reply("targetmemo2", gfxsw::kOptTargetMemo2, a); }
debugsrv::Reply fixedmemo(const debugsrv::Args& a) { return draw_opt_reply("fixedmemo", gfxsw::kOptFixedMemo, a); }
debugsrv::Reply vtxident(const debugsrv::Args& a) { return draw_opt_reply("vtxident", gfxsw::kOptVtxIdentity, a); }
// "asynccopy [0|1]" (issue #145): the draws' vertex copies on the copy thread; on with core 3, not saved
debugsrv::Reply asynccopy(const debugsrv::Args& a) { return draw_opt_reply("asynccopy", gfxsw::kOptAsyncCopy, a); }
// "asynccopyspin [us]" (issue #145, test): the copy thread's spin for the next job before it sleeps; not saved
debugsrv::Reply asynccopyspin(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_async_copy_spin_us(atoi(a[0].c_str()));
    return debugsrv::ok("asynccopyspin " + std::to_string(gfxsw::async_copy_spin_us()));
}

// "rtcores [preferred mask]" (test): the render thread's cores (svcSetThreadCoreMask; mask bit n = core n), and which
// core it was last seen on (a context read)
debugsrv::Reply rtcores(const debugsrv::Args& a) {
    if (!gx2::g_render_thread_handle) return debugsrv::err("rtcores: no render thread yet");
    if (a.size() >= 2) {
        const Result rc = svcSetThreadCoreMask(gx2::g_render_thread_handle, atoi(a[0].c_str()), strtoul(a[1].c_str(), nullptr, 0));
        if (R_FAILED(rc)) return debugsrv::err("rtcores: svcSetThreadCoreMask 0x" + std::to_string(rc));
        LOG("[debug] render thread cores: preferred %s, mask %s", a[0].c_str(), a[1].c_str());
    }
    s32 pref = -1;
    u64 mask = 0;
    svcGetThreadCoreMask(&pref, &mask, gx2::g_render_thread_handle);
    return debugsrv::ok("rtcores preferred " + std::to_string(pref) + " mask 0x" + std::to_string(mask));
}

// "malloc": the heap's use (mallinfo) and what the call cost. Not in the 5 s [mem] line any more: mallinfo walks every
// free chunk with malloc's lock held (console: ~9 ms after a 10 min warp tour), stalling every allocating thread.
// The same "[mem] malloc ..." start as before in the log (memory_tour.py)
debugsrv::Reply malloc_info(const debugsrv::Args&) {
    const auto t0 = std::chrono::steady_clock::now();
    const struct mallinfo mi = mallinfo();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    char line[200];
    snprintf(line, sizeof line, "[mem] malloc %zu MiB in use of %zu MiB taken (heap never used %zu MiB), %zu free chunks, "
             "mallinfo %.2f ms", size_t(mi.uordblks) >> 20, size_t(mi.arena) >> 20, heap_never_used_mib(),
             size_t(mi.ordblks), ms);
    LOG("%s", line);
    return debugsrv::ok(line);
}

// "coreprobe [core] [seconds] [priority]" (test, docs/cpu-threading-plan.md 0.5): a thread on that core spins for the
// seconds and counts the time it did not run (gaps over 20 us between two reads of the tick counter): how much of the
// core an application thread gets (core 3 needs the forwarder's NPDM to allow it: the process's core mask)
debugsrv::Reply coreprobe(const debugsrv::Args& a) {
    struct Probe {
        double seconds;
        uint64_t wallNs = 0, lostNs = 0, longestNs = 0, gaps = 0, gapsOver1ms = 0;
    };
    const int core = a.size() > 0 ? atoi(a[0].c_str()) : 3;
    const double seconds = a.size() > 1 ? std::clamp(atof(a[1].c_str()), 0.5, 30.0) : 5.0;
    const int prio = a.size() > 2 ? int(strtol(a[2].c_str(), nullptr, 0)) : 0x2C;
    u64 mask = 0;
    svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    static Probe probe;
    probe = Probe{seconds};
    Thread t;
    Result rc = threadCreate(&t, [](void* arg) {
        Probe& p = *static_cast<Probe*>(arg);
        const uint64_t start = armGetSystemTick(), end = start + uint64_t(p.seconds * double(armGetSystemTickFreq()));
        uint64_t last = start;
        for (;;) {
            const uint64_t now = armGetSystemTick();
            const uint64_t gap = armTicksToNs(now - last);
            if (gap > 20'000) {
                p.lostNs += gap;
                p.gaps++;
                p.gapsOver1ms += gap > 1'000'000;
                p.longestNs = std::max(p.longestNs, gap);
            }
            last = now;
            if (now >= end) break;
        }
        p.wallNs = armTicksToNs(last - start);
    }, &probe, nullptr, 0x4000, prio, core);
    if (R_FAILED(rc))
        return debugsrv::err("coreprobe: threadCreate on core " + std::to_string(core) + " refused (0x" +
                             std::to_string(rc) + "); process core mask " + std::to_string(mask));
    threadStart(&t);
    threadWaitForExit(&t);
    threadClose(&t);
    char b[300];
    snprintf(b, sizeof b, "coreprobe core %d priority 0x%X, %.1f s: ran %.1f%% of the time; %llu gaps over 20 us "
             "(%llu over 1 ms, longest %.2f ms); process core mask 0x%llx", core, prio, double(probe.wallNs) / 1e9,
             probe.wallNs ? 100.0 * double(probe.wallNs - probe.lostNs) / double(probe.wallNs) : 0.0,
             (unsigned long long)probe.gaps, (unsigned long long)probe.gapsOver1ms, double(probe.longestNs) / 1e6,
             (unsigned long long)mask);
    LOG("[debug] %s", b);
    return debugsrv::ok(b);
}

// "core3 [0|1]" (test, docs/core3-plan.md): background shader compiles on core 3 or as before (cores 0-2)
debugsrv::Reply core3(const debugsrv::Args& a) {
    if (!a.empty()) cores::wanted() = atoi(a[0].c_str()) != 0;
    if (!a.empty()) LOG("[debug] core 3 for background work: %s", cores::core3() ? "on" : "off");
    return debugsrv::ok(std::string("core3 ") + (cores::core3() ? "on" : "off") +
                        (cores::allowed() ? "" : " (the process has no core 3: the forwarder's NPDM)"));
}

// "guestcore3 [0|1]" (test, docs/guest-core3-plan.md): the game's threads of emulated cores 0 and 2 also on core 3
debugsrv::Reply guestcore3(const debugsrv::Args& a) {
    if (!a.empty()) cores::guest_wanted() = atoi(a[0].c_str()) != 0;
    const bool on = cores::allowed() && cores::guest_wanted().load();
    if (!a.empty()) LOG("[debug] guest threads of cores 0 and 2 on core 3 too: %s", on ? "on" : "off");
    return debugsrv::ok(std::string("guestcore3 ") + (on ? "on" : "off") +
                        (cores::allowed() ? "" : " (the process has no core 3: the forwarder's NPDM)"));
}

debugsrv::Reply pacing(const debugsrv::Args& a) {
    if (!a.empty()) frame_pacing::set_mode(atoi(a[0].c_str()));
    return debugsrv::ok("pacing " + std::to_string(frame_pacing::mode()) + ": swap interval " +
                        (frame_pacing::mode() ? "the game's" : "1"));
}

// "dspguard [0|1]": the game's DSP-overload guard (audio_guard_switch.h): 1 the game's own, 0 off (the default)
debugsrv::Reply dspguard(const debugsrv::Args& a) {
    if (!a.empty()) audio_guard::set_kept(a[0] != "0");
    return debugsrv::ok(std::string("dspguard ") + (audio_guard::kept() ? "the game's own" : "off"));
}

// "shaderthreads [0-3]": threads that compile the shaders draws ask for (gfx/deko helper_main; 0 auto; not saved)
debugsrv::Reply shaderthreads(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_shader_compile_threads(atoi(a[0].c_str()));
    return debugsrv::ok("shaderthreads " + std::to_string(gfxsw::shader_compile_threads()));
}

// "shaderwait [0-3]": draws of a shader still compiling (shader_wait_switch.h, #49): 0 skipped (the default), 1 wait
// while an item is shown, 2 also during events, 3 always; not saved (the menu saves it)
debugsrv::Reply shaderwait(const debugsrv::Args& a) {
    if (!a.empty()) shader_wait::set_mode(atoi(a[0].c_str()));
    return debugsrv::ok(std::string("shaderwait ") + std::to_string(shader_wait::mode()) + ": " +
                        shader_wait::label(shader_wait::mode()));
}

// "shadowscale [0.5|1|2]", "noao [0|1]", "miiverse [0|1]": the Developer options' performance tests (not saved)
debugsrv::Reply shadowscale(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_shadow_scale(float(atof(a[0].c_str())));
    return debugsrv::ok("shadowscale " + std::to_string(gfxsw::shadow_scale()));
}
debugsrv::Reply aniso(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_aniso_level(atoi(a[0].c_str()));
    return debugsrv::ok("aniso " + std::to_string(gfxsw::aniso_level()));
}
debugsrv::Reply noao(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_skip_ao(atoi(a[0].c_str()) != 0);
    return debugsrv::ok(std::string("noao ") + (gfxsw::skip_ao() ? "1" : "0"));
}
debugsrv::Reply repeatdraw(const debugsrv::Args& a) {
    if (!a.empty() && !gfxsw::set_repeat_draw(atoi(a[0].c_str())))
        return debugsrv::err("repeatdraw: 0 or 1, and only when started with WWHD_DK_REPEAT_DRAW=1 ([dev])");
    // (a request is taken at the next frame's start: the reply names the mode in effect, and the one asked for)
    return debugsrv::ok("repeatdraw " + std::to_string(gfxsw::repeat_draw()) + (a.empty() ? "" : " -> " + a[0]));
}
// (this fork, 9 Dec) replayed draws on in-between frames (replay_draws.h; test only): 0 off, 8 ceiling, 1 stage 1;
// "replaydraws shadow 0|1" the stage 1 shadow prepass
debugsrv::Reply replaydraws_cmd(const debugsrv::Args& a) {
    if (a.size() >= 2 && a[0] == "shadow") replay_draws::set_shadow(atoi(a[1].c_str()));
    else if (!a.empty()) replay_draws::request(atoi(a[0].c_str()));
    return debugsrv::ok(replay_draws::describe());
}
debugsrv::Reply envlight_cmd(const debugsrv::Args& a) {
    if (!a.empty()) envlight::request(atoi(a[0].c_str()));
    return debugsrv::ok(envlight::describe());
}
debugsrv::Reply fastinterp_cmd(const debugsrv::Args& a) {
    return debugsrv::ok(interp::fast_interp_cmd(a.empty() ? -1 : atoi(a[0].c_str())));
}
// (hd-textures) HD 2D art live, for in-boot A/B (perf_test toggle): 0 off, 2 or 4; not saved
debugsrv::Reply hd2d_cmd(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_hd2d(atoi(a[0].c_str()));
    return debugsrv::ok("hd2d " + gfxsw::hd2d_status() + "; packs: 2x " + std::to_string(gfxsw::hd2d_pack_files(2)) +
                        " files (" + std::to_string(gfxsw::hd2d_pack_3d_files(2)) + " in 3d), 4x " +
                        std::to_string(gfxsw::hd2d_pack_files(4)) + " files (" +
                        std::to_string(gfxsw::hd2d_pack_3d_files(4)) + " in 3d)");
}
// (v0.5.0 trial) HD world textures (the packs' 3d folders) off, 2x or 4x, live, for in-boot A/B; not saved ("1": 2x)
debugsrv::Reply hd2d3d_cmd(const debugsrv::Args& a) {
    if (!a.empty()) {
        const int v = atoi(a[0].c_str());
        gfxsw::set_hd2d_3d(v == 1 ? 2 : v);
    }
    const int m3 = gfxsw::hd2d_3d();
    return debugsrv::ok(std::string("hd2d3d ") + (m3 ? (m3 == 4 ? "4x" : "2x") : "off") + "; hd2d " + gfxsw::hd2d_status());
}
// (8 Dec 2026, the world tour crash) the replacement-image guards: 1 on (the default), 0 the old behaviour; not saved
debugsrv::Reply hd2dguard_cmd(const debugsrv::Args& a) {
    if (!a.empty()) gfxsw::set_hd2d_guard(atoi(a[0].c_str()) != 0);
    return debugsrv::ok(std::string("hd2dguard ") + (gfxsw::hd2d_guard() ? "1" : "0"));
}
// (8 Dec 2026) read-only measurements (mods/readout.h): the camera's globe, centre and eye before and after the
// collision check for N logic steps (the Minimum camera distance read-out), and the game heaps' free space
debugsrv::Reply camprobe_cmd(const debugsrv::Args& a) {
    const int steps = a.empty() ? 240 : std::clamp(atoi(a[0].c_str()), 0, 3000);
    mods::readout::request_camera(steps);
    return debugsrv::ok("camprobe: " + std::to_string(steps) + " logic steps (the log: [readout] cam)");
}
debugsrv::Reply heaps_cmd(const debugsrv::Args& a) {
    const int watch = a.empty() ? 0 : std::clamp(atoi(a[0].c_str()), 0, 30 * 600) * 30;
    const std::string line = mods::readout::request_heaps(watch);
    if (line.empty()) return debugsrv::err("heaps: no answer from the game thread (not in play?)");
    return debugsrv::ok(line + (watch ? " (watching, the log: [readout] heaps)" : ""));
}
// (9 Dec 2026, read-only) the in-game menu's MAP tab: the screens' states (is a sea chart tile zoomed?)
debugsrv::Reply mapstate_cmd(const debugsrv::Args&) { return debugsrv::ok("mapstate: " + minus_map::map_state()); }
// (9 Dec 2026) shadow flicker triage, all live and not saved (interp.cpp shadow_debug, interp_fx.cpp)
debugsrv::Reply rsync_cmd(const debugsrv::Args& a) {
    std::string add, del;
    if (a.size() >= 2 && a[0] == "add") add = a[1];
    else if (a.size() >= 2 && a[0] == "del") del = a[1];
    else if (!a.empty() && (a[0] == "0" || a[0] == "1" || a[0] == "2")) shadow_debug::rsync(atoi(a[0].c_str()));
    else if (!a.empty()) return debugsrv::err("rsync [0|1|2] | rsync add NAME | rsync del NAME");
    const int m = shadow_debug::rsync(-1);
    return debugsrv::ok(std::string("rsync ") + std::to_string(m) + (m == 0 ? " (fence off)" : m == 1 ? " (fence in every stage)" : " (fence in the stage list)") +
                        "; stages " + shadow_debug::rsync_stages(add, del) + " (* this session or [dev])");
}
// (10 Dec 2026) "framehash [N]": the flicker detector (framehash.h), read-only: hashes the next N presented frames
// (default 600, at most 3000) as a tile grid and reports the tiles that flickered (A B A, A B B A). Waits for the
// frames (the readback slows them), at most N / 10 + 30 seconds.
debugsrv::Reply framehash_cmd(const debugsrv::Args& a) {
    const uint32_t n = a.empty() ? 600u : uint32_t(std::clamp(atoi(a[0].c_str()), 3, int(framehash::kMaxFrames)));
    if (!framehash::start(n)) return debugsrv::err("framehash: a run is going on");
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30 + n / 10);
    while (!framehash::done() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return debugsrv::ok(framehash::finish());
}
debugsrv::Reply shadowstat_cmd(const debugsrv::Args&) { return debugsrv::ok("shadowstat: " + shadow_debug::stat()); }
debugsrv::Reply shadowsplit_cmd(const debugsrv::Args& a) {
    const int v = interp_fx::set_split(a.empty() ? -1 : atoi(a[0].c_str()) != 0);
    return debugsrv::ok(std::string("shadowsplit ") + (v ? "1 (split distances blended between steps)" : "0 (each step's own)"));
}
debugsrv::Reply exactcull_cmd(const debugsrv::Args& a) {
    const int v = interp::set_exact_cull(a.empty() ? -1 : atoi(a[0].c_str()) != 0);
    return debugsrv::ok(std::string("exactcull ") + (v ? "1 (the step's exact camera for culling and the cascades)" : "0 (the blended camera)"));
}
// (9 Dec 2026) "softchest [0|1|2]": the Soft chest light mod live (not saved; 2 = the narrow shaft trial), and what
// it found; "softchest shape X Y Z" tunes the narrow shaft
debugsrv::Reply softchest_cmd(const debugsrv::Args& a) {
    if (!a.empty() && a[0] == "shape") {  // "softchest shape X Y Z": the narrow shape's scale
        if (a.size() == 4) mods::set_soft_chest_narrow(strtof(a[1].c_str(), nullptr), strtof(a[2].c_str(), nullptr),
                                                       strtof(a[3].c_str(), nullptr));
    } else if (!a.empty()) {  // 0 off, 1 on (soft shape), 2 on (narrow shape)
        const int v = atoi(a[0].c_str());
        if (v != 0) mods::set_soft_chest_shape(v == 2);
        mods::set_soft_chest_light(v != 0);
    }
    return debugsrv::ok("softchest: " + mods::soft_chest_light_status());
}
// (8 Dec 2026) crash hunts: the log written out every 20 ms, and the per-frame replacement lines; not saved
debugsrv::Reply logsync_cmd(const debugsrv::Args& a) {
    if (!a.empty()) log_set_sync(atoi(a[0].c_str()) != 0);
    return debugsrv::ok(std::string("logsync ") + (log_sync() ? "1" : "0"));
}
debugsrv::Reply dockedvrr_cmd(const debugsrv::Args& a) {
    return debugsrv::ok(interp::docked_vrr_cmd(a.empty() ? -1 : atoi(a[0].c_str())));
}
debugsrv::Reply fastpsq_cmd(const debugsrv::Args& a) {
    if (!a.empty()) {
        __atomic_store_n(&wwhd_fast_psq, atoi(a[0].c_str()), __ATOMIC_RELAXED);
        LOG("[fastpsq] mode %d", wwhd_fast_psq);
    }
    auto take = [](unsigned long long& v) { return __atomic_exchange_n(&v, 0ull, __ATOMIC_RELAXED); };
    char b[256];
    snprintf(b, sizeof b, "fastpsq %d (0 off, 1 inline fast-cast psq and fres/frsqrte, 2 check); checked since the last call: "
             "loads %llu (%llu differ), stores %llu (%llu differ)", wwhd_fast_psq, take(wwhd_fast_psq_n[0]),
             take(wwhd_fast_psq_bad[0]), take(wwhd_fast_psq_n[1]), take(wwhd_fast_psq_bad[1]));
    return debugsrv::ok(b);
}
debugsrv::Reply fastmtx_cmd(const debugsrv::Args& a) {
#if defined(__aarch64__)
    if (!a.empty()) {
        __atomic_store_n(&wwhd_fast_mtx, atoi(a[0].c_str()), __ATOMIC_RELAXED);
        LOG("[fastmtx] mode %d", wwhd_fast_mtx);
    }
#endif
    auto take = [](unsigned long long& v) { return __atomic_exchange_n(&v, 0ull, __ATOMIC_RELAXED); };
    char b[320];
    const unsigned long long n = take(wwhd_fast_mtx_n[0]), bad = take(wwhd_fast_mtx_bad[0]), d = take(wwhd_fast_mtx_diff[0]);
    snprintf(b, sizeof b, "fastmtx %d (0 off, 1 native PSMTXConcat, 2 check); checked since the last call: "
             "%llu (%llu differ, %llu values)", wwhd_fast_mtx, n, bad, d);
    return debugsrv::ok(b);
}
debugsrv::Reply fastsend_cmd(const debugsrv::Args& a) {
    return debugsrv::ok(threads::fast_send(a.empty() ? -1 : atoi(a[0].c_str())));
}

// (this fork) "ctrlscreen [version] [single] [flag1] [mode]": the controller-lost pause and the system's controller screen now
// (controller_lost_switch.h), whatever is connected; version 0 = libnx's choice, single 1 (default) or 0
debugsrv::Reply ctrlscreen(const debugsrv::Args& a) {
    const int version = a.size() > 0 ? atoi(a[0].c_str()) : 0;
    const bool single = a.size() > 1 ? atoi(a[1].c_str()) != 0 : true;
    const bool flag1 = a.size() > 2 && atoi(a[2].c_str()) != 0;
    const int mode = a.size() > 3 ? atoi(a[3].c_str()) : 0;
    controller_lost::test_request(version, single, flag1, mode);
    return debugsrv::ok("ctrlscreen: requested (version " + std::to_string(version) + ", single " + (single ? "1" : "0") +
                        "); the result is in the log ([controller])");
}

// "profile [seconds]": sample the frame threads (thread_sampler.h, docs/cpu-threading-plan.md 0.2); "profile status"
debugsrv::Reply profile(const debugsrv::Args& a) {
    if (!a.empty() && a[0] == "status") return debugsrv::ok("profile: " + thread_sampler::status());
    const std::string why = thread_sampler::start(a.empty() ? 10 : atof(a[0].c_str()));
    return why.empty() ? debugsrv::ok("profile: sampling") : debugsrv::err("profile: " + why);
}

// "stall <ms> [core] [count] [gap ms]": a host thread above every game thread spins on a core, as
// the hitches that set off the game's "kill DSP channel" (issue #13) do; to test the guard at will
Thread g_stallThread;
std::atomic<bool> g_stalling{false};
int g_stallMs = 0, g_stallCount = 0, g_stallGapMs = 0;

void stall_main(void*) {
    for (int i = 0; i < g_stallCount; ++i) {
        const uint64_t end = armGetSystemTick() + armNsToTicks(uint64_t(g_stallMs) * 1000000);
        while (armGetSystemTick() < end) {}
        if (i + 1 < g_stallCount) svcSleepThread(int64_t(g_stallGapMs) * 1000000);
    }
    g_stalling = false;
}

debugsrv::Reply stall(const debugsrv::Args& a) {
    if (a.empty()) return debugsrv::err("stall <ms> [core] [count] [gap ms]");
    if (g_stalling.exchange(true)) return debugsrv::err("a stall is running");
    if (g_stallThread.handle) threadClose(&g_stallThread);
    g_stallMs = std::max(1, std::min(atoi(a[0].c_str()), 1000));
    const int core = a.size() > 1 ? std::max(0, std::min(atoi(a[1].c_str()), 2)) : 0;
    g_stallCount = a.size() > 2 ? std::max(1, std::min(atoi(a[2].c_str()), 1000)) : 1;
    g_stallGapMs = a.size() > 3 ? std::max(0, std::min(atoi(a[3].c_str()), 10000)) : 1000;
    if (R_FAILED(threadCreate(&g_stallThread, stall_main, nullptr, nullptr, 64 << 10, 0x20, core)) ||
        R_FAILED(threadStart(&g_stallThread))) {
        g_stalling = false;
        return debugsrv::err("thread not started");
    }
    LOG("[debug] stall: %d ms on core %d, %d times, %d ms apart", g_stallMs, core, g_stallCount, g_stallGapMs);
    return debugsrv::ok("stalling");
}

// "evict [now | idle <frames>]": texture eviction (issue #11, gfx/deko/surfaces.cpp)
debugsrv::Reply evict(const debugsrv::Args& a) {
    if (!a.empty() && a[0] == "now") gfxsw::evict_textures_now();
    else if (a.size() > 1 && a[0] == "idle") gfxsw::set_texture_idle_frames(strtoull(a[1].c_str(), nullptr, 10));
    else if (!a.empty()) return debugsrv::err("evict [now | idle <frames>]");
    return debugsrv::ok(gfxsw::texture_eviction_report());
}

// game memory as hex, 16 bytes a line (big-endian words as the game sees them): MEM2 (data, heap) only
debugsrv::Reply peek(const debugsrv::Args& a) {
    if (a.empty()) return debugsrv::err("peek <address> [bytes]");
    const uint32_t addr = uint32_t(strtoul(a[0].c_str(), nullptr, 16)) & ~3u;
    const uint32_t len = std::min<uint32_t>(a.size() > 1 ? uint32_t(strtoul(a[1].c_str(), nullptr, 0)) : 64u, 4096u);
    if (addr < mem::kMem2Start || addr + len > mem::kMem2End || addr + len < addr)
        return debugsrv::err("peek: outside MEM2 (10000000-4FFFFFFF)");
    std::string out;
    char b[16];
    for (uint32_t o = 0; o < len; o += 4) {
        if (o % 16 == 0) {
            snprintf(b, sizeof b, "%s%08X:", o ? "\n" : "", addr + o);
            out += b;
        }
        snprintf(b, sizeof b, " %08X", ld32(addr + o));
        out += b;
    }
    return debugsrv::ok(out + "\n");
}

// a big-endian word into game memory (MEM2), for experiments on the game's data
debugsrv::Reply poke(const debugsrv::Args& a) {
    if (a.size() < 2) return debugsrv::err("poke <address> <word>");
    const uint32_t addr = uint32_t(strtoul(a[0].c_str(), nullptr, 16)) & ~3u;
    const uint32_t v = uint32_t(strtoul(a[1].c_str(), nullptr, 16));
    if (addr < mem::kMem2Start || addr + 4 > mem::kMem2End) return debugsrv::err("poke: outside MEM2 (10000000-4FFFFFFF)");
    const uint32_t old = ld32(addr);
    st32(addr, v);
    LOG("[debug] poke %08X: %08X -> %08X", addr, old, v);
    char b[64];
    snprintf(b, sizeof b, "%08X: %08X -> %08X\n", addr, old, v);
    return debugsrv::ok(b);
}

debugsrv::Reply quit(const debugsrv::Args&) {
    debugsrv::Reply r = debugsrv::ok("quitting");
    r.after = [] {
        LOG("[debug] quit requested");
        debugsrv::stop();
        g_quit = true;
    };
    return r;
}

}  // namespace

void start() {
    std::string on;
    if (!hostui::get(switch_settings::kKeyDebugServer, on) || on != "1") return;
    g_port = kPort;
    // a console under test from the computer is often left alone for minutes: no auto-sleep while the server runs
    appletSetAutoSleepDisabled(true);
    LOG("[debug] auto-sleep off while the debug server runs");
    debugsrv::add_command("info", "info                   build, frame, stage, heap, battery, address", info);
#ifdef WWHD_HEAP_CENSUS
    ::heap_census::register_commands();  // (this fork, memory round 2) heap_census_switch.cpp
#endif
    debugsrv::add_command("warps", "warps                  the warp destinations, numbered", warps);
    debugsrv::add_command("warp", "warp <n> | warp <stage> [room] [point]", warp);
    debugsrv::add_command("shot", "shot [game]            PNG of the next frame (game: the game's picture alone)", shot);
    debugsrv::add_command("reload", "reload                 restart: the forwarder loads the NRO again (put it first)", reload);
    debugsrv::add_command("prepare", "prepare start|stop|status  the Prepare graphics sweep", prepare);
    debugsrv::add_command("scanbench", "scanbench              time reading the game's shader programs (log)", scanbench);
    debugsrv::add_command("shaderthreads", "shaderthreads [0-3]    shader compile threads: 0 auto, 1-3", shaderthreads);
    debugsrv::add_command("shaderwait", "shaderwait [0-3]       draws of a compiling shader: 0 skip, 1 items, 2 +events, 3 always",
                          shaderwait);
    debugsrv::add_command("shadowscale", "shadowscale [0.5|1|2]   (test) the shadow maps' scale", shadowscale);
    debugsrv::add_command("aniso", "aniso [1|2|4|8|16]    anisotropic filtering level (not saved)", aniso);
    debugsrv::add_command("noao", "noao [0|1]             (test) skip the ambient-occlusion pass", noao);
    debugsrv::add_command("ctrlscreen", "ctrlscreen [ver] [single] [flag1] [mode]  (test) the controller-lost pause and screen now",
                          ctrlscreen);
    debugsrv::add_command("repeatdraw", "repeatdraw [0|1]       (test) repeat-draw fast path (started with WWHD_DK_REPEAT_DRAW=1)",
                          repeatdraw);
    debugsrv::add_command("fastsend", "fastsend [0|1|2|3]     (test) frame-thread sends without the queue mutex (2 counters, 3 senders)",
                          fastsend_cmd);
    debugsrv::add_command("fastpsq", "fastpsq [0|1|2]        (test) inline fast-cast paired loads/stores and fres/frsqrte (2 check)",
                          fastpsq_cmd);
    debugsrv::add_command("fastmtx", "fastmtx [0|1|2]        (test) native PSMTXConcat (2 check)",
                          fastmtx_cmd);
    debugsrv::add_command("fastinterp", "fastinterp [0|1|2]     (test) cheaper interpolation bookkeeping (2 check)", fastinterp_cmd);
    debugsrv::add_command("dockedvrr", "dockedvrr [0|1|2]      (test) docked TV as VRR: 1 even pacing, 2 free pacing (not saved)",
                          dockedvrr_cmd);
    debugsrv::add_command("hd2d", "hd2d [0|2|4]           (test) HD 2D art off, 2x or 4x, live (not saved); its status",
                          hd2d_cmd);
    debugsrv::add_command("hd2d3d", "hd2d3d [0|2|4]         (test) HD world textures (the packs' 3d folders) off, 2x or 4x, live (not saved)",
                          hd2d3d_cmd);
    debugsrv::add_command("hd2dguard", "hd2dguard [0|1]        (test) replacement-image guards: 1 on (default), 0 the old behaviour",
                          hd2dguard_cmd);
    debugsrv::add_command("camprobe", "camprobe [steps]       (read-only) camera globe/centre/eye before and after collision, a log line a step (240)",
                          camprobe_cmd);
    debugsrv::add_command("heaps", "heaps [seconds]        (read-only) the game heaps' free space now; with seconds also logged every 0.5 s",
                          heaps_cmd);
    debugsrv::add_command("mapstate", "mapstate               (read-only) the menu's MAP tab: UI, map screen, sea chart and its pages' states",
                          mapstate_cmd);
    debugsrv::add_command("rsync", "rsync [0|1|2] | add NAME | del NAME  the shadow fence live: off, every stage, the stage list (not saved)", rsync_cmd);
    debugsrv::add_command("framehash", "framehash [N]          (read-only) flicker detector: tiles that flicker in the next N frames (600)", framehash_cmd);
    debugsrv::add_command("shadowstat", "shadowstat             (read-only) shadow sync and fence counters since the last shadowstat; stage, switches", shadowstat_cmd);
    debugsrv::add_command("shadowsplit", "shadowsplit [0|1]      the shadow split-distance blend between steps, live (not saved)", shadowsplit_cmd);
    debugsrv::add_command("exactcull", "exactcull [0|1]        the exact step camera for culling and shadow cascades, live (not saved)", exactcull_cmd);
    debugsrv::add_command("softchest", "softchest [0|1|2] | shape X Y Z  Soft chest light live (2 narrow shaft; not saved)", softchest_cmd);
    debugsrv::add_command("logsync", "logsync [0|1]          (test) crash hunts: the log written every 20 ms, replacement lines a frame",
                          logsync_cmd);
    debugsrv::add_command("replaydraws", "replaydraws [0|1|8] | shadow 0|1  (test) in-betweens replay the logic pass's lists: 8 ceiling, 1 stage 1",
                          replaydraws_cmd);
    debugsrv::add_command("envlight", "envlight [0|1|2]       (test) in-between passes' light sets: 0 off, 1 reuse, 2 check",
                          envlight_cmd);
    debugsrv::add_command("profile", "profile [s] | status   sample the main and render threads (logs/prof_*.samples)",
                          profile);
    debugsrv::add_command("dspguard", "dspguard [0|1]         the game's DSP-overload guard: 1 its own, 0 off", dspguard);
    debugsrv::add_command("clockrate", "clockrate [1-4]        the game clock's rate (as fast forward sets it)", clockrate);
    debugsrv::add_command("targetmemo2", "targetmemo2 [0|1]      target memo by state words + same-frame skip", targetmemo2);
    debugsrv::add_command("fixedmemo", "fixedmemo [0|1]        fixed state in three memos", fixedmemo);
    debugsrv::add_command("vtxident", "vtxident [0|1]         vertex states by layout identity", vtxident);
    debugsrv::add_command("asynccopy", "asynccopy [0|1]        vertex copies on a copy thread (core 3)", asynccopy);
    debugsrv::add_command("asynccopyspin", "asynccopyspin [us]     (test) the copy thread's spin before it sleeps", asynccopyspin);
    debugsrv::add_command("rtcores", "rtcores [pref mask]    (test) the render thread's preferred core and core mask", rtcores);
    debugsrv::add_command("malloc", "malloc                 heap use (mallinfo; stalls allocations for ms)", malloc_info);
    debugsrv::add_command("coreprobe", "coreprobe [core] [s] [prio]  how much of a core a spinning thread gets (test)", coreprobe);
    debugsrv::add_command("core3", "core3 [0|1]            background shader compiles on core 3 (test)", core3);
    debugsrv::add_command("guestcore3", "guestcore3 [0|1]       guest threads of cores 0/2 also on core 3 (test)", guestcore3);
    debugsrv::add_command("pacing", "pacing [0|1]           frame pacing: 1 swap interval the game's, 0 always 1", pacing);
    debugsrv::add_command("res", "res [scale] [dyn 0|1]  internal resolution 0.5..2, from the next frame (test; not saved)", res);
    debugsrv::add_command("bloom", "bloom [0|1]            the Switch tab's Bloom (not saved)", bloom);
    debugsrv::add_command("blur", "blur [0|1]             the Switch tab's Distance blur (not saved)", blur);
    debugsrv::add_command("upscaler", "upscaler [0-2]         scale-up below 1080p (stretch, fsr, sgsr; not saved)", upscaler);
    debugsrv::add_command("fxaa", "fxaa [0|1]             edge smoothing (FXAA, not saved)", fxaa);
    debugsrv::add_command("sharpen", "sharpen [0-3]          sharpening before the HUD (off, low, medium, high; not saved)", sharpen);
    debugsrv::add_command("vibrance", "vibrance [0-100]       the Picture tab's Vibrance in percent (not saved)", vibrance_cmd);
    debugsrv::add_command("stall", "stall <ms> [core] [n] [gap]  spin above the game threads (audio guard tests)", stall);
    debugsrv::add_command("evict", "evict [now | idle <n>] texture eviction: now, or after n unused frames", evict);
    debugsrv::add_command("bgshaders", "bgshaders [start]      background shaders: start / status", bgshaders);
    bench::register_commands();  // (this fork) "bench": docs/perf-test.md
    hittrace::register_commands();  // (this fork, test) "hittrace": the combat hitch
#ifdef WWHD_PGO_GEN
    pgo::register_commands();  // (this fork) a training build (cmake WWHD_PGO=GEN, docs/pgo.md): "pgo"
#endif
    debugsrv::add_command("quit", "quit                   end the program", quit);
    debugsrv::add_command("peek", "peek <addr> [bytes]    game memory (MEM2) as hex words", peek);
    debugsrv::add_command("poke", "poke <addr> <word>     write a word of game memory (MEM2)", poke);
    debugsrv::Config c;
    c.port = g_port;
    c.root = host::config_dir();
    c.log = [](const char* line) { LOG("%s", line); };
    c.threadStart = [] { host::raise_thread_priority(); };
    g_running = debugsrv::start(c);
    if (g_running)
        LOG("[debug] server listening on %s:%d (Switch tab > Debug, settings.ini %s=1; client: "
            "tools/switch/wwhd_debug.py; local network only, no password)", ip_text().c_str(), g_port,
            switch_settings::kKeyDebugServer);
}

bool quit_requested() { return g_quit.load(std::memory_order_relaxed); }
void request_quit() {
    LOG("[quit] quit requested");
    debugsrv::stop();
    g_quit = true;
}
bool running() { return g_running; }
int port() { return g_port; }

bool relaunch_through_loader(const char* why) {
    if (!envHasNextLoad()) {
        LOG("[relaunch] not started by a loader with next-load: no relaunch");
        return false;
    }
    // the NRO's own path: hbloader gives it as argv[0] (hbmenu starts "sdmc:/switch/wwhd/wwhd.nro")
    const char* self = __system_argc > 0 && __system_argv ? __system_argv[0] : nullptr;
    const size_t len = self ? strlen(self) : 0;
    if (len < 5 || strcmp(self + len - 4, ".nro") != 0) {
        LOG("[relaunch] this NRO's path is unknown (argv[0] %s): no relaunch", self ? self : "(none)");
        return false;
    }
    // the argument line hbmenu builds: the path first (quoted when it holds a space), then the arguments
    char args[768];
    const bool quote = strchr(self, ' ') != nullptr;
    snprintf(args, sizeof args, quote ? "\"%s\" %s" : "%s %s", self, why ? why : "");
    const Result rc = envSetNextLoad(self, args);
    if (R_FAILED(rc)) {
        LOG("[relaunch] envSetNextLoad failed (0x%X): no relaunch", rc);
        return false;
    }
    LOG("[relaunch] the loader starts %s again after the quit (%s)", self, why ? why : "");
    log_flush();
    request_quit();  // run_main_loop ends; quit_to_loader hands back to the loader, which loads the next program
    return true;
}

}  // namespace debug_switch
