// (this fork) minus_map_switch.h. The in-game UI (sIngameUi, hdIngameUi_c*): its state machine's current state at
// +0x18 (descriptor at +8), else the pending one at +0x14 (as game_settings_page.cpp reads it); the menu states
// l_ingameToMenuState, l_ingameMenuState and the subwindow state. The menu switches tabs itself
// (hdIngameUi_c::changeActiveScreen): with no tab button selected it goes to the tab at +0x228.
// The menu opens on its current tab (+0x224, Items: the game sets both back to 0 when it closes): its opening
// (l_ingameToMenuState) starts the Items screen's appear animation when that tab is Items, and the switch to the tab
// at +0x228 came only after, so Items showed for a moment while it closed. When the tap is taken (still in play) the
// game's own tab switch (changeActiveScreen, 02714000) is called with +0x228 = MAP: it closes Items, opens MAP and
// sets +0x224, so the menu opens on MAP. When that cannot be done (a tab button selected) the game switches after
// its opening as before; when the menu then does not open (a cutscene), the switch goes back to Items.
// Leaving Items plays its slide-out (still running when the menu is first drawn); that is run to its end at once.
// The game's tab is put back only when the menu has fully closed (back in Play, where the screens are not drawn).
// ZL / ZR in the open menu step through the tabs (tab_frame below).
// (9 Dec 2026, the owner's rule) + always opens on Items and a Minus tap always on MAP, whatever tab was used last:
// whenever the menu has closed (back in Play from its closing), Items is made current again (restore_frame), and a
// Minus tap's put-back is Items too.
// (9 Dec 2026, the owner's decision) The Bottles tab is hidden: it only listed Tingle Bottles from other players,
// which were Miiverse posts (none ever wash up here; its Settings were the Miiverse settings, no effect). Its tab
// button (the pane N_MenuBtn_02, entry 3 of the tab buttons' pane list at hdMenuButtons +0x50 count / +0x54 array;
// console 9 Dec) is made invisible every frame, ZL / ZR step between Items and MAP, and changeActiveScreen (hooked)
// never goes to it: a Bottles button chosen (a touch on its place) or +0x228 = 2 is turned into the current tab.
// The cursor: the menu input's focused element is at *(101F4FF0) +0x70; the tab buttons' elements carry their id
// at +0x10 (0xC0 Items, 0xC1 MAP, 0xC2 Bottles) and their left / right neighbours at +0x50 / +0x54. MAP's right
// neighbour (Bottles) is cleared, so Right on MAP stays there; a cursor already on Bottles goes back to MAP.
// [dev] WWHD_BOTTLES_TAB=1 shows it as before.
// debug: WWHD_MINUS_MAP_TRACE=1 logs the state and the tab each frame while a request is being served.
#include "minus_map_switch.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "guest_addr.h"
#include "../runtime.h"

namespace minus_map {
namespace {
constexpr uint32_t kUiPending = 0x14, kUiCurrent = 0x18, kUiActiveTab = 0x224, kUiTransitionTab = 0x228, kTabMap = 1;
constexpr uint32_t kTabItems = 0;  // (9 Dec 2026) the tab + opens on
constexpr uint32_t kUiMenuButtons = 0x184, kButtonsSelected = 0x60;  // hdMenuButtons::mSelected (reset every frame)
constexpr int kOpenFrames = 30;  // the menu did not open within this many frames (a talk, a cutscene): give up
std::atomic<bool> g_request{false};
uint32_t g_saved = ~0u;  // the tab the game had, until it is put back
int g_frames = 0;
bool g_opened = false;
bool g_switched = false;  // the tab switch was tried on the opening's first frame
// (9 Dec 2026) the tab to make current again after the menu closed: + opened on MAP after a Minus tap. Closed, the
// game keeps MAP current (+0x224), and on the next opening its tab buttons still have MAP selected, so the switch
// to +0x228 at the opening goes to MAP again (changeActiveScreen copies a selected button into +0x228). Made
// current in Play with the game's own switch (as before the opening, above); when that cannot run yet (a tab button
// selected), tried again each frame in Play, and at the next opening +0x228 is held on it until the menu is open,
// where the game switches to it (the MAP screen then slides out as with a tab button). A stage change drops it.
uint32_t g_restore = ~0u;
int g_restore_frames = 0;
bool g_restore_opening = false;

bool object(uint32_t p, uint32_t size) { return (p & 3) == 0 && p >= mem::kMem2Start && p <= mem::kMem2End - size; }
uint32_t descriptor(uint32_t ui) {
    const uint32_t cur = ld32(ui + kUiCurrent);
    return object(cur, 12) ? ld32(cur + 8) : ld32(ui + kUiPending);
}
bool menu(uint32_t d) {
    static const uint32_t to_menu = GD(0x1049EC84), in_menu = GD(0x1049ECB0), sub = GD(0x1049ECDC);
    return d == to_menu || d == in_menu || d == sub;
}
// The menu's screens that slide out when left: Items (+0x17C) and Bottles (+0x180); MAP (+0x218) is where the tap
// goes. Each keeps its current state descriptor at +0x14 (its state machine at +0x10); a descriptor holds the
// state's init / execute / finalize as {delta 16, index 16, function or table offset}, index 0xFFFF = a plain
// function, else an entry (8 bytes: delta, function) of the table at that offset in the object.
constexpr uint32_t kUiItems = 0x17C, kUiBottles = 0x180, kScreenState = 0x14;
constexpr int kMaxSteps = 120;
uint32_t screen_state(uint32_t screen) { return object(screen, 0x18) ? ld32(screen + kScreenState) : 0; }
// the execute function of the state `d` of `screen`, 0 if it cannot be read
uint32_t state_execute(uint32_t screen, uint32_t d) {
    const uint32_t ptmf = ld32(d + 0x14), arg = ld32(d + 0x18);
    if ((ptmf >> 16) != 0) return 0;  // a this-adjustment: not used by these states
    if ((ptmf & 0xFFFF) == 0xFFFF) return arg;
    if (arg > 0x40) return 0;
    const uint32_t vt = ld32(screen + arg), slot = vt + (ptmf & 0xFFFF) * 8;
    return object(slot, 8) ? ld32(slot + 4) : 0;
}
// the screen left by a tab switch plays its slide-out (OutAll, ~14 frames), still running when the menu is first
// drawn: the flash. Its step (the state's execute: the animation done? then the layout's update) runs here until
// it reaches its hidden state, so the menu opens with it already out. Returns the steps run.
int finish_slide_out(Cpu* c, uint32_t screen, uint32_t out_all) {
    int steps = 0;
    while (steps < kMaxSteps && screen_state(screen) == out_all) {
        const uint32_t fn = state_execute(screen, out_all);
        if (!fn) break;
        guest_call(c, fn, {screen});
        steps++;
    }
    return steps;
}
bool trace() {
    static const bool on = std::getenv("WWHD_MINUS_MAP_TRACE") != nullptr;
    return on;
}

// the game's tab switch to `tab` (above); the guest registers are put back after the call, as controller_reapply.cpp
// does at this boundary. False when it cannot run (a tab button selected: the game would go to that one).
bool switch_to(Cpu* c, uint32_t ui, uint32_t tab) {
    const uint32_t buttons = ld32(ui + kUiMenuButtons);
    if (!object(buttons, 0x64) || ld32(buttons + kButtonsSelected) <= 2) return false;
    static const uint32_t kChangeActiveScreen = GC(0x02714000);
    st32(ui + kUiTransitionTab, tab);
    const uint32_t from = ld32(ui + kUiActiveTab);
    const Cpu saved = *c;
    guest_call(c, kChangeActiveScreen, {ui});
    // the screen left (Items or Bottles) is out at once (finish_slide_out)
    static const uint32_t kItemsOutAll = GD(0x10496F50), kBottlesOutAll = GD(0x10497708);
    if (from == 0 || from == 2) {
        const uint32_t screen = ld32(ui + (from == 0 ? kUiItems : kUiBottles));
        const uint32_t out_all = from == 0 ? kItemsOutAll : kBottlesOutAll;
        const int steps = finish_slide_out(c, screen, out_all);
        if (steps) LOG("[minus] map: the %s slide-out finished at once (%d steps, %s)", from == 0 ? "Items" : "Bottles",
                       steps, screen_state(screen) == out_all ? "still sliding" : "now hidden");
    }
    const uint32_t core = c->core;
    void* const thread = c->thread;
    *c = saved;
    c->core = core;
    c->thread = thread;
    return ld32(ui + kUiActiveTab) == tab;
}

// (9 Dec 2026) the Bottles tab hidden (top of the file)
bool bottles_hidden() {
    static const bool shown = [] {
        const char* e = std::getenv("WWHD_BOTTLES_TAB");
        return e && std::atoi(e) != 0;
    }();
    return !shown;
}
constexpr uint32_t kButtonsPaneCount = 0x50, kButtonsPanes = 0x54, kPaneFlag = 0x44, kPaneName = 0x80;
void hide_bottles_button(uint32_t ui) {
    static int logged = 0;
    const uint32_t buttons = ld32(ui + kUiMenuButtons);
    if (!object(buttons, 0x64) || ld32(buttons + kButtonsPaneCount) != 4) return;
    const uint32_t panes = ld32(buttons + kButtonsPanes);
    if (!object(panes, 16)) return;
    const uint32_t pane = ld32(panes + 12);
    if (!object(pane, 0x90)) return;
    char name[13] = {};
    for (int i = 0; i < 12; i++) name[i] = char(ld8(pane + kPaneName + i));
    if (std::string(name) != "N_MenuBtn_02" || ld8(pane + kPaneName + 12) != 0) {
        if (logged < 3) { ++logged; LOG("[menu] the Bottles tab button is not where expected (%s): left shown", name); }
        return;
    }
    const uint8_t flag = ld8(pane + kPaneFlag);
    if (flag & 1) {
        st8(pane + kPaneFlag, uint8_t(flag & ~1u));
        if (logged < 3) { ++logged; LOG("[menu] the Bottles tab button hidden (pane %08X)", pane); }
    }
}
// the tab cursor kept off the Bottles button (top of the file)
constexpr uint32_t kFocus = 0x70, kElemId = 0x10, kElemLeft = 0x50, kElemRight = 0x54;
constexpr uint32_t kIdItems = 0xC0, kIdMap = 0xC1, kIdBottles = 0xC2;
bool element(uint32_t e, uint32_t id) { return object(e, 0x60) && ld32(e + kElemId) == id; }
void keep_cursor_off_bottles(uint32_t d) {
    static const uint32_t kInMenu = GD(0x1049ECB0), kInput = GD(0x101F4FF0);
    static int logged = 0;
    if (d != kInMenu) return;
    const uint32_t input = ld32(kInput);
    if (!object(input, 0x80)) return;
    const uint32_t focus = ld32(input + kFocus);
    uint32_t map = 0;
    if (element(focus, kIdMap)) map = focus;
    else if (element(focus, kIdItems) && element(ld32(focus + kElemRight), kIdMap)) map = ld32(focus + kElemRight);
    else if (element(focus, kIdBottles) && element(ld32(focus + kElemLeft), kIdMap)) {
        map = ld32(focus + kElemLeft);
        st32(input + kFocus, map);
        if (logged++ < 5) LOG("[menu] the cursor was on the Bottles tab button: back on MAP");
    }
    if (map && element(ld32(map + kElemRight), kIdBottles)) {
        st32(map + kElemRight, 0);
        if (logged++ < 5) LOG("[menu] MAP's right neighbour (the Bottles tab button) cleared: the cursor stops at MAP");
    }
}

// ZL / ZR: the previous / next tab while the menu is open (its Menu state: not opening or closing, no subwindow such
// as an item's Info), no tab switch already under way (+0x224 = +0x228) and no tab button chosen this frame. The
// tab at +0x228 is the game's own switch (its execute calls changeActiveScreen every frame): the screen left slides
// out and the new one in, as with the tab buttons. A press made outside the menu is dropped on the next frame.
std::atomic<int> g_tab_step{0};
void tab_frame(uint32_t ui, uint32_t d) {
    const int step = g_tab_step.exchange(0, std::memory_order_relaxed);
    if (!step) return;
    static const uint32_t kInMenu = GD(0x1049ECB0);
    if (d != kInMenu) return;
    const uint32_t tab = ld32(ui + kUiActiveTab), buttons = ld32(ui + kUiMenuButtons);
    if (tab > 2 || ld32(ui + kUiTransitionTab) != tab) return;
    if (!object(buttons, 0x64) || ld32(buttons + kButtonsSelected) <= 2) return;
    // (9 Dec 2026) Items <-> MAP only while the Bottles tab is hidden
    const uint32_t next = bottles_hidden() ? (tab == kTabMap ? kTabItems : kTabMap) : uint32_t((int(tab) + step + 3) % 3);
    st32(ui + kUiTransitionTab, next);
    LOG("[menu] %s: tab %u -> %u (screens: items %08X, map %08X, bottles %08X)", step < 0 ? "ZL" : "ZR", tab, next,
        screen_state(ld32(ui + kUiItems)), screen_state(ld32(ui + 0x218)), screen_state(ld32(ui + kUiBottles)));
}

void restore_frame(Cpu* c, uint32_t ui) {
    if (g_restore == ~0u) return;
    static const uint32_t kPlay = GD(0x1049EC00), kToMenu = GD(0x1049EC84);
    const uint32_t d = descriptor(ui);
    if (d == kPlay) {
        if (ld32(ui + kUiActiveTab) == g_restore) {
            g_restore = ~0u;
            return;
        }
        if (switch_to(c, ui, g_restore)) {
            LOG("[minus] map: tab %u made current again after %d frames (the + menu opens on it)", g_restore,
                g_restore_frames);
            g_restore = ~0u;
        } else if (g_restore_frames++ == 0) {
            LOG("[minus] map: tab %u not made current yet (a tab button selected): tried each frame, else held at the"
                " next opening", g_restore);
        }
        return;
    }
    if (d == kToMenu) {  // the menu opening with MAP still current: the game's switch made to go to the saved tab
        st32(ui + kUiTransitionTab, g_restore);
        if (!g_restore_opening) LOG("[minus] map: the menu opens with MAP current; tab %u held for its opening", g_restore);
        g_restore_opening = true;
        return;
    }
    if (g_restore_opening) {  // open: the game switches to the tab at +0x228 (its slide, as a tab button)
        st32(ui + kUiTransitionTab, g_restore);
        LOG("[minus] map: the menu is open; switching to tab %u (now %u)", g_restore, ld32(ui + kUiActiveTab));
    }
    g_restore = ~0u;
}

// (9 Dec 2026, read-only) the map tab's state. Offsets corrected from the console read-out (9 Dec): the MAP
// screen's current state descriptor is at +0x0C, the sea chart's at +0x14; other objects: the first of +0x0C,
// +0x14, +0x20 that holds a named state. for the "map tile zoomed at close" question: the in-game UI's state
// and tabs, the MAP screen (+0x218) and its sea chart (+0x28, "MenuMap") and dungeon map (+0x2C), each with its
// state machine's current state (a state descriptor's +4 is its name, "::StateID_..."), and every object the sea
// chart points to (its first 0x800 bytes) whose state machine at +0x18 has a named current state: the tile page
// with its ZoomIn / FullZoomIn / ZoomOut states is one of them.
std::string state_name(uint32_t desc);
std::string any_state(uint32_t p) {
    for (uint32_t off : {0x0Cu, 0x14u, 0x20u}) {
        std::string n = state_name(ld32(p + off));
        if (!n.empty()) return n;
    }
    return "";
}
std::string state_name(uint32_t desc) {
    if (!object(desc, 0x30)) return "";
    const uint32_t name = ld32(desc + 4);
    if (name < 0x10000000u || name > 0x10200000u) return "";
    std::string out;
    for (uint32_t i = 0; i < 48; i++) {
        const char ch = char(ld8(name + i));
        if (!ch) break;
        if (ch < 32 || ch > 126) return "";
        out += ch;
    }
    return out.rfind("::StateID_", 0) == 0 ? out.substr(10) : "";
}
}  // namespace

std::string map_state() {
    static const uint32_t kIngameUi = GD(0x101F8344);
    const uint32_t ui = ld32(kIngameUi);
    if (!object(ui, 0x24C)) return "no in-game UI (not in play)";
    char buf[160];
    std::string out;
    snprintf(buf, sizeof buf, "ui %08X state %s tab %u next %u", ui, state_name(descriptor(ui)).c_str(),
             ld32(ui + kUiActiveTab), ld32(ui + kUiTransitionTab));
    out += buf;
    const uint32_t map = ld32(ui + 0x218);
    if (!object(map, 0x70)) return out + "; no MAP screen";
    snprintf(buf, sizeof buf, "; map screen %08X %s", map, state_name(ld32(map + 0x0C)).c_str());
    out += buf;
    const uint32_t chart = ld32(map + 0x28), dungeon = ld32(map + 0x2C);
    if (object(chart, 0x800)) {
        snprintf(buf, sizeof buf, "; sea chart %08X %s", chart, state_name(ld32(chart + 0x14)).c_str());
        out += buf;
        for (uint32_t off = 0x20; off < 0x800; off += 4) {
            const uint32_t p = ld32(chart + off);
            if (p == chart || !object(p, 0x40)) continue;
            const std::string n = any_state(p);
            if (n.empty()) continue;
            snprintf(buf, sizeof buf, "; chart+0x%X %08X %s", off, p, n.c_str());
            out += buf;
        }
        // the MAP screen's own objects (its window at +0x1A0 went Blank -> LoopAll at the third zoom press)
        for (uint32_t off = 0x30; off < 0x300; off += 4) {
            const uint32_t p = ld32(map + off);
            if (p == map || p == chart || !object(p, 0x40)) continue;
            const std::string n = any_state(p);
            if (n.empty()) continue;
            snprintf(buf, sizeof buf, "; map+0x%X %08X %s", off, p, n.c_str());
            out += buf;
        }
    }
    if (object(dungeon, 0x930)) {
        snprintf(buf, sizeof buf, "; dungeon map %08X %s", dungeon, any_state(dungeon).c_str());
        out += buf;
        const uint32_t floor = ld32(dungeon + 0x920);
        if (object(floor, 0x40)) {
            snprintf(buf, sizeof buf, " (floor map %08X %s)", floor, any_state(floor).c_str());
            out += buf;
        }
    }
    return out;
}

void request() { g_request.store(true, std::memory_order_relaxed); }
bool bottles_tab_hidden() { return bottles_hidden(); }
void tab_request(int step) { g_tab_step.store(step < 0 ? -1 : 1, std::memory_order_relaxed); }

void frame(Cpu* c) {
    static const uint32_t kIngameUi = GD(0x101F8344), kToMenu = GD(0x1049EC84), kPlay = GD(0x1049EC00);
    const uint32_t ui = ld32(kIngameUi);
    const bool ok = object(ui, 0x24C);
    if (ok) tab_frame(ui, descriptor(ui));
    if (ok && bottles_hidden()) hide_bottles_button(ui), keep_cursor_off_bottles(descriptor(ui));
    else g_tab_step.store(0, std::memory_order_relaxed);
    if (ok) restore_frame(c, ui);
    else g_restore = ~0u;
    // (9 Dec 2026) the menu has just closed (ToPlay -> Play) on another tab than Items: Items made current again, so
    // + opens on it. Only right after a close (a tab the game sets in play to open the menu on it is left alone).
    {
        static uint32_t last = 0;
        static const uint32_t kToPlay = GD(0x1049EBD4), kPlayState = GD(0x1049EC00);
        const uint32_t d = ok ? descriptor(ui) : 0;
        if (ok && d == kPlayState && (last == kToPlay || menu(last)) && g_saved == ~0u && g_restore == ~0u) {
            if (ld32(ui + kUiActiveTab) != kTabItems) {
                LOG("[minus] the menu closed on tab %u: Items made current again (+ opens on Items)", ld32(ui + kUiActiveTab));
                g_restore = kTabItems, g_restore_frames = 0, g_restore_opening = false;
                restore_frame(c, ui);
            } else if (ld32(ui + kUiTransitionTab) != kTabItems) {
                st32(ui + kUiTransitionTab, kTabItems);
            }
        }
        last = d;
    }
    if (g_request.exchange(false, std::memory_order_relaxed) && ok && g_saved == ~0u && !menu(descriptor(ui))) {
        // (9 Dec 2026) put back Items, whatever the game's tab was: + opens on Items
        g_saved = kTabItems, g_frames = 0, g_opened = false, g_switched = false;
        g_restore = ~0u;
        LOG("[minus] map: the menu opens on its MAP tab (the game's tab was %u)", ld32(ui + kUiActiveTab));
        if (ld32(ui + kUiActiveTab) != kTabMap) {
            g_switched = switch_to(c, ui, kTabMap);
            LOG("[minus] map: %s", g_switched ? "MAP made the current tab before the menu opens"
                                              : "the tab switch could not run (a tab button selected): MAP follows the opening");
        }
    }
    if (g_saved == ~0u) return;
    if (!ok) {  // the in-game UI went away (a stage change): nothing to put back
        g_saved = ~0u;
        return;
    }
    const uint32_t d = descriptor(ui);
    if (menu(d)) g_opened = true;
    if (trace()) {
        LOG("[minus] frame %d: state %08X, tab %u, now %u, items %08X, bottles %08X", g_frames, d, ld32(ui + kUiTransitionTab),
            ld32(ui + kUiActiveTab), screen_state(ld32(ui + kUiItems)), screen_state(ld32(ui + kUiBottles)));
    }
    // written until the menu is open, in case its opening sets the tab itself
    if (!g_opened || d == kToMenu) st32(ui + kUiTransitionTab, kTabMap);
    g_frames++;
    // put back once the menu is fully closed (Play): the game's execute switches to the tab at +0x228 whenever it
    // differs (changeActiveScreen, every frame), so during its closing (ToPlay) the old tab would slide in
    if ((g_opened && d == kPlay) || (!g_opened && g_frames >= kOpenFrames)) {
        // the menu did not open: Items made the current tab again (closed, the game does that itself)
        if (!g_opened && g_switched && ld32(ui + kUiActiveTab) == kTabMap && g_saved != kTabMap &&
            !switch_to(c, ui, g_saved))
            LOG("[minus] map: the tab could not be switched back (the menu opens on MAP once more)");
        st32(ui + kUiTransitionTab, g_saved);
        LOG("[minus] map: %s; the game's tab %u put back", g_opened ? "the menu closed" : "the menu did not open", g_saved);
        // closed on MAP: the game's tab made current again, so + opens on it (restore_frame)
        if (g_opened && g_saved <= 2 && ld32(ui + kUiActiveTab) != g_saved) {
            g_restore = g_saved, g_restore_frames = 0, g_restore_opening = false;
            restore_frame(c, ui);
        }
        g_saved = ~0u;
    }
}
}  // namespace minus_map

// (9 Dec 2026) hdIngameUi_c::changeActiveScreen (02714000, every frame from the UI's execute): with the Bottles tab
// hidden, a Bottles tab button chosen (mSelected 2: the cursor or a touch on its place) or a switch asked to tab 2 is
// turned into the current tab, so the menu stays where it is.
extern "C" void f_02714000_orig(Cpu*);
extern "C" void hook_02714000(Cpu* c) {
    const uint32_t ui = c->r[3];
    if (minus_map::bottles_tab_hidden() && (ui & 3) == 0 && ui >= mem::kMem2Start && ui <= mem::kMem2End - 0x24C) {
        static int logged = 0;
        const uint32_t tab = ld32(ui + 0x224), buttons = ld32(ui + 0x184);
        const uint32_t stay = tab == 2 ? 0 : tab;
        if ((buttons & 3) == 0 && buttons >= mem::kMem2Start && buttons <= mem::kMem2End - 0x64 && ld32(buttons + 0x60) == 2) {
            st32(buttons + 0x60, stay);
            if (logged++ < 10) LOG("[menu] the Bottles tab button chosen: stays on tab %u", stay);
        }
        if (ld32(ui + 0x228) == 2) {
            st32(ui + 0x228, stay);
            if (logged++ < 10) LOG("[menu] a switch to the Bottles tab: stays on tab %u", stay);
        }
    }
    f_02714000_orig(c);
}
