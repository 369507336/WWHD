// SPDX-License-Identifier: MPL-2.0
// (this fork, 2026-12-16) Quick songs' runtime (quick_songs.h has the rules and the game's side): the list opened
// when Link raises the Wind Waker, its input in the game's pad reads (VPADRead, or KPADReadEx in Pro Controller
// mode), the notes fed through mDoAud_getTactDirection (025E162C, tools/recomp/hooks_mods.txt), and the list drawn
// through the host HUD (guest_hud.h, as the item ring: the TV picture and the GamePad screen, on every platform).
//
// Option: the Mods tab's "Quick songs" (settings mod.quick-songs.enabled; WWHD_MOD_QUICK_SONGS=0/1 for tests); on by
// default (AGENTS.md). While the list is open the game does not see A, d-pad up and down or the left stick (the
// list's); B reaches the game, which puts the Wind Waker away. Moving the right stick conducts by hand (the list
// closes). While a song plays, the game sees the song's directions in place of both sticks; B still cancels.
// Nothing else is written: the game judges the notes, and its own code plays the song and does what it does.
// WWHD_QUICK_SONGS_LOG=1 logs every step of a played song ("[quick-songs] ...").
#include "quick_songs.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "guest_addr.h"
#include "guest_hud.h"
#include "mods.h"
#include "runtime.h"
#include "../input.h"
#include "../menu_i18n.h"
#include "../overlay/overlay.h"

extern "C" void f_025E162C_orig(Cpu*);

namespace mods {
namespace {
using namespace songs;
namespace hud = guestmods::hud;
constexpr const char* kOwner = "quick-songs";

std::atomic<bool> g_on{[] {
    const char* e = std::getenv("WWHD_MOD_QUICK_SONGS");
    return !e || std::atoi(e) != 0;
}()};
bool step_log() {
    static const bool on = [] {
        const char* e = std::getenv("WWHD_QUICK_SONGS_LOG");
        return e && *e && *e != '0';
    }();
    return on;
}

// ---- the game (USA addresses; quick_songs.h) ----
const uint32_t kGameInfo = GD(0x1046F0B0);
constexpr uint32_t kPlayer = 0x5B2C;          // mPlayerInfo[0].mpPlayer: Link
const uint32_t kTact = GD(0x1048CDD0);        // m_Do_audio's JAIZelInst mTact: +7 mBeat, +0x18 mBeatFrames
const uint32_t kMelodyTable = GD(0x1018DBB8); // JAIZelInst's mMelodyPattern: 8 rows of 7 bytes
const uint32_t kSaveInfoPtr = GD(0x101F84DC); // *this + 0x20: dSv_player_c
constexpr uint32_t kSaveSongs = 0xBD;         // dSv_player_collect_c's song bits (isTact)
constexpr uint32_t kLinkSize = 0x8284;
constexpr uint32_t kCurProc = 0x65F0, kVar0 = 0x6916, kVar1 = 0x6918, kVar2 = 0x691A, kVar3 = 0x691C,
                   kVar5 = 0x6920, kVar6 = 0x69C0, kCounter = 0x69F8, kBeatsLeft = 0x6A7C;
// the buttons (VPAD bits, as input.h)
constexpr uint32_t kSongsA = 0x8000, kSongsUp = 0x0200, kSongsDown = 0x0100;

bool guest(uint32_t p, uint32_t size) { return (p & 3) == 0 && p >= mem::kMem2Start && p <= mem::kMem2End - size; }
uint32_t link_address() {
    const uint32_t link = ld32(kGameInfo + kPlayer);
    return guest(link, kLinkSize) ? link : 0;
}
Link read_link(uint32_t a) {
    Link l;
    if (!a) {
        l.proc = 0;
        return l;
    }
    l.proc = int32_t(ld32(a + kCurProc));
    l.mode = int32_t(ld32(a + kVar6));
    l.beat_index = int16_t(ld16(a + kVar5));
    l.judge_wait = int16_t(ld16(a + kVar0));
    l.match_wait = int16_t(ld16(a + kVar1));
    l.right_prev = int16_t(ld16(a + kVar2));
    l.left_prev = int16_t(ld16(a + kVar3));
    l.counter = float(ldf32(a + kCounter));
    l.beats_left = ld32(a + kBeatsLeft);
    l.meter = ld8(kTact + 7);
    l.beat_steps = float(ldf32(kTact + 0x18));
    return l;
}
uint8_t learned_songs() {
    const uint32_t info = ld32(kSaveInfoPtr);
    return guest(info, 0x200) ? ld8(info + 0x20 + kSaveSongs) : 0;
}

// The songs as the game's own table has them (read once; ours where a row is not one the feeder can play)
Song g_songs[kSongs];
bool g_songs_read = false;
void read_songs() {
    if (g_songs_read) return;
    g_songs_read = true;
    int differ = 0;
    for (int i = 0; i < kSongs; i++) {
        uint8_t row[7];
        for (int b = 0; b < 7; b++) row[b] = ld8(kMelodyTable + 7 * i + b);
        Song s;
        if (parse_row(row, s)) {
            g_songs[i] = s;
        } else {
            g_songs[i] = song(i);
            LOG("[quick-songs] the game's row %d (%02X %02X %02X %02X %02X %02X %02X) is not a song: the port's table", i,
                row[0], row[1], row[2], row[3], row[4], row[5], row[6]);
        }
        differ += std::memcmp(row, kGameRows[i], 7) != 0;
    }
    if (differ) LOG("[quick-songs] %d of the game's song rows differ from the port's table; the game's are used", differ);
}

// ---- state (the pad reads, the hook and the frame boundary: game threads) ----
std::mutex g_mu;
Menu g_menu;
Feeder g_feeder;
std::atomic<bool> g_feeding{false};  // the hook's fast check
bool g_open = false;       // the list is shown and takes the input
bool g_dismissed = false;  // closed for this raise of the baton (Conduct by hand, the right stick, nothing learned)
bool g_prev_a = false;
int g_last_song = -1;      // chosen again at the next raise
bool g_drawn = false;
const auto g_t0 = std::chrono::steady_clock::now();
double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_t0).count(); }

const char* name_of(int entry) { return menu_i18n::tr(entry == kByHand ? "Conduct by hand" : kNames[entry]); }

void close_for_this_raise(const char* why) {
    g_open = false;
    g_dismissed = true;
    LOG("[quick-songs] the list closes: %s", why);
}

// ---- drawing (frame boundary) ----
// TV units (1280 x 720), anchored to the left edge; both screens (the GamePad's scaled from the TV's)
constexpr float kX = 40, kW = 700, kRowH = 40, kTitleH = 50, kHintH = 40, kPad = 14;
constexpr float kNameSize = 24, kNoteSize = 15, kNoteGap = 22;
constexpr uint32_t kPanel = 0x000000B4, kTitle = 0xFFE8B0FF, kText = 0xFFFFFFFF, kSel = 0xFFE680FF,
                   kSelBar = 0xFFE68038, kDim = 0xFFFFFF80, kLit = 0xFFE680FF, kHint = 0xD8E0E8FF;

struct Out {
    std::vector<hud::Command> cmds;
    hud::Command base(hud::Command::Kind k) {
        hud::Command c;
        c.kind = k;
        c.anchor = hud::Anchor::Left;
        return c;
    }
    void rect(float x, float y, float w, float h, uint32_t rgba) {
        hud::Command c = base(hud::Command::Rect);
        c.x = x, c.y = y, c.w = w, c.h = h, c.rgba = rgba;
        cmds.push_back(std::move(c));
    }
    void text(const char* s, float x, float y, float size, uint32_t rgba) {
        hud::Command c = base(hud::Command::Text);
        c.x = x + size * 0.06f, c.y = y + size * 0.06f, c.size = size, c.rgba = 0x000000C0, c.text = s;  // a shadow first
        cmds.push_back(c);
        c.x -= size * 0.06f, c.y -= size * 0.06f, c.rgba = rgba;
        cmds.push_back(std::move(c));
    }
    void line(float x0, float y0, float x1, float y1, uint32_t rgba, float thick) {
        hud::Command c = base(hud::Command::Line);
        c.x = x0, c.y = y0, c.w = x1 - x0, c.h = y1 - y0, c.rgba = rgba, c.thickness = thick;
        cmds.push_back(std::move(c));
    }
    void ring(float x, float y, float r, uint32_t rgba, float thick) {
        hud::Command c = base(hud::Command::CircleOutline);
        c.x = x, c.y = y, c.size = r, c.rgba = rgba, c.thickness = thick;
        cmds.push_back(std::move(c));
    }
    // a note: an arrow (up, right, down, left) or a ring (neutral), centred on (x, y), `s` high
    void note(int n, float x, float y, float s, uint32_t rgba) {
        const float h = s * 0.5f, t = s * 0.14f, head = s * 0.32f;
        if (n == kNeutral) return ring(x, y, s * 0.28f, rgba, t);
        float dx = 0, dy = 0;
        if (n == kUp) dy = -1;
        else if (n == kDown) dy = 1;
        else if (n == kLeft) dx = -1;
        else dx = 1;
        const float tipx = x + dx * h, tipy = y + dy * h;
        line(x - dx * h, y - dy * h, tipx, tipy, rgba, t);
        // the head: two strokes back from the tip, at 45 degrees
        line(tipx, tipy, tipx - dx * head - dy * head, tipy - dy * head - dx * head, rgba, t);
        line(tipx, tipy, tipx - dx * head + dy * head, tipy - dy * head + dx * head, rgba, t);
    }
};

void draw_locked() {
    using menu_i18n::tr;
    const bool playing = g_feeder.active();
    Out o;
    // what is listed: the menu's entries, or while a song plays that song alone
    int entries[kSongs + 1], n = 0, sel = -1;
    if (playing) {
        entries[n++] = g_feeder.song_index();
        sel = 0;
    } else {
        for (int i = 0; i < g_menu.list.n; i++) entries[n++] = g_menu.list.entry[i];
        sel = g_menu.sel;
    }
    const float h = kPad + kTitleH + n * kRowH + (playing ? 0 : kHintH) + kPad;
    const float y0 = 360 - h * 0.5f;
    o.rect(kX, y0, kW, h, kPanel);
    o.text(tr(playing ? "Playing" : "Songs"), kX + 22, y0 + kPad + 6, 28, kTitle);
    for (int i = 0; i < n; i++) {
        const float y = y0 + kPad + kTitleH + i * kRowH;
        const bool on = i == sel;
        if (on) o.rect(kX + 8, y, kW - 16, kRowH - 4, kSelBar);
        o.text(name_of(entries[i]), kX + 22, y + (kRowH - 4 - kNameSize) * 0.5f, kNameSize, on ? kSel : kText);
        if (entries[i] == kByHand) continue;
        const Song& s = g_songs[entries[i]];
        // the notes, right-aligned, and the time signature before them
        const float right = kX + kW - 24, cy = y + (kRowH - 4) * 0.5f;
        for (int k = 0; k < s.count; k++) {
            const float x = right - (s.count - 1 - k) * kNoteGap;
            const bool lit = playing && g_feeder.phase() != Phase::kMeter && k <= g_feeder.note();
            o.note(s.notes[k], x, cy, kNoteSize, lit ? kLit : on ? kText : kDim);
        }
        char sig[8];
        std::snprintf(sig, sizeof sig, "%d/4", s.beats);
        o.text(sig, right - (s.count - 1) * kNoteGap - 62, y + (kRowH - 4 - 18) * 0.5f, 18, on ? kText : kDim);
    }
    if (!playing) {
        std::string hint = std::string(tr("A Play")) + "     " + tr("B Put away");
        o.text(hint.c_str(), kX + 22, y0 + h - kPad - kHintH + 10, 20, kHint);
    }
    auto& store = hud::store();
    const hud::Handle list = store.begin(kOwner, 2);
    if (!list) return;
    for (auto& c : o.cmds) store.append(kOwner, list, std::move(c));
    store.commit(kOwner, list);
    g_drawn = true;
}
}  // namespace

bool quick_songs() { return g_on.load(std::memory_order_relaxed); }
void set_quick_songs(bool on) {
    g_on.store(on, std::memory_order_relaxed);
    if (on) return;
    std::lock_guard<std::mutex> lk(g_mu);
    g_open = false;  // (a song already playing finishes: the game is mid-bar)
}

// ---- the pad reads (game thread) ----
void quick_songs_pad(input::PadState& p, bool repeat) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_on.load(std::memory_order_relaxed) && !g_open && !g_feeder.active()) return;
    const Link l = read_link(link_address());
    if (l.proc != kProcTactWait || l.mode != kModePlayer) {  // no baton up (or an event's conducting): all forgotten
        if (g_open || g_feeder.active()) LOG("[quick-songs] the baton is down (proc %X, mode %d)", l.proc, l.mode);
        g_open = false;
        g_dismissed = false;
        g_feeder.stop();
        g_feeding.store(false, std::memory_order_relaxed);
        return;
    }
    if (g_feeder.active()) return;  // a song plays: the game's input as it is (B still cancels)
    if (!g_open) {
        if (repeat || g_dismissed || !g_on.load(std::memory_order_relaxed)) return;
        // a fresh raise: nothing conducted yet, no song matched
        if (l.left_prev != kNeutral || l.beat_index != 0 || l.beats_left != 0 || l.match_wait > 0) return;
        const List list = list_for(learned_songs());
        if (!list.n) {
            g_dismissed = true;  // no song learned: the baton as in the original game
            return;
        }
        read_songs();
        g_menu.open(list, g_last_song);
        g_open = true;
        g_prev_a = (p.buttons & kSongsA) != 0;  // a press already held does not play
        LOG("[quick-songs] the list opens: %d songs (save bits %02X)", list.n - 1, learned_songs());
    }
    if (overlay::blocks_input()) return;
    if (std::hypot(p.rx, p.ry) > 0.5f) {  // the right stick: conducting by hand
        close_for_this_raise("the right stick conducts by hand");
        return;
    }
    const bool up = (p.buttons & kSongsUp) || (p.ly > 0.6f && std::fabs(p.ly) > std::fabs(p.lx));
    const bool down = (p.buttons & kSongsDown) || (p.ly < -0.6f && std::fabs(p.ly) > std::fabs(p.lx));
    const bool a = (p.buttons & kSongsA) != 0;
    p.buttons &= ~(kSongsA | kSongsUp | kSongsDown);  // the list's: not the game's
    p.lx = p.ly = 0;
    if (repeat) return;
    MenuIn in;
    in.up = up, in.down = down, in.a = a && !g_prev_a, in.now = now_s();
    g_prev_a = a;
    const int pick = g_menu.input(in);
    if (pick == kByHand) {
        close_for_this_raise("Conduct by hand");
    } else if (pick >= 0) {
        g_open = false;
        g_last_song = pick;
        g_feeder.start(pick, g_songs[pick]);
        g_feeding.store(true, std::memory_order_relaxed);
        const Song& s = g_songs[pick];
        LOG("[quick-songs] plays %s (%d/4, %d notes; the meter now %d/4, %.2f steps a beat)", kNames[pick], s.beats,
            s.count, l.meter, double(l.beat_steps));
    }
}

// ---- the frame boundary (game thread, interp.cpp) ----
void quick_songs_service() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_open || g_feeder.active()) {
        draw_locked();
    } else if (g_drawn) {
        hud::store().drop(kOwner);
        g_drawn = false;
    }
}

void quick_songs_reset() {  // a state load
    std::lock_guard<std::mutex> lk(g_mu);
    g_open = false;
    g_dismissed = false;
    g_feeder.stop();
    g_feeding.store(false, std::memory_order_relaxed);
}
}  // namespace mods

// mDoAud_getTactDirection(stick, previous): procTactWait's two stick reads (1 the meter, 0 the note). While a chosen
// song plays, the song's direction; otherwise the game's own reading.
extern "C" void hook_025E162C(Cpu* c) {
    using namespace mods::songs;
    if (!mods::g_feeding.load(std::memory_order_relaxed)) {
        f_025E162C_orig(c);
        return;
    }
    const int stick = int32_t(c->r[3]);
    int d = -1;
    {
        std::lock_guard<std::mutex> lk(mods::g_mu);
        const Link l = mods::read_link(mods::link_address());
        Result res;
        const Phase before = mods::g_feeder.phase();
        const int note_before = mods::g_feeder.note();
        d = mods::g_feeder.direction(stick, l, &res);
        if (res == Result::kFailed)
            LOG("[quick-songs] %s was not taken by the game (beat %d, meter %d/4): the list comes back",
                kNames[std::max(0, mods::g_feeder.song_index())], l.beat_index, l.meter);
        if (!mods::g_feeder.active()) {
            mods::g_feeding.store(false, std::memory_order_relaxed);
            mods::g_dismissed = false;  // the list comes back once the sticks rest (the pad read)
        }
        if (mods::step_log() && stick == 1 &&
            (mods::g_feeder.phase() != before || mods::g_feeder.note() != note_before || l.judge_wait == 0))
            LOG("[quick-songs] step: phase %d note %d -> %d; beat %d judge %d counter %.1f/%.1f meter %d", int(before),
                note_before, mods::g_feeder.note(), l.beat_index, l.judge_wait, double(l.counter), double(l.beat_steps),
                l.meter);
    }
    if (d < 0) {
        f_025E162C_orig(c);
        return;
    }
    c->r[3] = uint32_t(d);
}
