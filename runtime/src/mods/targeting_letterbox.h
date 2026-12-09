#pragma once
#include <cstdint>

namespace mods::targeting_letterbox {
struct Context {
    uint32_t size, mode;
    bool event, scripted, minigame, target, normal_write;
    bool attention = false;  // (local) the attention system is targeting (L held: lock state 1 or 2)
    bool aim = false;        // (local) defaultTriming's aim bars: camera mode 10 or 11 with an aim status (kAimStatus)
    bool launch = false;     // (local) defaultTriming's size-2 bars: camera mode 10 or 11 with kLaunchStatus
    bool launch_latched = false;  // (local) this camera's size 2 is still the one a launch set (see suppress_launch)
    bool item_scene = false;      // (local) Link's item scene runs this camera (item_scene below)
};
// (local, 2026-12-04) Link's item scenes: showing an item that does nothing here (X with a Chu jelly: procNotUse,
// player status1 0x800), opening (0x4000), drinking (0x2000) or catching (0x1000) with a bottle, setting or throwing
// bait, throwing a bottle, writing the Tingle Bottle letter. Each calls dCamera_c::StartEventCamera (0253E70C: caller's
// id at camera +0x410, type at +0x414, flag 0x20000000 at +0x510, the "scripted" of the logs) with event type 0x12 and
// only a "Type" parameter, so eventCamera keeps its default trim 2 ("CINESCO", 024FF33C; a "Trim" parameter would give
// STAN 0, VIST 1, DEMO 3, NONE 4, KEEP) and CalcTrimSize grows the size-2 bars while no event runs (024FF914).
// Real cutscenes play the event manager's camera instead (flag clear, play +0x52E4), and the other StartEventCamera
// users have other types (death 9, ship warp 0x0E, the thrown bottle's camera 6): they keep their bars.
// (local, 2026-12-10) The Wind Waker: raising the baton and conducting (procTact's start, 023E984C: status1 0x1) calls
// StartEventCamera with type 0x0C and no parameter at all, the same default trim 2, and the bars grew in the same way
// (Tyson's play report, 9 Dec). It is Link's item scene too. What a song then does (wind change, the Ballad of Gales
// warp, the Command Melody, the sages' songs) runs as an event (event 1 or the event manager's camera): bars kept.
constexpr uint32_t kActorEventCamera = 0x20000000;
constexpr uint32_t kItemSceneCameraType = 0x12;
constexpr uint32_t kBatonCameraType = 0x0C;
constexpr bool item_scene(uint32_t camera_flags, uint32_t camera_type, uint32_t requester, uint32_t link_id) {
    return (camera_flags & kActorEventCamera) != 0 &&
           (camera_type == kItemSceneCameraType || camera_type == kBatonCameraType) && link_id != 0 &&
           requester == link_id;
}
// (local, 2026-12-04) the item scenes' size-2 bars, under the same switch; events keep theirs (the event check is the
// game's own there too: CalcTrimSize shrinks size 2 while an event runs).
constexpr bool suppress_item_scene(bool enabled, const Context& c) {
    return !enabled && c.size == 2 && c.item_scene && !c.event;
}
// (local, 2026-12-01) defaultTriming (024FBF9C) sets the Vista trim itself in camera modes 10 and 11 when the player's
// status 0 (play + 0x5CD8) has one of these aims: bow 0x1000, hookshot 0x4000, grappling hook 0x20000, boomerang
// 0x80000 (024FC048-024FC068, mask 0xA5000; status 0x40000 there gives trim size 2, not Vista, and is left alone).
// The grappling hook's aim showed the bars (2026-11-30 report). Not the targeting write: the bars are removed under
// the same switch, with the same exceptions (events, scripted trims, minigames).
constexpr uint32_t kAimStatus = 0xA5000;
constexpr bool aim_bars(uint32_t mode, uint32_t status0) { return (mode == 10 || mode == 11) && (status0 & kAimStatus) != 0; }
// (local, 2026-12-01) In the same modes, status 0 bit 0x40000 (checked first) gives trim size 2: CalcTrimSize's other
// bar height (camera +0x7A8, 024FF914-024FF944). The grappling hook's launch showed these bars (2026-12-01 test: the
// aim bars were gone, the launch bars stayed). Removed under the same switch and exceptions.
constexpr uint32_t kLaunchStatus = 0x40000;
constexpr bool launch_bars(uint32_t mode, uint32_t status0) { return (mode == 10 || mode == 11) && (status0 & kLaunchStatus) != 0; }
constexpr bool suppress(bool enabled, const Context& c) {
    return !enabled && c.size == 1 && c.mode == 2 && !c.event && !c.scripted && !c.minigame &&
           c.target && c.normal_write;
}
// (local) Letterbox off for any targeting, not only a locked-on target: camera mode 1 (L held, nothing or someone
// non-hostile in front) and mode 2 (lock-on), whenever the trim came from normal play's own targeting write
// (normal_write: that write's provenance, kept until another write replaces it). Cutscenes, scripted and forced trims,
// minigames and events keep their bars.
// The camera mode is not checked here: moving the camera with the right stick while targeting switches it to another
// mode (7 or above in the 2026-11-25 test) with the targeting trim still in place, and the bars came back there. The
// provenance (normal_write) is what ties the trim to targeting: it starts at the targeting write (modes 1 and 2) and
// ends when the trim stops being Vista or an explicit or event trim replaces it (targeting_letterbox.cpp). Or the
// attention system is targeting right now: locking on while the right stick moves the camera (mode 12) sets the trim
// without the targeting write (2026-11-25 test), and the bars came back there.
// Camera mode 12 is the right-stick camera while targeting: L held with nothing targeted while it moves sets the Vista
// trim with neither the targeting write nor a lock (lock state 0), and the bars came back there too (2026-11-25).
// (local) In a minigame the bars go only while the attention system is targeting (L held): Orca's sword training
// kept them (2026-11-25 report). A minigame's own trims without L held keep their bars.
constexpr bool targeting_bars(const Context& c) {
    return !c.event && !c.scripted && (!c.minigame || c.attention) && (c.normal_write || c.attention || c.mode == 12 || c.aim);
}
// (local) the size-2 launch bars: defaultTriming's own, outside events, scripted trims and minigames.
// (local, 2026-12-02) In modes 10 and 11 defaultTriming keeps the trim size it had when status 0 holds neither the launch
// bit nor an aim (024FC06C): after a launch the size 2 stays while the camera stays in mode 10, so hanging or swinging on
// the grapple (status0 0x00800000, Dragon Roost boss room M_DragB, 2026-12-01 19:59) kept the bars. launch_latched: the
// size 2 a removed launch set, still in place (targeting_letterbox.cpp: until the size or the mode changes, or an
// explicit or event trim replaces it).
constexpr bool suppress_launch(bool enabled, const Context& c) {
    return !enabled && c.size == 2 && (c.launch || c.launch_latched) && !c.event && !c.scripted && !c.minigame;
}
constexpr bool suppress_any_target(bool enabled, const Context& c) {
    return !enabled && c.size == 1 && targeting_bars(c);
}
}
