// SPDX-License-Identifier: MPL-2.0
// (this fork, 2026-12-16) Quick songs: raise the Wind Waker and a list of the songs Link has learned appears; up and
// down choose, A plays, B puts the Wind Waker away (the game's own cancel). Playing a song feeds its notes into the
// game's own conducting, one direction per beat at the game's tempo, in the song's time signature, so the game
// judges the notes, plays the song and does everything it does after a song conducted by hand (the wind compass,
// the Ballad of Gales' warp map, cutscenes, its "nothing happened" where a song does not work). "Conduct by hand"
// closes the list. Research and choices: records/research/quick_songs_plan.md.
//
// This header is pure (no game, no host): quick_songs_test runs it.
//
// The game (USA addresses; the HD decomp's d_a_player_main_07.cpp, JAIZelInst.cpp, m_Do_audio.cpp):
// - daPy_lk_c::procTactWait (0243A094, proc 0x9A) is Link holding the baton up. Each step it reads two
//   directions through mDoAud_getTactDirection(stick, previous) (025E162C): stick 1 (the left stick, at 0243A3B0,
//   previous mProcVar2) holds the time signature, stick 0 (the right stick, at 0243A3C0, previous mProcVar3) the note.
//   Directions: 0 neutral, 1 up, 2 right, 3 down, 4 left. Only procTactWait calls it.
// - The meter: a change to or from 2 or 4 on stick 1 calls JAIZelInst::setBeat (0202A040): 0 -> 3 beats (3/4, 30
//   steps a beat), 4 -> 4 beats (4/4, 25.7 steps), 2 -> 6 beats (6/4, 22.5 steps), and restarts the bar.
// - The notes: the first non-neutral note starts a bar (mProcVar5 == 0): a tick at once, then one every beat
//   (m35A0 counts steps, JAIZelInst::mBeatFrames a beat, m3624 the beats left). Two steps after each tick
//   JAIZelInst::judge (0202A3B4) takes the note held then (mProcVar3) and mProcVar5 goes up by one (back to 0 after
//   the bar). judge compares the last notes with the song table (1018DBB8: 8 rows of {beats, 6 notes, 0xFF end});
//   a learned song (save +0xBD bit, rows 6 and 7 never) gives mProcVar1 = 30 and, 30 steps later,
//   procTactPlay_init: the game's own from there.
// - A neutral note reaches mProcVar3 two steps after the stick goes back (m35A8's debounce); other notes at once.
#pragma once
#include <cstdint>
#include <cstring>

namespace mods::songs {

// ---- the songs ----
enum Note : uint8_t { kNeutral = 0, kUp = 1, kRight = 2, kDown = 3, kLeft = 4 };
constexpr int kSongs = 6;      // the six the player learns (melody numbers 0..5, save bits 0..5)
constexpr int kMaxNotes = 6;
struct Song {
    uint8_t beats = 0;  // 3, 4 or 6
    uint8_t count = 0;  // notes in the song
    uint8_t notes[kMaxNotes] = {};
};
// The game's table (USA 1018DBB8, read from cking.rpx 2026-12-16): melody number order, which is also the save's
// bit order and the order the story teaches them. The runtime reads the game's own table and uses it (this one
// is the fallback, and the tests' reference).
inline constexpr uint8_t kGameRows[kSongs][7] = {
    {3, 1, 4, 2, 0xFF, 0xFF, 0xFF},  // Wind's Requiem: up, left, right (3/4)
    {4, 3, 2, 4, 1, 0xFF, 0xFF},     // Ballad of Gales: down, right, left, up (4/4)
    {4, 4, 0, 2, 0, 0xFF, 0xFF},     // Command Melody: left, neutral, right, neutral (4/4)
    {6, 3, 3, 0, 2, 4, 0},           // Earth God's Lyric: down, down, neutral, right, left, neutral (6/4)
    {6, 1, 1, 3, 2, 4, 2},           // Wind God's Aria: up, up, down, right, left, right (6/4)
    {3, 2, 4, 3, 0xFF, 0xFF, 0xFF},  // Song of Passing: right, left, down (3/4)
};
// English names (the game's own, message.msbt 00457..00462); the menu translates them (menu_i18n_mods.inc)
inline constexpr const char* kNames[kSongs] = {"Wind's Requiem",  "Ballad of Gales", "Command Melody",
                                               "Earth God's Lyric", "Wind God's Aria", "Song of Passing"};

// One row of the game's table as a song; false when it is not one the feeder can play: a known meter, 1..6 notes,
// each a direction, the first not neutral (a bar starts on a note), and no more notes than beats (one bar).
inline bool parse_row(const uint8_t row[7], Song& out) {
    Song s;
    s.beats = row[0];
    if (s.beats != 3 && s.beats != 4 && s.beats != 6) return false;
    int n = 0;
    while (n < kMaxNotes && row[1 + n] != 0xFF) {
        if (row[1 + n] > kLeft) return false;
        s.notes[n] = row[1 + n];
        n++;
    }
    if (n == 0 || n > s.beats || s.notes[0] == kNeutral) return false;
    s.count = uint8_t(n);
    out = s;
    return true;
}
inline Song song(int i) {
    Song s;
    if (i >= 0 && i < kSongs) parse_row(kGameRows[i], s);
    return s;
}

// The left stick's direction (stick 1) that sets a meter: JAIZelInst::setBeat 0 -> 3, 4 -> 4, 2 -> 6
inline uint8_t meter_direction(int beats) { return beats == 4 ? kLeft : beats == 6 ? kRight : kNeutral; }

// ---- the list ----
constexpr int kByHand = -1;  // the last entry: close the list and conduct by hand
struct List {
    int entry[kSongs + 1] = {};
    int n = 0;
};
// The learned songs (save +0xBD, bit i = melody i) in the game's order, then "Conduct by hand". Empty when no song
// is learned: nothing to choose, so no list (the baton is up as in the original game).
inline List list_for(uint8_t learned) {
    List l;
    for (int i = 0; i < kSongs; i++)
        if (learned & (1u << i)) l.entry[l.n++] = i;
    if (l.n) l.entry[l.n++] = kByHand;
    return l;
}

// ---- the menu's input (each full pad read while the list is open) ----
constexpr double kRepeatDelay = 0.40, kRepeatEvery = 0.15;  // a held up / down moves again
struct MenuIn {
    bool up = false, down = false;  // held: the d-pad or the left stick
    bool a = false;                 // A pressed this read (an edge)
    double now = 0;                 // seconds, any steady clock
};
struct Menu {
    List list;
    int sel = 0;
    // a move by up / down (with the hold's repeat); returns the entry A picked this read, or -2 for none
    int input(const MenuIn& in) {
        const int dir = in.up == in.down ? 0 : in.up ? -1 : 1;
        if (dir == 0) {
            held_ = 0;
        } else if (dir != held_) {
            held_ = dir;
            next_ = in.now + kRepeatDelay;
            move(dir);
        } else if (in.now >= next_) {
            next_ = in.now + kRepeatEvery;
            move(dir);
        }
        if (in.a && list.n > 0) return list.entry[sel];
        return -2;
    }
    void move(int dir) {
        if (list.n <= 0) return;
        sel = (sel + dir + list.n) % list.n;  // wraps
    }
    // opening: the song played last time is chosen again when it is still in the list
    void open(const List& l, int last_song) {
        list = l;
        sel = 0;
        held_ = 0;
        for (int i = 0; i < l.n; i++)
            if (l.entry[i] == last_song && last_song != kByHand) sel = i;
    }

private:
    int held_ = 0;
    double next_ = 0;
};

// ---- the feeder ----
// Link's conducting state as procTactWait sees it at the start of a step (the hook's first call, stick 1)
struct Link {
    int proc = 0;              // mCurProc (+0x65F0): 0x9A while the baton is up
    int mode = 0;              // mProcVar6 (+0x69C0): -1 when the player raised it
    int beat_index = 0;        // mProcVar5 (+0x6920): notes judged in this bar
    int judge_wait = -1;       // mProcVar0 (+0x6916): steps to the next judge, -1 none
    int match_wait = 0;        // mProcVar1 (+0x6918): > 0 a song matched (the wait before it plays)
    int right_prev = 0;        // mProcVar2 (+0x691A): the meter stick's direction
    int left_prev = 0;         // mProcVar3 (+0x691C): the note stick's direction
    float counter = 0;         // m35A0 (+0x69F8): steps into the beat
    uint32_t beats_left = 0;   // m3624 (+0x6A7C): beats left in the bar
    int meter = 3;             // JAIZelInst::mBeat (mTact +7)
    float beat_steps = 30;     // JAIZelInst::mBeatFrames (mTact +0x18)
};
constexpr int kProcTactWait = 0x9A;
constexpr int kModePlayer = -1;
// A note goes on the stick this many steps before its beat's tick (a player leads the beat a little; a neutral
// note needs 2 steps to register, the judge comes 2 steps after the tick)
constexpr float kLeadSteps = 4;
constexpr int kTimeoutSteps = 8 * 30;  // nothing moved on for 8 s (the longest song is under 5 s): give up

enum class Phase : uint8_t { kOff, kMeter, kNotes, kJudged };
enum class Result : uint8_t { kRunning, kStopped, kFailed };

class Feeder {
public:
    bool active() const { return phase_ != Phase::kOff; }
    int song_index() const { return index_; }
    int note() const { return k_; }  // the note on the stick now
    Phase phase() const { return phase_; }
    const Song& song() const { return song_; }

    void start(int index, const Song& s) {
        index_ = index;
        song_ = s;
        phase_ = Phase::kMeter;
        k_ = 0;
        steps_ = 0;
        last_beat_index_ = -1;
    }
    void stop() { phase_ = Phase::kOff; }

    // The hook's call for `stick` (1 first, then 0, once each per step); `l` Link now. Returns the direction to give
    // the game, or -1: the game's own reading of the stick. `result`: kFailed when the feeder gave up this call.
    int direction(int stick, const Link& l, Result* result = nullptr) {
        if (result) *result = Result::kRunning;
        if (phase_ == Phase::kOff) return -1;
        if (l.proc != kProcTactWait || l.mode != kModePlayer) {  // the baton went down, an event took over
            phase_ = Phase::kOff;
            if (result) *result = Result::kStopped;
            return -1;
        }
        if (stick == 1 && !step(l)) {
            phase_ = Phase::kOff;
            if (result) *result = Result::kFailed;
            return -1;
        }
        if (stick == 1) return meter_direction(song_.beats);
        return phase_ == Phase::kMeter ? int(kNeutral) : int(song_.notes[k_]);
    }

private:
    // once a step (the stick-1 call); false: give up (the bar ended without the game taking the song, or it hung)
    bool step(const Link& l) {
        if (++steps_ > kTimeoutSteps) return false;
        const uint8_t want = meter_direction(song_.beats);
        if (phase_ == Phase::kMeter) {
            // the meter is the song's, no bar is under way and the note stick is at rest (the first note must be a
            // change of direction to start a bar): the first note can start one
            if (l.meter == song_.beats && l.right_prev == want && l.left_prev == kNeutral && l.beat_index == 0 &&
                l.beats_left == 0 && l.judge_wait < 0) {
                phase_ = Phase::kNotes;
                k_ = 0;
                last_beat_index_ = 0;
                steps_ = 0;
            }
            return true;
        }
        if (l.meter != song_.beats) return false;  // the meter changed under the song
        if (phase_ == Phase::kJudged) return false;  // called again after the last judge: no match
        if (l.beat_index != last_beat_index_) {
            // a judge: the next index, or 0 after the bar's last note
            if (l.beat_index == 0) {
                if (k_ != song_.count - 1) return false;
                phase_ = Phase::kJudged;
                last_beat_index_ = 0;
                return true;  // (a match stops procTactWait's input before the next step: no more calls)
            }
            if (l.beat_index != last_beat_index_ + 1) return false;
            last_beat_index_ = l.beat_index;
            steps_ = 0;
        }
        // the next note goes on the stick once the one before was judged, a little before its tick
        if (k_ + 1 < song_.count && l.beat_index == k_ + 1 && l.counter + 1.0f + kLeadSteps >= l.beat_steps) k_++;
        return true;
    }

    Phase phase_ = Phase::kOff;
    Song song_;
    int index_ = -1;
    int k_ = 0;
    int steps_ = 0;
    int last_beat_index_ = -1;
};

}  // namespace mods::songs
