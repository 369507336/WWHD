// (this fork, test build) The hit trace: the debug server's "hittrace rec N" records N presented frames one by one
// with what happened in each (frame time, main and render thread time, the game's logic steps and how many of them
// its pause timer held, a new pause value = a hit the game registered, texture uploads, shader work, file reads and
// opens, sound voices started, the buttons held) and sends them back as text. Nothing is recorded, written or kept
// otherwise. Made for a combat hitch: is a freeze on a hit the game's own hit-stop (dScnPly_ply_c::pauseTimer,
// set by cc_at_check 025192A8 and some enemies), or loading work at that moment? tools/switch/hittrace.py
#pragma once
#include <cstdint>

struct Cpu;  // runtime/include/ppc.h

namespace hittrace {
// game thread, at the frame boundary (interp.cpp, beside bench::game_frame); logicNext: the pass that follows
// runs a logic step (not an in-between pass)
void game_frame(Cpu* c, bool logicNext);
// render thread, at the end of each present (gfx/deko/backend.cpp present())
void present(uint64_t nowNs, uint64_t draws, uint64_t uploads, uint64_t uploadBytes, uint64_t uploadNs,
             uint64_t translations, uint64_t dkshLoads, uint64_t shaderNs);
// debug_switch.cpp start(): adds "hittrace" to the debug server
void register_commands();
}  // namespace hittrace
