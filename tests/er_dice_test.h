// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: the Spiritcaller Snail's dice (src/er/coop/dice.h) between several games. His five scripts, line by line as
// m30_03's file has them (tools/check_event_lists.py holds that), run in every game, each at its own frame rate; the flags travel by
// the game's packets, in order from one game to another and not between three. One game runs him: its scripts alone carry him.
// What a script writes goes through the co-op's own rules, as worldflags.cpp asks them. The hooks themselves: tests/er/flagwire_test.cpp.
#include "../src/er/coop/dice.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

namespace dice_test {

namespace dice = coop::dice;

constexpr uint32_t kFrom = 30032822, kThere = 30032839;  // the flags: 822 whole, 823 to 834 the places, 839
constexpr int kPlaces = 12;
constexpr double kNever = 1e9;

struct Setup {
    std::vector<int> fps{60, 60};
    double way = 0.03, shake = 0.002;  // one way, in seconds
    bool mend = true;
    int turns = 14;                    // so often he vanishes
    int late = -1;                     // this game's player comes at the 5th turn, with a copy of the flags
    bool fell = false;                 // ... they were in it before, and their own world's flags of the moment were cleared (the host)
    int gone = -1;                     // this game leaves, so long after the 5th vanishing
    double gone_after = 0;
    int next = -1;                     // this game runs him from then on
    double next_at = 0;                // so long after the 5th vanishing
    int invader = -1;                  // this game is an invader's: not its own world
    bool carries_first = false;        // 30032838 runs before 30032821 in a frame: which one does was not read
    bool lost = false;                 // the fight is lost after the 7th turn: all load, he is whole again
};
struct Came {
    int turns = 0, moved = 0, other = 0;  // below nine tenths, from the second on: he went; to the other half
    int last = 0, last_moved = 0;         // of the last three
    int none = 0;                         // games that ended without any place
    int apart = 0;                        // turns, but for the 5th, a second after which the games did not all have the same flags
    int not_one = 0;                      // ... or had them, and not one place and 839
    int answers_change = 0;               // left out when it was asked behind the change, and not before it
    int told_whole = 0;                   // "above nine tenths" said by a game that came late
};

struct Packet {
    double at;
    uint32_t flag;
    bool on;
};
struct Game {
    double t = 0, dt = 0;
    std::array<bool, 18> f{};
    std::vector<std::pair<double, double>> effect;  // the vanishing, as this game has it on him
    std::vector<Packet> in;
    std::vector<double> last;                       // from each game: its latest packet
    std::vector<std::pair<double, int>> carried;    // when, to which place
    bool here = true, own_world = true;
    int throwing = 0, carrying = 0;                 // 30032821, 30032838: 0 waits, 1 until the effect is over
    bool below = false;                             // 30032845 has run
    double mist = 0;                                // 30032810 runs then
    size_t looked = 0;                               // the turns whose flags are in `seen`
    std::vector<std::array<bool, 18>> seen;
};

class Fight {
public:
    Fight(const Setup& s, unsigned seed) : s_(s), dice_(seed) {
        const auto part = [this] { return std::uniform_real_distribution<double>(0, 1)(dice_); };
        for (int fps : s.fps) {
            Game g;
            g.dt = 1.0 / fps, g.t = part() * g.dt;
            g.last.assign(s.fps.size(), 0);
            games_.push_back(g);
        }
        double t = 10;
        for (int i = 0; i < s.turns; ++i) turns_.push_back(t), t += 3 + 2 * part();
        end_ = t;
        if (s.late >= 0) games_[s.late].here = s.fell, games_[s.late].mist = kNever;
        if (s.invader >= 0) games_[s.invader].own_world = false;
        for (double& at : turns_) vanish(&at);
    }
    Came run() {
        bool lost = false, late = false;
        for (;;) {
            size_t who = 0;
            for (size_t i = 1; i < games_.size(); ++i) if (games_[i].t < games_[who].t) who = i;
            Game& g = games_[who];
            if (g.t >= end_) break;
            if (s_.gone == int(who) && g.t >= turns_[4] + s_.gone_after) g.here = false;
            if (s_.late >= 0 && !late && g.t >= turns_[4] + 1) comes_late(), late = true;
            if (s_.lost && !lost && g.t >= turns_[6] + 1) all_load(), lost = true;
            if (g.here) step(int(who));
            g.t += g.dt;
        }
        return count();
    }

private:
    int runner(double t) const { return s_.next >= 0 && t >= turns_[4] + s_.next_at ? s_.next : 0; }
    // By the last sharing-out, as each game knows it: the owner of the block (game 0) at once, the others a packet later. Of one who
    // has left it is known half a second later.
    int runner_for(int who, double t) const { return runner(t - (s_.gone == 0 ? 0.5 : who ? s_.way : 0)); }
    // His health at that time, in thousandths: below nine tenths from the 1st turn on; whole again after a lost fight, for two turns.
    dice::Boss boss(double t) const {
        const bool whole = t < 5 || (s_.lost && t >= turns_[6] + 1 && t < turns_[8] + 1);
        return {whole ? 1000 : 700, 1000, false};
    }
    // The effect of vanishing. The runner's scripts see it at `at`; it left a frame before what they then write. There for its
    // length; at the others for a frame, and for its length where the animation has come so far by then.
    void vanish(double* turn) {
        constexpr double kLong = 0.0667;
        const int r = runner(*turn);
        const Game& runs = games_[r];
        const double at = *turn = runs.t + std::ceil((*turn - runs.t) / runs.dt) * runs.dt;
        std::normal_distribution<double> shake(0, s_.shake);
        for (size_t i = 0; i < games_.size(); ++i) {
            const double comes = at - runs.dt + 0.004 + s_.way + std::abs(shake(dice_));
            if (int(i) == r) games_[i].effect.push_back({at - 0.0001, at + kLong});
            else games_[i].effect.push_back({comes, comes + (dice_() % 2 ? games_[i].dt : kLong)});
        }
        if (s_.next >= 0 && s_.next_at > 0 && s_.next_at < kLong && turn == &turns_[4]) {
            games_[s_.next].effect.push_back({at + s_.next_at, at + kLong + s_.way});
        }
    }
    static bool vanished(const Game& g) {
        return std::any_of(g.effect.begin(), g.effect.end(), [&g](const auto& e) { return e.first <= g.t && g.t < e.second; });
    }
    void tell(int who, uint32_t flag, bool on) {
        std::normal_distribution<double> shake(0, s_.shake);
        for (size_t i = 0; i < games_.size(); ++i) {
            Game& to = games_[i];
            if (int(i) == who || !to.here) continue;
            const double at = std::max(games_[who].t + 0.004 + s_.way + std::abs(shake(dice_)), to.last[who]);
            to.last[who] = at;
            to.in.push_back({at, flag, on});
        }
    }
    // 2003[63] and [69] tell everybody, 2003[17] does not; what the co-op makes of it is worldflags.cpp's way.
    void write(int who, uint32_t event, uint32_t flag, bool on, bool tells) {
        Game& g = games_[who];
        const auto him = [&](uint32_t) {
            dice::Boss b = boss(g.t);
            b.anothers = runner_for(who, g.t) != who;
            return b;
        };
        const auto is_on = [&g](uint32_t f) { return bool{g.f[f - kFrom]}; };
        if (s_.mend && dice::left_out(event, flag, on, him, is_on)) return;
        bool& now = g.f[flag - kFrom];
        const bool changed = now != on;
        now = on;
        if (s_.mend && dice::left_out(event, flag, on, him, is_on)) ++answers_change_;  // (asked again before it is told)
        if (who == s_.late && flag == kFrom && on && boss(g.t).health < 900) ++told_whole_;
        if (tells) tell(who, flag, on);
        else if (s_.mend && changed && dice::to_be_told(event, flag, on)) tell(who, flag, on);
    }
    static int place(const Game& g) {  // the first that is on, -1 none
        for (int i = 0; i < kPlaces; ++i) if (g.f[1 + i]) return i;
        return -1;
    }
    void step(int who) {
        Game& g = games_[who];
        std::stable_sort(g.in.begin(), g.in.end(), [](const Packet& a, const Packet& b) { return a.at < b.at; });
        size_t n = 0;
        for (; n < g.in.size() && g.in[n].at <= g.t; ++n) g.f[g.in[n].flag - kFrom] = g.in[n].on;
        g.in.erase(g.in.begin(), g.in.begin() + n);
        const bool below = boss(g.t).health < 900;
        while (g.looked < turns_.size() && g.t >= turns_[g.looked] + 1) g.seen.push_back(g.f), ++g.looked;
        if (!g.own_world) return;  // each of them ends or waits at its question for the own world
        if (g.mist <= g.t) {  // 30032810
            g.mist = kNever;
            for (uint32_t f = kFrom; f <= kThere; ++f) write(who, 30032810, f, false, true);
            write(who, 30032810, kFrom, true, true);
            write(who, 30032810, kThere, true, true);
        }
        if (s_.carries_first) carries(who);
        throws(who, below);
        if (!s_.carries_first) carries(who);
        if (!g.below && below) {  // 30032845
            g.below = true;
            write(who, 30032845, kFrom, false, true);
            write(who, 30032845, kFrom + kPlaces, true, true);
        }
    }
    void throws(int who, bool below) {  // 30032821
        Game& g = games_[who];
        if (g.throwing == 0 && vanished(g) && g.f[17]) {
            const int at = place(g);
            if (below && !g.f[0] && at >= 0) {
                for (uint32_t f = kFrom + 1; f <= kFrom + kPlaces; ++f) write(who, 30032821, f, false, true);
                const uint32_t half = at < 6 ? 6 : 0;
                write(who, 30032821, kFrom + 1 + half + dice_() % 6, true, false);
                write(who, 30032821, kThere, false, true);
            }
            g.throwing = 1;
        } else if (g.throwing == 1 && !vanished(g)) {
            g.throwing = 0;
        }
    }
    void carries(int who) {  // 30032838
        Game& g = games_[who];
        if (g.carrying == 0 && vanished(g) && !g.f[17] && place(g) >= 0) {
            const bool whole = g.f[0];
            if (!whole) g.carried.push_back({g.t, place(g)});  // the warp: only the runner's counts (count)
            write(who, 30032838, kThere, true, true);
            if (whole) write(who, 30032838, kFrom, false, true);
            g.carrying = 1;
        } else if (g.carrying == 1 && !vanished(g)) {
            g.carrying = 0;
        }
    }
    void comes_late() {
        Game& g = games_[s_.late];
        if (!s_.fell) g.looked = 5, g.seen.assign(5, {});
        g.here = true, g.below = false, g.throwing = g.carrying = 0, g.in.clear();
        g.f = s_.fell ? std::array<bool, 18>{} : games_[s_.late ? 0 : 1].f;
        g.mist = g.t + 1.5;
    }
    void all_load() {
        for (Game& g : games_) g.f = {}, g.in.clear(), g.below = false, g.throwing = g.carrying = 0, g.mist = g.t + 1;
    }
    Came count() const {
        Came c;
        int before = kPlaces - 1;
        const size_t after_loss = s_.lost ? 9 : 1;
        for (size_t i = 0; i < turns_.size(); ++i) {
            const Game& r = games_[runner(turns_[i] + 0.07)];
            int to = -1;
            for (const auto& [t, p] : r.carried) {
                if (t >= turns_[i] - 0.02 && t < turns_[i] + 0.2 + s_.way) to = p;
            }
            const bool counts = i >= 1 && (i < 7 || i > after_loss);
            if (counts) {
                ++c.turns, c.moved += to >= 0 && to != before, c.other += to >= 0 && (to < 6) != (before < 6);
                if (i + 3 >= turns_.size()) ++c.last, c.last_moved += to >= 0 && to != before;
            }
            if (to >= 0) before = to;
        }
        for (const Game& g : games_) c.none += g.here && g.own_world && place(g) < 0;
        for (size_t i = 1; i < turns_.size(); ++i) {  // (from the 2nd on: all have been below nine tenths for a while)
            if (i == 4 || (s_.lost && i >= 6 && i <= after_loss)) continue;
            const Game* first = nullptr;
            bool apart = false, one = true;
            for (size_t n = 0; n < games_.size(); ++n) {
                const Game& g = games_[n];
                if (!g.here || g.seen.size() <= i || (int(n) == s_.late && i <= 4)) continue;
                if (!first) first = &g;
                apart = apart || g.seen[i] != first->seen[i];
                one = one && g.seen[i][17] && !g.seen[i][0] && std::count(g.seen[i].begin() + 1, g.seen[i].begin() + 1 + kPlaces, true) == 1;
            }
            c.apart += apart, c.not_one += !apart && !one;
        }
        c.answers_change = answers_change_;
        c.told_whole = told_whole_;
        return c;
    }

    Setup s_;
    std::mt19937 dice_;
    std::vector<Game> games_;
    std::vector<double> turns_;
    double end_ = 0;
    int told_whole_ = 0, answers_change_ = 0;
};

inline Came many(const Setup& s) {
    Came all;
    for (unsigned seed = 1; seed <= 30; ++seed) {
        const Came c = Fight(s, seed).run();
        all.turns += c.turns, all.moved += c.moved, all.other += c.other, all.last += c.last, all.last_moved += c.last_moved;
        all.none += c.none, all.told_whole += c.told_whole, all.apart += c.apart, all.not_one += c.not_one;
        all.answers_change += c.answers_change;
    }
    return all;
}

inline int run(bool all = false) {  // how many failed; all: every row is printed
    int failed = 0;
    // `at_least`: in so many of a hundred turns he goes to another place, over the whole fight and in its last three turns.
    const auto one = [&failed, all](const char* what, Setup s, double at_least, double last) {
        const Came now = many(s);
        s.mend = false;
        const Came was = many(s);
        const double moved = 100.0 * now.moved / now.turns, end = 100.0 * now.last_moved / now.last;
        const bool good = moved >= at_least && end >= last && !now.none && !now.told_whole && !now.apart && !now.not_one && !now.answers_change;
        if (all || !good) {
            std::printf("\n   %s%-46s moves %5.1f of 100 (last three %5.1f; other half %5.1f), games apart %d, not one place %d, %d%d%d   without: %4.1f (%4.1f), %d, %d",
                        good ? "" : "FAILED ", what, moved, end, 100.0 * now.other / now.turns, now.apart, now.not_one, now.none, now.told_whole,
                        now.answers_change, 100.0 * was.moved / was.turns, 100.0 * was.last_moved / was.last, was.apart, was.not_one);
        }
        failed += !good;
        return was;
    };
    const auto is = [&one](const char* what, Setup s, double at_least, double last) {
        const Came was = one(what, s, at_least, last);
        s.carries_first = true;
        one("... carried first", s, at_least, last);
        return was;
    };
    Setup s;
    // As it was: he stays where he is. If this ever goes well without the rule, the model has lost what it is for.
    const Came was = is("two games", s, 99.9, 99.9);
    failed += 100.0 * was.moved / was.turns >= 20;
    s.fps = {240, 60};
    is("he is run at 240, a friend has 60", s, 99.9, 99.9);
    s.fps = {60, 240};
    is("... and the other way round", s, 99.9, 99.9);
    s.fps = {30, 60};
    is("30 and 60", s, 99.9, 99.9);
    s.fps = {240, 60, 144}, s.way = 0.06, s.shake = 0.006;
    is("three games, a long way", s, 99.9, 99.9);
    s = {};
    s.next = 1;
    for (double at : {0.004, 0.018, 0.03, 0.05, 3.0}) {
        s.next_at = at;
        char what[80];
        std::snprintf(what, sizeof(what), "another game runs him %.0f ms into the 5th", at * 1000);
        is(what, s, 90, 99.9);
    }
    s = {};
    for (double at : {0.0, 0.02, 0.05, 0.12}) {
        for (int who : {0, 1}) {
            s.gone = who, s.gone_after = at, s.next = who ? -1 : 1, s.next_at = at;
            char what[80];
            std::snprintf(what, sizeof(what), "%s leaves %.0f ms into the 5th", who ? "a friend" : "who runs him", at * 1000);
            is(what, s, 90, 99.9);
        }
    }
    s = {};
    s.late = 1;
    const Came late = is("a friend comes late", s, 99.9, 99.9);
    failed += !late.told_whole;
    s.fps = {60, 144, 60}, s.late = 2;
    is("... to two others", s, 99.9, 99.9);
    s.fell = true;
    is("one who fell comes back, flags cleared", s, 99.9, 99.9);
    s = {};
    s.fps = {60, 60, 60}, s.invader = 2;
    is("an invader looks on", s, 99.9, 99.9);
    s = {};
    s.lost = true, s.turns = 16;
    is("the fight is lost, and begun again", s, 99.9, 99.9);
    s.fps = {240, 60, 144};
    is("... by three", s, 99.9, 99.9);

    // The rule by itself.
    const auto check = [&failed](bool good, const char* what) {
        if (!good) std::printf("\n   FAILED: %s\n", what), ++failed;
    };
    const auto asks = [](uint32_t event, uint32_t flag, bool on, dice::Boss him, uint32_t is_on = 0) {
        return dice::left_out(event, flag, on, [&](uint32_t e) { return e == 30030800 ? him : dice::Boss{}; }, [&](uint32_t f) { return f == is_on; });
    };
    check(asks(30032810, 30032822, true, {899, 1000}), "late below nine tenths: left out");
    check(!asks(30032810, 30032822, true, {900, 1000}), "at nine tenths: as the game does it");
    check(!asks(30032810, 30032822, true, {}), "he is not here: as the game does it");
    check(!asks(30032810, 30032822, true, {-1, 1000}), "his health is not known: as the game does it");
    check(!asks(30032810, 30032839, true, {2000000000, 2147483647}) && asks(30032810, 30032839, true, {1900000000, 2147483647}), "large numbers");
    check(!asks(30032810, 30032822, true, {1000, 1000, true}), "whoever begins the fight need not run him");
    check(asks(30032821, 30032823, false, {100, 1000, true}) && asks(30032838, 30032839, true, {100, 1000, true}), "another runs him");
    check(!asks(30032821, 30032823, false, {100, 1000}) && !asks(30032838, 30032839, true, {100, 1000}), "we run him, or nobody does");
    check(!asks(30032890, 30032822, true, {100, 1000, true}), "not the script of the knights");
    check(!asks(30032845, 30032834, true, {100, 1000, true}) && !asks(30032845, 30032834, true, {100, 1000}, 30032834), "the first place, in any game");
    check(asks(30032845, 30032834, true, {100, 1000}, 30032825) && !asks(30032845, 30032822, false, {100, 1000}, 30032825), "... not beside another one");
    check(!asks(30032810, 30032812, true, {100, 1000, true}) && !asks(30032821, 30032840, true, {100, 1000, true}), "no other flag");
    for (uint32_t f = 30032800; f < 30032900; ++f) {
        const bool a_place = f >= 30032823 && f <= 30032834;
        check(dice::to_be_told(30032821, f, true) == a_place && !dice::to_be_told(30032821, f, false) && !dice::to_be_told(30032845, f, true),
              "told: the twelve places, on, by the one script that throws");
    }
    return failed;
}

}  // namespace dice_test
