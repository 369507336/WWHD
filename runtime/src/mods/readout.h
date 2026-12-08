// (this fork) Read-only measurements for the debug server (2026-12-08): nothing here changes the game.
// - Camera: for the next N logic steps, one log line a step with the camera's style, its engine, and its globe
//   (radius, angles), centre and eye as the engine left them (before dCamera_c::bumpCheck, the wall and terrain
//   check) and after bumpCheck. For the Minimum camera distance mod (records/research/minimum_camera_distance.md,
//   step 0): which fields to change, and the return after targeting in numbers.
// - Heaps: the free bytes of the game's heaps (archive, game, zelda, command and the actor heap actors' own parts
//   come from), largest free block and total free, read on the game thread. For the Dropped items stay cap: the
//   actor heap's room in a busy room and one dropped item's cost.
// Both are sampled from the camera's bumpCheck hook (interp.cpp), which runs every logic step in play.
#pragma once
#include <cstdint>
#include <string>

struct Cpu;

namespace mods::readout {
// debug server thread: start a camera read-out of `steps` logic steps (0 stops one)
void request_camera(int steps);
// debug server thread: ask for one heap sample; `watch_steps` > 0 also logs one every 15 steps for that long,
// with each heap's lowest free value. Waits up to 2 s for the game thread; the reply text, or "" (no answer: the
// game is not in play)
std::string request_heaps(int watch_steps);

// game thread, around dCamera_c::bumpCheck (r3 the dCamera_c)
void camera_before(Cpu* c, uint32_t dcam);
void camera_after(Cpu* c, uint32_t dcam);
}  // namespace mods::readout
