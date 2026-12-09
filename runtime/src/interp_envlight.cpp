// (this fork) Per-model environment light on in-between passes (main-thread profile option B, 2 Dec 2026;
// build\envlight\report.md). Off by default.
//
// dScnKy_env_light_c::settingTevStruct (025626A4) is called from the draws, once per light set (an actor's tevstr
// at +0x110, or a model's own). From the frame's colour blend in g_env_light (10475A68: time of day, weather, the
// room's palette), the position it is given, the point lights near it (plightcol_plus 025615B8: torches and
// candles, with a cM_rndF flicker), the effect lights (eflightcol_plus 02561BA4) and its own easing values, it
// writes the light set (dKy_tevstr_c, 0x1C8 bytes) and a few per-call bytes of g_env_light (+0xB67, +0xB6B,
// +0xF48..+0xF57; for the player, type 9, also +0xB2C..+0xB37 and +0x1090..+0x1091). Between a step's logic pass
// and its in-between passes none of its inputs moves: actors and lights move only in logic, the flicker's random
// numbers are the logic pass's again (interp_fx.cpp), and each tevstr is put back after an in-between pass
// (interp.cpp tevstr_put_back). An in-between pass works the same light set out again, plus one step of easing
// that is thrown away afterwards.
// WWHD_INTERP_ENVLIGHT ([dev]): 1 = in-between passes take the light set the step's logic pass made (the tevstr
// bytes and the per-call g_env_light bytes), as the 30 fps game shows one light set per step; 2 = check mode: the
// full call always runs and its result is compared with the cached one and with a blend of the last two steps'
// ("[envlight] check" lines); 0 = as before. Unset: 1 on the Switch (since 2026-12-06), 0 elsewhere. Set to any
// value (or switched by the debug command "envlight [0|1|2]", which takes effect at the next logic pass), the
// "[envlight]" line with every pass's settingTevStruct time is logged every 5 s. Off and never switched: the call
// alone, as before.
// setLightTevColorType (02562F5C), which follows it in the draws, always runs: it writes the model DATA's
// material colours (shared by every model of that kind, so each draw writes its own) and the light's view-space
// position from j3dSys's view (104B45F8), which moves on in-between passes.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "guest_addr.h"
#include "runtime.h"
#include "true60.h"

namespace mods { std::string current_stage(); }  // (mods.h)

namespace interp {
bool enabled();
bool hold_pass();
float pass_t();
uint64_t logic_steps();
}

namespace envlight {
namespace {
constexpr uint32_t kTevBytes = 0x1C8;
// g_env_light's bytes a settingTevStruct call writes (025626A4 at 02562720 / 02562730 / 02562738, its +0x3E4..+0x3F2
// stores from +0xB64 and 025628A8; colget_player 0256146C; plightcol_plus 025615B8 +0xF48..+0xF54)
struct Range { uint16_t off, len; bool player; };
constexpr Range kEnvWrites[] = {{0xB67, 1, false}, {0xB6B, 1, false}, {0xF48, 16, false}, {0xB2C, 12, true}, {0x1090, 2, true}};
constexpr uint32_t kEnvBytes = 1 + 1 + 16 + 12 + 2;
uint32_t env_addr() { return GD(0x10475A68); }                       // g_env_light (dKy_getEnvlight 02555D0C)
uint32_t env_size() { return GD(0x104773B4) - GD(0x10475A68); }      // up to its guard word

struct Out {  // one settingTevStruct call of the step's logic pass
    uint32_t tev, pos, lr;
    int32_t type;
    uint32_t p[3];  // the position's words (no position: 0)
    uint8_t bytes[kTevBytes];
    uint8_t env[kEnvBytes];
    bool steady;  // the same result as the step before's (only then reused: a light set that changes from step
                  // to step, fading or easing, gets the full call on every pass, as before)
};

#ifdef __SWITCH__
constexpr int kDefaultMode = 1;  // (2026-12-06) on by default on the Switch; 0 under [dev] turns it off
#else
constexpr int kDefaultMode = 0;
#endif
int initial_mode() {
    const char* e = getenv("WWHD_INTERP_ENVLIGHT");
    return e && *e ? std::clamp(atoi(e), 0, 2) : kDefaultMode;
}
int g_mode = initial_mode();
bool g_counting = g_mode != 0 || getenv("WWHD_INTERP_ENVLIGHT") != nullptr;  // (the path below runs)
bool g_report = getenv("WWHD_INTERP_ENVLIGHT") != nullptr;  // the "[envlight]" line (set, or the debug command)
std::atomic<int> g_request{-1};  // the debug command's mode, taken at the next logic pass
bool g_logic = true;             // the running pass is a logic pass
std::vector<Out> g_cur, g_prev;  // this step's logic-pass calls, the step before's
// Fixed open-addressing tables, reused from pass to pass (emptied by a new generation, no allocation):
// (tevstr, its call number) -> index into g_cur / g_prev, and tevstr -> its calls so far this pass
struct Table {
    struct Slot { uint64_t key; uint32_t val, gen; };
    static constexpr uint32_t kSlots = 16384;  // (a power of two; at most 8192 calls are recorded a step)
    std::vector<Slot> slots = std::vector<Slot>(kSlots, Slot{0, 0, 0});
    uint32_t gen = 1;
    void clear() { gen++; }
    static uint32_t hash(uint64_t k) { k *= 0x9E3779B97F4A7C15ull; return uint32_t(k >> 40) & (kSlots - 1); }
    uint32_t* ref(uint64_t k) {  // the value for k, made 0 if new (nullptr: full)
        for (uint32_t i = hash(k), n = 0; n < kSlots; i = (i + 1) & (kSlots - 1), n++) {
            Slot& x = slots[i];
            if (x.gen != gen) { x = {k, 0, gen}; return &x.val; }
            if (x.key == k) return &x.val;
        }
        return nullptr;
    }
    const uint32_t* find(uint64_t k) const {
        for (uint32_t i = hash(k), n = 0; n < kSlots; i = (i + 1) & (kSlots - 1), n++) {
            const Slot& x = slots[i];
            if (x.gen != gen) return nullptr;
            if (x.key == k) return &x.val;
        }
        return nullptr;
    }
};
Table g_curAt, g_prevAt, g_nth;
uint16_t next_nth(uint32_t tev) {
    uint32_t* v = g_nth.ref(tev);
    return v ? uint16_t((*v)++) : 0xFFFF;
}

inline uint64_t key(uint32_t tev, uint16_t nth) { return (uint64_t)tev << 16 | nth; }
inline bool guest(uint32_t a) { return a >= 0x10000000 && a < 0x50000000; }
inline uint64_t now_ns() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void env_save(uint8_t* to, bool player) {
    uint32_t k = 0;
    for (const Range& r : kEnvWrites) {
        if (!r.player || player) memcpy(to + k, ppc_ptr(env_addr() + r.off), r.len);
        k += r.len;
    }
}
void env_load(const uint8_t* from, bool player) {
    uint32_t k = 0;
    for (const Range& r : kEnvWrites) {
        if (!r.player || player) memcpy(ppc_ptr(env_addr() + r.off), from + k, r.len);
        k += r.len;
    }
}
bool replayed(uint32_t off, bool player) {
    for (const Range& r : kEnvWrites)
        if ((!r.player || player) && off >= r.off && off < uint32_t(r.off + r.len)) return true;
    return false;
}

// ---- check mode: differences between two light sets (big-endian guest bytes)
int s16(const uint8_t* b, int o) { return (int16_t)(b[o] << 8 | b[o + 1]); }
float f32(const uint8_t* b, int o) {
    const uint32_t w = (uint32_t)b[o] << 24 | (uint32_t)b[o + 1] << 16 | (uint32_t)b[o + 2] << 8 | b[o + 3];
    float f;
    memcpy(&f, &w, 4);
    return f;
}
void put_s16(uint8_t* b, int o, int v) { b[o] = uint8_t(v >> 8); b[o + 1] = uint8_t(v); }
void put_f32(uint8_t* b, int o, float f) {
    uint32_t w;
    memcpy(&w, &f, 4);
    b[o] = uint8_t(w >> 24); b[o + 1] = uint8_t(w >> 16); b[o + 2] = uint8_t(w >> 8); b[o + 3] = uint8_t(w);
}
// worked out again by setLightTevColorType on every pass: view-space light (+0x00, +0xC0), +0xD8..+0xE3, +0x15C..
// +0x16F
bool redone(int o) { return o < 0x0C || (o >= 0xC0 && o < 0xCC) || (o >= 0xD8 && o < 0xE4) || (o >= 0x15C && o < 0x170); }
// measured separately: light position +0x84, C0 +0x90, K0 +0x98, fog colour +0xA0, fog start / end +0xA8 / +0xAC
bool measured(int o) { return (o >= 0x84 && o < 0x9C) || (o >= 0xA0 && o < 0xB0); }
constexpr int kS16Colours[] = {0x90, 0x92, 0x94, 0x96, 0xA0, 0xA2, 0xA4, 0xA6};
struct Diff { int colour = 0; float light = 0, fog = 0; int other = 0, firstOther = -1; };
Diff diff(const uint8_t* a, const uint8_t* b) {
    Diff d;
    for (int o : kS16Colours) d.colour = std::max(d.colour, std::abs(s16(a, o) - s16(b, o)));
    for (int o = 0x98; o < 0x9C; o++) d.colour = std::max(d.colour, std::abs(int(a[o]) - int(b[o])));
    const float dx = f32(a, 0x84) - f32(b, 0x84), dy = f32(a, 0x88) - f32(b, 0x88), dz = f32(a, 0x8C) - f32(b, 0x8C);
    d.light = std::sqrt(dx * dx + dy * dy + dz * dz);
    d.fog = std::max(std::fabs(f32(a, 0xA8) - f32(b, 0xA8)), std::fabs(f32(a, 0xAC) - f32(b, 0xAC)));
    for (int o = 0; o < int(kTevBytes); o++)
        if (a[o] != b[o] && !redone(o) && !measured(o)) {
            if (d.firstOther < 0) d.firstOther = o;
            d.other++;
        }
    return d;
}
// the blend variant: colours, light position and fog lerped from the step before's to this step's at the pass's
// fraction, the rest this step's; this step's alone when the step before's is missing, its room (+0xB9), palettes
// (+0xB4, +0xB5) or light mode (+0xBB) differ, or the light moved more than 400 units (the matrices' jump rule)
void blend(uint8_t* out, const uint8_t* prev, const uint8_t* cur, float t) {
    memcpy(out, cur, kTevBytes);
    if (!prev || prev[0xB9] != cur[0xB9] || prev[0xB4] != cur[0xB4] || prev[0xB5] != cur[0xB5] || prev[0xBB] != cur[0xBB]) return;
    if (diff(prev, cur).light > 400.f) return;
    for (int o : kS16Colours) put_s16(out, o, (int)std::lrintf(s16(prev, o) + (s16(cur, o) - s16(prev, o)) * t));
    for (int o = 0x98; o < 0x9C; o++) out[o] = (uint8_t)std::lrintf(prev[o] + (int(cur[o]) - int(prev[o])) * t);
    for (int o : {0x84, 0x88, 0x8C, 0xA8, 0xAC}) put_f32(out, o, f32(prev, o) + (f32(cur, o) - f32(prev, o)) * t);
}

struct Hist {
    uint64_t b[5] = {};
    void add(int v) { b[v == 0 ? 0 : v <= 1 ? 1 : v <= 4 ? 2 : v <= 16 ? 3 : 4]++; }
};
struct Check {
    uint64_t compared = 0, differ = 0, other = 0;
    int firstOther = -1;
    Hist colour;
    float light = 0, fog = 0;
    int worst = -1;
    uint32_t worstTev = 0, worstLr = 0;
    int32_t worstType = 0;
    uint64_t worstStep = 0;
    void add(const Diff& d, uint32_t tev, int32_t type, uint32_t lr) {
        compared++;
        differ += d.colour || d.light > 0 || d.fog > 0 || d.other;
        colour.add(d.colour);
        if (d.other) { other++; if (firstOther < 0) firstOther = d.firstOther; }
        light = std::max(light, d.light);
        fog = std::max(fog, d.fog);
        if (d.colour > worst) { worst = d.colour; worstTev = tev; worstType = type; worstLr = lr; worstStep = interp::logic_steps(); }
    }
};
struct Stats {
    uint64_t passes[2] = {}, calls[2] = {}, ns[2] = {};  // [0] logic passes, [1] in-between passes
    uint64_t reused = 0, missNone = 0, missCall = 0, missMoved = 0, missChanging = 0;
    Check cache, blended, step;
    uint64_t envOther = 0;
    int envOtherAt[4] = {-1, -1, -1, -1};
} g_s;

// the call's cached logic-pass result for an in-between pass (nullptr: run the call)
const Out* find(uint32_t tev, uint32_t pos, int32_t type, uint16_t* nth) {
    *nth = next_nth(tev);
    const uint32_t* at = g_curAt.find(key(tev, *nth));
    if (!at) { g_s.missNone++; return nullptr; }
    const Out& o = g_cur[*at];
    if (o.type != type || o.pos != pos) { g_s.missCall++; return nullptr; }
    if (guest(pos) && (ld32(pos) != o.p[0] || ld32(pos + 4) != o.p[1] || ld32(pos + 8) != o.p[2])) { g_s.missMoved++; return nullptr; }
    if (!o.steady) { g_s.missChanging++; return nullptr; }
    return &o;
}
// two results the same, except the bytes setLightTevColorType works out again on every pass
bool same(const Out& a, const Out& b) {
    // (the spans outside redone(): +0x0C..+0xBF, +0xCC..+0xD7, +0xE4..+0x15B, +0x170..+0x1C7)
    return a.type == b.type && a.pos == b.pos && memcmp(a.env, b.env, kEnvBytes) == 0 &&
           memcmp(a.bytes + 0x0C, b.bytes + 0x0C, 0xC0 - 0x0C) == 0 && memcmp(a.bytes + 0xCC, b.bytes + 0xCC, 0xD8 - 0xCC) == 0 &&
           memcmp(a.bytes + 0xE4, b.bytes + 0xE4, 0x15C - 0xE4) == 0 && memcmp(a.bytes + 0x170, b.bytes + 0x170, kTevBytes - 0x170) == 0;
}
void record(uint32_t tev, uint32_t pos, int32_t type, uint32_t lr) {
    if (g_cur.size() >= 8192) return;
    const uint16_t nth = next_nth(tev);
    uint32_t* slot = g_curAt.ref(key(tev, nth));
    if (!slot) return;
    Out& o = g_cur.emplace_back();
    o.tev = tev; o.pos = pos; o.type = type; o.lr = lr;
    for (int i = 0; i < 3; i++) o.p[i] = guest(pos) ? ld32(pos + 4 * i) : 0;
    memcpy(o.bytes, ppc_ptr(tev), kTevBytes);
    env_save(o.env, type == 9);
    *slot = uint32_t(g_cur.size() - 1);
    const uint32_t* p = g_prevAt.find(key(tev, nth));
    const Out* prev = p ? &g_prev[*p] : nullptr;
    o.steady = prev && same(*prev, o);
    if (g_mode == 2 && prev && prev->type == type) g_s.step.add(diff(prev->bytes, o.bytes), tev, type, lr);
}
void check(Cpu* c, void (*orig)(Cpu*), const Out& o, uint16_t nth, uint32_t tev, int32_t type, uint32_t lr) {
    static std::vector<uint8_t> before;
    const uint8_t* env = (const uint8_t*)ppc_ptr(env_addr());
    before.assign(env, env + env_size());
    orig(c);
    const uint8_t* full = (const uint8_t*)ppc_ptr(tev);
    g_s.cache.add(diff(o.bytes, full), tev, type, lr);
    const uint32_t* p = g_prevAt.find(key(tev, nth));
    const Out* prev = p && g_prev[*p].type == type ? &g_prev[*p] : nullptr;
    uint8_t b[kTevBytes];
    blend(b, prev ? prev->bytes : nullptr, o.bytes, interp::pass_t());
    g_s.blended.add(diff(b, full), tev, type, lr);
    bool other = false;
    for (uint32_t i = 0; i < env_size(); i++)
        if (env[i] != before[i] && !replayed(i, type == 9)) {
            other = true;
            for (int& k : g_s.envOtherAt)
                if (k < 0 || k == int(i)) { k = int(i); break; }
        }
    g_s.envOther += other;
}

std::string check_line(const char* what, const Check& k, double between) {
    char b[512];
    snprintf(b, sizeof b, "[envlight] check %s: %llu compared, %llu differ (%.2f a pass); colour 0/1/2-4/5-16/>16: "
             "%llu/%llu/%llu/%llu/%llu, worst %d (tevstr %08X type %d, draw %08X, step %llu); light position %.2f; "
             "fog %.2f; other bytes %llu (first +0x%X)", what, (unsigned long long)k.compared, (unsigned long long)k.differ,
             between ? k.differ / between : 0.0, (unsigned long long)k.colour.b[0], (unsigned long long)k.colour.b[1],
             (unsigned long long)k.colour.b[2], (unsigned long long)k.colour.b[3], (unsigned long long)k.colour.b[4],
             k.worst, k.worstTev, (int)k.worstType, k.worstLr, (unsigned long long)k.worstStep, k.light, k.fog,
             (unsigned long long)k.other, k.firstOther < 0 ? 0 : k.firstOther);
    return b;
}
void report() {
    if (!g_report) return;  // (its counts start again when the debug command switches the mode)
    static uint64_t last = 0;
    const uint64_t t = now_ns();
    if (!last) last = t;
    if (t - last < 5'000'000'000ull) return;
    last = t;
    auto per = [](uint64_t n, uint64_t passes) { return passes ? double(n) / double(passes) : 0.0; };
    const double between = double(g_s.passes[1]);
    // (9 Dec) the stage, and a plain warning when nothing was worked out: a check run where no actor is drawn (the
    // title screen, the file select, a load, or a test state still waiting for a game in progress) counts 0 calls
    const std::string stage = mods::current_stage();
    LOG("[envlight] stage %s%s", stage.empty() ? "-" : stage.c_str(),
        g_s.calls[0] + g_s.calls[1] ? "" : ": no light sets worked out in these 5 s (no actors drawn: title, file select or a load?)");
    LOG("[envlight] mode %d: logic passes %llu, %.0f calls and %.3f ms a pass; in-between passes %llu, %.0f calls and "
        "%.3f ms a pass, %.0f reused; misses a pass: no logic-pass call %.1f, other type or position %.1f, position moved %.1f, changed since the step before %.1f",
        g_mode, (unsigned long long)g_s.passes[0], per(g_s.calls[0], g_s.passes[0]), per(g_s.ns[0], g_s.passes[0]) / 1e6,
        (unsigned long long)g_s.passes[1], per(g_s.calls[1], g_s.passes[1]), per(g_s.ns[1], g_s.passes[1]) / 1e6,
        per(g_s.reused, g_s.passes[1]), per(g_s.missNone, g_s.passes[1]), per(g_s.missCall, g_s.passes[1]),
        per(g_s.missMoved, g_s.passes[1]), per(g_s.missChanging, g_s.passes[1]));
    if (g_mode == 2) {
        LOG("%s", check_line("cached vs full", g_s.cache, between).c_str());
        LOG("%s", check_line("blended vs full", g_s.blended, between).c_str());
        LOG("%s", check_line("step to step", g_s.step, double(g_s.passes[0])).c_str());
        LOG("[envlight] check g_env_light written outside the replayed bytes: %llu calls (first offsets +0x%X +0x%X +0x%X +0x%X)",
            (unsigned long long)g_s.envOther, std::max(0, g_s.envOtherAt[0]), std::max(0, g_s.envOtherAt[1]),
            std::max(0, g_s.envOtherAt[2]), std::max(0, g_s.envOtherAt[3]));
    }
    g_s = Stats{};
}
}  // namespace

// hook_025626A4 (true60_test.cpp), after interp_tevstr_keep: the call, or its cached result
void setting(Cpu* c, void (*orig)(Cpu*)) {
    if (!g_counting) { orig(c); return; }  // (unset and never switched: as before)
    const uint32_t tev = c->r[6], pos = c->r[5], lr = c->lr;
    const int32_t type = (int32_t)c->r[4];
    const bool on = g_mode != 0 && interp::enabled() && !true60::enabled() && guest(tev);
    const bool between = !g_logic;  // (an edge draw on a logic pass counts as the logic pass's, not recorded)
    const uint64_t t0 = now_ns();
    if (on && between) {
        uint16_t nth = 0;
        const Out* o = find(tev, pos, type, &nth);
        if (o && g_mode == 1) {
            memcpy(ppc_ptr(tev), o->bytes, kTevBytes);
            env_load(o->env, type == 9);
            g_s.reused++;
        } else if (o) {
            check(c, orig, *o, nth, tev, type, lr);
        } else {
            orig(c);
        }
    } else {
        orig(c);
        if (on && !interp::hold_pass()) record(tev, pos, type, lr);
    }
    g_s.ns[between] += now_ns() - t0;
    g_s.calls[between]++;
}
// interp.cpp, at every pass start once it is known whether a logic pass follows
void pass_start(bool logic) {
    const int r = g_request.exchange(-1);
    if (!g_counting && r < 0) return;
    if (logic && r >= 0) {
        g_mode = r;
        g_counting = g_report = true;
        g_s = Stats{};
        g_cur.clear(); g_curAt.clear(); g_prev.clear(); g_prevAt.clear();
        LOG("[envlight] mode %d from step %llu", r, (unsigned long long)interp::logic_steps() + 1);
    } else if (r >= 0) {
        g_request.store(r);  // (taken at the next logic pass)
    }
    if (logic) {
        std::swap(g_prev, g_cur);
        std::swap(g_prevAt, g_curAt);
        g_cur.clear();
        g_curAt.clear();
        if (g_cur.capacity() < 1024) g_cur.reserve(1024);
    }
    g_logic = logic;
    g_nth.clear();
    g_s.passes[logic ? 0 : 1]++;
    report();
}
void request(int mode) { g_request.store(std::clamp(mode, 0, 2)); }
std::string describe() {
    const int r = g_request.load();
    return "envlight " + std::to_string(g_mode) + (r >= 0 ? " (" + std::to_string(r) + " from the next logic pass)" : "") +
           " (0 off, 1 in-between passes reuse the logic pass's light sets, 2 check)";
}
}  // namespace envlight
