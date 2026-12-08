// (this fork) Camera distance mod (camera_distance.h). The camera style table (1004487C, 145 rows of 0x84 bytes:
// a 4-letter name, the engine, then 31 floats) as the game reads it in dCamera_c::followCamera (025028B8) and
// dCamera_c::manualCamera (0250FDC8), both called with the style in r4:
//   follow (engine 1, FN01 to FN43, FP01, FP38, LE01, LW01, FN81, FN82): +0x30 the distance while moving, +0x34 the
//     distance at rest (FN01: 480 / 280);
//   manual (engine 10, the right-stick camera, MM01 to MM23, MM81 to MM83): +0x30, +0x34, +0x38 its distances
//     (MM01: 250 / 150 / 700). The boat's free look (MM07: 750 / 500 / 1000) takes the sailing factor and maximum;
//   ride (engine 8, the boat only: BN07, BP07, BN08, BP08, BW07, BE07, BE08, dCamera_c::rideCamera 0250D4E8): +0x30 its
//     distance (BN07 800, BP07 900, BN08 1000; the follow camera's +0x30 is its upper radius too), sailing factor.
//     rideCamera reads its whole style row at its start (0250D5E4 to 0250D65C).
// The words are scaled before the call and the exact words put back after it, so nothing else ever reads a changed
// table. WWHD_CAMERA_DISTANCE_LOG=1 logs every style change (otherwise the first 20 of a session).
#include "camera_distance.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "guest_addr.h"
#include "mods.h"
#include "runtime.h"

namespace mods {
namespace {
using namespace camera_distance;
constexpr uint32_t kStyleSize = 0x84, kStyleCount = 145, kStyleEngine = 4;
constexpr uint32_t kFollow[2] = {0x30, 0x34};
constexpr uint32_t kManual[3] = {0x30, 0x34, 0x38};
constexpr uint32_t kRide[1] = {0x30};
const uint32_t kStyles = GD(0x1004487C);

void log_style(uint32_t style, uint32_t row, Engine engine, const float* before, const float* after, int n) {
    static uint32_t last = ~0u;
    static int logged = 0;
    static const bool all = std::getenv("WWHD_CAMERA_DISTANCE_LOG") != nullptr;
    if (style == last) return;
    last = style;
    if (!all && logged++ >= 20) return;
    char name[5] = {};
    for (int i = 0; i < 4; i++) {
        const char ch = char(ld8(row + i));
        name[i] = ch >= 32 && ch < 127 ? ch : '?';
    }
    char text[96] = {};
    int at = 0;
    for (int i = 0; i < n && at < int(sizeof text); i++)
        at += std::snprintf(text + at, sizeof text - at, "%s%.0f -> %.0f", i ? ", " : "", before[i], after[i]);
    LOG("[camera-distance] style %u %s (%s): %s", style, name,
        engine == kEngineFollow ? "follow" : engine == kEngineRide ? "ride, sailing" : "manual", n ? text : "unchanged");
}
}  // namespace

CameraDistanceScope::CameraDistanceScope(uint32_t style, Engine engine, bool in_ship) {
    if (!camera_distance_on() || style >= kStyleCount) return;
    const bool sailing = engine == kEngineRide || (engine == kEngineManual && in_ship);
    const float k = sailing ? camera_distance_sail_factor() : camera_distance_factor();
    if (k <= kMinFactor) return;
    const uint32_t row = kStyles + style * kStyleSize;
    if (ld32(row + kStyleEngine) != engine) return;
    const float cap = sailing ? camera_distance_sail_max() : camera_distance_max();
    const uint32_t* offs = engine == kEngineFollow ? kFollow : engine == kEngineRide ? kRide : kManual;
    const int count = engine == kEngineFollow ? 2 : engine == kEngineRide ? 1 : 3;
    float before[3] = {}, after[3] = {};
    int logged = 0;
    for (int i = 0; i < count; i++) {
        const uint32_t a = row + offs[i], w = ld32(a);
        const float v = u32_as_f32(w), s = scaled(v, k, cap);
        if (s == v) continue;
        addr_[n_] = a, word_[n_] = w, n_++;
        st32(a, f32_as_u32(s));
        before[logged] = v, after[logged] = s, logged++;
    }
    log_style(style, row, engine, before, after, logged);
}

// (2026-12-08) Minimum camera distance. The dCamera_c fields as followCamera writes them (build/gen, 025028B8): the
// globe's radius at +0x3C (its angles at +0x40/+0x42), the centre at +0x44 and the eye at +0x50 (centre + globe).
// PLACEHOLDER until the step 0 read-out (debug "camprobe", records/research/minimum_camera_distance.md): that these
// are the fields the next step and the collision check start from. Styles left out by name: none yet (to fill
// from the read-out and "[camera-distance] style" lines in crawl spaces, ladders and tight corridors).
void camera_distance_floor(uint32_t cam, uint32_t style) {
    constexpr uint32_t kRadius = 0x3C, kCentre = 0x44, kEye = 0x50;  // PLACEHOLDER (above)
    static const char* const kLeftOut[] = {""};                         // PLACEHOLDER (above): 4-letter style names
    const float floor = camera_distance_min();
    if (!camera_distance_on() || floor <= 0.0f || style >= kStyleCount) return;
    const uint32_t row = kStyles + style * kStyleSize;
    if (ld32(row + kStyleEngine) != kEngineFollow) return;
    char name[5] = {};
    for (int i = 0; i < 4; i++) name[i] = char(ld8(row + i));
    for (const char* n : kLeftOut)
        if (*n && std::strncmp(n, name, 4) == 0) return;
    // never past the style's own running distance, as the scope scaled it for the call
    const float own = scaled(u32_as_f32(ld32(row + kFollow[0])), camera_distance_factor(), camera_distance_max());
    const float want = std::min(floor, own);
    const float r = u32_as_f32(ld32(cam + kRadius));
    if (!(r > 1.0f && r < want)) return;
    float d[3], len2 = 0;
    for (int i = 0; i < 3; i++) {
        d[i] = u32_as_f32(ld32(cam + kEye + 4 * i)) - u32_as_f32(ld32(cam + kCentre + 4 * i));
        len2 += d[i] * d[i];
    }
    const float len = std::sqrt(len2);
    if (!(len > 1.0f)) return;
    const float k = want / len;
    for (int i = 0; i < 3; i++)
        st32(cam + kEye + 4 * i, f32_as_u32(u32_as_f32(ld32(cam + kCentre + 4 * i)) + d[i] * k));
    st32(cam + kRadius, f32_as_u32(want));
    static int logged = 0;
    if (logged < 20) {
        ++logged;
        LOG("[camera-distance] minimum: style %u %.4s, radius %.0f (eye %.0f away) -> %.0f", style, name, r, len, want);
    }
}

void camera_distance_ride_observe(uint32_t style, uint32_t cam) {
    static uint32_t last = ~0u;
    static int calls = 0;
    if (style != last) last = style, calls = 0;
    if (++calls != 90 || !camera_distance_on() || style >= kStyleCount) return;  // ~3 s at 30 steps a second
    const uint32_t row = kStyles + style * kStyleSize;
    const float table = u32_as_f32(ld32(row + kRide[0]));
    const float k = camera_distance_sail_factor(), aim = scaled(table, k, camera_distance_sail_max());
    LOG("[camera-distance] sailing: style %u, camera distance now %.0f (table %.0f, %.2fx -> %.0f)", style,
        u32_as_f32(ld32(cam + 0x3C)), table, k, aim);
}

CameraDistanceScope::~CameraDistanceScope() {
    while (n_ > 0) {
        n_--;
        st32(addr_[n_], word_[n_]);  // the exact words back
    }
}
}  // namespace mods
