// (this fork, 2026-12-09) Soft chest light: the light when a big chest opens is dimmer, wider and softer, and the
// sparkles carry the moment. On by default 2026-12-09, off from v0.5.0 (AGENTS.md); research
// records/research/soft_chest_light.md (the values and addresses below are from it, each checked in build/gen or
// the game files).
//
// What the game does (daTbox_c, d_a_tbox): OpenInit (024B6494) starts the flash model it_takara_flash (Dalways.bfres:
// an open box of four walls around the chest's mouth, drawn additively in pure yellow), six particle emitters, two
// lights, and darkens the whole scene to 40% (dKy_set_allcol_ratio 02560444). The open timer (+0x78A) counts steps;
// the flash is drawn from step 36, its brightness (the colour anim's alpha curve) 0.47 there and 0.20 held.
// Changed here, and nothing else (lights, the item held up afterwards, the short open of small chests stay):
// - The shaft's brightness: the colour anim's alpha curve (tev_color0's 4th curve: 9 cubic keys, end frame 180) has
//   its 36 key coefficients scaled by 0.45 (every value of the curve x0.45), and faded in over steps 36 to 43 for
//   the big chest. The curve sits in the permanent Dalways resource and is found where effectShapeSet hands it to
//   ext_brkInit (024B4C88); it is checked (FSHU, frames, key count, first key) before any write, and checked again
//   before each later write. The salvage chest (daSbox_c) shares it, so its shaft is softer too.
// - The shaft's shape: execute (024B54F8) sets the flash model's base scale to (1.43, 1, 1) every step; after it,
//   (2.0, 0.8, 1.3): wider, lower, deeper (about 220 x 78 units, 112 tall). Trial (owner, 9 Dec): a "narrow" shape
//   so the close-up's camera is no longer inside the box (the whole picture turned yellow-green in the console
//   captures): (0.9, 0.6, 0.6), about 95 x 36 units, 84 tall; live A/B with debug "softchest 1|2", the narrow
//   shape tunable with "softchest shape X Y Z" (not saved). The shape on at start: soft, unless
//   [dev] WWHD_SOFT_CHEST_SHAPE=narrow.
// - The darkening: the ratio passed at 024B7430 (actionOpenWait) and 024B72A4 (demoProc, every step) keeps half its
//   darkening (0.4 -> 0.7; the game's ramp back to 1.0 stays). The salvage chest's four calls the same (0246A5C8,
//   0246A83C, 0246A870, 0246A8D0).
// - The particles, when OpenInit makes them (the instruction after each dPa_set; r3 the emitter, or 0): the flash
//   bursts PAKAF 0x1F1, NAKAF 0x1F2, PAKAF_SOTO 0x1F6 global alpha 255 -> 150; the upward streaks UEF 0x1F3 alpha 180
//   and 1.5x wider; the sparkles TSUBU 0x1F4 1.4x larger and 3 a step instead of 2; the haze VOLM 0x1F5 1.3x larger
//   (its alpha is the game's: volmProc fades it). Emitter fields: global alpha +0x247 (volmProc writes it), particle
//   scale +0x238/+0x23C and rate +0x38 (the GameCube layout: the alpha and flags sit 0x48 further on in WWHD, so the
//   scale does too; the rate is at the start, unshifted). Each is written only when it holds the expected default
//   (alpha 255, scale 1.0, rate 2.0): anything else is logged and left alone. The sparkles' rate still reads 0
//   when dPa_set returns (console, 9 Dec): it is tried again at the chest's next steps, and if it never reads 2.0
//   the emitter's words holding 2.0 are logged once (to find the field).
// Visual only: no save data, no game state. Live switch: the Mods list, debug "softchest 0|1|2".
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

#include "guest_addr.h"
#include "mods.h"
#include "runtime.h"

extern "C" void f_024B54F8_orig(Cpu*);

namespace {
constexpr float kShaftAlpha = 0.45f;                     // the shaft's brightness factor
constexpr float kShaftScale[3] = {2.0f, 0.8f, 1.3f};     // width, height, depth (the game's 1.4286, 1, 1)
float g_narrow[3] = {0.9f, 0.6f, 0.6f};                  // the trial's narrow shape (debug "softchest shape")
std::atomic<bool> g_narrow_on{[] {
    const char* e = std::getenv("WWHD_SOFT_CHEST_SHAPE");
    return e && std::string(e) == "narrow";
}()};
constexpr float kGameScale[3] = {1.4285714f, 1.0f, 1.0f};
constexpr float kDarkKept = 0.5f;                        // the share of the darkening kept: 0.4 -> 0.7
constexpr int kFadeFrom = 36, kFadeSteps = 8;            // the shaft fades in over steps 36..43

// daTbox_c fields (V, research appendix)
constexpr uint32_t kFlashModel = 0x460, kOpenTimer = 0x78A, kFlashPlaying = 0x78D, kVolm = 0x77C;
constexpr uint32_t kModelScale = 0xBC;
// emitter fields
constexpr uint32_t kRate = 0x38, kScaleX = 0x238, kScaleY = 0x23C, kAlpha = 0x247;

// (v0.5.0) off by default: the console check of 15 Dec still showed bright sheets of light at the camera
std::atomic<bool> g_on{[] {
    const char* e = std::getenv("WWHD_MOD_SOFT_CHEST_LIGHT");
    return e && std::atoi(e) != 0;
}()};

bool object(uint32_t p, uint32_t size) { return (p & 3) == 0 && p >= mem::kMem2Start && p <= mem::kMem2End - size; }
uint32_t rel(uint32_t at) { return at + ld32(at); }  // a bfres offset: relative to where it is stored
float ldf(uint32_t a) { return u32_as_f32(ld32(a)); }
void stf(uint32_t a, float v) { st32(a, f32_as_u32(v)); }
bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int g_logged = 0;
void note(const char* f, ...) __attribute__((format(printf, 1, 2)));
void note(const char* f, ...) {
    if (g_logged >= 60) return;
    ++g_logged;
    char b[200];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    LOG("[softchest] %s", b);
}

// ---- the shaft's alpha curve
constexpr int kKeys = 9, kCoefs = kKeys * 4;
constexpr float kFrames[kKeys] = {0, 4, 32, 33, 43, 114, 167, 179, 180};
std::mutex g_curve_mutex;
uint32_t g_res = 0, g_keys = 0;  // the FSHU and the curve's key coefficients (0: not found)
float g_orig[kCoefs];
float g_applied = 1.0f;          // the factor the keys hold now
uint64_t g_fade_step = 0;        // the last step an opening chest set the factor (other chests leave it then)
std::string g_curve_status = "not seen yet (no big chest made since the start)";

// the alpha curve of the colour anim at fshu, checked against the game file's (records/research/soft_chest_light.md)
uint32_t find_alpha_curve(uint32_t fshu, std::string& why) {
    if (!object(fshu, 0x40) || ld32(fshu) != 0x46534855u) { why = "not an FSHU"; return 0; }  // "FSHU"
    if (int32_t(ld32(fshu + 0x10)) != 180 || ld16(fshu + 0x14) != 1) { why = "frame count or material count differs"; return 0; }
    const uint32_t mat = rel(fshu + 0x2C);
    if (!object(mat, 0x20) || ld16(mat) != 1 || ld16(mat + 2) != 4) { why = "material anim differs"; return 0; }
    const uint32_t curves = rel(mat + 0x18);
    if (!object(curves, 4 * 0x24)) { why = "no curves"; return 0; }
    const uint32_t c = curves + 3 * 0x24;  // tev_color0's 4th curve: alpha
    if (ld16(c) != 0 || ld16(c + 2) != kKeys || ld32(c + 4) != 12 || !near(ldf(c + 0xC), 180.0f)) {
        why = "the alpha curve differs";
        return 0;
    }
    const uint32_t frames = rel(c + 0x1C), keys = rel(c + 0x20);
    if (!object(frames, kKeys * 4) || !object(keys, kCoefs * 4)) { why = "curve data out of range"; return 0; }
    for (int i = 0; i < kKeys; i++)
        if (!near(ldf(frames + 4 * i), kFrames[i])) { why = "the curve's frames differ"; return 0; }
    return keys;
}

// the curve's keys = the game's x k (k 1: the game's own). Called with the mutex held.
void apply_locked(float k) {
    if (!g_keys || near(k, g_applied)) return;
    // still the curve found (the resource is permanent; checked anyway before every write)
    if (ld32(g_res) != 0x46534855u || !near(ldf(g_keys), g_orig[0] * g_applied)) {
        note("the shaft's curve is no longer where it was: left alone");
        g_curve_status = "lost (left alone)";
        g_keys = 0;
        return;
    }
    for (int i = 0; i < kCoefs; i++) stf(g_keys + 4 * i, g_orig[i] * k);
    g_applied = k;
}
void apply(float k) {
    std::lock_guard lock(g_curve_mutex);
    apply_locked(k);
}

// ---- the particles: written only when they hold the expected default
void set_alpha(uint32_t e, uint8_t a, const char* name) {
    const uint8_t now = ld8(e + kAlpha);
    if (now == 255) st8(e + kAlpha, a);
    else note("%s: alpha %u, not 255: left alone", name, now);
}
void set_scale(uint32_t e, float x, float y, const char* name) {
    const float sx = ldf(e + kScaleX), sy = ldf(e + kScaleY);
    if (!near(sx, 1.0f) || !near(sy, 1.0f)) {
        note("%s: particle scale %.3f %.3f, not 1: left alone", name, double(sx), double(sy));
        return;
    }
    stf(e + kScaleX, x);
    stf(e + kScaleY, y);
}
// the sparkles' rate, tried again at the next steps (it reads 0 right after dPa_set)
std::atomic<uint32_t> g_tsubu{0};
int g_tsubu_tries = 0;
bool g_tsubu_scanned = false;
bool tsubu_rate(uint32_t e) {
    const float rate = ldf(e + kRate);
    if (near(rate, 2.0f)) {
        stf(e + kRate, 3.0f);
        note("TSUBU: rate 2 -> 3 (emitter %08X, try %d)", e, g_tsubu_tries);
        return true;
    }
    return false;
}
void tsubu_retry() {
    const uint32_t e = g_tsubu.load(std::memory_order_relaxed);
    if (!e) return;
    if (!object(e, 0x260)) { g_tsubu = 0; return; }
    ++g_tsubu_tries;
    if (tsubu_rate(e)) { g_tsubu = 0; return; }
    if (g_tsubu_tries < 12) return;
    g_tsubu = 0;
    if (g_tsubu_scanned) return;
    g_tsubu_scanned = true;
    std::string at;
    for (uint32_t o = 0; o < 0x260; o += 4)
        if (near(ldf(e + o), 2.0f)) { char b[12]; snprintf(b, sizeof b, " +%03X", o); at += b; }
    note("TSUBU: rate at +0x38 never read 2 (now %.3f); words holding 2.0:%s", double(ldf(e + kRate)),
         at.empty() ? " none" : at.c_str());
}

void particle(Cpu* c, uint32_t id) {
    if (!mods::soft_chest_light()) return;
    const uint32_t e = c->r[3];
    if (!object(e, 0x260)) return;  // no emitter (the particle pool full)
    switch (id) {
    case 0x1F1: set_alpha(e, 150, "PAKAF"); break;
    case 0x1F2: set_alpha(e, 150, "NAKAF"); break;
    case 0x1F6: set_alpha(e, 150, "PAKAF_SOTO"); break;
    case 0x1F3:
        set_alpha(e, 180, "UEF");
        set_scale(e, 1.5f, 1.0f, "UEF");
        break;
    case 0x1F4: {
        set_scale(e, 1.4f, 1.4f, "TSUBU");
        g_tsubu_tries = 0;
        if (!tsubu_rate(e)) g_tsubu = e;  // tried again at the chest's next steps
        break;
    }
    case 0x1F5: set_scale(e, 1.3f, 1.3f, "VOLM"); break;
    }
    note("particle %03X softened (emitter %08X)", id, e);
}

// the darkening: keep kDarkKept of it
void soften_ratio(Cpu* c) {
    if (!mods::soft_chest_light()) return;
    const double r = c->f[1].ps0;
    if (!(r >= 0.0 && r < 1.0)) return;
    const double soft = 1.0 - (1.0 - r) * kDarkKept;
    c->f[1].ps0 = soft;
    c->f[1].ps1 = soft;
}
}  // namespace

namespace mods {
bool soft_chest_light() { return g_on.load(std::memory_order_relaxed); }
void set_soft_chest_light(bool on) {
    g_on.store(on, std::memory_order_relaxed);
    apply(on ? kShaftAlpha : 1.0f);  // the shaft's curve at once (the other parts: at the next step or opening)
}
void set_soft_chest_shape(bool narrow) {
    g_narrow_on.store(narrow, std::memory_order_relaxed);
    LOG("[softchest] shape: %s", narrow ? "narrow" : "soft");
}
void set_soft_chest_narrow(float x, float y, float z) {
    if (!(x > 0.05f && x < 4.0f && y > 0.05f && y < 4.0f && z > 0.05f && z < 4.0f)) return;
    g_narrow[0] = x, g_narrow[1] = y, g_narrow[2] = z;
    LOG("[softchest] narrow shape %.2f %.2f %.2f", double(x), double(y), double(z));
}
std::string soft_chest_light_status() {
    std::lock_guard lock(g_curve_mutex);
    char b[300];
    snprintf(b, sizeof b, "%s, shape %s (soft %.2f %.2f %.2f, narrow %.2f %.2f %.2f); shaft curve: %s (keys x%.2f)",
             soft_chest_light() ? "on" : "off", g_narrow_on.load() ? "narrow" : "soft", double(kShaftScale[0]),
             double(kShaftScale[1]), double(kShaftScale[2]), double(g_narrow[0]), double(g_narrow[1]),
             double(g_narrow[2]), g_curve_status.c_str(), double(g_applied));
    return b;
}
}  // namespace mods

// effectShapeSet, before ext_brkInit: r5 the flash's colour anim (the FSHU, or an object pointing to it)
extern "C" void site_024B4C88(Cpu* c) {
    const uint32_t r5 = c->r[5];
    std::lock_guard lock(g_curve_mutex);
    if (g_keys && g_res == r5) return;  // seen before
    std::string why;
    uint32_t fshu = r5, keys = find_alpha_curve(fshu, why);
    for (uint32_t off = 0; !keys && off < 0x20 && object(r5, 0x20); off += 4) {  // a wrapper: one of its first words
        const uint32_t p = ld32(r5 + off);
        std::string w2;
        if (object(p, 0x40) && ld32(p) == 0x46534855u && (keys = find_alpha_curve(p, w2))) fshu = p;
    }
    if (!keys) {
        char b[120];
        snprintf(b, sizeof b, "not found at %08X (%s): the shaft keeps its brightness", r5, why.c_str());
        g_curve_status = b;
        note("%s", b);
        return;
    }
    // a curve already written by us (a second chest, a loaded state): the factor it holds comes back from key 0
    const float k0 = ldf(keys);
    const float held = near(k0, 1.0f) ? 1.0f : near(k0, kShaftAlpha) ? kShaftAlpha : 0.0f;
    if (held == 0.0f) {
        g_curve_status = "found, but its first key is not the game's: left alone";
        note("shaft curve at %08X: first key %.4f, not the game's 1.0: left alone", keys, double(k0));
        return;
    }
    g_res = fshu;
    g_keys = keys;
    for (int i = 0; i < kCoefs; i++) g_orig[i] = ldf(keys + 4 * i) / held;
    g_applied = held;
    char b[80];
    snprintf(b, sizeof b, "found at %08X", keys);
    g_curve_status = b;
    note("shaft curve %s (FSHU %08X)", b, fshu);
    apply_locked(mods::soft_chest_light() ? kShaftAlpha : 1.0f);
}

// daTbox_c::execute: the shaft's shape and fade-in
extern "C" void hook_024B54F8(Cpu* c) {
    const uint32_t box = c->r[3];
    f_024B54F8_orig(c);
    if (!object(box, 0x790)) return;
    tsubu_retry();
    const bool on = mods::soft_chest_light();
    const bool playing = ld8(box + kFlashPlaying) != 0;
    const uint64_t now = mods::step();
    float k = on ? kShaftAlpha : 1.0f;
    if (!playing) {
        // a closed or opened chest: the plain factor, unless a chest in the room is opening now
        if (now > g_fade_step + 1) apply(k);
        return;
    }
    g_fade_step = now;
    if (on) {
        const int t = int16_t(ld16(box + kOpenTimer));
        if (t >= kFadeFrom && t < kFadeFrom + kFadeSteps) k = kShaftAlpha * float(t - kFadeFrom + 1) / float(kFadeSteps);
        const uint32_t model = ld32(box + kFlashModel);
        if (object(model, 0xD0) && near(ldf(model + kModelScale), kGameScale[0]) &&
            near(ldf(model + kModelScale + 4), kGameScale[1]) && near(ldf(model + kModelScale + 8), kGameScale[2]))
        {
            const float* shape = g_narrow_on.load(std::memory_order_relaxed) ? g_narrow : kShaftScale;
            for (int i = 0; i < 3; i++) stf(model + kModelScale + 4 * i, shape[i]);
        }
        if (t == kFadeFrom) note("opening: chest %08X, step %d", box, t);
    }
    apply(k);
}

// the darkening: the big chest (actionOpenWait, demoProc) and the salvage chest
extern "C" void site_024B7430(Cpu* c) { soften_ratio(c); }
extern "C" void site_024B72A4(Cpu* c) { soften_ratio(c); }
extern "C" void site_0246A5C8(Cpu* c) { soften_ratio(c); }
extern "C" void site_0246A83C(Cpu* c) { soften_ratio(c); }
extern "C" void site_0246A870(Cpu* c) { soften_ratio(c); }
extern "C" void site_0246A8D0(Cpu* c) { soften_ratio(c); }

// OpenInit's particles: the instruction after each dPa_set (r3 the emitter)
extern "C" void site_024B6520(Cpu* c) { particle(c, 0x1F1); }
extern "C" void site_024B6558(Cpu* c) { particle(c, 0x1F2); }
extern "C" void site_024B6590(Cpu* c) { particle(c, 0x1F3); }
extern "C" void site_024B65C8(Cpu* c) { particle(c, 0x1F4); }
extern "C" void site_024B6600(Cpu* c) { particle(c, 0x1F6); }
extern "C" void site_024B6638(Cpu* c) { particle(c, 0x1F5); }
