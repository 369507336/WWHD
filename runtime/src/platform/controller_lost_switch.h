// (this fork, 2026-12-03) No controller connected: the game pauses at its frame boundary, the sound goes silent and
// the system's controller screen opens (the controller applet, as hidLaShowControllerSupport); the game runs again
// when a controller is back, and the buttons used to close the screen do not reach it. If the screen does not open,
// the game simply runs on (and the screen is not tried again until a controller has been connected). Audit item 1
// (build\native).
// The screen opens only with the applet's private argument flag1 set, which is undocumented: libnx's own call for
// applications leaves it clear, and the applet then ends at once as cancelled (system 20.0.0 under kaiHEN, 3 Dec
// 2026). A system update could change that; the fallback above keeps the game running if it does.
// "No controller": neither the attached Joy-Cons (handheld) nor player 1 as a Pro Controller or a Joy-Con pair (both
// halves: a lone Joy-Con does not count, input_switch.cpp full_controller), for 1 s, and not within 2 s of a
// handheld / docked change or of the game coming back to the front (HOME, sleep): both drop the controllers for a
// moment. Not while Prepare graphics runs.
// On by default; [dev] WWHD_CONTROLLER_PAUSE=0 turns it off. Test: debug command ctrlscreen (debug_switch.cpp).
#pragma once

namespace controller_lost {
// host loop (input::update), every 4 ms; may block while the system's screen is open. connected: a usable controller
// in this update; connected_now: reads the controllers again (after the screen). Returns true when the game was
// paused: the buttons held now are kept from the game until they are let go.
bool host_tick(bool connected, bool blocked, bool (*connected_now)());
void game_frame();  // the game's thread, at its frame boundary (interp.cpp): held here while paused
bool muted();       // the audout thread: write silence
bool holding();     // the watchdog: a legitimate pause, no hang reports
bool pause_on();    // the pause is on (the default; [dev] WWHD_CONTROLLER_PAUSE=0 off): the Changes tab
// test (debug command ctrlscreen): the pause and the screen at the next host tick, whatever is connected; version:
// the applet's argument version (0: libnx's choice), single: its single-player mode, flag1: the private argument's
// flag1 (the system's own launches set it), mode: 0 the controller screen, 1 the strap guide
void test_request(int version, bool single, bool flag1 = false, int mode = 0);
}  // namespace controller_lost
