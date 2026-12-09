// The deko3d renderer's device, presentation and host loop, and its entry in the renderer table (dk.h).
// Every GX2 swap presents the game's TV picture (present_source, dk_surfaces.h) with the picture adjustments,
// the FPS counter and the settings overlay (hold Minus); black until the game has copied a picture to the TV
// scan buffer. Also here: submits, the statistics, hitch log and trace.
#include <sys/iosupport.h>
#include <unistd.h>
extern "C" char* fake_heap_end;  // libnx: the end of the heap malloc grows into (sbrk)
#include "platform/bench_switch.h"  // (this fork) the performance test
#include "platform/hittrace_switch.h"  // (this fork, test) the hit trace
#include <switch.h>

#include "dk.h"
#include "dk_capture.h"
#include "framehash.h"  // (this fork, 10 Dec 2026)
#include "../../screenshot.h"  // (local, quit to hbmenu) its writer stopped at the quit
#include "dk_draw.h"
#include "render_prof.h"
#include "dk_shaders.h"
#include "dk_surfaces.h"
#include "dk_sync.h"
#include "hd2d.h"  // (hd-textures) its status line
#include "frame_pacing.h"  // (this fork, #23) vblank statistics and pacing modes
#include "../../interp_pacing.h"  // (local, 120 fps) even frame delivery (EvenSchedule)
namespace interp { int output_fps(); bool interp_on(); int fps(); void set_display_hz(int hz); void set_display_vrr(bool on);
                   int docked_vrr_mode(); void set_free_pacing(bool on); }
#include "../../platform/background_shaders_switch.h"  // (this fork) the counter's shader line
#include "../../platform/update_notice_switch.h"  // (local, quit to hbmenu) the update check's thread
#include "../../platform/thread_sampler.h"  // (this fork) the sampler's hitch mode
#include "../../platform/saltynx_switch.h"  // (this fork) the overlays' frame rate

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "audio_out.h"
#include "gfx/renderer.h"
#include "gfx/renderer_ext.h"
#include "gx2/shader_key_dirty.h"
#include "gfx/switch_renderer.h"
#include "gx2/gx2.h"
#include "../../interp.h"  // (local, item 10) dynamic resolution by frame-rate tier
#include "imgui.h"
#include "input.h"
#include "overlay/hostui.h"
#include "overlay/overlay.h"
#include "platform/debug_switch.h"
#include "platform/host.h"
#include "platform/input_switch.h"
#include "platform/settings_switch.h"
#include "runtime.h"
#include "lockstep.h"  // (this fork, #67)
#include "savestate.h"  // (local fix) ss::finish_auto_save on the way out
#include "platform/core_switch.h"  // (local, quit to hbmenu) the log writer and the guest memory
namespace audio_switch { void stop(); }  // (local, quit to hbmenu) audio_out_switch.cpp
void log_crash_write(const char* text, size_t n);  // (local, quit to hbmenu) core_switch.cpp: no lock taken

// (local, quit to hbmenu) every deko3d memory block alive, registered as it is created (the link wraps
// dkMemBlockCreate and dkMemBlockDestroy, cmake/SwitchPort.cmake): Quit destroys each before the device. A block
// made CPU-uncached keeps its heap pages uncached until it is destroyed, and the next program (hbmenu) faults on them
namespace {
Mutex g_memBlocksMutex;
std::vector<DkMemBlock>* g_memBlocks = nullptr;  // (allocated on first use: no static destructor)
bool g_quitting = false;  // set just before the return to the loader: libnx's exit steps are logged (quit_line)
}  // namespace
extern "C" DkMemBlock __real_dkMemBlockCreate(const DkMemBlockMaker* maker);
extern "C" DkMemBlock __wrap_dkMemBlockCreate(const DkMemBlockMaker* maker) {
    mutexLock(&g_memBlocksMutex);
    const DkMemBlock b = __real_dkMemBlockCreate(maker);
    if (b) {
        if (!g_memBlocks) g_memBlocks = new std::vector<DkMemBlock>();
        g_memBlocks->push_back(b);
    }
    mutexUnlock(&g_memBlocksMutex);
    return b;
}
extern "C" void __real_dkMemBlockDestroy(DkMemBlock b);
extern "C" void __wrap_dkMemBlockDestroy(DkMemBlock b) {
    mutexLock(&g_memBlocksMutex);
    if (g_memBlocks)
        for (size_t i = 0; i < g_memBlocks->size(); i++)
            if ((*g_memBlocks)[i] == b) {
                (*g_memBlocks)[i] = g_memBlocks->back();
                g_memBlocks->pop_back();
                break;
            }
    __real_dkMemBlockDestroy(b);
    mutexUnlock(&g_memBlocksMutex);
}
// (local, quit to hbmenu) deko3d's process-wide GPU session (libdrako3d dk_device.o: the GSV GPU session, its worker,
// client, sync session and an nv reference) is closed only by the handler it registers with atexit when the first
// device is created (nvLibAtExit); destroying the device just drops a count. The return to the loader goes out through
// _exit, which runs no atexit handler, so the session stayed open and hbmenu could not open its own (gsvOpenGpu
// 0x200F3: a black screen, 2026-11-24). The handlers registered while the device and queue are made are kept here
// (link: --wrap=atexit, cmake/SwitchPort.cmake) and run by quit_to_loader once the device is destroyed
namespace {
bool g_inDkCreate = false;
void (*g_dkAtExit[4])(void) = {};
int g_dkAtExitCount = 0;
}  // namespace
// (local, quit to hbmenu) the clock sessions of the stats line's "clocks:" (clock_report below): one clkrst session per
// module (CPU, GPU, memory). They were never closed, and clkrstExit closes only the service's own session: under
// hbloader the process outlives the program, so 3 sessions stayed open per launch, and the 8th launch died opening
// them at its first stats line (error 2162-0002, 2026-11-24). Closed in __libnx_exit, before clkrstExit
namespace {
uint64_t g_heldFrames = 0, g_heldLate = 0;  // (local, 120 fps) frames held for even delivery, and of those the ones a
                                            // next present pushed out late (present(); the 5 s pacing line)
ClkrstSession g_clockSessions[3];
int g_clockSessionsOpen = 0;
void close_clock_sessions() {
    while (g_clockSessionsOpen > 0) clkrstCloseSession(&g_clockSessions[--g_clockSessionsOpen]);
}
}  // namespace
extern "C" int __real_atexit(void (*f)(void));
extern "C" int __wrap_atexit(void (*f)(void)) {
    if (g_inDkCreate && g_dkAtExitCount < 4) g_dkAtExit[g_dkAtExitCount++] = f;
    return __real_atexit(f);
}
// (local, quit to hbmenu) libnx's exit runs the destructor functions (the default window's teardown may be one of
// them) and then userAppExit, before it closes its services and the SD card: each step is written to the log, so a
// crash there shows where (the crash handler can still write until the SD card is closed)
static void quit_line(const char* text) {
    if (g_quitting) log_crash_write(text, strlen(text));
}
extern "C" void __real___libc_fini_array(void);
extern "C" void __wrap___libc_fini_array(void) {
    quit_line("[quit] libnx exit: running the destructor functions\n");
    __real___libc_fini_array();
    quit_line("[quit] libnx exit: destructor functions done\n");
}
// (local, quit to hbmenu) libounce's own exit (init_malloc.o: __libnx_exit, then __appExit), step by step and
// in the same calls, but with the SD card closed last, so every step but the jump to the loader is logged.
// libounce_core: __appExit = userAppExit, __nx_gpu_exit (none here), __nx_win_exit (the Switch 2 display layer),
// fsdevUnmountAll, fsExit, timeExit, hidExit, appletExit, smExit; then __libnx_exit: _serviceGuardCloseAll (every
// service still open), _gsvSyncExit (the GPU sync session), _threadReleaseExited (stacks of ended threads), and
// __nx_exit to the loader. Both are weak there;
// this replaces them for every exit of the program
extern "C" {
void __nx_win_exit(void);
void _gsvSyncExit(void);
void _threadReleaseExited(void);
void __nx_exit(Result rc, LoaderReturnFn ret) NX_NORETURN;
void __libnx_exit(int rc) NX_NORETURN;
}
// (local, quit to hbmenu) the GPU supervisor's root (gsv) closed for good: libounce's gsvInitialize in the next
// program waits for as long as the previous root is still open (hbmenu on a black screen). It is closed by then;
// this only makes sure
static void quit_close_gsv() {
    for (int i = 0; i < 16 && gsvGetServiceSession()->session != INVALID_HANDLE && gsvGetServiceSession()->session != 0; i++)
        gsvExit();
}

// (local, quit to hbmenu, stage 1) shaped as KaiKart's return to hbmenu (kaihen_platform.c __appExit): the SD card
// stays mounted (unmounting it with other threads still around crashed there; hbmenu opens its own file system
// session), the loader's sm session is closed as it was given (no swap, sm_session_switch2.c), and nothing else is
// force-closed. The log stays open to the last step, so a log that ends before "handing back" shows the step
void __libnx_exit(int rc) {
    quit_line("[quit] libnx exit: the display layer (vi2)\n");
    __nx_win_exit();
    quit_line("[quit] libnx exit: the GPU sync session (gsv)\n");
    _gsvSyncExit();
    if (g_quitting) quit_close_gsv();
    quit_line("[quit] libnx exit: time service\n");
    timeExit();
    quit_line("[quit] libnx exit: input\n");
    hidExit();
    quit_line("[quit] libnx exit: applet\n");
    appletExit();
    quit_line("[quit] libnx exit: stacks of ended threads\n");
    _threadReleaseExited();
    quit_line("[quit] libnx exit: sm (the SD card stays mounted)\n");
    smExit();
    // (as libounce's own __libnx_exit: under hbloader the process outlives the program, so a session left open would
    // stay open for the next program; hbmenu then cannot open its own). The SD card's file system and the log file are
    // sessions of their own and stay open
    // the services this program opens, closed one at a time with a line before each, so a hang shows which one (an
    // exit of a service that is not open does nothing)
    struct { const char* line; void (*exit)(void); } closes[] = {
        {"[quit] libnx exit: closing apm (the GPU profile)\n", apmExit},
        {"[quit] libnx exit: closing the clock sessions (clkrst, the stats line's clocks)\n", close_clock_sessions},
        {"[quit] libnx exit: closing clkrst (clock overrides)\n", clkrstExit},
        {"[quit] libnx exit: closing pcv (clock overrides)\n", pcvExit},
        {"[quit] libnx exit: closing setsys\n", setsysExit},
        {"[quit] libnx exit: closing set\n", setExit},
        {"[quit] libnx exit: closing audout\n", audoutExit},
        {"[quit] libnx exit: closing lbl\n", lblExit},
        {"[quit] libnx exit: closing caps:sc\n", capsscExit},
        {"[quit] libnx exit: closing vi\n", viExit},
        {"[quit] libnx exit: closing nvfence\n", nvFenceExit},
        {"[quit] libnx exit: closing nvmap\n", nvMapExit},
        {"[quit] libnx exit: closing nvdrv\n", nvExit},
    };
    for (const auto& c : closes) {
        quit_line(c.line);
        c.exit();
    }
    // fs stays open while anything can still write to the card (the log, its writer thread): closing it there hung
    // (2026-11-24)
    quit_line("[quit] libnx exit: closing the SD card and fs, then handing back to the loader (the log ends here)\n");
    if (g_quitting)
        if (const int fd = fileno(stderr); fd >= 0) close(fd);  // (the log file: nothing writes to the card after this)
    // (2026-11-24) the SD card and fs closed, now that every thread has ended: under hbloader the process outlives
    // the program, so a file system session left open stayed open for good, one more per launch, until a later
    // launch's fsInitialize failed and libnx aborted before the log opened (error 2162-0002 after 8 or 9 quits)
    fsdevUnmountAll();
    fsExit();
    __nx_exit(rc, envGetExitFuncPtr());
}

// the renderer's own shaders, compiled by uam at build time (CMakeLists.txt, gfx/deko/shaders)
#include "depth_fsh_dksh.h"
#include "fxaa_fsh_dksh.h"
#include "sharpen_fsh_dksh.h"
#include "upscale_fsh_dksh.h"
#include "imgui_fsh_dksh.h"
#include "imgui_vsh_dksh.h"
#include "present_fsh_dksh.h"
#include "present_vsh_dksh.h"
#include "text_fsh_dksh.h"
#include "text_vsh_dksh.h"

namespace gfxdk {
Renderer R;

namespace {
constexpr uint32_t kSwapImages = 3;
// the window (swapchain images): 1280x720 handheld, 1920x1080 docked (window_wanted below); the game's picture is
// scaled into it by the present pass. Render thread only once the device exists.
uint32_t g_winW = 1280, g_winH = 720;
uint64_t g_windowResizes = 0;  // swapchains recreated for a new window size (the stats line)
// the console's operation mode as the host loop last read it (run_main_loop: appletGetOperationMode, which libnx
// updates on AppletMessage_OperationModeChanged): 1 docked (TV), 0 handheld, -1 not read yet
std::atomic<int> g_opMode{-1};

// WWHD_DK_DOCKED_1080 (on unless =0): docked, the window is 1920x1080 (the TV's output); handheld 1280x720 (the
// screen). =0: 1280x720 always (the old path; the system scales it to the TV). WWHD_DK_WINDOW=WxH (at most
// 1920x1080) forces that size in both modes, for A/B tests in handheld. The game renders its picture at the
// internal resolution of the mode's picture profile (settings_switch.h; docked 1.5x = 1920x1080 by default, lower
// while dynamic resolution needs it): the present pass scales it into the window.
// (local, Batch 2) on Switch 2 the handheld screen is 1920x1080 too, so handheld also gets a 1920x1080 window
// (the 1.5x picture shown 1:1); WWHD_DK_HANDHELD_1080=0 keeps the Switch 1 handheld 1280x720.
struct WindowConfig {
    int mode = 1;  // 0 always 1280x720, 1 by the operation mode, 2 forced
    uint32_t w = 0, h = 0;
    bool handheld1080 = false;
};
const WindowConfig& window_config() {
    static const WindowConfig c = [] {
        WindowConfig c;
        if (const char* e = getenv("WWHD_DK_WINDOW"); e && *e) {
            unsigned w = 0, h = 0;
            if (sscanf(e, "%ux%u", &w, &h) == 2 && w >= 320 && h >= 180 && w <= 1920 && h <= 1080) {
                c.mode = 2;
                c.w = w;
                c.h = h;
            } else
                LOG("[dk] WWHD_DK_WINDOW=%s ignored: WxH from 320x180 to 1920x1080", e);
        }
        if (c.mode != 2)
            if (const char* e = getenv("WWHD_DK_DOCKED_1080"); e && *e == '0') c.mode = 0;
#ifdef __SWITCH2__
        if (c.mode == 1) {
            const char* e = getenv("WWHD_DK_HANDHELD_1080");
            c.handheld1080 = !(e && *e == '0');
        }
#endif
        if (c.mode == 2)
            LOG("[dk] window: %ux%u in both modes (WWHD_DK_WINDOW); the game's 1280x720 picture is scaled into it", c.w, c.h);
        else if (c.mode == 1 && c.handheld1080)
            LOG("[dk] window: 1920x1080 docked and handheld (Switch 2 screen; WWHD_DK_HANDHELD_1080=0: handheld 1280x720)");
        else if (c.mode == 1)
            LOG("[dk] window: docked 1920x1080, handheld 1280x720, the swapchain recreated when the mode changes; the game's "
                "1280x720 picture is scaled into it (WWHD_DK_DOCKED_1080=0: 1280x720 always, the old path)");
        else
            LOG("[dk] window: 1280x720 in both modes (WWHD_DK_DOCKED_1080=0, the old path; docked the system scales it)");
        return c;
    }();
    return c;
}
void window_wanted(uint32_t& w, uint32_t& h) {
    const WindowConfig& c = window_config();
    if (c.mode == 2) {
        w = c.w;
        h = c.h;
        return;
    }
    const bool big = c.mode == 1 && (c.handheld1080 || g_opMode.load(std::memory_order_relaxed) == 1);
    w = big ? 1920 : 1280;
    h = big ? 1080 : 720;
}
// the host loop: the operation mode, logged when it changes (appletMainLoop handled the applet message)
void poll_operation_mode() {
    const int docked = appletGetOperationMode() == AppletOperationMode_Console ? 1 : 0;
    const int before = g_opMode.exchange(docked, std::memory_order_relaxed);
    if (before == docked) return;
    uint32_t w, h;
    window_wanted(w, h);
    if (before < 0)
        LOG("[dk] operation mode: %s; window %ux%u", docked ? "docked (TV)" : "handheld", w, h);
    else
        LOG("[dk] operation mode changed (AppletMessage_OperationModeChanged): now %s; window %ux%u from the next present",
            docked ? "docked (TV)" : "handheld", w, h);
}
#ifdef WWHD_DEKO3D_DEBUG_LIB
constexpr bool kDebugLib = true;  // linked against libdeko3dd (CMakeLists.txt)
#else
constexpr bool kDebugLib = false;
#endif

DkSwapchain g_swapchain = nullptr;
DkImage g_swapImages[kSwapImages];
DkImage g_depth;
DkShader g_shaders[kShaderCount];
bool g_shaderOk[kShaderCount] = {};
DkShader g_presentShaders[2];  // the present pass of the game's picture (vertex, fragment)
bool g_presentOk = false;
std::atomic<int> g_debugMessages{0};

// deko3d's messages. Only the debug library (libdeko3dd, WWHD_DEKO3D_DEBUG_LIB) calls this: its checks of
// every call, warnings (result DkResult_Success) and errors, after which it traps. The release library calls
// nothing on an error: it aborts with result 2359-xxxx (diagAbortWithResult), the log writer thread's last
// lines lost; hence the log_flush() before each creation and the queue checks in present().
void debug_message(void*, const char* context, DkResult result, const char* message) {
    if (result != DkResult_Success)  // a trap follows: the error ends the process here, readably
        fatal("[dk] deko3d error in %s: result %d: %s (frame %llu)", context ? context : "?", int(result),
              message ? message : "", (unsigned long long)R.frame + 1);
    // GPU queue error reporting
    static std::atomic<int> errorReportLines{0};
    if (message && strstr(message, "entered error state")) errorReportLines.store(400);
    if (errorReportLines.load() > 0) {
        errorReportLines.fetch_sub(1);
        LOG("[dk] deko3d %s: %s", context ? context : "?", message);
        return;
    }
    const int n = g_debugMessages.fetch_add(1);
    if (n < 200) LOG("[dk] deko3d %s: %s", context ? context : "?", message ? message : "");
    else if (n == 200) LOG("[dk] deko3d: more messages, not logged");
}

// deko3d aborts on any call that touches a queue in an error state (a GPU fault: submit, acquire, present,
// flush): checked before each, the error ends the process with the frame and the counts in the log
void check_queue(const char* before, uint64_t frame) {
    if (!dkQueueIsInErrorState(R.queue)) return;
    const Renderer::Counts& c = R.counts;
    fatal("[dk] the deko3d queue is in an error state (a GPU fault) before %s of frame %llu; deko3d messages %d; "
          "GX2 so far: %llu draws (%llu executed), %llu clears, %llu surface copies, %llu scan copies",
          before, (unsigned long long)frame, g_debugMessages.load(), (unsigned long long)c.draws,
          (unsigned long long)R.drawCount, (unsigned long long)c.clears, (unsigned long long)c.copies,
          (unsigned long long)c.scans);
}

void load_shaders() {
    static const struct {
        const uint8_t* data;
        size_t size;
        const char* name;
    } kEmbedded[kShaderCount] = {
        {text_vsh_dksh, text_vsh_dksh_size, "text_vsh"},          {text_fsh_dksh, text_fsh_dksh_size, "text_fsh"},
        {imgui_vsh_dksh, imgui_vsh_dksh_size, "imgui_vsh"},       {imgui_fsh_dksh, imgui_fsh_dksh_size, "imgui_fsh"},
        {depth_fsh_dksh, depth_fsh_dksh_size, "depth_fsh"},        {fxaa_fsh_dksh, fxaa_fsh_dksh_size, "fxaa_fsh"},
        {sharpen_fsh_dksh, sharpen_fsh_dksh_size, "sharpen_fsh"},      {upscale_fsh_dksh, upscale_fsh_dksh_size, "upscale_fsh"},
    };
    size_t bytes = 0;
    int ok = 0;
    for (int i = 0; i < kShaderCount; i++) {
        g_shaderOk[i] = code_load(g_shaders[i], kEmbedded[i].data, uint32_t(kEmbedded[i].size), kEmbedded[i].name);
        ok += g_shaderOk[i];
        bytes += kEmbedded[i].size;
    }
    g_presentOk = code_load(g_presentShaders[0], present_vsh_dksh, uint32_t(present_vsh_dksh_size), "present_vsh") &&
                  code_load(g_presentShaders[1], present_fsh_dksh, uint32_t(present_fsh_dksh_size), "present_fsh");
    bytes += present_vsh_dksh_size + present_fsh_dksh_size;
    LOG("[dk] embedded shaders: %d of %d loaded, present pass %s (%zu bytes of DKSH)", ok, int(kShaderCount),
        g_presentOk ? "loaded" : "NOT loaded: the game's picture cannot be shown", bytes);
}

ImageAlloc g_swapMem[kSwapImages], g_depthMem;

void init_image(DkImage& image, ImageAlloc& mem, DkImageFormat format, uint32_t flags, const char* what) {
    DkImageLayoutMaker m;
    dkImageLayoutMakerDefaults(&m, R.device);
    m.flags = flags;
    m.format = format;
    m.dimensions[0] = g_winW;
    m.dimensions[1] = g_winH;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &m);
    mem = image_alloc(uint32_t(dkImageLayoutGetSize(&layout)), dkImageLayoutGetAlignment(&layout));
    dkImageInitialize(&image, &layout, mem.block, mem.offset);
    LOG("[dk] %s: %ux%u, %u KiB at image heap offset 0x%X", what, g_winW, g_winH, mem.size >> 10, mem.offset);
}

void init_swapchain() {
    const DkImage* images[kSwapImages];
    for (uint32_t i = 0; i < kSwapImages; i++) {
        char what[48];
        snprintf(what, sizeof what, "swapchain image %u (RGBA8)", i);
        init_image(g_swapImages[i], g_swapMem[i], DkImageFormat_RGBA8_Unorm,
                   DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression, what);
        images[i] = &g_swapImages[i];
    }
    init_image(g_depth, g_depthMem, DkImageFormat_Z24S8, DkImageFlags_UsageRender | DkImageFlags_HwCompression,
               "present pass depth buffer (Z24S8)");
#ifdef __SWITCH2__
    // (local, Batch 2) the window's own size to the images' (it stayed 1280x720 with 1920x1080 images, leaving the
    // compositor to scale); both modes the same, as the swapchain is recreated when the size changes.
    // WWHD_DK_MODE_DIMS=0 leaves the window's size to libounce, as before
    if (const char* e = getenv("WWHD_DK_MODE_DIMS"); !(e && *e == '0')) {
        const Result mrc = nwindowSetModeDimensions(nwindowGetDefault(), g_winW, g_winH, g_winW, g_winH);
        if (R_FAILED(mrc)) LOG("[dk] window: nwindowSetModeDimensions %ux%u: rc 0x%X", g_winW, g_winH, mrc);
    }
#endif
    DkSwapchainMaker m;
    dkSwapchainMakerDefaults(&m, R.device, nwindowGetDefault(), images, kSwapImages);
    LOG("[dk] creating the swapchain on the default window");
    log_flush();  // a failed creation aborts (debug_message)
    g_swapchain = dkSwapchainCreate(&m);
    dkSwapchainSetSwapInterval(g_swapchain, 1);
    u32 nw = 0, nh = 0;
    nwindowGetDimensions(nwindowGetDefault(), &nw, &nh);
    LOG("[dk] swapchain: %u RGBA8 images of %ux%u on the default window (%ux%u), swap interval 1 until the first present (frame_pacing)", kSwapImages, g_winW,
        g_winH, nw, nh);
}

// a new window size (the operation mode changed): the GPU finishes what was submitted (the previous present
// passes into the old images), the old swapchain releases the window's buffers (nwindowReleaseBuffers), and new
// images and a new swapchain of the new size take their place (deko3d sets the window's dimensions from them,
// nwindowSetDimensions). The old images' memory is freed once the GPU is done with this frame. The next present
// sets the swap interval again (frame_pacing, #23: the game's, 2 at 30 fps); relaxed vsync is gx2_core's own
// pacing (steady clock, 59.94 Hz), the same in both modes.
void resize_window(uint32_t w, uint32_t h, uint64_t frame) {
    const uint64_t t0 = now_ns();
    const uint32_t ow = g_winW, oh = g_winH;
    check_queue("recreating the swapchain", frame);
    dkQueueWaitIdle(R.queue);
    const uint64_t t1 = now_ns();
    dkSwapchainDestroy(g_swapchain);
    g_swapchain = nullptr;
    for (uint32_t i = 0; i < kSwapImages; i++) image_free_later(g_swapMem[i]);
    image_free_later(g_depthMem);
    g_winW = w;
    g_winH = h;
    init_swapchain();
    g_windowResizes++;
    LOG("[dk] frame %llu: window %ux%u -> %ux%u: swapchain recreated in %.1f ms (GPU idle wait %.1f ms), swap interval set again at the next present",
        (unsigned long long)frame, ow, oh, w, h, double(now_ns() - t0) / 1e6, double(t1 - t0) / 1e6);
}

// ---- state for the renderer's own passes
void bind_pass_state(bool blend, bool depthTest) {
    DkRasterizerState rs;
    dkRasterizerStateDefaults(&rs);
    rs.cullMode = DkFace_None;
    dkCmdBufBindRasterizerState(R.cmd, &rs);
    DkColorState cs;
    dkColorStateDefaults(&cs);
    dkColorStateSetBlendEnable(&cs, 0, blend);
    dkCmdBufBindColorState(R.cmd, &cs);
    DkColorWriteState cw;
    dkColorWriteStateDefaults(&cw);
    dkCmdBufBindColorWriteState(R.cmd, &cw);
    DkBlendState bs;
    dkBlendStateDefaults(&bs);
    dkBlendStateSetFactors(&bs, DkBlendFactor_SrcAlpha, DkBlendFactor_InvSrcAlpha, DkBlendFactor_One,
                           DkBlendFactor_InvSrcAlpha);
    dkCmdBufBindBlendStates(R.cmd, 0, &bs, 1);
    DkDepthStencilState ds;
    dkDepthStencilStateDefaults(&ds);
    ds.depthTestEnable = depthTest;
    ds.depthWriteEnable = depthTest;
    ds.depthCompareOp = DkCompareOp_Less;
    dkCmdBufBindDepthStencilState(R.cmd, &ds);
}

void set_view(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    const DkViewport vp = {float(x), float(y), float(w), float(h), 0.0f, 1.0f};
    const DkScissor sc = {x, y, w, h};
    dkCmdBufSetViewports(R.cmd, 0, &vp, 1);
    dkCmdBufSetScissors(R.cmd, 0, &sc, 1);
}

bool bind_shaders(ShaderId vs, ShaderId fs) {
    if (!g_shaderOk[vs] || !g_shaderOk[fs]) return false;
    const DkShader* sh[] = {&g_shaders[vs], &g_shaders[fs]};
    dkCmdBufBindShaders(R.cmd, DkStageFlag_GraphicsMask, sh, 2);
    return true;
}

// ---- text: the FPS counter's 3x5 pixel font (as the OpenGL renderer's), one draw per text box
uint32_t glyph_bits(char c) {
    static const struct { char c; const char* rows; } kFont[] = {
        {'0', "111101101101111"}, {'1', "010110010010111"}, {'2', "111001111100111"}, {'3', "111001111001111"},
        {'4', "101101111001001"}, {'5', "111100111001111"}, {'6', "111100111101111"}, {'7', "111001001001001"},
        {'8', "111101111101111"}, {'9', "111101111001111"}, {'A', "010101111101101"}, {'B', "110101110101110"},
        {'C', "011100100100011"}, {'D', "110101101101110"}, {'E', "111100110100111"}, {'F', "111100110100100"},
        {'G', "011100101101011"}, {'H', "101101111101101"}, {'I', "111010010010111"}, {'J', "001001001101010"},
        {'K', "101101110101101"}, {'L', "100100100100111"}, {'M', "101111111101101"}, {'N', "110101101101101"},
        {'O', "010101101101010"}, {'P', "110101110100100"}, {'Q', "010101101110011"}, {'R', "110101110101101"},
        {'S', "011100010001110"}, {'T', "111010010010010"}, {'U', "101101101101111"}, {'V', "101101101101010"},
        {'W', "101101111111101"}, {'X', "101101010101101"}, {'Y', "101101010010010"}, {'Z', "111001010100111"},
        {'%', "101001010100101"}, {':', "000010000010000"}, {'/', "001001010100100"}, {'-', "000000111000000"},
        {'.', "000000000000010"}, {',', "000000000010100"}, {'=', "000111000111000"}, {'(', "010100100100010"},
        {')', "010001001001010"}, {'>', "100010001010100"}, {'<', "001010100010001"}, {'+', "000010111010000"},
    };
    for (auto& g : kFont)
        if (g.c == c) {
            uint32_t bits = 0;
            for (int i = 0; i < 15; i++) bits = bits << 1 | uint32_t(g.rows[i] == '1');
            return bits;
        }
    return 0;  // space and anything else
}

struct TextUbo {  // text_fsh.glsl, std140
    float box[4];
    int32_t grid[4];
    float fg[4], bg[4];
    uint32_t glyphs[768];  // uvec4 glyphs[192]: character i in component i & 3 of entry i >> 2
};
static_assert(offsetof(TextUbo, box) == 0 && offsetof(TextUbo, grid) == 16 && offsetof(TextUbo, fg) == 32 &&
                  offsetof(TextUbo, bg) == 48 && offsetof(TextUbo, glyphs) == 64 && sizeof(TextUbo) == 64 + 768 * 4,
              "TextUbo must match text_fsh.glsl's std140 block");

// start-up self-test of the FPS counter's data: the glyph bits of the characters it shows, the TextUbo
// offsets next to the std140 offsets text_fsh.glsl reads, and the shader's lookup replayed on the CPU for
// a sample line (the characters read back from the packed words, as text_fsh selects them)
void text_self_test() {
    std::string bits;
    for (const char* c = "0123456789FPS."; *c; c++) {
        char b[16];
        snprintf(b, sizeof b, " %c=%04X", *c, glyph_bits(*c));
        bits += b;
    }
    LOG("[dk] FPS counter self-test: glyph bits (3x5, row 0 in bits 14-12)%s", bits.c_str());
    const size_t off[5] = {offsetof(TextUbo, box), offsetof(TextUbo, grid), offsetof(TextUbo, fg), offsetof(TextUbo, bg),
                           offsetof(TextUbo, glyphs)};
    static const size_t kStd140[5] = {0, 16, 32, 48, 64};
    const bool layoutOk = !memcmp(off, kStd140, sizeof off);
    LOG("[dk] FPS counter self-test: TextUbo offsets box %zu grid %zu fg %zu bg %zu glyphs %zu, size %zu (text_fsh.glsl "
        "std140: 0 16 32 48 64, size 3136): %s", off[0], off[1], off[2], off[3], off[4], sizeof(TextUbo),
        layoutOk ? "match" : "MISMATCH");
    // the shader's lookup: entry i >> 2, component i & 3, bit (4 - row) * 3 + (2 - column)
    const std::string sample = "30.0 FPS";
    TextUbo t{};
    for (size_t i = 0; i < sample.size(); i++) t.glyphs[i] = glyph_bits(sample[i]);
    std::string back;
    for (int i = 0; i < int(sample.size()); i++) {
        const uint32_t* q = &t.glyphs[(i >> 2) * 4];
        const uint32_t g = q[i & 3];
        char found = '?';
        for (const char* c = " 0123456789FPS."; *c; c++)
            if (glyph_bits(*c) == g) {
                found = *c;
                break;
            }
        back += found;
    }
    LOG("[dk] FPS counter self-test: \"%s\" packed and read back as \"%s\": %s", sample.c_str(), back.c_str(),
        back == sample ? "ok" : "MISMATCH");
}

// lines at (left, top) in window pixels, `scale` window pixels per font pixel
void draw_text(int left, int top, int scale, const std::vector<std::string>& lines, const float fg[4], const float bg[4]) {
    if (lines.empty() || !bind_shaders(kTextVs, kTextFs)) return;
    int columns = 0;
    for (auto& l : lines) columns = std::max(columns, int(l.size()));
    const int rows = std::min(int(lines.size()), 768 / std::max(columns, 1));
    constexpr uint32_t kUboSize = (sizeof(TextUbo) + 255) & ~255u;
    StreamAlloc u = stream_alloc(kUboSize, DK_UNIFORM_BUF_ALIGNMENT);
    if (!u) return;
    TextUbo t{};
    t.box[0] = float(left);
    t.box[1] = float(top);
    t.box[2] = float(scale);
    t.grid[0] = columns;
    t.grid[1] = rows;
    memcpy(t.fg, fg, sizeof t.fg);
    memcpy(t.bg, bg, sizeof t.bg);
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < int(lines[size_t(r)].size()); c++) t.glyphs[r * columns + c] = glyph_bits(lines[size_t(r)][size_t(c)]);
    memcpy(u.cpu, &t, sizeof t);
    const int w = (columns * 4 + 1) * scale, h = (rows * 6 + 1) * scale;
    bind_pass_state(true, false);
    set_view(uint32_t(left), uint32_t(top), uint32_t(std::min<int>(w, int(g_winW) - left)),
             uint32_t(std::min<int>(h, int(g_winH) - top)));
    const DkBufExtents ubo = {u.gpu, kUboSize};
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, &ubo, 1);
    dkCmdBufBindVtxAttribState(R.cmd, nullptr, 0);
    dkCmdBufBindVtxBufferState(R.cmd, nullptr, 0);
    dkCmdBufDraw(R.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
}

// ---- performance overlay in the top-left corner (WWHD_FPS, the OpenGL renderer's counter)
std::atomic<int> g_fpsMode{-1};  // -1: not read yet
int overlay_mode() {
    int mode = g_fpsMode.load(std::memory_order_relaxed);
    if (mode < 0) {
        const char* e = getenv("WWHD_FPS");
        mode = e && *e ? atoi(e) : 0;  // off for players; the Switch tab or WWHD_FPS turn it on
        int expected = -1;
        if (!g_fpsMode.compare_exchange_strong(expected, mode)) mode = expected;
    }
    return mode;
}

struct OverlayStats {
    double renderBusy = -1, gpuBusyPct = -1, draws = 0;
} overlayStats;

void draw_fps() {
    const int mode = overlay_mode();
    if (mode <= 0) return;
    static uint64_t windowStart = now_ns(), windowFrame = R.frame;
    static double fps = 0;
    const uint64_t now = now_ns();
    if (now - windowStart >= 500'000'000) {
        fps = double(R.frame - windowFrame) * 1e9 / double(now - windowStart);
        windowStart = now;
        windowFrame = R.frame;
    }
    std::vector<std::string> lines;
    char b[32];
    snprintf(b, sizeof b, "%.1f FPS", fps);
    lines.push_back(b);
    if (mode >= 2) {
        auto& s = overlayStats;
        if (s.renderBusy >= 0) {
            snprintf(b, sizeof b, "RT %.0f%% DR %.0f", s.renderBusy / 10, s.draws);
            lines.push_back(b);
        }
        if (s.gpuBusyPct >= 0) {
            snprintf(b, sizeof b, "GPU BUSY %.0f%%", s.gpuBusyPct);
            lines.push_back(b);
        }
    }
    {  // (this fork) shaders being compiled: for the draws of this place, and the background list
        size_t forDraws = 0, background = 0;
        shader_queue(forDraws, background);
        if (forDraws) {
            snprintf(b, sizeof b, "SHADERS %zu", forDraws);
            lines.push_back(b);
        }
        if (background_shaders::running()) {
            const background_shaders::CardState c = background_shaders::card();
            const char* wait = background_shaders::paused() ? " WAIT" : "";
            if (c.phase == background_shaders::CardState::kCompiling && c.total)
                snprintf(b, sizeof b, "BG SHADERS %.0f%%%s", 100.0 * double(c.done) / double(c.total), wait);
            else
                snprintf(b, sizeof b, "BG SHADERS READ%s", wait);
            lines.push_back(b);
        } else if (background) {
            snprintf(b, sizeof b, "BG SHADERS %zu", background);
            lines.push_back(b);
        }
    }
    static const float fg[4] = {1.0f, 0.95f, 0.35f, 1.0f}, bg[4] = {0, 0, 0, 0.6f};
    const int scale = std::max(2, int(g_winH) / 180), margin = std::max(4, int(g_winH) / 90);  // 4 and 8 at 720, 6 and 12 at 1080
    draw_text(margin, margin, scale, lines, fg, bg);
}

// ---- picture adjustments (gfx/switch_renderer.h): kept for the present pass of the game's picture
// (P2)
std::mutex g_gradeMu;
gfxsw::PictureGrade g_gradeSet;
bool g_gradeChanged = false;
gfxsw::PictureGrade picture_grade() {
    {
        std::lock_guard<std::mutex> lk(g_gradeMu);
        if (g_gradeChanged) return g_gradeSet;
    }
    static const gfxsw::PictureGrade g = [] {
        gfxsw::PictureGrade g;
        auto read = [](const char* name, float& v, float lo, float hi) {
            const char* e = getenv(name);
            if (!e || !*e) return;
            v = std::clamp(strtof(e, nullptr), lo, hi);
            LOG("[dk] %s=%.2f", name, v);
        };
        read("WWHD_EXPOSURE", g.exposure, 0.25f, 4.0f);
        read("WWHD_CONTRAST", g.contrast, 0.0f, 2.0f);
        read("WWHD_SATURATION", g.saturation, 0.0f, 3.0f);
        read("WWHD_GAMMA", g.gamma, 0.5f, 2.0f);
        read("WWHD_VIBRANCE", g.vibrance, 0.0f, 1.0f);
        return g;
    }();
    return g;
}

// ---- the game's TV picture into the window: fit 16:9 (bars around other shapes), row 0 at the top, with
// the picture adjustments and, for an sRGB TV format, sRGB encoding (as gfx/gl present)
struct PresentUbo {  // present_fsh.glsl, std140
    float grade[4];
    int32_t encode[4];  // x: encode as sRGB (sRGB TV format); y: the image is sRGB (sampling decoded it); z: unused (was FSR 1)
    float grade2[4];    // (local) x: vibrance 0..1
};
// where the picture went in the window (GamePad touch, gfxsw::gamepad_touch): x, y, w, h; w 0 while the
// GamePad picture is not the one shown
std::atomic<int> g_padRect[4] = {0, 0, 0, 0};
std::atomic<bool> g_gamepadView{true};  // the GamePad picture (the controller acts as the GamePad by default)
// (local) Night mode (gfxsw::night_mode): a warm tint with less blue in the present pass, its strength in percent
std::atomic<bool> g_nightOn{false};
std::atomic<int> g_nightStrength{50};
std::atomic<bool> g_gamepadPip{false};  // the GamePad picture in a corner of the TV's (gfxsw::gamepad_pip)
// the scene filters' taps expect values in 0..1 (FXAA, sharpening, the upscaler): UNORM and sRGB pictures only.
// (FormatInfo::FLOAT is the type the shader sees: UNORM, SNORM and float formats alike)
bool unorm_picture(const Surface& s) {
    if (s.fmt.kind != FormatInfo::FLOAT || (s.format & 0x200)) return false;  // integer, or SNORM (GX2 flag 0x200)
    switch (s.fmt.image) {
    case DkImageFormat_R16_Float: case DkImageFormat_R32_Float: case DkImageFormat_RG16_Float: case DkImageFormat_RG32_Float:
    case DkImageFormat_RG11B10_Float: case DkImageFormat_RGBA16_Float: case DkImageFormat_RGBA32_Float: return false;
    default: return true;
    }
}
// `corner`: the picture in the window's bottom right corner, a third of its width (the GamePad picture-in-picture)
bool draw_picture(const PresentSource& src, bool capture, bool corner = false) {
    if (!g_presentOk || !src.surface || !src.width || !src.height) return false;
    commit_descriptors();  // present_source wrote the picture's view into kPresentImageId
    const float a = float(src.width) / float(src.height);
    const int areaW = corner ? int(g_winW) / 3 : int(g_winW), areaH = int(g_winH);
    int w = areaW, h = int(float(areaW) / a);
    if (h > areaH) {
        h = areaH;
        w = int(float(areaH) * a);
    }
    const int margin = corner ? int(g_winH) / 40 : 0;
    const int x = corner ? int(g_winW) - w - margin : (int(g_winW) - w) / 2;
    const int y = corner ? int(g_winH) - h - margin : (int(g_winH) - h) / 2;
    const bool pad = src.imageId == kGamepadImageId;
    g_padRect[0] = x, g_padRect[1] = y, g_padRect[3] = h;
    g_padRect[2] = pad ? w : 0;
    constexpr uint32_t kUboSize = (sizeof(PresentUbo) + 255) & ~255u;
    StreamAlloc u = stream_alloc(kUboSize, DK_UNIFORM_BUF_ALIGNMENT);
    if (!u) return false;
    const gfxsw::PictureGrade g = picture_grade();
    const bool encode = R.tvSrgb.load(std::memory_order_relaxed);
    // a picture of the window's size is copied pixel for pixel; others are filtered. (local, item 7 phase 2) FSR 1
    // moved before the HUD (the upscaler, surfaces.cpp upscale_scene): with it the picture comes here at full size
    const bool exact = src.pw == uint32_t(w) && src.ph == uint32_t(h);
    // (local) encode.w: Night mode's strength in percent (0: off; never in captures, so debug pictures keep the game's colours)
    const int night = !capture && g_nightOn.load(std::memory_order_relaxed) ? g_nightStrength.load(std::memory_order_relaxed) : 0;
    PresentUbo p{{g.exposure, g.contrast, g.saturation, g.gamma}, {encode ? 1 : 0, src.srgb ? 1 : 0, 0, night},
                 {g.vibrance, 0, 0, 0}};
    memcpy(u.cpu, &p, sizeof p);
    static int encoded = -1;
    if (!pad && int(encode) * 2 + int(src.srgb) != encoded) {
        encoded = int(encode) * 2 + int(src.srgb);
        LOG("[dk] presenting the game's picture (%ux%u, GX2 format %03X%s) with %s", src.width, src.height,
            src.surface->format, src.srgb ? ", sRGB" : "", encode ? "sRGB encoding (sRGB TV format)" : "no encoding");
    }
    const bool integer = src.surface->fmt.kind != FormatInfo::FLOAT;
    const DkResHandle tex =
        dkMakeTextureHandle(src.imageId, exact || integer ? kPresentNearestSamplerId : kPresentLinearSamplerId);
    bind_pass_state(false, false);
    set_view(uint32_t(x), uint32_t(y), uint32_t(w), uint32_t(h));
    const DkShader* sh[] = {&g_presentShaders[0], &g_presentShaders[1]};
    dkCmdBufBindShaders(R.cmd, DkStageFlag_GraphicsMask, sh, 2);
    const DkBufExtents ubo = {u.gpu, kUboSize};
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, &ubo, 1);
    dkCmdBufBindTextures(R.cmd, DkStage_Fragment, 0, &tex, 1);
    dkCmdBufBindVtxAttribState(R.cmd, nullptr, 0);
    dkCmdBufBindVtxBufferState(R.cmd, nullptr, 0);
    dkCmdBufDraw(R.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
    if (capture)
        LOG("[dk] capture frame %llu: presented %s (image %ux%u, descriptor %u) at %d,%d %dx%d", (unsigned long long)R.frame + 1,
            trace_name(src.surface).c_str(), src.pw, src.ph, src.imageId, x, y, w, h);
    return true;
}

// The clocks the console runs at (CPU, GPU, memory), as the OpenGL renderer reports them: clkrst
// (8.0.0+) or pcv; nothing if the game may use neither.
std::string clock_report() {
    static int state = 0;  // 0: not tried, 1: clkrst, 2: pcv, -1: unavailable
    ClkrstSession* const sessions = g_clockSessions;  // (local, quit to hbmenu) closed at quit: close_clock_sessions
    static const PcvModuleId ids[3] = {PcvModuleId_CpuBus, PcvModuleId_GPU, PcvModuleId_EMC};
    static const PcvModule modules[3] = {PcvModule_CpuBus, PcvModule_GPU, PcvModule_EMC};
    if (state == 0) {
        state = -1;
        if (hosversionAtLeast(8, 0, 0)) {
            if (R_SUCCEEDED(clkrstInitialize())) {
                bool ok = true;
                for (int i = 0; i < 3 && ok; i++) {
                    ok = R_SUCCEEDED(clkrstOpenSession(&sessions[i], ids[i], 3));
                    if (ok) g_clockSessionsOpen = i + 1;
                }
                if (ok) state = 1;
                else close_clock_sessions();
            }
        } else if (R_SUCCEEDED(pcvInitialize()))
            state = 2;
        if (state < 0) LOG("[dk] clocks: the clock services (clkrst, pcv) cannot be used: not logged");
    }
    if (state < 0) return "";
    u32 hz[3] = {};
    for (int i = 0; i < 3; i++) {
        if (state == 1) clkrstGetClockRate(&sessions[i], &hz[i]);
        else pcvGetClockRate(modules[i], &hz[i]);
    }
    char b[96];
    snprintf(b, sizeof b, "CPU %u MHz, GPU %u MHz, memory %u MHz", hz[0] / 1000000, hz[1] / 1000000, hz[2] / 1000000);
    return b;
}

// ---- captures (both sticks clicked): the next frame's passes, draws and present pass in the log, and its
// pictures, render targets and textures as PNG files (dk_capture.h, capture.cpp)
std::atomic<bool> g_captureRequested{false};
std::atomic<bool> g_picturesRequested{false};  // the debug server's screenshot: the next frame's pictures only
uint64_t g_captureFrame = ~0ull;
bool capturing() { return R.frame + 1 == g_captureFrame; }

// WWHD_DYNAMIC_RES (on unless =0; gfx/gl's semantics): dynamic resolution needs the GPU passes' idle time
bool dynamic_res_requested() {
    static const bool on = [] {
        const char* e = getenv("WWHD_DYNAMIC_RES");
        return !(e && atof(e) == 0.0 && *e == '0');
    }();
    return on;
}

// ---- dynamic resolution (WWHD_DYNAMIC_RES, on unless =0; =0.x sets the lowest factor for tests, default 1 = 720p).
// (local, item 10) by frame-rate tier: the internal resolution steps between the named levels (720p, 900p, 1080p,
// at most the profile's) only when that wins a frame-rate tier the game's threads already carry. At each sampled
// frame (GpuPasses, every 29th while it is on; the mean of the last four) it compares, in frames a paced step (33.37 ms) can hold: what the main thread (CPU
// per logic and in-between pass) and the render thread (CPU per frame) carry, what the GPU's own work (busy time
// minus its waits for the render thread's next submit) carries, and what the planner (interp.cpp) drew. Down (10% or more of
// the steps of the last ~5 s short of the threads' tier, 8 s after a change or a load (a frame over 100 ms); the
// planner first retries the higher rate once at each level): the GPU alone keeps the planner below the threads' tier, and a lower level is predicted
// to win a tier (one level at a time, each measured before the next). From the lowest level the one above is retried
// after 30 s (doubling to 4 min while it fails). Up, slowly (12 samples in a row, at least 4 s after
// a step down, longer after a step up that did not hold): the level above is predicted to keep the tier held now,
// with 10% to spare; so when the threads are the limit it climbs back to the chosen level. A step down after which
// half the steps still miss the frames it was to win (4 s after, 8 s after a load; checked again after a planner
// retry) is undone and no step down follows for a minute. Predictions: 65% of the GPU's
// own work follows the pixel count, the rest (shadow maps, the small bloom passes, the HUD, the present pass) does
// not; the upscaler's cost (Stretch 0.35, FSR 1 2.5, SGSR 0.9 ms) is added below 1080p; a level measured in the last
// minute is taken as measured. A change waits for the next step start (gx2 OP_STEP_START, the logic pass's
// first command) so that all frames of a step have one level. Without paced interpolation (one frame a step) the
// tier is 30 fps and the frame rate measured over half a second decides the step down, as before.
// The handheld / docked profiles (gfxsw::set_resolution_profile) set the top level and on / off at any time.
std::atomic<uint32_t> g_profileSeq{0};
std::atomic<float> g_profileScale{1.0f};
std::atomic<bool> g_profileDynamic{true};
void dynamic_res_step_start();  // below
struct DynamicRes {
    static constexpr float kLevels[3] = {1.0f, 1.25f, 1.5f};  // 720p, 900p, 1080p (settings_switch.h kResLevelScales)
    static constexpr float kFull = 1.5f;                       // 1080p: below it the upscaler runs
    static constexpr double kStepMs = 33.367;                  // a paced step (interp.cpp kPacedStep)
    // the share of a frame each part may use (the GPU's own work: the sea holds 120 fps at 7.7 to 8.1 ms of 8.34)
    static constexpr double kCpuShare = 0.90, kGpuShare = 0.97;
    static constexpr int kHist = 8;  // GPU own work samples kept
    bool on = false, ready = false;
    float lo = 1.0f, hi = 1.0f, scale = 1.0f, loAsked = 1.0f;
    uint32_t profileSeen = 0;
    // the 30 fps rule (no paced interpolation): frames and GPU-behind presents in a half-second window
    uint64_t windowStart = 0, frames = 0, behind = 0;
    // the tier rule
    double own[kHist] = {};  // the last sampled frames' GPU own work (ms)
    int ownN = 0;
    // the paced steps of the last kWin samples (~5 s at 120 fps): all, those that drew fewer frames than the threads
    // carry, and those short of the frames the last step down was to win
    static constexpr int kWin = 20;
    struct Win {
        uint32_t steps = 0, miss = 0, short_ = 0;
    } win[kWin];
    int winN = 0;
    uint64_t stepsSeen[5] = {};
    uint64_t kickedAt = 0;
    uint64_t lastFrameAt = 0, loadAt = 0;
    bool gainKicked = false;  // the gain check already had the planner retry once  // the last frame, the last load (a frame over 100 ms)                                     // the planner last retried before a step down
    uint64_t probeAt = 0, probeDelay = 30'000'000'000ull;      // the next retry of the level above the lowest
    bool probing = false;
    double lastShare = 0;
    uint32_t upOk = 0;       // samples in a row in which the level above was predicted to keep the tier
    struct Seen {
        double ms = 0;
        uint64_t at = 0;
    } seen[3];               // GPU own work measured at each level (median of the samples there)
    uint64_t ownSeen = 0, lastChange = 0, lastDown = 0, lastUp = 0, noDownUntil = 0, gainCheckAt = 0;
    uint64_t backoff = 4'000'000'000ull;
    int gainFrames = 0;      // the frames a step the last step down was to win
    double renderCpuMs = 0;  // the render thread's CPU per frame (averaged, at present)
    // pending: a level waiting for the next step start
    float pending = 0;
    uint64_t pendingAt = 0;
    uint64_t downs = 0, ups = 0, atStep = 0, lastReport = 0;
    // the last decision's inputs, for the report line
    int lastT = 0, lastG = 0, lastPlanned = 0, lastFit = 0, maxSeen = 0;
    double lastMed = 0;
    void setup() {
        ready = true;
        hi = res_scale();
        const char* e = getenv("WWHD_DYNAMIC_RES");
        on = dynamic_res_requested();
        if (e && atof(e) > 0) loAsked = std::clamp(float(atof(e)), 0.5f, 1.0f);
        lo = std::min(loAsked, hi);
        scale = hi;
        gx2::g_step_start_hook = dynamic_res_step_start;  // the logic passes mark their start in the command stream
        if (on) LOG("[dk] dynamic resolution: %.2f to %.2f by frame-rate tier (WWHD_DYNAMIC_RES)", lo, hi);
        else LOG("[dk] dynamic resolution: off (WWHD_DYNAMIC_RES=0); internal resolution stays %.2f", hi);
    }
    static int level_index(float s) {
        for (int i = 0; i < 3; i++)
            if (s <= kLevels[i] + 0.01f) return i;
        return 2;
    }
    static const char* level_name(float s) {
        static const char* const names[3] = {"720p", "900p", "1080p"};
        return std::fabs(s - kLevels[level_index(s)]) < 0.01f ? names[level_index(s)] : "between levels";
    }
    // the next level below / above s within lo..hi (s itself when there is none)
    float level_below(float s) const {
        for (int i = 2; i >= 0; i--)
            if (kLevels[i] < s - 0.01f && kLevels[i] >= lo - 0.01f) return kLevels[i];
        return s;
    }
    float level_above(float s) const {
        for (int i = 0; i < 3; i++)
            if (kLevels[i] > s + 0.01f && kLevels[i] <= hi + 0.01f) return kLevels[i];
        return s < hi ? hi : s;
    }
    void apply(float s, const char* why) {
        s = std::clamp(s, lo, hi);
        if (s == scale) return;
        LOG("[dk] dynamic resolution %s -> %s (%s)", level_name(scale), level_name(s), why);
        scale = s;
        set_res_scale(s);
        lastChange = now_ns();
        upOk = 0;
        ownN = 0;  // samples from the old level no longer count
        winN = 0;
        kickedAt = 0;  // each level gets its planner retry
    }
    // a change for the next step start (the tier rule); applied at once when no step starts come (not paced)
    void request(float s, const char* why) {
        if (s == scale) return;
        pending = s;
        pendingAt = now_ns();
        LOG("[dk] dynamic resolution: %s -> %s at the next step start (%s)", level_name(scale), level_name(s), why);
    }
    // the render thread, at a logic pass's start (gx2 OP_STEP_START). The game swaps the previous frame early in
    // its pass, so the mark comes after the step's last in-between frame was drawn and before its swap (measured:
    // ~2,500 draws, a whole frame, between the last present and the mark): the latch at that swap's present makes
    // the logic frame the first one at the new level
    void step_start() {
        if (pending <= 0) return;
        const float s = pending;
        pending = 0;
        if (s < scale) interp::dynres_retry();  // the planner tries the frames that fit now, at once
        apply(s, "step start");
        atStep++;
    }
    // a new profile (handheld / docked, or the menu): its level from the next frame, the measures start again
    void take_profile() {
        const uint32_t seq = g_profileSeq.load(std::memory_order_acquire);
        if (seq == profileSeen) return;
        profileSeen = seq;
        hi = std::clamp(g_profileScale.load(std::memory_order_relaxed), 0.5f, 2.0f);
        on = g_profileDynamic.load(std::memory_order_relaxed);
        lo = std::min(loAsked, hi);
        LOG("[dk] resolution profile: internal resolution %.2f, dynamic resolution %s (%.2f to %.2f)", hi,
            on ? "on" : "off", lo, hi);
        scale = hi;
        pending = 0;
        set_res_scale(hi);
        windowStart = frames = behind = 0;
        ownN = 0;
        upOk = 0;
        lastChange = now_ns();
        lastDown = lastUp = noDownUntil = gainCheckAt = 0;
        backoff = 4'000'000'000ull;
        winN = 0;
        kickedAt = probeAt = 0;
        probeDelay = 30'000'000'000ull;
        probing = false;
        for (Seen& m : seen) m = Seen{};
    }
    // frames a step (in-between frames + 1) that work of ms a frame fits, at most maxFrames, only counts the planner
    // would draw; 0: not even one frame a step
    static int frames_for(double ms, double share, int maxFrames) {
        for (int f = maxFrames; f >= 1; f--)
            if (interp::dynres_allowed(f - 1) && ms <= share * kStepMs / f) return f;
        return 0;
    }
    int thread_frames(int maxFrames) const {
        const double logic = interp::dynres_logic_ms(), hold = interp::dynres_hold_ms();
        for (int f = maxFrames; f >= 1; f--) {
            if (!interp::dynres_allowed(f - 1)) continue;
            if (logic + (f - 1) * hold <= kCpuShare * kStepMs && renderCpuMs <= kCpuShare * kStepMs / f) return f;
        }
        return 0;
    }
    static double upscale_ms() {
        switch (upscaler()) {
        case 1: return 2.5;
        case 2: return 0.9;
        default: return 0.35;
        }
    }
    // the GPU's own work at level `to`, from `ms` measured at `from`
    double predict(double ms, float from, float to, uint64_t now) const {
        const Seen& m = seen[level_index(to)];
        if (m.at && now - m.at < 60'000'000'000ull) return m.ms;
        const double base = ms - (from < kFull - 0.01f ? upscale_ms() : 0.0);
        const double r = double(to) * to / (double(from) * from);
        return std::max(0.0, base) * (0.35 + 0.65 * r) + (to < kFull - 0.01f ? upscale_ms() : 0.0);
    }
    // one sampled frame's GPU own work (the tier rule)
    void sample(uint64_t now, double ownMs) {
        const int maxFrames = interp::dynres_in_between_cap() + 1;
        maxSeen = maxFrames;
        // the steps since the last sample, by frames drawn (always, so that a window starts from the sample before)
        uint64_t steps[5];
        interp::dynres_steps(steps);
        uint64_t d[5];
        for (int i = 0; i < 5; i++) d[i] = steps[i] - stepsSeen[i], stepsSeen[i] = steps[i];
        if (maxFrames <= 1) return;  // not paced: the 30 fps rule
        if (now - lastChange < 1'000'000'000ull || pending > 0) return;  // the targets resampled, the queue draining
        for (int i = kHist - 1; i > 0; i--) own[i] = own[i - 1];
        own[0] = ownMs;
        ownN = std::min(ownN + 1, kHist);
        // the mean of the last four (consecutive samples land on different frames of a step: GpuPasses samples
        // every 29th frame while dynamic resolution is on)
        const int m4 = std::min(ownN, 4);
        double med = 0;
        for (int i = 0; i < m4; i++) med += own[i] / m4;
        seen[level_index(scale)] = {med, now};
        const int T = thread_frames(maxFrames), G = frames_for(med, kGpuShare, maxFrames);
        const int planned = interp::dynres_planned() + 1, fit = interp::dynres_fit() + 1;
        // the window: steps, and steps that drew fewer frames than the threads carry (and than gainFrames)
        for (int i = kWin - 1; i > 0; i--) win[i] = win[i - 1];
        win[0] = Win{};
        for (int k = 1; k <= 4; k++) {
            win[0].steps += uint32_t(d[k]);
            if (k < T) win[0].miss += uint32_t(d[k]);
            if (k < gainFrames) win[0].short_ += uint32_t(d[k]);
        }
        winN = std::min(winN + 1, kWin);
        uint32_t wSteps = 0, wMiss = 0, wShort = 0;
        for (int i = 0; i < winN; i++) wSteps += win[i].steps, wMiss += win[i].miss, wShort += win[i].short_;
        const double share = wSteps ? double(wMiss) / wSteps : 0.0;
        lastT = T, lastG = G, lastPlanned = planned, lastFit = fit, lastMed = med, lastShare = share;
        // a step down that won nothing (half the steps or more still short of the frames it was to win): back up,
        // and no step down for a minute
        if (gainCheckAt && now >= gainCheckAt) {
            if (wSteps < 60) gainCheckAt = now + 1'000'000'000ull;  // not enough steps yet
            else {
                gainCheckAt = 0;
                // (the first time, the planner retries the frames that fit and the check runs again 4 s later: right
                // after a change or a load it can stay at the lower rate at a level that holds the higher one)
                if (wShort * 2 >= wSteps && scale < hi && !gainKicked) {
                    gainKicked = true;
                    interp::dynres_retry();
                    winN = 0;
                    gainCheckAt = now + 4'000'000'000ull;
                } else if (wShort * 2 >= wSteps && scale < hi) {
                    noDownUntil = now + 60'000'000'000ull;
                    request(level_above(scale), "the step down won no frames: back, no step down for a minute");
                    return;
                }
            }
        }
        // Down: the GPU's own work misses the threads' tier, 10% or more of the steps of the last ~5 s drew fewer
        // frames than the threads carry, and 8 s at the level (the planner raises its count one frame a second, so
        // right after a change or a load it is still low: the sea read 83-92% of steps short then, ~11% later)
        if (G < T && share >= 0.10 && wSteps >= 100 && now >= noDownUntil && now - lastChange >= 8'000'000'000ull &&
            now - loadAt >= 8'000'000'000ull &&
            scale > lo + 0.001f) {
            // first the planner tries the frames that fit at once (near the GPU's limit a level can hold either
            // rate: Forbidden Woods at 900p holds 120 fps started there, but stays at 90 when it arrives at 90);
            // only if the steps still miss after that does the level step down
            if (!kickedAt || now - kickedAt > 15'000'000'000ull) {
                interp::dynres_retry();
                kickedAt = now;
                winN = 0;
                LOG("[dk] dynamic resolution: %.0f%% of steps below %d fps at %s; the planner retries %d fps before a step down",
                    100.0 * share, 30 * T, level_name(scale), 30 * T);
                return;
            }
            // one level at a time, if any level down to the lowest is predicted to win a frame: the GPU's work
            // measured while the planner draws fewer frames runs high (Forbidden Woods: 9.0 to 9.2 ms a frame at
            // 1080p and 90 fps, so 900p was predicted to miss, yet 900p holds 120 fps at 7.5 ms), so each level is
            // measured before the next step down
            float want = 0;
            for (float s = level_below(scale); s < scale; s = level_below(s)) {
                if (frames_for(predict(med, scale, s, now), kGpuShare, maxFrames) > G) {
                    want = level_below(scale);
                    break;
                }
                if (s <= lo + 0.001f) break;
            }
            if (want > 0) {
                if (lastUp && now - lastUp < 20'000'000'000ull) {
                    backoff = std::min<uint64_t>(backoff * 2, 64'000'000'000ull);
                    if (probing) probeDelay = std::min<uint64_t>(probeDelay * 2, 240'000'000'000ull);  // the retry failed
                }
                probing = false;
                char why[192];
                snprintf(why, sizeof why, "%.0f%% of steps below %d fps; GPU own work %.1f ms a frame: %d fps; %s predicted %.1f ms",
                         100.0 * share, 30 * T, med, 30 * G, level_name(want), predict(med, scale, want, now));
                request(want, why);
                lastDown = now;
                gainFrames = G + 1;  // at least one more frame a step
                gainCheckAt = now + 4'000'000'000ull;
                gainKicked = false;
                if (want <= lo + 0.001f) probeAt = now + probeDelay;
                downs++;
                return;
            }
        }
        if (probing && now - lastUp > 30'000'000'000ull) probing = false, probeDelay = 30'000'000'000ull;  // it held
        if (scale < hi && now - lastDown >= std::max<uint64_t>(backoff, 4'000'000'000ull)) {
            const float up = level_above(scale);
            const int held = std::min(T, std::max(G, planned));
            upOk = frames_for(predict(med, scale, up, now) * 1.1, kGpuShare, maxFrames) >= held ? upOk + 1 : 0;
            if (upOk >= 12) {
                char why[128];
                snprintf(why, sizeof why, "%s predicted %.1f ms a frame keeps %d fps (threads %d fps)", level_name(up),
                         predict(med, scale, up, now), 30 * held, 30 * T);
                request(up, why);
                lastUp = now;
                ups++;
                return;
            }
        } else
            upOk = 0;
        // at the lowest level, the level above is tried again after a while (30 s, doubling to 4 min while the
        // retries fail): its predicted cost runs high when measured at the lower frame rate
        if (scale <= lo + 0.001f && scale < hi && probeAt && now >= probeAt && now - lastDown >= backoff) {
            char why[96];
            snprintf(why, sizeof why, "retry after %.0f s at %s", double(probeDelay) / 1e9, level_name(scale));
            request(level_above(scale), why);
            lastUp = now;
            probing = true;
            probeAt = 0;
            ups++;
            return;
        }
        if (now - lastDown > 30'000'000'000ull) backoff = 4'000'000'000ull;
    }
    // once a frame at present
    void frame(uint64_t now, bool gpuBehind, double ownMs, uint64_t passFrames) {
        if (!ready) setup();
        take_profile();
        // (this fork, #67) a lockstep run (lockstep.h): the profile's level, whatever the GPU's time
        if (lockstep::armed()) {
            pending = 0;
            if (scale != hi) {
                LOG("[dk] dynamic resolution held at %.2f for a lockstep run", hi);
                scale = hi;
                set_res_scale(hi);
            }
            windowStart = frames = behind = 0;
            return;
        }
        if (!on) {
            pending = 0;
            return;
        }
        // a load (a frame over 100 ms: a state load, a room change): the steps before it say nothing about the scene
        // after it, so the window starts again, no step down for 8 s, and a gain check waits 8 s more
        if (lastFrameAt && now - lastFrameAt > 100'000'000ull) {
            winN = 0;
            upOk = 0;
            loadAt = now;
            if (gainCheckAt) gainCheckAt = now + 8'000'000'000ull;
        }
        lastFrameAt = now;
        // a change no step start took within half a second (interpolation off, a load): now
        if (pending > 0 && now - pendingAt > 500'000'000ull) {
            const float s = pending;
            pending = 0;
            apply(s, "no step start came");
        }
        if (passFrames != ownSeen && ownMs >= 0) {
            ownSeen = passFrames;
            sample(now, ownMs);
        }
        report(now);
        // the 30 fps rule (no paced interpolation): frames below 29 per second with the GPU still busy at half of
        // the presents: one level down
        if (interp::dynres_in_between_cap() > 0) {
            windowStart = frames = behind = 0;
            return;
        }
        if (!windowStart) windowStart = now;
        frames++;
        behind += gpuBehind;
        if (now - windowStart < 500'000'000ull) return;
        const double fps = double(frames) / (double(now - windowStart) / 1e9), behindPct = 100.0 * double(behind) / double(frames);
        windowStart = now;
        frames = behind = 0;
        if (now - lastChange < 1'000'000'000ull) return;
        if (fps < 29.0 && behindPct >= 50 && scale > lo + 0.001f) {
            char why[96];
            snprintf(why, sizeof why, "GPU-bound: %.1f fps, GPU still busy at %.0f%% of presents", fps, behindPct);
            apply(level_below(scale), why);
            lastDown = now;
            downs++;
        }
    }
    void report(uint64_t now) {
        if (now - lastReport < 5'000'000'000ull) return;
        lastReport = now;
        if (!lastMed) return;
        LOG("[dk] dynamic resolution: %s (top %s); frames a step: threads %d, GPU %d (own work %.1f ms a frame), planner %d (fits %d), %.0f%% of steps below the threads'; "
            "main CPU logic %.1f / in-between %.1f ms a pass, render CPU %.1f ms a frame; %llu down, %llu up (%llu at a "
            "step start)",
            level_name(scale), level_name(hi), lastT, lastG, lastMed, lastPlanned, lastFit, 100.0 * lastShare, interp::dynres_logic_ms(),
            interp::dynres_hold_ms(), renderCpuMs, (unsigned long long)downs, (unsigned long long)ups,
            (unsigned long long)atStep);
    }
} dynamicRes;
// (local, item 10) the step start's hook (gx2 OP_STEP_START), the rescale pool's size (surfaces.cpp)
void dynamic_res_step_start() { dynamicRes.step_start(); }

// ---- GPU time per render pass (as gfx/gl's GpuPasses; WWHD_DK_GPU_PASSES, on unless =0).
// Every 30th frame, a timestamp (dkCmdBufReportCounter DkCounter_Timestamp: written when the work before it
// has passed the ROP, so a pass's pixel work counts in that pass) goes at the frame's start, where its render
// targets change, at clears, copies and present; the next sampled frame reads them (30 frames later: frame_begin
// waited for that frame's fence long before) and the 5 s report lists the passes that took the most GPU time.

// The GPU's timestamps do not count real nanoseconds on the Switch: the Tegra X1's GPU timer runs at 19.2 MHz
// and is read as if it ran at 31.25 MHz (deko3d's dkTimestampToNs: x625/384, the starting factor). The factor
// is measured as gfx/gl GpuClock does: the sampled frames' first timestamps against the CPU clock when they were
// submitted, over the whole session.
struct GpuClock {
    bool have = false;
    uint64_t cpu0 = 0, gpu0 = 0;
#ifdef __SWITCH2__
    double factor = 1.0;
#else
    double factor = 31.25 / 19.2;
#endif
    bool logged = false;
    void sample(uint64_t cpuNs, uint64_t gpuTs) {
        if (!have) {
            have = true;
            cpu0 = cpuNs;
            gpu0 = gpuTs;
            return;
        }
        if (gpuTs <= gpu0 || cpuNs - cpu0 < 4'000'000'000ull) return;
        factor = double(cpuNs - cpu0) / double(gpuTs - gpu0);
        if (!logged && cpuNs - cpu0 > 30'000'000'000ull) {
            logged = true;
            LOG("[dk] GPU timer: %.4f real ns per GPU ns (measured over %.0f s); GPU times in this log are real time",
                factor, double(cpuNs - cpu0) / 1e9);
        }
    }
} gpuClock;

bool g_gpuPassSampling = false;  // the frame being recorded is sampled

struct GpuPasses {
    static constexpr uint32_t kSlots = kQuerySize / 16;  // 16 bytes per report: counter value, timestamp
    struct Mark {
        uint32_t slot;
        std::string label;
        uint64_t draws;
        uint64_t cpuNs;  // when it was recorded
    };
    // the GPU idle at a sampled frame's start, against the CPU time from the frame's start to the first pass
    // being recorded: equal when the GPU waits for the game to send the frame (not for its own work)
    double idleSumMs = 0, queueSumMs = 0;
    bool on = false, ready = false, fullLogged = false;
    uint64_t startCpu = 0;                    // when the sampled frame's start was submitted (GpuClock)
    double lastIdleMs = -1, lastBusyMs = -1;  // the last sampled frame: GPU idle at its start, and the rest
    double lastOwnMs = -1;                    // (local, item 10) and of the rest, the GPU's own work
    uint64_t collected = 0;                   // sampled frames read
    uint64_t incomplete = 0;                  // sampled frames whose timestamps were not all written (skipped)
    std::vector<Mark> marks;                  // of the sampled frame whose results are pending
    struct Total {
        double ms = 0;
        uint64_t draws = 0;
    };
    std::unordered_map<std::string, Total> totals;
    uint64_t frames = 0;
    void setup() {
        ready = true;
        const char* e = getenv("WWHD_DK_GPU_PASSES");
        on = !(e && *e == '0') || dynamic_res_requested();  // dynamic resolution steps up by the sampled idle time
        LOG("[dk] GPU passes: %s", on ? "timestamps every 30th frame ('[dk] GPU passes' every 5 s; WWHD_DK_GPU_PASSES=0 "
                                        "turns them off unless dynamic resolution is on)"
                                      : "off (WWHD_DK_GPU_PASSES=0)");
    }
    uint64_t timestamp(uint32_t slot) const {
        uint64_t t;
        memcpy(&t, query_memory().cpu + size_t(slot) * 16 + 8, 8);
        return t;
    }
    void collect() {  // the previous sampled frame's results
        if (marks.size() < 2) {
            marks.clear();
            drawMarks.clear();
            return;
        }
        std::vector<uint64_t> t(marks.size());
        for (size_t i = 0; i < marks.size(); i++) {
            t[i] = timestamp(marks[i].slot);
            // (cleared when recorded: a zero, or time going backwards, is a report the GPU did not write)
            if (!t[i] || (i && t[i] < t[i - 1])) {
                incomplete++;
                marks.clear();
                drawMarks.clear();
                return;
            }
        }
        gpuClock.sample(startCpu, t[0]);
        const double k = gpuClock.factor / 1e6;
        for (size_t i = 0; i + 1 < marks.size(); i++) {
            Total& x = totals[marks[i].label];
            x.ms += double(t[i + 1] - t[i]) * k;
            x.draws += marks[i + 1].draws - marks[i].draws;
        }
        lastIdleMs = double(t[1] - t[0]) * k;
        idleSumMs += lastIdleMs;
        queueSumMs += double(marks[1].cpuNs - marks[0].cpuNs) / 1e6;
        lastBusyMs = double(t.back() - t[1]) * k;
        {
            // (local, item 10) the GPU's own work: busy time minus its waits for the render thread's next submit and
            // for a free swapchain image (the display)
            double waitMs = 0;
            for (size_t i = 1; i + 1 < marks.size(); i++)
                if (marks[i].label.rfind("work: waiting for the next submit", 0) == 0 || marks[i].label == "swapchain wait")
                    waitMs += double(t[i + 1] - t[i]) * k;
            lastOwnMs = std::max(0.0, lastBusyMs - waitMs);
        }
        collected++;
        frames++;
        marks.clear();
        collect_draws(k);  // (local, 120 fps)
    }
    // begin_commands of `frame`, before anything of the frame is recorded
    void frame_start(uint64_t frame) {
        if (!ready) setup();
        g_gpuPassSampling = false;
        // (local, item 10) with dynamic resolution on, every 29th: 30 is a multiple of a step's 3 frames (90 fps), so
        // every sample was the same frame of the step (measured ~1 ms more GPU work than the step's average)
        if (!on || frame % (dynamicRes.on ? 29 : 30)) return;
        collect();
        g_gpuPassSampling = true;
        startCpu = now_ns();
        workStack.clear();
        mark("frame start", nullptr, nullptr);
        // sent now: the GPU writes it when it is done with the previous frame's work, not when the first pass
        // is submitted (what lies between is the GPU idle at the frame's start)
        check_queue("the GPU pass sampling's frame start", frame);
        stream_copies_finish();  // (issue #145) the copy thread's bytes before the GPU can read them
        dkQueueSubmitCommands(R.queue, dkCmdBufFinishList(R.cmd));
        dkQueueFlush(R.queue);
    }
    // a timestamp that starts a line of the report (false: the frame's slots are used up)
    bool push_mark(const std::string& label) {
        if (marks.size() >= kDrawSlot0) {
            if (!fullLogged) {
                fullLogged = true;
                LOG("[dk] GPU passes: more than %u marks in frame %llu; the rest of it is not timed", kDrawSlot0,
                    (unsigned long long)R.frame + 1);
            }
            return false;
        }
        const uint32_t slot = uint32_t(marks.size());
        memset(query_memory().cpu + size_t(slot) * 16, 0, 16);
        dkCmdBufReportCounter(R.cmd, DkCounter_Timestamp, query_memory().gpu + DkGpuAddr(slot) * 16);
        marks.push_back({slot, label, R.drawCount, now_ns()});
        return true;
    }
    // (local) non-draw work inside a pass (gpu_work_begin / gpu_work_end, dk_draw.h): its own line, "work: <what>
    // in <pass>", then the interrupted label again. Per-draw timing (WWHD_DK_GPU_DRAWS) stops at the pass's first
    // work mark
    std::vector<std::string> workStack;  // the labels gpu_work_begin interrupted, innermost last
    void work_begin(const char* what) {
        if (marks.empty()) return;
        drawPass = false;
        workStack.push_back(marks.back().label);
        const std::string& pass = workStack.front();  // the pass the outermost work interrupted
        push_mark(std::string("work: ") + what + " in " + pass);
    }
    void work_end() {
        if (workStack.empty()) return;
        std::string label = std::move(workStack.back());
        workStack.pop_back();
        push_mark(label);  // back to what the work interrupted
    }
    void mark(const char* kind, const Surface* color, const Surface* depth) {
        drawPass = false;  // (local, 120 fps) a new pass: per-draw timing only if it is a color-only draw pass
        workStack.clear();
        char label[96];
        if (color || depth) {
            const Surface* s = color ? color : depth;
            snprintf(label, sizeof label, "%s %ux%u%s%s", kind, s->width, s->height,
                     color ? (" color " + std::to_string(color->format)).c_str() : "",
                     depth ? (" depth " + std::to_string(depth->format)).c_str() : "");
        } else
            snprintf(label, sizeof label, "%s", kind);
        if (!push_mark(label)) return;
        // (local, 120 fps) a draw pass into color targets without a depth buffer (full-screen effects: the sea's
        // and sky's passes among them) is timed draw by draw, from this mark on
        if (gpu_draw_timing() && !strcmp(kind, "draw") && color && !depth && draw_slot_mark(label, 0, 0, 0, 0, true))
            drawPass = true;
    }
    // (local, 120 fps) per-draw GPU time in color-only draw passes of the sampled frames (upper half of the query
    // slots): a timestamp after each draw; a draw's time is the gap to the mark before it. Approximate where the
    // GPU overlaps draws, but a draw that costs milliseconds stands out. Reported every 5 s ('[dk] GPU draws')
    static constexpr uint32_t kDrawSlot0 = kSlots / 2;
    // the per-draw timing is a diagnostic: off unless WWHD_DK_GPU_DRAWS=1 ([dev]); the passes are timed either way
    static bool gpu_draw_timing() {
        static const bool on = [] { const char* e = getenv("WWHD_DK_GPU_DRAWS"); return e && atoi(e) != 0; }();
        return on;
    }
    struct DrawMark {
        uint32_t slot;
        bool start;  // the pass's start (no draw)
        uint32_t ps, vs, count, instances;
        std::string pass;
    };
    std::vector<DrawMark> drawMarks;
    bool drawPass = false, drawFullLogged = false;
    struct DrawTotal {
        double ms = 0;
        uint64_t draws = 0, vertices = 0;
    };
    std::unordered_map<std::string, DrawTotal> drawTotals;  // by "pass | ps vs"
    uint64_t drawFrames = 0;
    bool draw_slot_mark(const std::string& pass, uint32_t ps, uint32_t vs, uint32_t count, uint32_t instances, bool start) {
        const uint32_t slot = kDrawSlot0 + uint32_t(drawMarks.size());
        if (slot >= kSlots) {
            if (!drawFullLogged) {
                drawFullLogged = true;
                LOG("[dk] GPU draws: more than %u timed draws in frame %llu; the rest are not timed", kSlots - kDrawSlot0,
                    (unsigned long long)R.frame + 1);
            }
            return false;
        }
        memset(query_memory().cpu + size_t(slot) * 16, 0, 16);
        dkCmdBufReportCounter(R.cmd, DkCounter_Timestamp, query_memory().gpu + DkGpuAddr(slot) * 16);
        drawMarks.push_back({slot, start, ps, vs, count, instances, pass});
        return true;
    }
    void draw_mark(uint32_t ps, uint32_t vs, uint32_t count, uint32_t instances) {
        if (!drawPass || marks.empty()) return;
        if (!draw_slot_mark(marks.back().label, ps, vs, count, instances, false)) drawPass = false;
    }
    void collect_draws(double k) {
        int64_t prev = -1;
        for (const DrawMark& d : drawMarks) {
            const uint64_t t = timestamp(d.slot);
            if (!t) break;  // not written (the frame's timestamps were incomplete): the rest is skipped
            if (!d.start && prev >= 0 && t >= uint64_t(prev)) {
                char key[160];
                snprintf(key, sizeof key, "%s | ps %08X vs %08X", d.pass.c_str(), d.ps, d.vs);
                DrawTotal& x = drawTotals[key];
                x.ms += double(t - uint64_t(prev)) * k;
                x.draws++;
                x.vertices += uint64_t(d.count) * std::max<uint32_t>(d.instances, 1);
            }
            prev = int64_t(t);
        }
        drawMarks.clear();
        drawFrames++;
    }
    std::string draw_report() {
        if (!drawFrames || drawTotals.empty()) {
            drawFrames = 0;
            return "";
        }
        std::vector<std::pair<double, std::string>> v;
        double sum = 0;
        for (auto& [key, t] : drawTotals) {
            v.push_back({t.ms / double(drawFrames), key});
            sum += t.ms;
        }
        std::sort(v.rbegin(), v.rend());
        char head[160];
        snprintf(head, sizeof head, "%.1f ms a frame in color-only passes, %zu kinds of draws (%llu sampled frames); costliest:",
                 sum / double(drawFrames), drawTotals.size(), (unsigned long long)drawFrames);
        std::string out = head;
        for (size_t i = 0; i < v.size() && i < 8; i++) {
            const DrawTotal& t = drawTotals[v[i].second];
            char item[256];
            snprintf(item, sizeof item, " %s%s %.2f ms (%.1f draws, %.0f vertices)", i ? ";" : "", v[i].second.c_str(),
                     v[i].first, double(t.draws) / double(drawFrames), double(t.vertices) / double(drawFrames));
            out += item;
        }
        drawTotals.clear();
        drawFrames = 0;
        return out;
    }
    void frame_end() {  // present, before the frame's fence
        if (!g_gpuPassSampling) return;
        mark("frame end", nullptr, nullptr);
        drawPass = false;
        g_gpuPassSampling = false;
    }
    std::string report() {
        if (!frames) return "";
        std::vector<std::pair<double, std::string>> v;
        double sum = 0;
        for (auto& [label, t] : totals) {
            v.push_back({t.ms / double(frames), label});
            sum += t.ms;
        }
        std::sort(v.rbegin(), v.rend());
        // the GPU's own work: everything but the idle time at the frame's start (P4: the figure to compare
        // between builds and switches, which the CPU's pace does not change)
        double startMs = 0;
        if (auto it = totals.find("frame start"); it != totals.end()) startMs = it->second.ms;
        char head[192];
        snprintf(head, sizeof head, "%.1f ms a frame in %zu kinds of passes (GPU busy %.1f ms without the frame start; "
                 "%llu sampled frames%s):", sum / double(frames), totals.size(), (sum - startMs) / double(frames),
                 (unsigned long long)frames,
                 incomplete ? (", " + std::to_string(incomplete) + " incomplete skipped").c_str() : "");
        std::string out = head;
        for (size_t i = 0; i < v.size() && i < 16; i++) {  // (local) 16, was 10: room for the work lines
            char item[256];
            snprintf(item, sizeof item, " %s%s %.1f ms (%.0f draws)", i ? ";" : "", v[i].second.c_str(), v[i].first,
                     double(totals[v[i].second].draws) / double(frames));
            out += item;
        }
        char tail[160];
        snprintf(tail, sizeof tail, "; frame start: GPU idle %.1f ms, first pass recorded %.1f ms after the frame's start (CPU)",
                 idleSumMs / double(frames), queueSumMs / double(frames));
        out += tail;
        idleSumMs = queueSumMs = 0;
        totals.clear();
        frames = 0;
        incomplete = 0;
        return out;
    }
} gpuPasses;

// ---- statistics every 5 s: frames, the GX2 commands counted, where the render thread spent its time,
// command and stream memory per frame, the heap, the clocks
struct FrameTimes {
    uint64_t presentNs = 0, acquireNs = 0, fenceNs = 0, submitNs = 0;
    uint64_t behind = 0, presents = 0;  // the GPU had not finished the previous frame at present
} g_times;

uint64_t thread_ticks() {
    u64 t = 0;
    if (R_FAILED(svcGetInfo(&t, InfoType_ThreadTickCount, CUR_THREAD_HANDLE, UINT64_MAX)))
        svcGetInfo(&t, InfoType_ThreadTickCountDeprecated, CUR_THREAD_HANDLE, UINT64_MAX);
    return t;
}

// How busy each of the application's cores is (round 41: is there room on a core for render-thread work?).
// svcGetInfo IdleTickCount answers only for the calling thread's core, so a thread on each of cores 0-2 reads
// it once a second (high priority: it wakes for microseconds); the 5 s report compares the last two reads.
struct CoreIdle {
    std::atomic<uint64_t> idle{0}, at{0};  // the core's idle ticks, and when they were read (system ticks)
};
CoreIdle g_coreIdle[3];
std::atomic<bool> g_samplerStop{false};  // (local, quit to hbmenu) the samplers end: quit_to_loader
void core_sampler_start() {
    static Thread threads[3];
    for (int core = 0; core < 3; core++) {
        const Result rc = threadCreate(
            &threads[core],
            [](void* arg) {
                CoreIdle& c = g_coreIdle[uintptr_t(arg)];
                for (;;) {
                    u64 idle = 0;
                    if (R_SUCCEEDED(svcGetInfo(&idle, InfoType_IdleTickCount, INVALID_HANDLE, UINT64_MAX))) {
                        c.idle.store(idle, std::memory_order_relaxed);
                        c.at.store(armGetSystemTick(), std::memory_order_release);
                    }
                    for (int i = 0; i < 10; i++) {  // a second, in steps the quit can end
                        if (g_samplerStop.load(std::memory_order_acquire)) return;
                        svcSleepThread(100'000'000ll);
                    }
                }
            },
            reinterpret_cast<void*>(uintptr_t(core)), nullptr, 0x4000, 0x20, core);
        if (R_SUCCEEDED(rc)) threadStart(&threads[core]);
        else LOG("[cpu] no load sampler on core %d (rc 0x%X)", core, rc);
    }
}
std::string core_report() {
    static bool started = false;
    if (!started) {
        started = true;
        core_sampler_start();
        return "";
    }
    static uint64_t lastIdle[3], lastAt[3];
    std::string out;
    for (int core = 0; core < 3; core++) {
        const uint64_t at = g_coreIdle[core].at.load(std::memory_order_acquire);
        const uint64_t idle = g_coreIdle[core].idle.load(std::memory_order_relaxed);
        char item[48];
        if (lastAt[core] && at > lastAt[core]) {
            const double idlePct = 100.0 * double(idle - lastIdle[core]) / double(at - lastAt[core]);
            snprintf(item, sizeof item, "%score %d %.0f%%", core ? ", " : "", core, std::clamp(100.0 - idlePct, 0.0, 100.0));
        } else
            snprintf(item, sizeof item, "%score %d ?", core ? ", " : "", core);
        out += item;
        lastIdle[core] = idle;
        lastAt[core] = at;
    }
    return out;
}

uint64_t g_hitches = 0;      // frames over 55 ms (check_hitch)
Renderer::Perf g_hitchBase;  // R.perf after the previous present

void frame_stats() {
    static uint64_t lastFrame = 0, lastWait = 0, lastTicks = 0, lastUnderrun = 0, lastFsCalls = 0, lastFsNs = 0;
    static Renderer::Counts last;
    static auto lastAt = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (now - lastAt < std::chrono::seconds(5)) return;
    const double secs = std::chrono::duration<double>(now - lastAt).count();
    lastAt = now;
    const uint64_t frames = R.frame - lastFrame;
    auto perFrame = [&](uint64_t n) { return frames ? double(n) / double(frames) : 0.0; };
    auto ms = [&](uint64_t ns) { return double(ns) / 1e6 / secs; };
    const Renderer::Counts c = R.counts;
    const uint64_t wait = gx2::render_thread_wait_ns();
    const double busy = 1000.0 - ms(wait - lastWait);
    const uint64_t ticks = thread_ticks();
    const double cpuMs = lastTicks ? double(ticks - lastTicks) * 1000.0 / double(armGetSystemTickFreq()) / secs : -1;
    const double behindPct = g_times.presents ? 100.0 * double(g_times.behind) / double(g_times.presents) : -1;
    const MemoryStats m = memory_stats_take();
    uint64_t fsCalls, fsNs, underrun, dropped;
    fs_stats(fsCalls, fsNs);
    audio::stats(underrun, dropped);
    LOG("[dk] %.1f fps; GX2 per frame: %.0f draws, %.0f clears, %.0f surface copies, %.0f scan "
        "copies, %.0f invalidates, %.0f flushes, %.0f waits; render thread busy %.0f ms/s (CPU %.0f ms/s), present %.0f "
        "ms/s (frame fence %.0f, swapchain image %.0f, submit %.0f; window %ux%u, %llu resizes); GPU behind at %.0f%% of presents; command memory "
        "per frame %.0f KiB (max %llu KiB, %llu frames over the %u MiB slice); stream %.1f KiB/frame (%llu full); "
        "heap never used %zu MiB; image heap %llu KiB in %llu chunks, shader code %llu KiB; files %llu (%.0f ms), audio "
        "gaps %.0f ms; deko3d messages %d",
        double(frames) / secs, perFrame(c.draws - last.draws), perFrame(c.clears - last.clears),
        perFrame(c.copies - last.copies), perFrame(c.scans - last.scans), perFrame(c.invalidates - last.invalidates),
        perFrame(c.flushes - last.flushes), perFrame(c.waits - last.waits), busy, cpuMs, ms(g_times.presentNs),
        ms(g_times.fenceNs), ms(g_times.acquireNs), ms(g_times.submitNs), g_winW, g_winH,
        (unsigned long long)g_windowResizes, behindPct,
        m.frames ? double(m.cmdBytesSum) / 1024.0 / double(m.frames) : 0.0, (unsigned long long)(m.cmdBytesMax >> 10),
        (unsigned long long)m.cmdOverflows, kCmdSliceSize >> 20,
        m.frames ? double(m.streamBytesSum) / 1024.0 / double(m.frames) : 0.0, (unsigned long long)m.streamFull,
        heap_never_used_mib(), (unsigned long long)(m.imageBytes >> 10), (unsigned long long)m.imageChunks,
        (unsigned long long)(m.codeBytes >> 10), (unsigned long long)(fsCalls - lastFsCalls), double(fsNs - lastFsNs) / 1e6,
        double(underrun - lastUnderrun) * 1000.0 / audio::kRate, g_debugMessages.load());
    // the draw path: what was executed or skipped and why, time per executed draw by stage (sampled), the
    // caches, bytes streamed and submits
    {
        static uint64_t lastDrawCount = 0;
        const Renderer::Perf& p = R.perf;
        const DrawSkips k = draw_skips_take();
        const uint64_t executed = R.drawCount - lastDrawCount;
        lastDrawCount = R.drawCount;
        auto us = [&](uint64_t ns) { return executed ? double(ns) / 1e3 / double(executed) : 0.0; };
        auto pct = [](uint64_t a, uint64_t b) { return b ? 100.0 * double(a) / double(b) : 0.0; };
        auto kib = [&](uint64_t bytes) { return perFrame(bytes) / 1024.0; };
        const uint64_t lookups = executed + k.noFetchShader + k.shaderPending + k.shaderFailed;
        LOG("[dk] draws per frame: %.0f executed; skipped %.1f shader pending, %.1f shader failed, %.1f no fetch shader, "
            "%.1f no target, %.1f empty scissor, %.1f stream full, %.1f unsupported, %.1f GamePad, %.1f TV; us per draw: total %.1f "
            "= lookup %.1f + indices %.1f + resources %.1f + state %.1f + submit %.1f; memo %.0f%% combos %.0f%% texture "
            "cache %.0f%% of %.0f lookups/frame; KiB/frame: vertices %.0f, indices %.0f, uniforms %.0f, stream %.0f "
            "(%.0f reused, copy %.1f ms/s); submits %.1f/frame (%.1f for draws, %.1f ms/s); GamePad draws %.1f/frame",
            perFrame(executed), perFrame(k.shaderPending), perFrame(k.shaderFailed), perFrame(k.noFetchShader),
            perFrame(k.noTarget), perFrame(k.scissorEmpty), perFrame(k.streamFull), perFrame(k.unsupported),
            perFrame(p.gamepadSkipped), perFrame(p.tvSkipped), us(p.drawNs), us(p.lookupNs), us(p.indexNs), us(p.resourceNs), us(p.stateNs),
            us(p.submitNs), pct(p.memoHits, lookups), pct(p.comboHits, lookups), pct(p.textureCacheHits, p.textureLookups),
            perFrame(p.textureLookups), kib(p.vertexBytes), kib(p.indexBytes), kib(p.uboBytes), kib(p.streamBytes),
            kib(p.reusedBytes), ms(p.copyNs), perFrame(p.flushes), perFrame(p.midFrameSubmits), ms(p.flushNs),
            perFrame(p.gamepadDraws));
        log_resource_stats(executed, frames);
        log_lookup_stats(frames);
        const ShaderStats sh = shader_stats_take();
        LOG("[dk] shaders: %llu translated, %llu DKSH in RAM, %llu from cache files, %llu queued, %llu compiled (%.0f ms in "
            "uam), %llu failed, %llu pending now, %llu draws skipped for them; loads %.1f ms, render thread %.1f ms/s "
            "(%llu loads), code %llu KiB",
            (unsigned long long)sh.translations, (unsigned long long)sh.memoryHits, (unsigned long long)sh.cacheHits,
            (unsigned long long)sh.queued, (unsigned long long)sh.compiled, double(sh.compileNs) / 1e6,
            (unsigned long long)sh.failed, (unsigned long long)sh.pendingNow, (unsigned long long)sh.skippedDraws,
            double(sh.loadNs) / 1e6, ms(p.shaderNs), (unsigned long long)p.dkshLoads, (unsigned long long)(sh.codeBytes >> 10));
        const DescriptorStats ds = descriptor_stats_take();
        size_t surfBytes = 0, targetBytes = 0, surfCount = 0;
        surface_memory(surfBytes, targetBytes, surfCount);
        LOG("[dk] surfaces: %zu (%zu MiB, render targets %zu MiB); uploads %.1f/frame (%.0f KiB/frame, %.1f ms/s); clears "
            "%.1f ms/s, copies %.1f ms/s (%llu, %llu on the CPU), invalidates %.1f ms/s, scans %.1f ms/s (%llu blits), "
            "feedback copies %llu, rescales %llu; descriptors: %u images, %u samplers in use, %llu + %llu written, sampler "
            "cache %llu hits %llu evictions; hitches %llu",
            surfCount, surfBytes >> 20, targetBytes >> 20, perFrame(p.uploads), kib(p.uploadBytes), ms(p.uploadNs),
            ms(p.clearNs), ms(p.surfaceCopyNs), (unsigned long long)p.surfaceCopies, (unsigned long long)p.cpuSurfaceCopies,
            ms(p.invalidateNs), ms(p.scanNs), (unsigned long long)p.scanBlits, (unsigned long long)p.feedbackCopies,
            (unsigned long long)p.rescales, ds.imagesUsed, ds.samplersUsed, (unsigned long long)ds.imageWrites,
            (unsigned long long)ds.samplerWrites, (unsigned long long)ds.samplerHits,
            (unsigned long long)ds.samplerEvictions, (unsigned long long)g_hitches);
        LOG("[dk] internal resolution %.2f (requested %.2f; dynamic %s); %llu render targets resampled, %llu from kept "
            "images (%zu MiB kept); HUD at full resolution in %.0f%% of frames; FXAA %s, in %.0f%% of frames (at the "
            "game's HUD start in %.0f%%, at the frame's end in %.0f%%%s); sharpening %d, in %.0f%% of frames; upscaler %s, "
            "FSR 1 / SGSR in %.0f%% of frames; filter results with their slots kept %.0f%% of frames",
            double(res_scale()), double(requested_res_scale()), dynamicRes.on ? "on" : "off", (unsigned long long)p.rescales,
            (unsigned long long)p.poolHits, rescale_pool_bytes() >> 20, 100.0 * perFrame(p.hudSwitches),
            fxaa_enabled() ? "on" : "off", 100.0 * perFrame(p.fxaaPasses), 100.0 * perFrame(p.hudMarks),
            100.0 * perFrame(p.hudMarkMissed), hud_marks_on() ? "" : ", marks off", sharpen_level(),
            100.0 * perFrame(p.sharpenPasses), upscaler_name(upscaler()), 100.0 * perFrame(p.upscalePasses),
            100.0 * perFrame(p.filterSlotSwaps));
        {  // (this fork, #37) what grows over a long session: malloc in use against its arena, and the containers
            // (this fork) no mallinfo here: it walks every free chunk with malloc's lock held, stalling every
            // allocating thread, and the heap fragments as the game plays (console, 10 min warp tour: 2,300 ->
            // 41,000 free chunks, 0.3 -> 8.9 ms a call, on the render thread every 5 s). The debug server's
            // "malloc" asks for it (memory_tour.py); the line keeps the heap's top (O(1))
            const ShaderMemory sm = shader_memory();
            const ImageHeapFigures ih = image_heap_figures();
            LOG("[mem] heap never used %zu MiB; shader variants %zu (%zu freed), GLSL %zu, "
                "programs %zu, translation records %zu (%zu KiB); surfaces %zu (with evicted ones); image heap %llu "
                "chunks, %llu MiB, %.1f MiB free, largest free %.1f MiB",
                heap_never_used_mib(), sm.variants, sm.evicted, sm.codes,
                sm.programs, sm.storedRecords, sm.storedBytes >> 10, surface_structs(), (unsigned long long)ih.chunks,
                (unsigned long long)(ih.total >> 20), double(ih.free) / 1048576.0, double(ih.largestFree) / 1048576.0);
            image_trace_flush();
            if (hd2d::active())
                LOG("[hd2d] %s", hd2d::status().c_str());  // (hd-textures) every 5 s while on or showing any
        }
        R.perf = {};  // (swap() takes the hitch base after present)
    }
    LOG("[dk] pacing: %s; held for even delivery %llu, of them out late %llu", frame_pacing::report().c_str(),
        (unsigned long long)g_heldFrames, (unsigned long long)g_heldLate);  // (this fork, #23; local, 120 fps)
    g_heldFrames = g_heldLate = 0;
    if (std::string passes = gpuPasses.report(); !passes.empty()) LOG("[dk] GPU passes: %s", passes.c_str());
    if (std::string draws = gpuPasses.draw_report(); !draws.empty()) LOG("[dk] GPU draws: %s", draws.c_str());  // (local, 120 fps)
    if (std::string sync = sync_report(frames); !sync.empty()) LOG("[dk] GPU sync %s", sync.c_str());
    {  // (issue #145) the vertex copies on the copy thread
        const AsyncCopyStats a = async_copy_stats_take();
        if (a.jobs)
            LOG("[dk] async copies per frame: %.0f (%.0f KiB), %.1f made by the render thread at %.1f finishes (%.2f ms), "
                "%.1f wake-ups", perFrame(a.jobs), perFrame(a.bytes) / 1024.0, perFrame(a.helped), perFrame(a.finishes),
                perFrame(a.waitNs) / 1e6, perFrame(a.wakes));
    }
    if (std::string clocks = clock_report(); !clocks.empty()) LOG("[dk] clocks: %s", clocks.c_str());
    if (std::string cores = core_report(); !cores.empty())
        LOG("[cpu] cores busy (since the last report): %s; the game's main thread has core 1, the render thread "
            "core 2 (or 0)", cores.c_str());
    overlayStats.renderBusy = busy;
    overlayStats.gpuBusyPct = behindPct;
    overlayStats.draws = perFrame(c.draws - last.draws);
    g_times = {};
    last = c;
    lastFrame = R.frame;
    lastWait = wait;
    lastTicks = ticks;
    lastUnderrun = underrun;
    lastFsCalls = fsCalls;
    lastFsNs = fsNs;
}

}  // namespace
std::atomic<bool> g_padShown{false};  // the last frame presented the GamePad picture (skip_tv, draw.cpp)

// ---- edge smoothing (FXAA, issue #21): off by default (WWHD_FXAA=1, the Switch tab's Picture)
std::atomic<bool> g_fxaa{[] {
    const char* e = getenv("WWHD_FXAA");
    return e && atoi(e) != 0;
}()};
bool fxaa_enabled() { return g_fxaa.load(std::memory_order_relaxed); }
void set_fxaa(bool on) {
    if (g_fxaa.exchange(on) != on) LOG("[dk] edge smoothing (FXAA) %s (from the next frame)", on ? "on" : "off");
}

// one full-screen triangle (present_vsh) through fxaa_fsh, from src (linear filter, its own grid) into all of dst
bool fxaa_pass(const SurfaceImage& src, const SurfaceImage& dst, bool linear) {
    if (!g_presentOk || !g_shaderOk[kFxaaFs] || !src.valid || !dst.valid) return false;
    constexpr uint32_t kUboSize = 256;
    StreamAlloc u = stream_alloc(kUboSize, DK_UNIFORM_BUF_ALIGNMENT);
    if (!u) return false;
    const int32_t mode[4] = {linear ? 1 : 0, 0, 0, 0};  // fxaa_fsh.glsl, std140
    memcpy(u.cpu, mode, sizeof mode);
    if (g_traceFrame) trace_event("fxaa %ux%u -> %ux%u", src.pw, src.ph, dst.pw, dst.ph);
    gpu_pass_mark("fxaa", nullptr, nullptr);
    forget_state();  // the game's next draw binds its targets and state again
    // the scene complete and the texture cache current before it is sampled
    sync_barrier(DkBarrier_Fragments, DkInvalidateFlags_Image, SyncWhy::ReadAfterWrite);
    commit_descriptors();
    static const DkViewportSwizzle kIdentity = {DkSwizzle_PositiveX, DkSwizzle_PositiveY, DkSwizzle_PositiveZ,
                                                DkSwizzle_PositiveW};
    dkCmdBufSetViewportSwizzles(R.cmd, 0, &kIdentity, 1);
    dkCmdBufSetPrimitiveRestart(R.cmd, false, 0);
    DkImageView color;
    dkImageViewDefaults(&color, &dst.image);
    const DkImageView* colors[] = {&color};
    dkCmdBufBindRenderTargets(R.cmd, colors, 1, nullptr);
    bind_pass_state(false, false);
    set_view(0, 0, dst.pw, dst.ph);
    const DkShader* sh[] = {&g_presentShaders[0], &g_shaders[kFxaaFs]};
    dkCmdBufBindShaders(R.cmd, DkStageFlag_GraphicsMask, sh, 2);
    const DkBufExtents ubo = {u.gpu, kUboSize};
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, &ubo, 1);
    const DkResHandle tex = dkMakeTextureHandle(src.imageId, kPresentLinearSamplerId);
    dkCmdBufBindTextures(R.cmd, DkStage_Fragment, 0, &tex, 1);
    dkCmdBufBindVtxAttribState(R.cmd, nullptr, 0);
    dkCmdBufBindVtxBufferState(R.cmd, nullptr, 0);
    dkCmdBufDraw(R.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
    return true;
}

// ---- (local, item 7) sharpening before the HUD: 0 off (the default), 1 Low, 2 Medium, 3 High (switchSharpen)
std::atomic<int> g_sharpen{0};
int sharpen_level() { return g_sharpen.load(std::memory_order_relaxed); }
void set_sharpen_level(int level) {
    level = std::clamp(level, 0, 3);
    static const char* kNames[] = {"off", "low", "medium", "high"};
    if (g_sharpen.exchange(level) != level) LOG("[dk] sharpening %s (from the next frame)", kNames[level]);
}
// FXAA or sharpening: the HUD start is looked for (draw.cpp) and the game's HUD marks are wanted (aspect.cpp)
bool scene_filters_on() { return fxaa_enabled() || sharpen_level() > 0; }
bool unorm_surface(const Surface& s) { return unorm_picture(s); }

// one full-screen triangle (present_vsh) through sharpen_fsh, from src into dst (the same size)
bool sharpen_pass(const SurfaceImage& src, const SurfaceImage& dst, bool linear, int level) {
    if (!g_presentOk || !g_shaderOk[kSharpenFs] || !src.valid || !dst.valid || level < 1) return false;
    constexpr uint32_t kUboSize = 256;
    StreamAlloc u = stream_alloc(kUboSize, DK_UNIFORM_BUF_ALIGNMENT);
    if (!u) return false;
    static const float kStops[4] = {0.0f, 1.0f, 0.5f, 0.25f};  // (High = the present pass's RCAS before item 7)
    const float p[4] = {exp2f(-kStops[std::clamp(level, 1, 3)]), linear ? 1.0f : 0.0f, 0.0f, 0.0f};  // sharpen_fsh.glsl
    memcpy(u.cpu, p, sizeof p);
    if (g_traceFrame) trace_event("sharpen %ux%u (level %d)", src.pw, src.ph, level);
    gpu_pass_mark("sharpen", nullptr, nullptr);
    forget_state();  // the game's next draw binds its targets and state again
    // the scene (and FXAA's pass, which read the image drawn into here) complete, the texture cache current
    sync_barrier(DkBarrier_Fragments, DkInvalidateFlags_Image, SyncWhy::ReadAfterWrite);
    commit_descriptors();
    static const DkViewportSwizzle kIdentity = {DkSwizzle_PositiveX, DkSwizzle_PositiveY, DkSwizzle_PositiveZ,
                                                DkSwizzle_PositiveW};
    dkCmdBufSetViewportSwizzles(R.cmd, 0, &kIdentity, 1);
    dkCmdBufSetPrimitiveRestart(R.cmd, false, 0);
    DkImageView color;
    dkImageViewDefaults(&color, &dst.image);
    const DkImageView* colors[] = {&color};
    dkCmdBufBindRenderTargets(R.cmd, colors, 1, nullptr);
    bind_pass_state(false, false);
    set_view(0, 0, dst.pw, dst.ph);
    const DkShader* sh[] = {&g_presentShaders[0], &g_shaders[kSharpenFs]};
    dkCmdBufBindShaders(R.cmd, DkStageFlag_GraphicsMask, sh, 2);
    const DkBufExtents ubo = {u.gpu, kUboSize};
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, &ubo, 1);
    const DkResHandle tex = dkMakeTextureHandle(src.imageId, kPresentLinearSamplerId);
    dkCmdBufBindTextures(R.cmd, DkStage_Fragment, 0, &tex, 1);
    dkCmdBufBindVtxAttribState(R.cmd, nullptr, 0);
    dkCmdBufBindVtxBufferState(R.cmd, nullptr, 0);
    dkCmdBufDraw(R.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
    return true;
}

// ---- (local, item 7 phase 2) the upscaler: how the 3D scene is enlarged into the 1920x1080 picture when it is
// smaller (720p, 900p, dynamic resolution below the level, the GamePad's picture in Off-TV Play): 0 Stretch (the 2D
// engine's bilinear blit, as before), 1 FSR 1 (EASU), 2 SGSR 1 (the default: the owner's pick by eye, 1 Dec 2026).
// GPU a frame at sea_totg, 720p and 900p: Stretch ~0.35 ms, SGSR ~0.9, FSR 1 ~2.5. switchUpscaler, the Video tab
std::atomic<int> g_upscaler{2};
int upscaler() { return g_upscaler.load(std::memory_order_relaxed); }
const char* upscaler_name(int mode) {
    static const char* const kNames[] = {"Stretch", "FSR 1", "SGSR"};
    return kNames[std::clamp(mode, 0, 2)];
}
void set_upscaler(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (g_upscaler.exchange(mode) != mode) LOG("[dk] upscaler %s (from the next frame)", upscaler_name(mode));
}
// one full-screen triangle (present_vsh) through upscale_fsh, from the scene's image src into all of dst (larger)
bool upscale_pass(const SurfaceImage& src, const SurfaceImage& dst, bool linear, int mode) {
    if (!g_presentOk || !g_shaderOk[kUpscaleFs] || !src.valid || !dst.valid || mode < 1) return false;
    constexpr uint32_t kUboSize = 256;
    StreamAlloc u = stream_alloc(kUboSize, DK_UNIFORM_BUF_ALIGNMENT);
    if (!u) return false;
    const int32_t m[4] = {mode, linear ? 1 : 0, 0, 0};  // upscale_fsh.glsl, std140
    memcpy(u.cpu, m, sizeof m);
    if (g_traceFrame)
        trace_event("upscale %ux%u -> %ux%u (%s)", src.pw, src.ph, dst.pw, dst.ph, upscaler_name(mode));
    gpu_pass_mark(mode == 1 ? "upscale FSR 1" : "upscale SGSR", nullptr, nullptr);
    forget_state();  // the game's next draw binds its targets and state again
    // the scene (and FXAA's pass) complete, the texture cache current
    sync_barrier(DkBarrier_Fragments, DkInvalidateFlags_Image, SyncWhy::ReadAfterWrite);
    commit_descriptors();
    static const DkViewportSwizzle kIdentity = {DkSwizzle_PositiveX, DkSwizzle_PositiveY, DkSwizzle_PositiveZ,
                                                DkSwizzle_PositiveW};
    dkCmdBufSetViewportSwizzles(R.cmd, 0, &kIdentity, 1);
    dkCmdBufSetPrimitiveRestart(R.cmd, false, 0);
    DkImageView color;
    dkImageViewDefaults(&color, &dst.image);
    const DkImageView* colors[] = {&color};
    dkCmdBufBindRenderTargets(R.cmd, colors, 1, nullptr);
    bind_pass_state(false, false);
    set_view(0, 0, dst.pw, dst.ph);
    const DkShader* sh[] = {&g_presentShaders[0], &g_shaders[kUpscaleFs]};
    dkCmdBufBindShaders(R.cmd, DkStageFlag_GraphicsMask, sh, 2);
    const DkBufExtents ubo = {u.gpu, kUboSize};
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, &ubo, 1);
    // linear: SGSR's base colour is the bilinear sample at the pixel's centre (EASU gathers, the filter is unused)
    const DkResHandle tex = dkMakeTextureHandle(src.imageId, kPresentLinearSamplerId);
    dkCmdBufBindTextures(R.cmd, DkStage_Fragment, 0, &tex, 1);
    dkCmdBufBindVtxAttribState(R.cmd, nullptr, 0);
    dkCmdBufBindVtxBufferState(R.cmd, nullptr, 0);
    dkCmdBufDraw(R.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
    return true;
}

// GPU time per render pass (dk_draw.h): a timestamp in sampled frames
void gpu_pass_mark(const char* kind, const Surface* color, const Surface* depth) {
    if (g_gpuPassSampling) gpuPasses.mark(kind, color, depth);
}
bool gpu_work_on() { return g_gpuPassSampling; }
void gpu_work_begin(const char* what) {
    if (g_gpuPassSampling) gpuPasses.work_begin(what);
}
void gpu_work_end() {
    if (g_gpuPassSampling) gpuPasses.work_end();
}
// (local, 120 fps) after each draw (draw.cpp): timed in sampled frames inside color-only draw passes
void gpu_draw_mark(uint32_t psAddr, uint32_t vsAddr, uint32_t count, uint32_t instances) {
    if (g_gpuPassSampling) gpuPasses.draw_mark(psAddr, vsAddr, count, instances);
}

// The frame's commands start here (dk.h): at the first GX2 command that records after a present, or at the
// present itself when none did
void begin_commands() {
    if (frame_open()) return;
    const uint64_t frame = R.frame + 1;
    const uint64_t t0 = now_ns();
    check_queue("the frame fence", frame);
    g_times.behind += !frame_done(R.frame);  // the previous frame's commands are still running
    frame_begin(frame);
    g_times.fenceNs += now_ns() - t0;
    // conservative (plan section 6.3): the texture, uniform and descriptor caches forget what the CPU
    // rewrote in this slot's stream slice four frames ago; and the previous frame's present pass, which may
    // sample the game's TV buffer itself (present_source), finishes before this frame's clears and draws
    // write to it (gpu_sync.cpp; also the tiled cache's state, WWHD_DK_TILED_CACHE)
    sync_frame_start();
    dkCmdBufBindImageDescriptorSet(R.cmd, image_descriptors(), kImageDescriptors);
    dkCmdBufBindSamplerDescriptorSet(R.cmd, sampler_descriptors(), kSamplerDescriptors);
    static bool samplersWritten = false;
    if (!samplersWritten) {
        // the renderer's samplers (dk_surfaces.h): 0 linear, clamped (the settings overlay's textures);
        // 1 linear and 2 nearest, clamped (kPresentLinearSamplerId, kPresentNearestSamplerId: the present pass)
        DkSamplerDescriptor d[3];
        for (int i = 0; i < 3; i++) {
            DkSampler s;
            dkSamplerDefaults(&s);
            s.minFilter = s.magFilter = i == 2 ? DkFilter_Nearest : DkFilter_Linear;
            s.wrapMode[0] = s.wrapMode[1] = s.wrapMode[2] = DkWrapMode_ClampToEdge;
            dkSamplerDescriptorInitialize(&d[i], &s);
        }
        static_assert(kPresentLinearSamplerId == 1 && kPresentNearestSamplerId == 2, "sampler slots");
        dkCmdBufPushData(R.cmd, sampler_descriptors(), d, sizeof d);
        dkCmdBufBarrier(R.cmd, DkBarrier_None, DkInvalidateFlags_Descriptors);
        samplersWritten = true;
    }
    gpuPasses.frame_start(frame);  // (every 30th frame: its start's timestamp, sent to the GPU at once)
    // the lanes' per-frame work (docs/deko3d-plan.md, "P2 lanes")
    surfaces_frame_start();
    shaders_frame_start();
    draw_frame_start();
}

// The commands recorded so far go to the GPU (dk_draw.h): GX2Flush, GX2DrawDone and every few hundred draws
// (draw.cpp), so the GPU starts on a frame before it is complete. Recording continues in the same frame.
void submit_commands(const char* why) {
    if (!frame_open()) return;
    // nothing recorded since the last submit: nothing to send
    static uint64_t lastWork = ~0ull;
    const uint64_t work = R.drawCount + R.counts.clears + R.counts.copies + R.counts.scans + R.perf.uploads +
                          R.perf.feedbackCopies + R.perf.writebacks + R.perf.flushes;
    if (work == lastWork) return;
    const uint64_t t0 = now_ns();
    {
        Stage stage("deko3d: submitting commands");
        check_queue(why, R.frame + 1);
        // (local) sampled frames: the begin mark ends this list, the end mark starts the next one, so the span is
        // how long the GPU waits for the render thread's next submit
        gpu_work_begin("waiting for the next submit (render thread)");
        stream_copies_finish();  // (issue #145) the copy thread's bytes before the GPU can read them
        dkQueueSubmitCommands(R.queue, dkCmdBufFinishList(R.cmd));
        dkQueueFlush(R.queue);
        gpu_work_end();
    }
    R.perf.flushes++;
    if (!strcmp(why, "draws")) R.perf.midFrameSubmits++;
    R.perf.flushNs += now_ns() - t0;
    lastWork = R.drawCount + R.counts.clears + R.counts.copies + R.counts.scans + R.perf.uploads +
               R.perf.feedbackCopies + R.perf.writebacks + R.perf.flushes;
    if (g_traceFrame) trace_event("submit (%s)", why);
}

bool quit_park_requested();             // (local, quit to hbmenu) below: the render thread ends at its next idle wait
[[noreturn]] void quit_render_exit();   // or between two frames (swap)
void copy_thread_quit();                // memory.cpp
namespace {

// (this fork, #67) lockstep frame hashes (lockstep.h): a tagged frame's shown picture (the GamePad's in GamePad play,
// else the TV's) hashed after its submit (the readback waits for the GPU); the frame's draws counted for every present
void lockstep_present(Surface* picture, bool held) {
    // (this fork, 10 Dec 2026) framehash (framehash.h): every present while a run wants it, in-between frames too
    if (framehash::wanted()) {
        static uint32_t grid[framehash::kTiles];
        const bool got = picture && capture_tile_grid(picture, framehash::kGridX, framehash::kGridY, grid);
        framehash::add(got ? grid : nullptr, picture ? picture->img.pw : 0, picture ? picture->img.ph : 0, held);
    }
    static uint64_t lastDraws = 0;
    static bool used = false;
    const uint64_t draws = R.drawCount - lastDraws;
    lastDraws = R.drawCount;
    lockstep::Record r;
    if (!lockstep::take_tag(r)) {
        if (used && !lockstep::armed()) {
            capture_hash_release();
            used = false;
        }
        return;
    }
    if (!used)
        LOG("[lockstep] hashing the %s picture: buffer %08X, %ux%u",
            !picture ? "(no)" : picture == S.tvSource || picture == S.tvScan.get() ? "TV" : "GamePad", picture ? picture->addr : 0,
            picture ? picture->img.pw : 0, picture ? picture->img.ph : 0);
    used = true;
    r.held = held;
    r.draws = uint32_t(std::min<uint64_t>(draws, UINT32_MAX));
    if (picture && capture_hash_image(picture, r.hash, r.tiles)) {
        r.w = picture->img.pw;
        r.h = picture->img.ph;
        r.format = uint32_t(picture->fmt.image);
    }
    lockstep::record(r);
}

// GX2 swap: the present pass into the next swapchain image
// (local, 120 fps) even frame delivery (interp_pacing.h EvenSchedule; gx2_core.cpp sends each swap's intended frame
// interval, interp.cpp frame_interval_ns: the step's length over its planned frames). deko3d had none of it, so
// frames went to the display as soon as they were recorded: at 60 fps the in-between frame 8 ms after the logic
// frame, then a 25 ms gap (2026-11-24, every 5 s line of a 120 fps test: half the presents under 12 ms, half 22-30).
// Now a frame ready early is submitted to the GPU at once but handed to the display (dkQueuePresentImage) only at
// its time: the render thread goes on with the next frame's commands, and gx2_core.cpp presents it when it is
// due (render::present_due / service_present, checked while idle and before each draw). A frame still held when
// the next frame's present comes goes out then. Never held longer than one interval (EvenSchedule)
int64_t steady_now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
interp::pacing::EvenSchedule g_even;
uint32_t g_nextIntervalNs = 0;  // the interval of the swap being executed (set_present_interval)
struct HeldFlip {
    bool pending = false;
    int slot = 0;
    int64_t due = 0;
} g_held;
void flip_now(int slot, int64_t due) {
    {
        Stage stage("deko3d: present");
        check_queue("the present", R.frame);
        dkQueuePresentImage(R.queue, g_swapchain, slot);
    }
    frame_pacing::on_flip();
    if (due) g_even.presented(due, steady_now_ns());
}
void flip_held(bool late) {
    if (!g_held.pending) return;
    g_held.pending = false;
    if (late) g_heldLate++;
    flip_now(g_held.slot, g_held.due);
}
void set_present_interval(uint32_t ns, bool) { g_nextIntervalNs = ns; }
int64_t present_due() { return g_held.pending ? g_held.due : 0; }
void service_present() { flip_held(false); }

void present() {
    flip_held(true);  // (local, 120 fps) a frame still held: out now, before this one takes a swapchain image
    const uint64_t frame = R.frame + 1;
    const bool capture = capturing();
    const uint64_t t0 = now_ns();
    g_times.presents++;
    const bool gpuBehind = !frame_done(R.frame);  // the GPU is still on the previous frame (dynamic resolution)
    begin_commands();  // (already open when a GX2 command recorded in this frame)
    {
        uint32_t ww, wh;
        window_wanted(ww, wh);
        if (ww != g_winW || wh != g_winH) {
            Stage stage("deko3d: recreating the swapchain");
            resize_window(ww, wh, frame);
        }
    }
    {
        // (this fork, #23) the swap interval of the pacing mode (frame_pacing.h): 1, or the game's
        static DkSwapchain set = nullptr;
        static uint32_t interval = 1;
        static int rate = 0;  // (local, Batch 2) the frame rate asked of VI2 (nwindowSetFrameRates); 0: the swap interval
        const uint32_t want = frame_pacing::swap_interval();
#ifdef __SWITCH2__
        // (local, Batch 2) keyed on the chosen rate (interp::fps), not output_fps: output_fps is capped by the refresh
        // rate VI2 reports, which is 60 until the 120 Hz request is made. 120 fps: every refresh at 120 Hz. 40 fps:
        // 120 Hz too (40 divides it: each frame 3 refreshes, even), where the panel and the TV can. 30/60 fps keep the
        // swap interval (libounce asks for VRR by default there). 240 fps stays on swap interval 0 (frame_pacing).
        int wantRate = 0;
        if (want >= 1 && interp::interp_on()) {
            const int f = interp::fps();
            if (f == 120) wantRate = 120;
            else if (f == 40) wantRate = 40;
        }
#else
        const int wantRate = 0;
#endif
        if (set != g_swapchain || want != interval || wantRate != rate) {
#ifdef __SWITCH2__
            if (wantRate) {
                const u32 r = wantRate == 120 ? 0 : u32(wantRate);  // 0: the display's highest rate
                const Result rc = nwindowSetFrameRates(nwindowGetDefault(), r, r, true);
                LOG("[dk] frame %llu: %d fps asked of the display (nwindowSetFrameRates %u/%u, VRR): rc 0x%x",
                    (unsigned long long)frame, wantRate, r, r, rc);
            } else
#endif
            {
                dkSwapchainSetSwapInterval(g_swapchain, want);
                if (want != interval || wantRate != rate) LOG("[dk] frame %llu: swap interval %u", (unsigned long long)frame, want);
            }
            set = g_swapchain;
            interval = want;
            rate = wantRate;
            frame_pacing::set_interval(want);
        }
    }
    // (this fork, #49) a frame drawn while draws wait, with shaders still compiling: they are compiled now (all at
    // once), the frame's passes are submitted (render targets the next frame reads), and it is not shown: the window
    // keeps the last whole picture, and the next frame draws with every shader
    if (finish_held_frame()) {
        // (this fork, #67) the picture the window would show: the GamePad's copy when the window shows it (as
        // gamepad_source decides, without its descriptor write), else the TV's (as present_source)
        Surface* heldPicture = nullptr;
        if (lockstep::armed()) {
            Surface* const pad = S.drcScan.get();
            const bool padShown = g_gamepadView.load(std::memory_order_relaxed) && gfxsw::gamepad_picture_drawn() && pad &&
                                  pad->img.valid && pad->drcCopyFrame && R.frame - pad->drcCopyFrame <= 30;
            heldPicture = padShown ? pad : S.scanSrc ? S.scanSrc : S.tvScan.get();
        }
        S.scanSrc = nullptr;
        if (S.tvSource) S.tvSource->hudFull = false;
        gpuPasses.frame_end();
        frame_pacing::on_present(R.cmd, frame);
        frame_end();
        check_queue("the submit (frame held)", frame);
        stream_copies_finish();  // (issue #145) the copy thread's bytes before the GPU can read them
        dkQueueSubmitCommands(R.queue, dkCmdBufFinishList(R.cmd));
        lockstep_present(heldPicture, true);  // (this fork, #67)
        frame_stats();
        latch_res_scale();
        return;
    }
    const uint64_t t1 = now_ns();
    // (local) on the GPU-pass sampled frames: the GPU's wait for a free swapchain image as its own line in
    // '[dk] GPU passes' ("swapchain wait"), not billed to the frame's last pass. The mark is submitted before the
    // acquire, since commands submitted after it run after the wait
    if (g_gpuPassSampling) {
        gpu_pass_mark("swapchain wait", nullptr, nullptr);
        stream_copies_finish();  // (issue #145) the copy thread's bytes before the GPU can read them
        dkQueueSubmitCommands(R.queue, dkCmdBufFinishList(R.cmd));
    }
    int slot;
    {
        Stage stage("deko3d: acquiring a swapchain image");
        check_queue("acquiring a swapchain image", frame);
        slot = dkQueueAcquireImage(R.queue, g_swapchain);
    }
    const uint64_t t2 = now_ns();
    if (rprof::enabled()) rprof::add_wait(rprof::kWaitAcquire, t2 - t1);
    if (capture) LOG("[dk] capture frame %llu: frame open (fence) %.2f ms, swapchain image %d after %.2f ms",
                     (unsigned long long)frame, double(t1 - t0) / 1e6, slot, double(t2 - t1) / 1e6);
    if (g_traceFrame) trace_event("present");
    gpu_pass_mark("present", nullptr, nullptr);
    forget_state();  // the present pass binds its own targets and state
    // state the game's draws set that the passes below do not: back to the defaults
    static const DkViewportSwizzle kIdentity = {DkSwizzle_PositiveX, DkSwizzle_PositiveY, DkSwizzle_PositiveZ,
                                                DkSwizzle_PositiveW};
    dkCmdBufSetViewportSwizzles(R.cmd, 0, &kIdentity, 1);
    dkCmdBufSetPrimitiveRestart(R.cmd, false, 0);
    // what the frame's passes rendered (and uploads still waiting for their barrier) is complete before the
    // picture is sampled (gpu_sync.cpp)
    sync_present();
    const PresentSource src = present_source();
    DkImageView color, depth;
    dkImageViewDefaults(&color, &g_swapImages[slot]);
    dkImageViewDefaults(&depth, &g_depth);
    const DkImageView* colors[] = {&color};
    dkCmdBufBindRenderTargets(R.cmd, colors, 1, &depth);
    set_view(0, 0, g_winW, g_winH);
    dkCmdBufClearColorFloat(R.cmd, 0, DkColorMask_RGBA, 0.0f, 0.0f, 0.0f, 1.0f);  // the bars, or no picture yet
    dkCmdBufClearDepthStencil(R.cmd, true, 1.0f, 0xFF, 0);
    static int shown = -1;  // the last frame's: 1 the game's picture, 0 black (logged when it changes)
    // the GamePad picture instead of the TV's while switched to it (ZL + ZR + Minus); the TV's while there is none
    static int padShown = -1;
    const PresentSource pad = g_gamepadView.load(std::memory_order_relaxed) ? gamepad_source() : PresentSource{};
    g_padShown.store(pad.surface != nullptr, std::memory_order_relaxed);
    if (int(pad.surface != nullptr) != padShown) {
        padShown = pad.surface != nullptr;
        LOG("[dk] frame %llu: the window shows the %s picture", (unsigned long long)frame, padShown ? "GamePad" : "TV");
    }
    if (!pad.surface) g_padRect[2] = 0;
    Surface* shownPicture = nullptr;  // (this fork, #67) what the window shows: hashed by a lockstep run
    if (pad.surface && draw_picture(pad, capture)) {
        shownPicture = pad.surface;
    } else if (draw_picture(src, capture)) {
        shownPicture = src.surface;
        if (shown != 1) LOG("[dk] frame %llu: presenting the game's TV picture", (unsigned long long)frame);
        shown = 1;
        // the GamePad picture in the corner, over the TV's (its touch area: g_padRect, set by draw_picture)
        static int pipShown = -1;
        const PresentSource corner = g_gamepadPip.load(std::memory_order_relaxed) ? gamepad_source() : PresentSource{};
        const bool pip = corner.surface && draw_picture(corner, capture, true);
        if (int(pip) != pipShown) {
            pipShown = pip;
            LOG("[dk] frame %llu: GamePad picture in the corner %s", (unsigned long long)frame, pip ? "shown" : "not shown");
        }
    } else {
        // black until the game copies a picture to the TV scan buffer
        if (shown != 0)
            LOG("[dk] frame %llu: no TV picture to present (%s): black", (unsigned long long)frame,
                !g_presentOk ? "the present shaders did not load"
                : !src.surface ? "no scan copy yet"
                               : "the picture has no size");
        shown = 0;
    }
    // the next frame draws into the buffer again: it gets its own copy only if the game copies it (gfx/gl)
    S.scanSrc = nullptr;
    if (S.tvSource) S.tvSource->hudFull = false;
    if (S.drcSource) S.drcSource->hudFull = false;
    draw_fps();
    // the settings overlay (Minus held, overlay/overlay.h), over the picture and the FPS counter
    // (the window's real size: the UI grows with it, overlay.cpp)
    if (ImDrawData* ui = overlay::frame(float(g_winW), float(g_winH), overlay_renderer_init)) overlay_draw(ui, int(g_winW), int(g_winH));
    gpuPasses.frame_end();
    frame_pacing::on_present(R.cmd, frame);  // (this fork, #23) the GPU writes the frame number when done
    frame_end();
    const uint64_t t3 = now_ns();
    check_queue("the submit", frame);
    stream_copies_finish();  // (issue #145) the copy thread's bytes before the GPU can read them
    dkQueueSubmitCommands(R.queue, dkCmdBufFinishList(R.cmd));
    {
        // (local, 120 fps) even frame delivery (above): held when it is ready more than 0.3 ms before its time
        const int64_t ready = steady_now_ns();
        const int64_t due = g_nextIntervalNs ? g_even.plan(ready, int64_t(g_nextIntervalNs)) : (g_even.reset(), 0);
        if (due > ready + 300'000) {
            dkQueueFlush(R.queue);  // the GPU starts on it now
            g_held = {true, slot, due};
            g_heldFrames++;
        } else
            flip_now(slot, due);
    }
    // (this fork) the frame rate for the console's overlays (SaltyNX's block; the game's picture is 720p x the scale)
    saltynx::frame(uint32_t(1280.0f * res_scale() + 0.5f), uint32_t(720.0f * res_scale() + 0.5f), g_winW, g_winH);
    const uint64_t t4 = now_ns();
    if (capture) LOG("[dk] capture frame %llu: recorded in %.2f ms, submitted and presented in %.2f ms", (unsigned long long)frame,
                     double(t3 - t2) / 1e6, double(t4 - t3) / 1e6);
    // the frame's pictures to PNG files (both sticks, WWHD_DUMP_*): waits for the GPU, copies its images back
    if (g_capture) capture_present(g_swapImages[slot], g_winW, g_winH, src);
    lockstep_present(shownPicture, false);  // (this fork, #67)
    g_times.acquireNs += t2 - t1;
    g_times.submitNs += t4 - t3;
    frame_stats();
    {
        // (local, item 10) the render thread's CPU time per frame (its waits left out), for dynamic resolution
        static uint64_t lastTicks = 0;
        const uint64_t ticks = thread_ticks();
        if (lastTicks) {
            const double ms = double(ticks - lastTicks) * 1e3 / double(armGetSystemTickFreq());
            double& avg = dynamicRes.renderCpuMs;
            avg = avg > 0 ? avg * 0.95 + std::min(ms, 4 * avg) * 0.05 : ms;
        }
        lastTicks = ticks;
    }
    dynamicRes.frame(now_ns(), gpuBehind, gpuPasses.lastOwnMs, gpuPasses.collected);
    bench::present(now_ns(), gpuBehind, gpuPasses.lastBusyMs, gpuPasses.collected, res_scale(), R.drawCount);  // (this fork)
    hittrace::present(now_ns(), R.drawCount, R.perf.uploads, R.perf.uploadBytes, R.perf.uploadNs, R.perf.shaders,
                      R.perf.dkshLoads, R.perf.shaderNs);  // (this fork, test)
    latch_res_scale();  // a new internal resolution from the next frame on
}

// WWHD_DK_TRACE_FRAMES=n,...: those frames' passes in the log, as gfx/gl's
std::vector<uint64_t> frame_list(const char* var) {
    std::vector<uint64_t> frames;
    if (const char* e = getenv(var))
        for (const char* p = e; *p;) {
            char* end = nullptr;
            const unsigned long long v = strtoull(p, &end, 10);
            if (end == p) break;
            frames.push_back(v);
            p = end;
            while (*p == ',' || *p == ' ') p++;
        }
    return frames;
}

// Frames that took much longer than the game's 33 ms are logged with what the render thread did in them
// ([hitch], as gfx/gl): R.perf minus its copy taken after the previous present covers exactly this frame
void check_hitch(uint64_t now) {
    static uint64_t lastSwap = 0, lastDraws = 0, lastSkipped = 0, lastRenderWait = 0;
    static int logged = 0;
    const uint64_t renderWait = gx2::render_thread_wait_ns();
    if (lastSwap) thread_sampler::mark_frame(armNsToTicks(lastSwap), armNsToTicks(now), R.frame);
    if (lastSwap && now - lastSwap > 55'000'000ull) {
        g_hitches++;
        if (logged < 300) {
            logged++;
            const Renderer::Perf& p = R.perf;
            const Renderer::Perf& b = g_hitchBase;
            auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
            const double frameMs = ms(now - lastSwap);
            LOG("[hitch] frame %llu took %.0f ms: render thread busy %.0f ms, %llu draws (%.0f ms; %llu skipped), "
                "shaders %.1f ms (%llu DKSH loads), texture uploads %llu (%.1f ms), clears/copies/invalidates/scans "
                "%.1f ms, submits %llu (%.1f ms), present %.1f ms",
                (unsigned long long)R.frame, frameMs, frameMs - ms(renderWait - lastRenderWait),
                (unsigned long long)(R.drawCount - lastDraws), ms(p.drawNs - b.drawNs),
                (unsigned long long)(R.skippedDraws - lastSkipped), ms(p.shaderNs - b.shaderNs),
                (unsigned long long)(p.dkshLoads - b.dkshLoads), (unsigned long long)(p.uploads - b.uploads),
                ms(p.uploadNs - b.uploadNs),
                ms((p.clearNs + p.surfaceCopyNs + p.invalidateNs + p.scanNs) - (b.clearNs + b.surfaceCopyNs + b.invalidateNs + b.scanNs)),
                (unsigned long long)(p.flushes - b.flushes), ms(p.flushNs - b.flushNs), ms(p.presentNs - b.presentNs));
        }
    }
    lastSwap = now;
    lastDraws = R.drawCount;
    lastSkipped = R.skippedDraws;
    lastRenderWait = renderWait;
}

// (local, quit to hbmenu) the render thread parks here, between frames, when Quit returns to the homebrew loader
// (quit_to_loader): no swapchain image is held and no deko3d call is in progress, so the queue, the swapchain
// and the device can go; it ends there (quit_render_exit) and never runs again
std::atomic<bool> g_quitPark{false}, g_quitParked{false};

void swap() {
    if (g_quitPark.load(std::memory_order_acquire)) quit_render_exit();  // (between frames: nothing in flight)
    const uint64_t start = now_ns();
    check_hitch(start);
    if (R.frame == 120) thread_sampler::start_flagged();  // (this fork) logs/hitch_profile.flag: the hitch mode
    present();
    R.perf.presentNs += now_ns() - start;
    g_times.presentNs += now_ns() - start;
    g_hitchBase = R.perf;
    R.completed = std::atomic_ref<uint64_t>(R.frame).fetch_add(1) + 1;
    if (g_captureRequested.exchange(false)) {
        g_captureFrame = R.frame + 1;
        const Renderer::Counts& c = R.counts;
        LOG("[dk] capture of frame %llu requested: its passes and present pass follow; GX2 so far: %llu draws (%llu "
            "executed), %llu clears, %llu surface copies, %llu scan copies", (unsigned long long)g_captureFrame,
            (unsigned long long)c.draws, (unsigned long long)R.drawCount, (unsigned long long)c.clears,
            (unsigned long long)c.copies, (unsigned long long)c.scans);
    }
    static const std::vector<uint64_t> traced = frame_list("WWHD_DK_TRACE_FRAMES");
    g_traceFrame = (!traced.empty() && std::find(traced.begin(), traced.end(), R.frame + 1) != traced.end()) ||
                   R.frame + 1 == g_captureFrame;
    g_captureDraws = R.frame + 1 == g_captureFrame;
    // the next frame's PNG files: a capture writes everything; WWHD_DUMP_FRAMES=n,... the pictures (as gfx/gl:
    // frame_<n>.png, frame_<n>_window.png), WWHD_DUMP_TARGETS=n,... the render targets, WWHD_DUMP_TEXTURES=n,...
    // the sampled textures and their upload data (captures/<n>/)
    static const std::vector<uint64_t> dumpFrames = frame_list("WWHD_DUMP_FRAMES");
    static const std::vector<uint64_t> dumpTargets = frame_list("WWHD_DUMP_TARGETS");
    static const std::vector<uint64_t> dumpTextures = frame_list("WWHD_DUMP_TEXTURES");
    auto listed = [](const std::vector<uint64_t>& v) { return std::find(v.begin(), v.end(), R.frame + 1) != v.end(); };
    uint32_t what = 0;
    if (listed(dumpFrames)) what |= kCapturePictures;
    if (listed(dumpTargets)) what |= kCaptureTargets;
    if (listed(dumpTextures)) what |= kCaptureTextures;
    const bool pictures = g_picturesRequested.exchange(false);
    if (pictures) what |= kCapturePictures;
    if (g_captureDraws) what = kCaptureAll;
    if (what || g_capture)
        capture_arm(what, g_captureDraws ? "both sticks" : pictures ? "debug server screenshot" : "WWHD_DUMP_*");
}

// start-up: a bar filling while shaders_init loads the DKSH caches (as gfx/gl shader_cache_progress), with its
// own small command buffer: nothing else records yet, and each bar waits for the GPU before the next
void shader_cache_progress(size_t done, size_t total) {
    static uint64_t last = 0;
    const uint64_t now = now_ns();
    if (done < total && now - last < 100'000'000) return;
    last = now;
    static DkMemBlock mem = nullptr;
    static DkCmdBuf cmd = nullptr;
    constexpr uint32_t kSize = 64u << 10;
    if (!cmd) {
        DkMemBlockMaker mm;
        dkMemBlockMakerDefaults(&mm, R.device, kSize);
        mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
        log_flush();
        mem = dkMemBlockCreate(&mm);
        DkCmdBufMaker cm;
        dkCmdBufMakerDefaults(&cm, R.device);
        cmd = dkCmdBufCreate(&cm);
    }
    dkCmdBufClear(cmd);
    dkCmdBufAddMemory(cmd, mem, 0, kSize);
    check_queue("acquiring a swapchain image for the start-up bar", 0);
    const int slot = dkQueueAcquireImage(R.queue, g_swapchain);
    DkImageView color;
    dkImageViewDefaults(&color, &g_swapImages[slot]);
    const DkImageView* colors[] = {&color};
    dkCmdBufBindRenderTargets(cmd, colors, 1, nullptr);
    const DkViewport vp = {0.0f, 0.0f, float(g_winW), float(g_winH), 0.0f, 1.0f};
    dkCmdBufSetViewports(cmd, 0, &vp, 1);
    // the bar laid out for 1280x720, scaled with the window
    auto sx = [](uint32_t v) { return v * g_winW / 1280; };
    auto sy = [](uint32_t v) { return v * g_winH / 720; };
    auto fill = [&](uint32_t x, uint32_t y, uint32_t w, uint32_t h, float v) {
        const DkScissor sc = {x, y, w, h};
        dkCmdBufSetScissors(cmd, 0, &sc, 1);
        dkCmdBufClearColorFloat(cmd, 0, DkColorMask_RGBA, v, v, v, 1.0f);
    };
    fill(0, 0, g_winW, g_winH, 0.0f);
    fill(sx(240), sy(344), sx(800), sy(32), 0.2f);
    const uint32_t w = uint32_t(sx(800) * done / std::max<size_t>(total, 1));
    if (w) fill(sx(240), sy(344), std::min<uint32_t>(w, sx(800)), sy(32), 0.9f);
    stream_copies_finish();  // (issue #145) the copy thread's bytes before the GPU can read them
    dkQueueSubmitCommands(R.queue, dkCmdBufFinishList(cmd));
    dkQueuePresentImage(R.queue, g_swapchain, slot);
    dkQueueWaitIdle(R.queue);  // (the command memory is reused by the next bar)
    if (done >= total) {  // the last one: the bar's resources go
        dkCmdBufDestroy(cmd);
        dkMemBlockDestroy(mem);
        cmd = nullptr;
        mem = nullptr;
    }
}

void init() {
    log_heap("before the deko3d setup");
    DkDeviceMaker dm;
    dkDeviceMakerDefaults(&dm);
    dm.cbDebug = debug_message;
    // window origin top left, depth 0 to 1; clip-space y up (dk.h)
    dm.flags = DkDeviceFlags_OriginUpperLeft | DkDeviceFlags_DepthZeroToOne;
    LOG("[dk] creating the device (deko3d %s library)", kDebugLib ? "debug" : "release");
    log_flush();  // deko3d aborts when a creation fails, without returning (debug_message)
    g_inDkCreate = true;  // (local, quit to hbmenu) deko3d's atexit handler is kept (__wrap_atexit)
    R.device = dkDeviceCreate(&dm);
    LOG("[dk] device created: flags 0x%X (origin upper left, depth 0 to 1, clip-space y up: the renderer's shaders "
        "negate y)", dm.flags);
    DkQueueMaker qm;
    dkQueueMakerDefaults(&qm, R.device);
    // zcull: on by default, with the invalidate before depth-biased draws (draw.cpp, WWHD_DK_ZCULL_BIAS_FIX);
    // WWHD_DK_ZCULL=0 gives the queue DisableZcull (the behaviour of 2026-10-07 to 10-22; dk.h, R.zcull)
    R.zcull = [] {
        const char* e = getenv("WWHD_DK_ZCULL");
        return !(e && *e && *e == '0');
    }();
    qm.flags = DkQueueFlags_Graphics | DkQueueFlags_MediumPrio |
               (R.zcull ? DkQueueFlags_EnableZcull : DkQueueFlags_DisableZcull);
    qm.commandMemorySize = 1u << 20;
    qm.flushThreshold = qm.commandMemorySize / 8;
    LOG("[dk] creating the queue");
    log_flush();
    R.queue = dkQueueCreate(&qm);
    g_inDkCreate = false;
    LOG("[dk] queue created: graphics, command memory %u KiB", qm.commandMemorySize >> 10);
    LOG("[dk] zcull: %s (WWHD_DK_ZCULL=0 turns it off: without the invalidate before depth-biased draws, ground "
        "decals such as Outset's grass lost whole 4x8-pixel tiles; gfx/gl's driver never uses zcull)",
        R.zcull ? "ON (queue)" : "off, as gfx/gl");
    memory_init();
    capture_init();  // (local) the kept readback block (capture.cpp)
    load_shaders();
    text_self_test();
    poll_operation_mode();
    window_wanted(g_winW, g_winH);  // the first swapchain at the current mode's size
    init_swapchain();
    frame_pacing::start();  // (this fork, #23)
    shaders_init(shader_cache_progress);  // the game shaders' worker and caches (dk_shaders.h)
    log_heap("after the deko3d setup");
    input::init();
}

#ifdef __SWITCH2__
// (local, Batch 2) the display's refresh rate from VI2, once a second (the Switch 1 vi vsync event that frame_pacing
// used is refused on Switch 2): logged when it changes, and given to frame interpolation (interp::set_display_hz:
// the drawn rate is capped to what the screen shows; 40 fps notes an uneven 60 Hz screen). WWHD_VI2_HZ=0: logged
// only. Polled rather than waited on: libounce's default window owns the refresh-rate event.
void poll_display_rate() {
    static const bool feed = [] { const char* e = getenv("WWHD_VI2_HZ"); return !(e && *e == '0'); }();
    static uint64_t next = 0;
    static u32 lastHz = 0;
    static int lastVrr = -1;
    static bool failed = false;
    const uint64_t t = now_ns();
    if (failed || t < next) return;
    next = t + 1'000'000'000ull;
    Vi2Display* d = nullptr;
    u32 hz = 0;
    bool vrr = false;
    Result rc = nwindowGetVi2Display(nwindowGetDefault(), &d);
    if (R_SUCCEEDED(rc)) rc = vi2QueryDisplayRefreshRate(d, &hz, &vrr);
    if (R_FAILED(rc)) {
        failed = true;
        LOG("[dk] display rate: VI2 refused the query (rc 0x%X): not read again", rc);
        return;
    }
    // (local, 2026-12-05) docked 90 fps (interp.cpp docked_vrr_mode): docked with VI2 saying VRR off, the TV is
    // treated as VRR (1, the default), with free pacing (2); 0 ([dev] WWHD_DOCKED_VRR=0) the steady tiers only
    static int lastForced = -1;
    const int dockedVrr = interp::docked_vrr_mode();
    const bool docked = g_opMode.load(std::memory_order_relaxed) == 1;
    const int forced = !vrr && docked && dockedVrr > 0 ? dockedVrr : 0;
    if (hz == lastHz && int(vrr) == lastVrr && forced == lastForced) return;
    if (hz != lastHz || int(vrr) != lastVrr) {
        // the modes on offer, at start and again at each change (a TV switched from 4K 60 Hz to 1080p 120 Hz)
        Vi2DisplayModeCapability cap{};
        if (R_SUCCEEDED(vi2QueryDisplayModeCapability(d, &cap)))
            // (2026-12-05) with VI2's HDR word (bits 0-1, meaning unknown: research only, NEXT WORK pinned 7c) and the
            // second refresh set
            LOG("[dk] display: modes 0x%llx (60 Hz %s, 120 Hz %s, VRR %s), HDR 0x%llx, second set 0x%llx",
                (unsigned long long)cap.refresh_rates, cap.refresh_rates & 1 ? "yes" : "no",
                cap.refresh_rates & 2 ? "yes" : "no", cap.refresh_rates >> 63 ? "yes" : "no",
                (unsigned long long)cap.hdr_output_formats, (unsigned long long)cap.refresh_rates_secondary);
        LOG("[dk] display rate: %u Hz, VRR %s (VI2)%s", hz, vrr ? "on" : "off", feed ? "" : " (WWHD_VI2_HZ=0: not used)");
    }
    if (forced != lastForced && (forced || lastForced > 0))
        LOG("[dk] docked VRR (mode %d: 1 the default, [dev] WWHD_DOCKED_VRR or debug dockedvrr; %s, VI2 VRR %s): %s",
            dockedVrr, docked ? "docked" : "handheld",
            vrr ? "on" : "off",
            forced == 2 ? "the TV treated as VRR, free pacing" : forced == 1 ? "the TV treated as VRR, even pacing" : "not applied");
    lastHz = hz;
    lastVrr = vrr;
    lastForced = forced;
    if (feed) {
        interp::set_display_hz(int(hz));
        interp::set_display_vrr(vrr || forced > 0);  // (local, 120 fps) a VRR screen shows any frame count per step evenly
        interp::set_free_pacing(forced == 2);
    }
}
#endif

// (local, quit to hbmenu) Quit returns to the homebrew loader, which shows hbmenu, instead of closing the title
// (run_main_loop: whenever a loader started the program; WWHD_QUIT_LOADER=0 closes the title instead). The loader
// starts the next program in this same process. Here: the render thread parks between
// frames, the GPU finishes, the swapchain, memory blocks, queue and device go (the swapchain gives the window's
// buffers back; the device closes nvdrv), audout and the other services close, and _exit returns to the loader
// through libnx's own exit (__libnx_exit above) without the C++ destructors. The loader itself deals with the
// threads left behind (stage 1: they are no longer paused here). Returns false, with nothing undone, when the
// render thread does not park: the caller closes the title instead
bool quit_to_loader(bool park_render = true) {
    if (kDebugLib) {  // the debug library stops on the memory blocks still allocated when the device goes
        LOG("[quit] no return to the loader with the deko3d debug library; closing instead");
        return false;
    }
    LOG("[quit] returning to the homebrew loader: the game's threads end first");
    // (local, quit to hbmenu) the background shader list first: it allocates and queues jobs while it runs, and
    // release_guest_memory below shrinks the heap back (a title with a system resource, e.g. Ocarina of Time), where a
    // thread still at work faulted ("There was a problem", 2026-11-28, a console with an unfinished list)
    if (background_shaders::running()) {
        const bool ended = background_shaders::stop(2000);
        LOG("[quit] background shader list: %s", ended ? "stopped" : "STILL RUNNING after 2 s");
    } else {
        background_shaders::stop(0);
    }
    // (local, quit to hbmenu) the update check's thread waited for and closed (it was a detached thread left behind:
    // every quit failed once the check went online, 2026-11-28)
    {
        const bool ended = update_notice::stop(3000);
        LOG("[quit] update check: %s", ended ? "no thread left" : "STILL RUNNING after 3 s");
    }
    // (hd-textures) the HD 2D art loader's thread waited for too: left behind, it stayed parked waiting on a condition
    // variable in this program's memory, which the next program reuses (a debug restart with HD 2D art on crashed the
    // next start, 2026-12-05). Before the guest threads end: the render thread may still ask for a replacement (none
    // is queued from here on)
    {
        const bool ended = hd2d::stop(2000);
        LOG("[quit] HD 2D art loader: %s", ended ? "no thread left" : "STILL RUNNING after 2 s");
    }
    // (stage 2) the loader parks at most 32 threads a program leaves running over the whole session and ends the
    // process past that, so no thread is left running: first each guest thread (and the alarm and AX frame service
    // threads) ends itself (threads.cpp quit_guest_threads) while the render thread still serves them (a game thread
    // waiting on a GX2 fence gives up at the quit); then the render thread ends at its idle wait, and after the GPU
    // is gone the copy thread, the scheduler tick, the shader cache writer (at the save) and the log writer
    {
        const int left = threads::quit_guest_threads(2000, [](const char* l) { log_crash_write(l, strlen(l)); });
        LOG("[quit] guest threads: %d still running after up to 2 s", left);
    }
    LOG("[quit] waiting for the render thread to end");
    g_quitPark.store(true, std::memory_order_release);
    const uint64_t until = now_ns() + 1'500'000'000ull;
    while (park_render && !g_quitParked.load(std::memory_order_acquire) && now_ns() < until) svcSleepThread(5'000'000);
    if (park_render && !g_quitParked.load(std::memory_order_acquire)) {
        LOG("[quit] the render thread did not end within 1.5 s; closing instead");
        return false;
    }
    if (R.queue) dkQueueWaitIdle(R.queue);  // (no GPU objects yet in the early start-up test)
    // (stage 1) the other threads keep running: kaiHEN's loader parks the ones a program leaves running (pauses
    // them for good and unmaps their stacks itself) and releases the ones that ended. Pausing them here, or
    // unmapping their stacks, made its own steps fail (ounce-hbloader clean_main.cpp unloadImage)
    LOG("[quit] render thread parked, GPU idle; releasing the GPU, audio and services");
    // (local, quit to hbmenu) the two PNG writers (the screenshots' and the full capture's) waited for too, now that the
    // render thread, which hands them their work, has ended, and before the memory blocks a screenshot reads from go.
    // Left behind, each stayed parked by the loader waiting on its condition variable in this program's memory, which
    // the next program reuses: a later session's first capture then died where it hands its pictures to the writer
    // (the capture crash parked 1 Dec: each crash came after a debug restart from a session that had captured, 2026-12-05)
    {
        const bool ended = screenshot::stop(5000);
        LOG("[quit] screenshot writer: %s", ended ? "no thread left" : "STILL RUNNING after 5 s");
    }
    {
        const bool ended = capture_stop(5000);
        LOG("[quit] capture writer: %s", ended ? "no thread left" : "STILL RUNNING after 5 s");
    }
    // from here each step is written straight to the log file (log_crash_write), so a log that ends early shows
    // the step that failed
    char line[160];
    auto mark = [&line](const char* fmt, auto... a) {
        const int n = snprintf(line, sizeof line, fmt, a...);
        if (n > 0) log_crash_write(line, std::min<size_t>(size_t(n), sizeof line - 1));
    };
    mutexLock(&g_memBlocksMutex);  // kept: no block is created or destroyed by another thread from here on
    if (g_swapchain) dkSwapchainDestroy(g_swapchain);
    g_swapchain = nullptr;
    mark("%s", "[quit] swapchain destroyed (the window's buffers given back)\n");
    size_t blocks = 0;
    if (g_memBlocks) {
        blocks = g_memBlocks->size();
        for (DkMemBlock b : *g_memBlocks) __real_dkMemBlockDestroy(b);
        g_memBlocks->clear();
    }
    mark("[quit] %zu memory blocks destroyed\n", blocks);
    if (R.queue) dkQueueDestroy(R.queue);
    R.queue = nullptr;
    mark("%s", "[quit] queue destroyed\n");
    if (R.device) dkDeviceDestroy(R.device);
    R.device = nullptr;
    mark("%s", "[quit] device destroyed\n");
    for (int i = 0; i < g_dkAtExitCount; i++) g_dkAtExit[i]();  // deko3d's GPU session (see __wrap_atexit)
    mark("[quit] deko3d's GPU session closed (%d atexit handler(s) of its own run)\n", g_dkAtExitCount);
    // the GPU driver's service (nv) holds a reference to the GPU supervisor (GSV root), whose closing the next program
    // waits for (libounce gsvInitialize: hbmenu on a black screen): nv is closed here however many times it was opened
    // (deko3d left it open once: 2026-11-24, the GSV root still open after the device went)
    int nvCloses = 0;
    while (serviceIsActive(nvGetServiceSession()) && nvCloses < 16) {
        nvExit();
        nvCloses++;
    }
    mark("[quit] nvdrv: %d close(s) needed%s\n", nvCloses,
         serviceIsActive(nvGetServiceSession()) ? ", STILL OPEN after 16" : ", closed");
    // (local, quit to hbmenu) the ssl service (the update check opens and closes it): closed if anything left it open
    int sslCloses = 0;
    while (serviceIsActive(sslGetServiceSession()) && sslCloses < 16) {
        sslExit();
        sslCloses++;
    }
    mark("[quit] ssl: %d close(s) needed\n", sslCloses);
    audio_switch::stop();
    plExit();
    psmExit();
    // the game's files (shader caches, saves, settings) written out and closed before the hand-back, as KaiKart does
    // (kaihen_platform.c __appExit): a buffered file left open (the shader cache is appended to all session) lost what
    // it had not written yet, and could leave the file cut short. Only the log stays open; a thread that still writes
    // to a closed file gets an error, nothing more
    g_samplerStop.store(true, std::memory_order_release);  // the core load samplers
    copy_thread_quit();  // (stage 2) the host's own threads end too (see above)
    threads::quit_host_threads();
    core_switch::stop_log_writer();
    svcSleepThread(300'000'000);  // (the log writer wakes every 250 ms, the copy thread at once, the tick every 0.5 ms)
    mark("%s", "[quit] host threads asked to end: copy thread, scheduler tick, log writer\n");
    fflush(nullptr);
    mark("%s", "[quit] closing files and sockets\n");
    int closedFiles = 0;
    for (int fd = 3; fd < 1024; fd++) {
        if (fd == fileno(stderr)) continue;
        // (local, quit to hbmenu) each handle named before it is closed: a quit that ends here shows which one
        const __handle* h = __get_handle(fd);
        if (!h) continue;
        const char* dev = h->device >= 0 && h->device < STD_MAX && devoptab_list[h->device] ? devoptab_list[h->device]->name : "?";
        mark("[quit] closing handle %d (%s)\n", fd, dev);
        if (close(fd) == 0) closedFiles++;
    }
    mark("[quit] files written out and closed (%d)\n", closedFiles);
    core_switch::release_guest_memory();  // guest page 0 writable again: the loader reuses this heap for the next program
    mark("%s", "[quit] audio and services closed, guest memory given back; returning to the loader through libnx's exit\n");
    g_quitting = true;
    _exit(0);
}

void run_main_loop() {
    while (appletMainLoop() && !debug_switch::quit_requested()) {
        input::update();
        poll_operation_mode();    // docked / handheld: the window size (present recreates the swapchain)
#ifdef __SWITCH2__
        poll_display_rate();      // (local, Batch 2) VI2's refresh rate and VRR, once a second
#endif
        hostui::run_posted();     // the settings overlay's changes, on this thread as on the desktop hosts
        switch_settings::tick();  // CPU / GPU clock overrides set again when the system changed them
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    input::stop_rumble();
    LOG("[boot] host loop ended at frame %llu", (unsigned long long)std::atomic_ref<uint64_t>(R.frame).load());
    // (local fix) an orderly exit. std::_Exit returned to the homebrew loader inside the same process,
    // with the game's threads still running and the guest memory (svcMapPhysicalMemory on kaiHEN) still
    // mapped, and the loader then failed ("There was a problem"). Now: the shader caches and screenshots
    // are written (render::shutdown, as the desktop hosts do), an auto save being written is finished,
    // the log is written and closed, and the whole process ends as HOME > Close does: every thread, the
    // guest memory and every handle (GPU, audio, files) go with it.
    ::render::shutdown();
    ::ss::finish_auto_save();
    // (local fix, 1b) an application that simply ends its process (svcExitProcess) is shown as crashed
    // ("There was a problem, and the software needed to close"). A normal exit asks the system to close
    // it (ISelfController::Exit, command 0, as libnx's own application exit does) and then waits: the
    // system ends the process itself, and shows nothing. svcExitProcess stays as the fallback.
    // (local, quit to hbmenu) started by a homebrew loader (hbmenu, kaiHEN's ounce-hbloader): Quit returns to it, and
    // it shows hbmenu again (quit_to_loader; returns only if it could not). Started as a title of its own (an NSO,
    // no loader to return to), or with WWHD_QUIT_LOADER=0: the system closes it as below
    if (const char* e = getenv("WWHD_QUIT_LOADER"); !envIsNso() && !(e && *e == '0')) quit_to_loader();
    LOG("[quit] asking the system to close the game (ISelfController::Exit)");
    log_flush();
    fflush(stderr);
    fclose(stderr);
    if (R_SUCCEEDED(serviceDispatch(appletGetServiceSession_SelfController(), 0)))
        for (;;) svcSleepThread(1'000'000'000ll);
    svcExitProcess();
}

}  // namespace

// (local, quit to hbmenu) the render thread ends when the quit asks it to park: at its idle wait for commands
// (gx2_core.cpp render_thread_main) or between frames (swap), holding no deko3d object in use either way
bool quit_park_requested() { return g_quitPark.load(std::memory_order_acquire); }
void quit_render_exit() {
    g_quitParked.store(true, std::memory_order_release);
    svcExitThread();
    for (;;) svcSleepThread(1'000'000'000ll);
}

const DkShader* shader(ShaderId id) { return g_shaderOk[id] ? &g_shaders[id] : nullptr; }

}  // namespace gfxdk

// ---- gfx/switch_renderer.h
namespace gfxdk {  // shaders_dk.cpp
int shader_compile_threads();
void set_shader_compile_threads(int n);
}  // namespace gfxdk
namespace gfxsw {
int shader_compile_threads() { return gfxdk::shader_compile_threads(); }
void set_shader_compile_threads(int n) { gfxdk::set_shader_compile_threads(n); }
PictureGrade picture_grade_now() { return gfxdk::picture_grade(); }
void set_picture_grade(const PictureGrade& g) {
    std::lock_guard<std::mutex> lk(gfxdk::g_gradeMu);
    gfxdk::g_gradeSet = g;
    gfxdk::g_gradeChanged = true;
}
// with the Pro Controller too while the window shows it: the game keeps its GamePad screen (and touch) then
bool gamepad_picture_drawn() { return !input::pro_controller() || gfxdk::g_gamepadView.load(std::memory_order_relaxed); }
bool gamepad_view() { return gfxdk::g_gamepadView.load(std::memory_order_relaxed); }
void set_gamepad_view(bool on) {
    if (gfxdk::g_gamepadView.exchange(on) != on) LOG("[dk] window: %s picture asked for", on ? "GamePad" : "TV");
}
int upscaler() { return gfxdk::upscaler(); }  // (local, item 7 phase 2)
int async_copy_spin_us() { return int(gfxdk::g_copySpinUs.load(std::memory_order_relaxed)); }
void set_async_copy_spin_us(int us) {
    gfxdk::g_copySpinUs = uint32_t(std::clamp(us, 0, 2000));
    LOG("[dk] A/B: async copy spin %d us from frame %llu", async_copy_spin_us(), (unsigned long long)gfxdk::R.frame + 1);
}
void set_upscaler(int mode) { gfxdk::set_upscaler(mode); }
bool night_mode() { return gfxdk::g_nightOn.load(std::memory_order_relaxed); }
void set_night_mode(bool on) {
    if (gfxdk::g_nightOn.exchange(on) != on) LOG("[dk] present: Night mode %s", on ? "on" : "off");
}
int night_strength() { return gfxdk::g_nightStrength.load(std::memory_order_relaxed); }
void set_night_strength(int percent) { gfxdk::g_nightStrength = std::clamp(percent, 10, 100); }
bool gamepad_pip() { return gfxdk::g_gamepadPip.load(std::memory_order_relaxed); }
void set_gamepad_pip(bool on) {
    if (gfxdk::g_gamepadPip.exchange(on) != on) LOG("[dk] window: GamePad picture in the corner %s", on ? "on" : "off");
}
bool gamepad_touch(float x, float y, float& tx, float& ty) {
    const int rx = gfxdk::g_padRect[0], ry = gfxdk::g_padRect[1], rw = gfxdk::g_padRect[2], rh = gfxdk::g_padRect[3];
    x *= float(gfxdk::g_winW), y *= float(gfxdk::g_winH);  // (window pixels)
    if (rw <= 0 || rh <= 0 || x < rx || y < ry || x >= rx + rw || y >= ry + rh) return false;
    tx = (x - rx) / float(rw);
    ty = (y - ry) / float(rh);
    return true;
}
int fps_overlay_mode() { return gfxdk::overlay_mode(); }
void set_fps_overlay_mode(int mode) { gfxdk::g_fpsMode = std::clamp(mode, 0, 2); }
bool skip_ao() { return gfxdk::g_skipAo.load(std::memory_order_relaxed); }
void set_skip_ao(bool on) {
    if (gfxdk::g_skipAo.exchange(on) != on) LOG("[dk] skip ambient occlusion %s (frame %llu)", on ? "on" : "off", (unsigned long long)gfxdk::R.frame);
}
int repeat_draw() { return gfxdk::repeat_draw_live(); }
bool set_repeat_draw(int mode) { return gfxdk::request_repeat_draw(mode); }
float shadow_scale() { return gfxdk::shadow_scale(); }
void set_shadow_scale(float s) { gfxdk::set_shadow_scale(s); }
bool aniso() { return gfxdk::aniso_enabled(); }
void set_aniso(bool on) { gfxdk::set_aniso(on); }
int aniso_level() { return gfxdk::aniso_level(); }
void set_aniso_level(int n) { gfxdk::set_aniso_level(n); }
bool fxaa() { return gfxdk::fxaa_enabled(); }
void set_fxaa(bool on) { gfxdk::set_fxaa(on); }
int sharpen_level() { return gfxdk::sharpen_level(); }
void set_sharpen_level(int level) { gfxdk::set_sharpen_level(level); }
bool fxaa_hud_marks() { return gfxdk::hud_marks_on(); }
void set_fxaa_hud_marks(bool on) { gfxdk::set_hud_marks(on); }
bool bloom() { return gfxdk::bloom_enabled(); }
void set_bloom(bool on) { gfxdk::set_bloom(on); }
bool distance_blur() { return gfxdk::blur_enabled(); }
void set_distance_blur(bool on) { gfxdk::set_blur(on); }
float dynamic_res_scale() { return gfxdk::res_scale_shown(); }  // the internal resolution in use (dynamic or not)
bool draw_opt(int which) {
    using namespace gfxdk;
    switch (which) {
    case kOptFixedSkip: return g_fixedSkip.load(std::memory_order_relaxed);
    case kOptDepthOnly: return g_depthOnly.load(std::memory_order_relaxed);
    case kOptTexSharedCache: return g_texSharedCache.load(std::memory_order_relaxed);
    case kOptVtxLayoutCache: return g_vtxLayoutCache.load(std::memory_order_relaxed);
    case kOptBigSubmits: return g_submitDraws.load(std::memory_order_relaxed) >= kBigSubmitDraws;
    case kOptProfiler: return rprof::enabled();
    case kOptPrefetch: return g_prefetch.load(std::memory_order_relaxed);
    case kOptRegGens: return g_regGens.load(std::memory_order_relaxed);
    case kOptSkipTv: return g_skipTv.load(std::memory_order_relaxed);
    case kOptTargetMemo2: return g_targetMemo2.load(std::memory_order_relaxed);
    case kOptFixedMemo: return g_fixedMemo.load(std::memory_order_relaxed);
    case kOptVtxIdentity: return g_vtxIdentity.load(std::memory_order_relaxed);
    case kOptAsyncCopy: return g_asyncCopy.load(std::memory_order_relaxed);
    default: return false;
    }
}
// (the settings overlay, on the render thread between draws)
void set_draw_opt(int which, bool on) {
    using namespace gfxdk;
    if (which < 0 || which >= kDrawOpts || draw_opt(which) == on) return;
    static const char* const names[kDrawOpts] = {
        "fixed state skip (WWHD_DK_FIXED_SKIP)", "depth-only draws without their pixel shader (WWHD_DK_DEPTH_ONLY)",
        "texture lookups at shared addresses cached (WWHD_DK_TEX_SHARED_CACHE)",
        "vertex layouts kept per vertex shader (WWHD_DK_VTX_LAYOUT_CACHE)",
        "a submit every 1024 draws instead of 256 (WWHD_DK_SUBMIT_DRAWS)", "render-thread profiler (WWHD_PROFILE)",
        "shader data prefetched at each draw (WWHD_DK_PREFETCH)",
        "targets, fixed state and viewport skipped while their registers are unchanged (WWHD_DK_REG_GENS)",
        "the TV picture not drawn while the window shows the GamePad's (WWHD_DK_SKIP_TV)",
        "target memo by state words, same-frame target checks skipped (WWHD_DK_TARGET_MEMO2)",
        "fixed state in three memos (WWHD_DK_FIXED_MEMO)", "vertex states by layout identity (WWHD_DK_VTX_IDENTITY)",
        "vertex copies on the copy thread (WWHD_DK_ASYNC_COPY)"};
    switch (which) {
    case kOptFixedSkip: g_fixedSkip = on; break;
    case kOptDepthOnly: g_depthOnly = on; break;
    case kOptTexSharedCache:
        g_texSharedCache = on;
        R.surfaceEpoch++;  // the draw path's texture lookups again, with the new rule
        break;
    case kOptVtxLayoutCache: g_vtxLayoutCache = on; break;
    case kOptBigSubmits: g_submitDraws = on ? kBigSubmitDraws : kSmallSubmitDraws; break;
    case kOptProfiler: rprof::set_enabled(on); break;
    case kOptPrefetch: g_prefetch = on; break;
    case kOptRegGens: g_regGens = on; break;
    case kOptSkipTv: g_skipTv = on; break;
    case kOptTargetMemo2: g_targetMemo2 = on; break;
    case kOptFixedMemo: g_fixedMemo = on; break;
    case kOptVtxIdentity: g_vtxIdentity = on; break;
    case kOptAsyncCopy: g_asyncCopy = on; break;
    }
    LOG("[dk] A/B: %s %s from frame %llu (menu)", names[which], on ? "ON" : "OFF", (unsigned long long)R.frame + 1);
}
void set_resolution_profile(float scale, bool dynamic) {
    gfxdk::g_profileScale.store(scale, std::memory_order_relaxed);
    gfxdk::g_profileDynamic.store(dynamic, std::memory_order_relaxed);
    gfxdk::g_profileSeq.fetch_add(1, std::memory_order_release);
}
std::string clock_report_now() { return gfxdk::clock_report(); }
void request_capture() { gfxdk::g_captureRequested = true; }
uint64_t request_pictures() {
    gfxdk::g_picturesRequested = true;
    return std::atomic_ref<uint64_t>(gfxdk::R.frame).load() + 1;
}
uint64_t pictures_done_frame() { return gfxdk::capture_done_frame(); }
}  // namespace gfxsw

namespace render {
namespace {
// a GX2 command the renderer cannot handle is skipped (and reported) rather than ending the game, as gfx/gl;
// deko3d's own errors end it through debug_message / check_queue (fatal)
template <class F> void guarded(const char* what, F&& f) {
    try {
        gfxdk::begin_commands();
        f();
    } catch (const std::exception& e) {
        static int reported = 0;
        if (reported++ < 50) LOG("[dk] %s skipped: %s", what, e.what());
    }
}
}  // namespace
const Backend& deko3d_backend() {
    using gfxdk::R;
    static const Backend b = [] {
        Backend b{};
        b.api = Api::Platform;  // registered through renderer_ext.h (register_deko3d below)
        b.init = gfxdk::init;
        b.run_main_loop = gfxdk::run_main_loop;
        b.peek_z = gfxdk::peek_z;  // (this fork, #94) the sun's corona and lens flare
        // GX2 render thread: the draw path (dk_draw.h) and the surfaces (dk_surfaces.h)
        b.draw = [](const uint32_t* regs, uint32_t prim, uint32_t count, uint32_t indexType, uint32_t indexAddr,
                    uint32_t baseVertex, uint32_t instances) {
            guarded("draw", [&] { gfxdk::draw(regs, prim, count, indexType, indexAddr, baseVertex, instances); });
        };
        b.clear_color = [](const uint32_t* regs, uint32_t cb, const float rgba[4]) {
            guarded("color clear", [&] { gfxdk::clear_color(regs, cb, rgba); });
        };
        b.clear_depth_stencil = [](const uint32_t* regs, uint32_t db, float depth, uint32_t stencil, uint32_t flags) {
            guarded("depth clear", [&] { gfxdk::clear_depth_stencil(regs, db, depth, stencil, flags); });
        };
        b.copy_surface = [](uint32_t src, uint32_t srcMip, uint32_t srcSlice, uint32_t dst, uint32_t dstMip,
                            uint32_t dstSlice) {
            guarded("surface copy", [&] { gfxdk::copy_surface(src, srcMip, srcSlice, dst, dstMip, dstSlice); });
        };
        b.copy_to_scan = [](uint32_t cb, uint32_t target) {
            guarded("scan copy", [&] { gfxdk::copy_to_scan(cb, target); });
        };
        b.swap = gfxdk::swap;
        b.set_present_interval = gfxdk::set_present_interval;  // (local, 120 fps) even frame delivery
        b.present_due = gfxdk::present_due;
        b.service_present = gfxdk::service_present;
        b.set_frame_aspect = [](float) {};
        b.target_aspect_factors = [](uint32_t, uint32_t, float& kx, float& ky) {
            kx = ky = 1.0f;
            return false;
        };
        b.frames_completed = [] { return R.completed.load(); };
        b.with_autorelease_pool = [](void (*fn)()) { fn(); };
        b.set_tv_format = [](uint32_t format, bool tv) {
            if (tv) R.tvSrgb = (format & 0x400) != 0;
        };
        b.invalidate = [](uint32_t flags, uint32_t addr, uint32_t size) {
            gfxdk::note_invalidate(flags);  // (P4 index lists)
            guarded("invalidate", [&] { gfxdk::invalidate(flags, addr, size); });
        };
        // GX2Flush / GX2DrawDone: what is recorded goes to the GPU (dk_draw.h submit_commands). The GPU itself is
        // waited for only when it wrote a surface the CPU reads (guest_writeback, dk_surfaces.h)
        b.guest_flush = [] {
            R.counts.flushes++;
            guarded("flush", [] { gfxdk::submit_commands("GX2Flush"); });
        };
        b.wait_idle = [] {
            R.counts.waits++;
            R.streamGen++;  // guest data the game changes after GX2DrawDone is uploaded again
            gfxdk::note_wait_idle();
            guarded("wait", [] {
                gfxdk::guest_writeback();  // the CPU-read surfaces the GPU wrote (rare: then the GPU is waited for)
                gfxdk::submit_commands("GX2DrawDone");
            });
        };
        // save states (gx2_ss_drain, backend_hooks.h draw_done): GX2DrawDone's whole work, and then the GPU itself:
        // the state must not be read or replaced while the GPU still runs commands that read guest data
        b.gpu_idle = [] {
            R.counts.waits++;
            R.streamGen++;
            gfxdk::note_wait_idle();
            guarded("gpu idle", [] {
                gfxdk::guest_writeback();
                gfxdk::submit_commands("save state");
                dkQueueWaitIdle(R.queue);
            });
        };
        // deko3d translates shaders as the OpenGL renderer does (the decompiler's OpenGL mode): register fields
        // its shader key ignores don't count as shader changes (gx2/backend_hooks.h)
        b.shader_key_mask = [](uint32_t reg, uint32_t& mask) {
            if (reg == Latte::REGADDR::SX_ALPHA_REF) {  // a uniform (uf_alphaTestRef)
                mask = 0;
                return true;
            }
            return gx2::vulkan_shader_key_mask(reg, mask);
        };
        b.ss_reset = [] {
            gfxdk::ss_reset_surfaces();
            gfxdk::reset_shader_memoization();
        };
        b.frame_count = [] { return std::atomic_ref<uint64_t>(R.frame).load(); };
        b.request_tv_dump = [](const std::string&, int) {};
        b.request_capture = [] { gfxsw::request_capture(); };
        b.shutdown = [] { gfxdk::save_shader_cache(); };  // the queue belongs to the render thread
        b.res_scale = gfxdk::requested_res_scale;
        b.set_res_scale = gfxdk::set_res_scale;
        b.ao_mode = gfxdk::ao_mode;  // (read-only, as gfx/gl: WWHD_AO_MODE chooses it)
        b.set_ao_mode = [](int) {};
        b.ao_hires = [] { return false; };
        b.set_ao_hires = [](bool) {};
        b.aniso = gfxdk::aniso_enabled;
        b.set_aniso = gfxdk::set_aniso;
        b.fxaa = gfxdk::fxaa_enabled;
        b.set_fxaa = gfxdk::set_fxaa;
        b.hud_mark = [](const uint32_t* regs) { gfxdk::hud_mark(regs); };
        b.scene_filters = gfxdk::scene_filters_on;
        b.feature_available = [](int f) { return f == render::kFeatureAniso || f == render::kFeatureFXAA; };
        return b;
    }();
    return b;
}

// deko3d as upstream's platform backend (renderer_ext.h): main_switch::start() registers it before
// render::choose(); the default renderer, "deko3d" for --renderer= / WWHD_RENDERER_RUNTIME
void register_deko3d() {
    ext::register_backend({"deko3d", "deko3d", &deko3d_backend(), true, gfxdk::select_decompiler});
}
}  // namespace render
