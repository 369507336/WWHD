// (this fork) Dropped items stay: a dropped rupee, heart, arrow bundle, magic jar and so on lies 30 seconds instead of
// 8, then blinks and goes as the game's own (2 s). At most 30 such items wait in an area: past that, the oldest
// start their blink at once. Decided by the owner 2026-12-08 (on by default: AGENTS.md); research
// records/research/dropped_items_stay.md.
//
// How the game times an item (daItem_c, d_a_item; checked in build/gen):
// - CreateInit (021800F0) copies two countdowns from the constants at 100121B0: +0x772 the wait (s16, 240 steps =
//   8 s) at 0218025C and +0x774 the blink (60 steps = 2 s) at 02180268.
// - timeCount (0217E608, every step) counts +0x772 down to 0, then +0x774.
// - execWaitMain (0217EA1C), the item lying on the ground: only when checkItemDisappear (0217E938) says yes and the
//   wait is 0, it blinks, and when the blink is 0 too the item is deleted. checkItemDisappear says no for items
//   placed in the level (+0x783 & 0x02), "never disappear" items (setItemTimer(-1): +0x783 & 0x10), keys and the
//   like (a table by item number), some modes and flags, and while an event runs.
// Changed here, and nothing else:
// - After CreateInit: the wait is 900 steps (30 s) when it is still the table's (a timer the caller sets after it,
//   setItemTimer, wins as before: the picture puzzle reward). Only the time an item waits changes: whether it times
//   out at all is still the game's (placed items, keys, events), and so are the ways items go for a reason:
//   picked up, the water mode (floats or sinks), lava and pits, a scene change.
// - Around checkItemDisappear: the items it says yes for while still waiting are counted (per area, by the items
//   seen in the last second); past the cap the oldest one's wait is set to 0 at its own next check, so it blinks 2 s
//   and goes as the game's own. Items are only ever written during their own check (never a remembered address).
// Logic steps run 30 a second at every frame rate (not in the experimental True 60).
// PLACEHOLDER (until the actor-heap measurement, the queue's step 3): kCap = 30 is the owner's choice; the
// measurement in a busy room confirms the actor heap has room for it. [dev] WWHD_DROPPED_ITEMS_CAP (1..200) and
// WWHD_DROPPED_ITEMS_SECONDS (8..600) override both for tests, read at the first item.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "guest_addr.h"
#include "mods.h"
#include "runtime.h"

extern "C" void f_021800F0_orig(Cpu*);
extern "C" void f_0217E938_orig(Cpu*);

namespace {
constexpr uint32_t kWait = 0x772, kAge = 0x748;
const uint32_t kTableWait = GD(0x100121B0) + 0x16;  // the s16 CreateInit copies into +0x772
constexpr int kStepsPerSecond = 30;
constexpr int kDefaultSeconds = 30;
constexpr int kDefaultCap = 30;  // PLACEHOLDER: confirm with the actor-heap measurement (see the top)

std::atomic<bool> g_on{[] {
    const char* e = std::getenv("WWHD_MOD_DROPPED_ITEMS_STAY");
    return !e || (std::atoi(e) != 0);
}()};

int env_int(const char* name, int lo, int hi, int fallback) {
    const char* e = std::getenv(name);
    if (!e || !*e) return fallback;
    return std::clamp(std::atoi(e), lo, hi);
}
int life_steps() {
    static const int s = env_int("WWHD_DROPPED_ITEMS_SECONDS", 8, 600, kDefaultSeconds) * kStepsPerSecond;
    return s;
}
int cap() {
    static const int n = env_int("WWHD_DROPPED_ITEMS_CAP", 1, 200, kDefaultCap);
    return n;
}

// the items waiting (the game thread only)
struct Item {
    uint32_t addr;
    uint32_t pid;       // its process id (+4): an address used again by a new actor is a new item
    uint32_t age;       // +0x748 at its last check
    uint64_t seen;      // the logic step of its last check
    bool release;       // over the cap: its wait goes to 0 at its next check
};
std::vector<Item> g_items;
uint64_t g_lastStep = ~0ull;

void note(const char* what, uint32_t addr, int value) {
    static int logged = 0;
    if (logged >= 40) return;
    ++logged;
    LOG("[dropped-items] %s: item %08X (%d)", what, addr, value);
}

// once a step: forget items not checked for a second (picked up, gone, another area), then mark the oldest over
// the cap
void step_once(uint64_t now) {
    if (now == g_lastStep) return;
    g_lastStep = now;
    g_items.erase(std::remove_if(g_items.begin(), g_items.end(),
                                 [now](const Item& i) { return now > i.seen + kStepsPerSecond; }),
                  g_items.end());
    int waiting = 0;
    for (const Item& i : g_items) waiting += !i.release;
    int over = waiting - cap();
    if (over <= 0) return;
    std::vector<Item*> order;
    for (Item& i : g_items)
        if (!i.release) order.push_back(&i);
    std::sort(order.begin(), order.end(), [](const Item* a, const Item* b) { return a->age > b->age; });
    for (int k = 0; k < over && k < int(order.size()); k++) order[k]->release = true;
}
}  // namespace

namespace mods {
bool dropped_items_stay() { return g_on.load(std::memory_order_relaxed); }
void set_dropped_items_stay(bool on) {
    g_on.store(on, std::memory_order_relaxed);
    if (!on) g_items.clear();  // (items already waiting longer keep their wait)
}
int dropped_items_seconds() { return life_steps() / kStepsPerSecond; }
int dropped_items_cap() { return cap(); }
}  // namespace mods

// daItem_c::CreateInit: the item's countdowns are set; a longer wait when it is still the table's
extern "C" void hook_021800F0(Cpu* c) {
    const uint32_t item = c->r[3];
    f_021800F0_orig(c);
    if (!mods::dropped_items_stay()) return;
    const int table = int16_t(ld16(kTableWait));
    const int wait = int16_t(ld16(item + kWait));
    if (table <= 0 || wait != table || life_steps() <= table) return;
    st16(item + kWait, uint16_t(life_steps()));
    note("waits longer", item, life_steps());
}

// daItem_c::checkItemDisappear: the game's answer is kept; items it would time out are counted for the cap
extern "C" void hook_0217E938(Cpu* c) {
    const uint32_t item = c->r[3];
    f_0217E938_orig(c);
    if (!mods::dropped_items_stay() || c->r[3] == 0) return;
    const uint64_t now = mods::step();
    step_once(now);
    if (int16_t(ld16(item + kWait)) <= 0) return;  // already blinking: on its way out
    const uint32_t pid = ld32(item + 4);
    auto it = std::find_if(g_items.begin(), g_items.end(), [&](const Item& i) { return i.addr == item; });
    if (it != g_items.end() && it->pid != pid) {
        g_items.erase(it);
        it = g_items.end();
    }
    if (it == g_items.end()) {
        g_items.push_back({item, pid, ld32(item + kAge), now, false});
        return;
    }
    it->age = ld32(item + kAge);
    it->seen = now;
    if (it->release) {
        st16(item + kWait, 0);  // the game's own blink (2 s), then gone
        note("over the cap, blinks now", item, int(g_items.size()));
        g_items.erase(it);
    }
}
