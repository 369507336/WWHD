// Quick songs (mods/quick_songs.h): the list and the menu, and the feeder against a model of the game's conducting
// (daPy_lk_c::procTactWait's input and beat part, JAIZelInst::setBeat / reset / judge, transcribed from the HD decomp:
// d_a_player_main_07.cpp 0243A094, JAIZelInst.cpp 0202A040 / 02029F10 / 0202A3B4) with the game's own song table.
// Every song is played to the game's match, in its meter, at the game's tempo (and at twice as many steps a beat,
// as a 60-step logic would count), a song the save does not have is refused by the game and the feeder gives up,
// and the baton put away stops it. No game files.
#include "mods/quick_songs.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace mods::songs;

namespace {
// the game's 8 rows (1018DBB8), rows 6 and 7 never match a player's free conducting
const uint8_t kAllRows[8][7] = {
    {3, 1, 4, 2, 0xFF, 0xFF, 0xFF}, {4, 3, 2, 4, 1, 0xFF, 0xFF}, {4, 4, 0, 2, 0, 0xFF, 0xFF}, {6, 3, 3, 0, 2, 4, 0},
    {6, 1, 1, 3, 2, 4, 2},          {3, 2, 4, 3, 0xFF, 0xFF, 0xFF}, {3, 1, 3, 2, 0xFF, 0xFF, 0xFF},
    {4, 1, 2, 4, 3, 0xFF, 0xFF},
};

// JAIZelInst, the parts procTactWait uses
struct Inst {
    int beat = 3;
    float beat_frames = 30;
    float rate = 1;  // steps a beat x this (2: a 60-step logic)
    uint8_t judged[6] = {};
    int n = 0;
    void reset() { beat = 3, beat_frames = 30 * rate, n = 0; }
    void set_beat(int r) {
        if (r == 0) beat = 3, beat_frames = 30.0f * rate;
        else if (r == 2) beat = 6, beat_frames = 30.0f * 0.75f * rate;
        else if (r == 4) beat = 4, beat_frames = 30.0f * 0.85714f * rate;
    }
    int judge(int beat_index, int cpos) {
        if (cpos >= 5) return -2;
        if (beat_index == 0) n = 0;
        if (n < 6) judged[n++] = uint8_t(cpos);
        else {
            for (int i = 0; i < 5; i++) judged[i] = judged[i + 1];
            judged[5] = uint8_t(cpos);
        }
        if (n < beat) return -1;
        for (int m = 0; m < 8; m++) {
            if (beat != kAllRows[m][0]) continue;
            int j = 1;
            for (int k = n - beat; k < n; k++) {
                if (judged[k] != kAllRows[m][j]) break;
                j++;
            }
            if (j == 7 || kAllRows[m][j] == 0xFF) return m;
        }
        return -1;
    }
};

// procTactWait's state and step (no ship, no GamePad touch, the cancel left out)
struct Game {
    Inst inst;
    uint8_t learned = 0x3F;
    int proc = kProcTactWait, mode = kModePlayer;
    int v0 = -1, v1 = -30, v2 = 0, v3 = 0, v5 = 0, v7 = -1;
    float m35A0 = 0, m35A4 = 0, m35A8 = 0;
    uint32_t m3624 = 0;
    int played = -1;  // procTactPlay_init's song
    // what was on the note stick at each step, and the steps of the ticks and judges (tests)
    std::vector<int> ticks, judges, judged_notes;
    int stepno = 0;

    Link link() const {
        Link l;
        l.proc = proc, l.mode = mode, l.beat_index = v5, l.judge_wait = v0, l.match_wait = v1, l.right_prev = v2,
        l.left_prev = v3, l.counter = m35A0, l.beats_left = m3624, l.meter = inst.beat, l.beat_steps = inst.beat_frames;
        return l;
    }
    template <class Dir>
    void step(Dir dir) {
        stepno++;
        if (proc != kProcTactWait) return;
        if (v1 > 0) {
            if (--v1 == 0) {
                played = v7;
                proc = 0x9B;  // procTactPlay_init
            }
            return;
        }
        if (v1 < -1) v1++;
        const int right = dir(1, v2), left = dir(0, v3);
        const bool count = m3624 != 0;
        if (count) m35A0 += 1;
        if (right != v2) {
            const float w = m35A4;
            if (!(w > 0) || right != 0) {
                if (v2 == 4 || v2 == 2 || right == 4 || right == 2) {
                    inst.reset();
                    inst.set_beat(right);
                    v5 = 0, m35A0 = 0, m3624 = 0, v0 = -1;
                }
                v2 = right;
                if (v2 != 0) m35A4 = 2;
            } else {
                m35A4 = w - 1;
            }
        } else if (v2 != 0) {
            m35A4 = 2;
        }
        bool beat_set = false;
        float cnt = 0, beat = 0;
        if (left != v3) {
            const float w = m35A8;
            if (!(w > 0) || left != 0) {
                v3 = left;
                if (v3 != 0) {
                    m35A8 = 2;
                    if (v5 == 0) {
                        m3624 = uint32_t(inst.beat);
                        cnt = m35A0 = inst.beat_frames;
                        beat = inst.beat_frames;
                        beat_set = true;
                    }
                }
            } else {
                cnt = m35A0;
                m35A8 = w - 1;
                beat = inst.beat_frames;
                beat_set = true;
            }
        } else if (v3 != 0) {
            m35A8 = 2;
        }
        if (!beat_set) cnt = m35A0, beat = inst.beat_frames;
        if (!(cnt < beat)) {
            ticks.push_back(stepno);
            v0 = 3;
            m35A0 = m35A0 - inst.beat_frames;
            if (m3624 != 0) m3624--;
        }
        int p0 = v0;
        if (p0 >= 0) {
            if (p0 > 0) v0 = --p0;
            if (p0 == 0) {
                judges.push_back(stepno);
                judged_notes.push_back(v3);
                v7 = inst.judge(v5, v3);
                v5++;
                if (!(v5 < inst.beat)) v5 = 0;
                v0 = -1;
                const int j = v7;
                if (j >= 0 && j != 6 && j != 7 && (learned & (1u << j))) {
                    v1 = 0x1E;
                    m35A0 = 0;
                } else {
                    v7 = -1;
                }
            }
        }
    }
};

struct Run {
    int played = -1;
    Result result = Result::kRunning;
    int steps = 0;
    Game game;
};
Run play(int index, uint8_t learned, float rate = 1, int start_meter_dir = 0, int put_away_at = -1) {
    Run r;
    Game& g = r.game;
    g.learned = learned;
    g.inst.rate = rate;
    g.inst.reset();
    if (start_meter_dir) {  // the player held the meter stick before choosing (set as the game would)
        g.inst.set_beat(start_meter_dir);
        g.v2 = start_meter_dir;
    }
    Feeder f;
    f.start(index, song(index));
    for (int s = 0; s < 2000 && g.proc == kProcTactWait; s++) {
        if (s == put_away_at) {  // B: procWait (the baton goes down); the runtime's next look at Link tells the feeder
            g.proc = 0;
            Result res;
            f.direction(1, g.link(), &res);
            r.result = res;
            break;
        }
        g.step([&](int stick, int) {
            Result res;
            const int d = f.direction(stick, g.link(), &res);
            if (res != Result::kRunning) r.result = res;
            return d < 0 ? 0 : d;  // the player's own sticks rest
        });
        if (!f.active() && r.result == Result::kRunning && g.proc == kProcTactWait && g.v1 <= 0) break;
    }
    r.played = g.played;
    r.steps = g.stepno;
    return r;
}
}  // namespace

int main() {
    // ---- the table ----
    for (int i = 0; i < kSongs; i++) {
        Song s;
        assert(parse_row(kGameRows[i], s));
        assert(s.count == s.beats);  // every song fills one bar
        assert(s.notes[0] != kNeutral);
    }
    {
        Song s;
        const uint8_t bad_meter[7] = {5, 1, 2, 0xFF, 0xFF, 0xFF, 0xFF};
        const uint8_t bad_first[7] = {3, 0, 2, 3, 0xFF, 0xFF, 0xFF};
        const uint8_t too_long[7] = {3, 1, 2, 3, 4, 0xFF, 0xFF};
        const uint8_t bad_dir[7] = {3, 1, 9, 3, 0xFF, 0xFF, 0xFF};
        assert(!parse_row(bad_meter, s) && !parse_row(bad_first, s) && !parse_row(too_long, s) && !parse_row(bad_dir, s));
    }
    assert(meter_direction(3) == kNeutral && meter_direction(4) == kLeft && meter_direction(6) == kRight);

    // ---- the list ----
    {
        List l = list_for(0);
        assert(l.n == 0);  // nothing learned: no list
        l = list_for(0x3F);
        assert(l.n == 7 && l.entry[0] == 0 && l.entry[5] == 5 && l.entry[6] == kByHand);
        l = list_for(0x21);  // Wind's Requiem and the Song of Passing
        assert(l.n == 3 && l.entry[0] == 0 && l.entry[1] == 5 && l.entry[2] == kByHand);
        l = list_for(0xC0 | 0x02);  // bits 6 and 7 are not songs
        assert(l.n == 2 && l.entry[0] == 1 && l.entry[1] == kByHand);
    }
    // ---- the menu ----
    {
        Menu m;
        m.open(list_for(0x3F), -1);
        assert(m.sel == 0);
        MenuIn in;
        in.now = 0;
        in.down = true;
        assert(m.input(in) == -2 && m.sel == 1);  // a press moves once
        in.now = 0.2;
        m.input(in);
        assert(m.sel == 1);  // held: not before the repeat delay
        in.now = 0.41;
        m.input(in);
        assert(m.sel == 2);
        in.now = 0.50;
        m.input(in);
        assert(m.sel == 2);
        in.now = 0.57;
        m.input(in);
        assert(m.sel == 3);  // then every 0.15 s
        in.down = false;
        in.now = 0.6;
        m.input(in);
        in.up = true;
        for (int i = 0; i < 4; i++) {
            in.now += 1;
            in.up = !in.up;
            m.input(in);
        }
        assert(m.sel == 1);  // two presses up
        in.up = in.down = true;  // both: nothing
        in.now += 1;
        m.input(in);
        assert(m.sel == 1);
        in.up = in.down = false;
        in.a = true;
        assert(m.input(in) == 1);  // A picks the Ballad of Gales
        // wraps both ways
        Menu w;
        w.open(list_for(0x01), -1);  // Wind's Requiem, Conduct by hand
        MenuIn u;
        u.up = true;
        w.input(u);
        assert(w.sel == 1 && w.list.entry[w.sel] == kByHand);
        u.up = false;
        w.input(u);
        u.down = true;
        w.input(u);
        assert(w.sel == 0);
        // reopening selects the song played last, when it is still there
        Menu r;
        r.open(list_for(0x3F), 4);
        assert(r.sel == 4);
        r.open(list_for(0x0F), 4);
        assert(r.sel == 0);
    }

    // ---- the feeder against the game ----
    for (float rate : {1.0f, 2.0f}) {
        for (int i = 0; i < kSongs; i++) {
            Run r = play(i, 0x3F, rate);
            const Song s = song(i);
            if (r.played != i) {
                std::printf("song %d at %.0fx: played %d (result %d)\n", i, rate, r.played, int(r.result));
                return 1;
            }
            assert(r.result == Result::kRunning);
            // the notes judged are the song's, one a beat at the game's tempo
            const Game& g = r.game;
            assert(int(g.judged_notes.size()) == s.count);
            for (int k = 0; k < s.count; k++) assert(g.judged_notes[k] == s.notes[k]);
            assert(int(g.ticks.size()) == s.count);
            const float beat = (s.beats == 3 ? 30.0f : s.beats == 4 ? 30.0f * 0.85714f : 22.5f) * rate;
            for (size_t k = 1; k < g.ticks.size(); k++) {
                const float gap = float(g.ticks[k] - g.ticks[k - 1]);
                assert(std::fabs(gap - beat) <= 1.0f);
            }
            std::printf("%-18s %d/4 at %.0fx: played after %d steps (%d ticks)\n", kNames[i], s.beats, rate, r.steps,
                        int(g.ticks.size()));
        }
    }
    // the player held the left stick for 6/4 and chose a 3/4 song: the meter goes back first
    {
        Run r = play(0, 0x3F, 1, 2);
        assert(r.played == 0);
        r = play(3, 0x3F, 1, 4);  // 4/4 held, a 6/4 song
        assert(r.played == 3);
    }
    // a song the save does not have: the game plays nothing, the feeder gives up after the bar
    {
        Run r = play(2, 0x3F & ~0x04);
        assert(r.played == -1 && r.result == Result::kFailed);
    }
    // B during the song: the baton goes down, the feeder stops
    {
        Run r = play(4, 0x3F, 1, 0, 40);
        assert(r.played == -1 && r.result == Result::kStopped);
    }
    // another mode (an event's conducting, the teaching): the feeder never drives it
    {
        Feeder f;
        f.start(0, song(0));
        Link l;
        l.proc = kProcTactWait;
        l.mode = 0;
        Result res;
        assert(f.direction(1, l, &res) == -1 && res == Result::kStopped && !f.active());
    }
    std::printf("quick_songs_test: all passed\n");
    return 0;
}
