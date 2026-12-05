// (this fork) Finishing blow pause: the freeze when a blow defeats an enemy.
//
// The game freezes the play scene for a few logic steps on a hit (its hit-stop): dScnPly_ply_c::nextPauseTimer
// (s8, USA 101EACB7) is moved into pauseTimer by the next scene step, and while that is not 0 every actor and the
// camera hold still and the frame is still drawn (item_ring.h). A blow that defeats an enemy holds 6 steps (200 ms,
// measured with the debug server's hittrace at Abship, 5 Dec 2026), and players took it for a stutter. Ordinary
// hits hold 1 step and keep it.
//
// Changed here, and nothing else:
// - cc_at_check (025192A8, d_cc_uty), the damage routine most enemies share: when the enemy's health after the hit
//   is 0 or less it takes the kill branch, where r26 = HIO(1047B688)+0xE + 6 is the value later stored in
//   nextPauseTimer (02519750; the ordinary hit's value, HIO+0xA + 1, comes from another branch). Site 025194AC,
//   after its extsb: r26 is used for nothing else until that store (checked in build/gen).
// - The Stalfos (d_a_st damage_check, in daSt_Execute): its head-destroyed branch, its death, sets 6 itself
//   (0249454C and 024945CC; zeldaret/tww: setPauseTimer(6) twice there). Each store gets a hook before it (the
//   value in the timer then) and one after it (rewritten).
// Left alone: the Darknut's own pauses (d_a_tn: helmet knocked off by a jump cut, a side hit on its armour, a
// piece of armour broken; it survives each; its death goes through cc_at_check), bosses, the Ice Arrow freeze,
// every other writer.
//
// Off: the timer keeps the value it had (as if the kill set nothing). Short: at most 2 steps (67 ms). Original:
// the game's value. Logic steps run 30 a second at every frame rate, so the length is the same at 30, 60 and 120.
// Default Off (a port default that differs from the game, AGENTS.md "Defaults are for the player").
// WWHD_MOD_FINISHING_PAUSE=off|short|original overrides the saved choice at start.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "mods.h"
#include "runtime.h"
#include "guest_addr.h"

namespace {
const uint32_t kNextPauseTimer = GD(0x101EACB7);
constexpr int kShortSteps = 2;

int env_choice() {  // -1: not set
    const char* e = std::getenv("WWHD_MOD_FINISHING_PAUSE");
    if (!e) return -1;
    if (!std::strcmp(e, "off") || !std::strcmp(e, "0")) return int(mods::FinishingPause::kOff);
    if (!std::strcmp(e, "short") || !std::strcmp(e, "1")) return int(mods::FinishingPause::kShort);
    return int(mods::FinishingPause::kOriginal);
}
// the mod's switch (on: the choice below applies; off: the game's own) and the choice it applies
std::atomic<bool> g_on{env_choice() != int(mods::FinishingPause::kOriginal)};
std::atomic<int> g_choice{env_choice() == int(mods::FinishingPause::kShort) ? int(mods::FinishingPause::kShort)
                                                                             : int(mods::FinishingPause::kOff)};

int s8(uint32_t v) { return int(int8_t(uint8_t(v))); }

// the value to leave in the timer for a kill that asked for `want` while it held `before`
int adjusted(int want, int before) {
    switch (mods::finishing_pause()) {
        case mods::FinishingPause::kOff: return before;
        case mods::FinishingPause::kShort: return std::min(want, kShortSteps);
        default: return want;
    }
}

void note(const char* who, int want, int now) {
    static unsigned logged = 0;
    if (logged >= 30) return;
    ++logged;
    static const char* const names[] = {"Off", "Short", "Original"};
    LOG("[finishing-pause] %s kill: pause %d -> %d steps (%s)", who, want, now, names[int(mods::finishing_pause())]);
}

int g_stalfos_before = 0;  // the timer before a Stalfos store (the game thread only)
void stalfos_after() {
    const int want = s8(ld8(kNextPauseTimer));
    const int now = adjusted(want, g_stalfos_before);
    if (now != want) st8(kNextPauseTimer, uint8_t(now));
    note("Stalfos", want, now);
}
}  // namespace

namespace mods {
FinishingPause finishing_pause() {
    return g_on.load(std::memory_order_relaxed) ? FinishingPause(g_choice.load(std::memory_order_relaxed))
                                                : FinishingPause::kOriginal;
}
bool finishing_pause_changed() { return g_on.load(std::memory_order_relaxed); }
void set_finishing_pause_changed(bool on) { g_on.store(on, std::memory_order_relaxed); }
FinishingPause finishing_pause_choice() { return FinishingPause(g_choice.load(std::memory_order_relaxed)); }
void set_finishing_pause_choice(FinishingPause p) {
    if (p == FinishingPause::kOff || p == FinishingPause::kShort) g_choice.store(int(p), std::memory_order_relaxed);
}
}  // namespace mods

// cc_at_check's kill branch, after `extsb r26, r26`: r26 is the pause value it will store
extern "C" void site_025194AC(Cpu* c) {
    const int want = s8(c->r[26]);
    const int now = adjusted(want, s8(ld8(kNextPauseTimer)));
    if (now != want) c->r[26] = uint32_t(int32_t(now));
    note("enemy", want, now);
}
// the Stalfos's two stores (its head destroyed): before and after each
extern "C" void site_0249454C(Cpu*) { g_stalfos_before = s8(ld8(kNextPauseTimer)); }
extern "C" void site_02494550(Cpu*) { stalfos_after(); }
extern "C" void site_024945CC(Cpu*) { g_stalfos_before = s8(ld8(kNextPauseTimer)); }
extern "C" void site_024945D0(Cpu*) { stalfos_after(); }
