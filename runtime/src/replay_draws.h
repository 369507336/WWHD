// (this fork, 9 Dec 2026) Replayed draws on in-between frames: a port of upstream ZeldaWWHDRecomp's "cheap
// in-between frames" (runtime/src/cheapib/, v0.6.1, MIT; upstream builds it only into its decomp build) onto the
// recompiled game. Research: ..\records\research\upstream_replayed_draws.md. Test-only, off by default.
//
// With interpolation a 30 Hz logic step draws one logic pass and one to three in-between (hold) passes. Today every
// in-between pass draws the whole frame again: every process's Draw (actors, J3D models, environment light, effects),
// agl's layer jobs, new display lists. A replayed in-between skips all of that: fpcDw_Handler (025DE37C) is not
// called, agl's RenderQueueManager runs no layer jobs (its own flag 0x200, which update 027C106C reads, plus
// collectJobs 027C1848 returning at once), and drawView (027C1AD8) calls the logic pass's submitted display lists
// again (rebuild = 0, the game's own path for flag 0x200).
//
// Modes (WWHD_REPLAY_DRAWS in [dev], or the debug command "replaydraws N", taken at the next logic pass):
//   0  off (default): every in-between drawn in full, as before.
//   8  ceiling (upstream's WWHD_CHEAPIB=8): in-betweens repeat the logic frame's picture, nothing patched. Wrong on
//      screen by design (the picture moves at 30 Hz): it measures what the main thread could save at most.
//   1  stage 1 (upstream's WWHD_CHEAPIB=1): as 8, and the logic pass's camera and every model's matrices are worked
//      out again at this pass's fraction into the uniform blocks the replayed lists bind (replay_draws_models.h);
//      the HD shadow prepass is painted again with this pass's view (upstream #745 / #748: without it the shadows
//      step at 30 Hz during camera pans). Still frozen at the logic pass (upstream's stage 2, not ported): particles,
//      sea, sway (grass, trees), material animations, clouds, sun and weather sprites, 2D lists.
// Counters every 300 logic steps: "[replaydraws] ...".
#pragma once
#include <cstdint>
#include <string>

struct Cpu;
namespace replay_draws {
int mode();                   // 0 off, 1 stage 1, 8 ceiling
inline bool on() { return mode() != 0; }
bool stage1();
void request(int mode);       // debug command: taken at the next logic pass
std::string describe();
void set_shadow(int on);      // debug: 0 leaves the shadow prepass at the logic pass's camera (stage 1)

// interp.cpp hook_0203593C: the pass entry (first), around the per-frame function (HOLD: an in-between pass)
void pass_entry();
void frame_begin(bool hold, bool interp);
void frame_end(bool hold, bool interp);
bool replaying();             // inside the per-frame function of a replayed in-between
// the hooks (replay_draws.cpp): fpcDw_Handler skipped now; the painter replays the logic pass's lists now
bool skip_draw_now();
bool painter_replay_now();
void count_painter(bool view);

// the HD shadow prepass on replayed in-betweens (stage 1; #745 / #748)
bool shadow_on();
void shadow_note(uint32_t layer, uint32_t pass);  // interp_fx hook_02736C10, after a painted drawShadowPass
void shadow_rerun(Cpu* c);                         // replay_draws_models.h replay(), after the camera
std::string shadow_report();
}  // namespace replay_draws
