// (this fork, 10 Dec 2026) framehash: a read-only flicker detector for the shadow flicker triage
// (records/research/shadow_flicker_review.md section 5, records/tools_local/flicker_triage.py).
//
// The debug command "framehash N" hashes the picture the window shows in each of the next N presented frames,
// in-between frames included (lockstep hashes only the frames that ran a logic step), as a grid of kGridX x kGridY
// tiles (about 60x60 pixels at 1080p). A one-frame flicker is a tile that differs from both of its neighbours while
// those two match (A B A); a two-frame one, A B B A or A B C A. With the camera still, steady areas repeat from frame
// to frame, moving ones (the sea, grass, particles) never repeat, and neither counts: only a tile that comes back to
// what it was counts. The report: how many such tiles and frames, how much of the picture moved, and where.
//
// Costs nothing until the command is sent (one relaxed load per present). While it runs, each present waits for the
// GPU to copy the picture back (as lockstep does), so the frame rate drops: a flicker that depends on timing can
// hide. Nothing is saved and the game is not changed.
#pragma once
#include <cstdint>
#include <string>

namespace framehash {

constexpr uint32_t kGridX = 32, kGridY = 18, kTiles = kGridX * kGridY;
constexpr uint32_t kMaxFrames = 3000;

// debug-server thread: starts a run of n frames (false: one is running)
bool start(uint32_t n);
// any thread: a run wants the next present's picture (one relaxed load)
bool wanted();
// render thread: the present's tile hashes (kTiles of them; nullptr: no picture), its size and whether it was late
void add(const uint32_t* tiles, uint32_t w, uint32_t h, bool held);
// debug-server thread: all frames are in
bool done();
// debug-server thread: ends the run (done or given up) and reports it
std::string finish();

// the analysis on its own (tests): frames x kTiles hashes, frame-major
std::string analyse(const uint32_t* tiles, uint32_t frames, uint32_t w, uint32_t h, uint32_t held);

}  // namespace framehash
