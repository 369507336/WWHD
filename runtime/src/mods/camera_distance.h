// (this fork) Camera distance mod: the normal follow camera (and the right-stick camera on foot) aims 1.0x to 2.0x as
// far from Link. Only the distances the game reads from its camera style table are scaled, for the length of one
// call of the camera function: the game's own easing and its collision check (dCamera_c::bumpCheck, which runs
// after the camera function) work with the longer distance, so the camera still comes in front of walls.
// Z-targeting, talking, first person, aiming, the hookshot, cutscenes and fixed cameras keep their own.
// 1.0x (or the mod off) changes nothing. A distance never grows past the maximum (default 1500): the big-room styles
// (already 1250 to 1500) stay as they are.
// (2026-12-05) Sailing has its own factor (1.0x to 2.5x, default 1.0x: the boat's camera was never scaled) and its own
// maximum (800 to 4000, default 2500): the boat's ride camera (engine 8, BN07 800, BP07 900, BN08/BP08 1000 at +0x30)
// and the boat's free look (MM07, the manual camera while Link is in the ship: 750 / 500 / 1000).
#pragma once

#include <algorithm>
#include <cstdint>

namespace mods {
namespace camera_distance {
constexpr float kMinFactor = 1.0f, kMaxFactor = 2.0f;
constexpr float kMinCap = 800.0f, kMaxCap = 3000.0f, kDefaultCap = 1500.0f;
constexpr float kMaxSailFactor = 2.5f;
// (2026-12-08) Minimum distance: 0 off (the default), else 300 to 1200
constexpr float kMinFloor = 300.0f, kMaxFloor = 1200.0f;
constexpr float kMinSailCap = 800.0f, kMaxSailCap = 4000.0f, kDefaultSailCap = 2500.0f;
enum Engine : uint32_t { kEngineFollow = 1, kEngineRide = 8, kEngineManual = 10 };

inline float clamp_factor(float f) { return f == f ? std::clamp(f, kMinFactor, kMaxFactor) : kMinFactor; }
inline float clamp_cap(float c) { return c == c ? std::clamp(c, kMinCap, kMaxCap) : kDefaultCap; }
inline float clamp_sail_factor(float f) { return f == f ? std::clamp(f, kMinFactor, kMaxSailFactor) : kMinFactor; }
inline float clamp_floor(float d) { return d == d && d > 0.0f ? std::clamp(d, kMinFloor, kMaxFloor) : 0.0f; }
inline float clamp_sail_cap(float c) { return c == c ? std::clamp(c, kMinSailCap, kMaxSailCap) : kDefaultSailCap; }
// one distance of the style table: `v` the game's, `k` the factor, `cap` the maximum. Values that are not
// distances (the table's -100000 / -10000 "unused") stay; a distance already past the cap stays as it is.
inline float scaled(float v, float k, float cap) {
    if (!(v > 0.0f && v < 10000.0f) || k <= 1.0f) return v;
    return std::max(v, std::min(v * k, cap));
}
}  // namespace camera_distance

// Around one followCamera / manualCamera / rideCamera call (true60.cpp, camera.cpp): the style row's distances scaled,
// the exact words put back when it ends. In the ship (the ride camera, and the manual camera's free look) the sailing
// factor and maximum apply, else the main ones.
class CameraDistanceScope {
public:
    CameraDistanceScope(uint32_t style, camera_distance::Engine engine, bool in_ship);
    ~CameraDistanceScope();
    CameraDistanceScope(const CameraDistanceScope&) = delete;
    CameraDistanceScope& operator=(const CameraDistanceScope&) = delete;

private:
    uint32_t addr_[3] = {}, word_[3] = {};
    int n_ = 0;
};

// (2026-12-08) Minimum camera distance: after a followCamera call (true60.cpp), with the mod on and a minimum set,
// the camera is moved out along its own line to the minimum when the engine left it closer. Never past the style's
// own (scaled) running distance, so close-up styles keep theirs; the collision check after the engine (bumpCheck)
// still pulls it in front of walls. `cam` the dCamera_c, `style` the follow call's style.
void camera_distance_floor(uint32_t cam, uint32_t style);

// After a rideCamera call (camera.cpp): logs the camera's actual distance (its direction globe's radius, dCamera_c
// +0x3C) once, ~3 s after each boat style change, to check the scaled value is the one the camera keeps.
void camera_distance_ride_observe(uint32_t style, uint32_t cam);
}  // namespace mods
