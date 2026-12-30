// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: a parry of an enemy that another player's game runs (src/er/coop/parries.h). One game runs a boss, the
// others see it late; its blows can be parried for a thirtieth to a fifteenth of a second (c4350's own seconds). A player
// parries on their own screen. As in the game, a game that sees a teammate's copy parry in that moment counts it by itself.
#include "../src/er/coop/parries.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <random>
#include <vector>

namespace parries_test {

using namespace coop::parries;
using coop::timeact::Motion;
using Say = Swings::Say;

constexpr uint64_t kFoe = 0x1000000A'3C2C2400;

struct Blow {
    int number;
    float length;
    std::vector<float> open;  // where it can be parried, for kOpen seconds each
};
constexpr float kOpen = 1.0f / 30;
inline const std::vector<Blow>& blows() {
    static const std::vector<Blow> all = {
        {1003000, 1.2f, {0.600f}}, {1003001, 1.4f, {0.733f}}, {1003008, 0.9f, {0.367f}}, {1003009, 2.6f, {0.933f, 1.433f, 2.100f}},
        {1003010, 1.5f, {}}, {1003000, 0.8f, {0.600f}}, {1003000, 1.2f, {0.600f}},
    };
    return all;
}

struct Duel {
    int games = 2;        // 0 runs the enemy; 1 (and 2) parry
    double way = 0.03;    // one way
    double fps = 60;
    double lag = 0;       // the copy's motions begin so much later still (the game's own smoothing)
    double copy = 1e9;    // the runner sees the parrier's copy parry so long after the parry itself; more: not at all
    bool mend = true;
    bool both = false;    // two players parry the same blow
    int needs = 1;        // so many parries stagger it
    double hands = -1;    // in the middle of a parry the enemy goes to the last game
    double after = -1;    // ... at the next parry after this time, so long after the runner has counted it
    double end = 60;
    double rate = 1.0;    // of the blows that can be parried, so many are
};
struct Came {
    int parried = 0;      // blows parried by a player, on their own screen
    int counted = 0;      // ... that the enemy has taken
    int twice = 0;        // blows that counted more than once
    int staggers = 0;
    double latest = 0;    // the longest time from the parry to its count
};

inline Came play(const Duel& d, unsigned seed) {
    // The enemy as its runner plays it: one motion after the other; a parry that counts ends in a stagger.
    struct Part {
        double begun;
        int number;
        float length;
        std::vector<float> open;
        int counted = 0;
        double first_parry = -1;
        bool cut = false;
    };
    std::vector<Part> parts;  // the runner's own time
    std::mt19937 dice(seed);
    const auto random = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(dice); };
    const double dt = 1 / d.fps;
    Came came;
    struct Game {
        Swings swings;
        Asked asked;
        std::deque<Asked::Parry> in;     // came = when it arrives
        std::vector<std::pair<size_t, float>> done;  // this player's parries
        std::vector<std::pair<double, size_t>> sees;  // a copy's parry seen by the runner, by itself
    };
    std::vector<Game> game(static_cast<size_t>(d.games));
    int left = d.needs;
    bool answers = false;  // the next motion answers a parry that was not the last
    double given = -1;
    size_t runner = 0;
    double next = 0.5;
    bool stagger_next = false;
    const auto marks = [&](size_t i) { return parts[i].counted > 0; };
    const auto count = [&](size_t part, double now) {
        if (++parts[part].counted > 1) return void(++came.twice);
        ++came.counted;
        came.latest = std::max(came.latest, now - parts[part].first_parry);
        if (--left <= 0) {
            left = d.needs;
            stagger_next = true;
            next = now;  // its script staggers at once
            ++came.staggers;
        } else if (d.needs > 1) {
            answers = true;
            next = now;
        }
        if (d.after >= 0 && given < 0 && now > 5) given = now + d.after;
    };
    // What the enemy does at a time of the runner's, as seen `late` later.
    const auto at = [&](double t, size_t* part) {
        for (size_t i = parts.size(); i-- > 0;) {
            if (t >= parts[i].begun) return *part = i, Motion{parts[i].number, static_cast<float>(t - parts[i].begun)};
        }
        return Motion{};
    };
    const auto open = [&](size_t part, float second) {
        for (const float o : parts[part].open) {
            if (second + dt > o && second < o + kOpen) return true;  // (an event that began or ended within the frame counts)
        }
        return false;
    };
    for (double now = 0; now < d.end; now += dt) {
        if (now >= next) {
            if (stagger_next) {
                parts.push_back({now, 8500, 1.5f, {}});
                stagger_next = answers = false;
            } else if (answers) {
                parts.push_back({now, 20001, 0.8f, {}});
                answers = false;
            } else if (!parts.empty() && parts.back().number != 0 && random(0, 1) < 0.3) {
                parts.push_back({now, 0, static_cast<float>(random(0.1, 1.0)), {}});
            } else {
                const Blow& b = blows()[static_cast<size_t>(random(0, static_cast<double>(blows().size()) - 0.001))];
                parts.push_back({now, b.number, b.length, b.open});
            }
            next = now + parts.back().length;
        }
        if (given >= 0 && now >= given && runner == 0) runner = game.size() - 1;
        for (size_t g = 0; g < game.size(); ++g) {
            Game& me = game[g];
            const double late = g == runner ? 0 : d.way + d.lag;
            size_t part = 0;
            Motion m = at(now - late, &part);
            const bool can = m.number >= 0 && open(part, m.second);
            // the first frame of a motion that follows another: its number, and the old one's second
            if (part && parts[part].begun > now - late - dt) m.second += static_cast<float>(parts[part].begun - parts[part - 1].begun);
            // our player parries on this screen
            if (m.number > 0 && can && g != 0 && (g == 1 || d.both) && random(0, 1) < d.rate &&
                std::none_of(me.done.begin(), me.done.end(), [&](const auto& x) { return x.first == part; })) {
                me.done.push_back({part, m.second});
                if (parts[part].first_parry < 0) parts[part].first_parry = now, ++came.parried;
                if (g == runner) {
                    if (!parts[part].counted) count(part, now);
                } else {
                    for (size_t to = 0; d.mend && to < game.size(); ++to) {
                        if (to != g) game[to].in.push_back({g, kFoe, m, now + d.way});
                    }
                    if (d.copy < 1) game[runner].sees.push_back({now + d.copy, part});
                    if (d.hands >= 0 && now > d.hands && runner == 0) runner = game.size() - 1;
                }
            }
            if (m.number < 0) continue;
            // the runner sees the copy's parry by itself, if the blow can still be parried there
            for (const auto& [when, which] : me.sees) {
                if (g == runner && now >= when && now < when + dt && which == part && can && !parts[part].counted) count(part, now);
            }
            me.swings.see(kFoe, m, can, g == runner && marks(part), now, m.number == 20001);
            while (!me.in.empty() && me.in.front().came <= now) {
                me.asked.add(me.in.front());
                me.in.pop_front();
            }
            for (const Asked::Answer& a : me.asked.settle(&me.swings, [&](uint64_t) { return g == runner; }, [](uint64_t) { return false; }, now)) {
                if (a.say != Say::Parried) continue;
                // the swing it names, by its number and time (the test knows it by itself)
                size_t which = parts.size();
                double least = 1e9;
                for (size_t i = 0; i < parts.size(); ++i) {
                    const double off = std::fabs(parts[i].begun + a.parry.motion.second - (a.parry.came - d.way - d.way - d.lag));
                    if (parts[i].number == a.parry.motion.number && off < least) least = off, which = i;
                }
                if (which < parts.size()) count(which, now);
            }
        }
    }
    return came;
}

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("  PARRIES: %s\n", what);
    };
    const auto duels = [&](const char* what, const Duel& d, double latest) {
        Came all;
        for (unsigned seed = 1; seed <= 60; ++seed) {
            const Came c = play(d, seed);
            all.parried += c.parried, all.counted += c.counted, all.twice += c.twice, all.staggers += c.staggers;
            all.latest = std::max(all.latest, c.latest);
        }
        char s[200];
        std::snprintf(s, sizeof(s), "%s: of %d parries %d counted, %d of them twice, the latest after %.0f ms; %d staggers", what, all.parried,
                      all.counted, all.twice, all.latest * 1000, all.staggers);
        // (one or two at the end of the time are still on their way)
        check(all.parried > 500 && all.parried - all.counted <= 60 && !all.twice && all.latest < latest, s);
    };
    Duel d;
    {   // the game alone: only what the runner sees by itself, and that is next to nothing with 30 ms
        Duel old;
        old.mend = false, old.copy = 0.05;
        int parried = 0, counted = 0;
        for (unsigned seed = 1; seed <= 60; ++seed) {
            const Came c = play(old, seed);
            parried += c.parried, counted += c.counted;
        }
        check(parried > 500 && counted * 5 < parried, "without our part hardly a parry counts");
    }
    duels("30 ms", d, 0.06);
    d.way = 0.1;
    duels("200 ms ping", d, 0.13);
    d.lag = 0.1;
    duels("200 ms ping, and the copy is late", d, 0.13);
    d.fps = 30, d.way = 0.05;
    duels("30 frames", d, 0.12);
    d = Duel{}, d.way = 0.005, d.copy = 0.012;
    duels("one network: the runner sees it too", d, 0.05);
    d = Duel{}, d.games = 3, d.both = true;
    duels("two players parry the same blow", d, 0.06);
    d = Duel{}, d.needs = 3;
    duels("a boss that takes three", d, 0.06);
    d = Duel{}, d.games = 3, d.hands = 10;
    duels("it changes hands as it is parried", d, 0.09);
    for (double after = 0; after < 0.2; after += 0.05) {
        d = Duel{}, d.games = 3, d.needs = 3, d.after = after;
        duels("a boss that takes three changes hands just after one", d, 0.06);
    }

    // One by one.
    constexpr double dt = 1.0 / 60;
    struct Line {
        Swings s;
        double now = 100;
        void motion(int number, double from, double to, double open = -1, bool parried = false) {
            for (double t = from; t < to; t += dt, now += dt) {
                s.see(kFoe, {number, static_cast<float>(t)}, open >= 0 && t >= open && t < open + kOpen, parried && t > open + kOpen, now);
            }
        }
        Say ask(int number, double second) { return s.ask(kFoe, {number, static_cast<float>(second)}, now); }
    };
    {
        Line l;
        l.motion(1003000, 0, 0.7, 0.6);
        check(l.ask(1003000, 0.61) == Say::Parried, "in the blow");
        check(l.ask(1003000, 0.3) == Say::Shut, "a second of it that cannot be parried");
        check(l.ask(1003001, 0.6) == Say::Unknown && l.s.ask(kFoe + 1, {1003000, 0.61f}, l.now) == Say::Unknown, "a blow, an enemy that we have not seen");
        l.motion(1003001, 0, 0.3, 0.733);
        check(l.ask(1003000, 0.61) == Say::Parried, "the next blow has begun");
        check(l.ask(1003001, 0.74) == Say::Wait, "that one has not come so far");
        l.motion(1003001, 0.3, 0.6, 0.733);
        check(l.ask(1003000, 0.61) == Say::Late, "too long ago");
    }
    {  // a chained blow's first frame has the old blow's second
        Line l;
        l.motion(1003000, 0, 1.08, 0.84);
        l.s.see(kFoe, {1003001, 1.08f}, false, false, l.now);
        check(l.ask(1003001, 0.96) == Say::Wait && l.ask(1003000, 0.85) == Say::Parried, "in that frame: wait, and the old blow is known");
        l.now += dt;
        l.motion(1003001, 0.01, 0.8, 0.733);
        check(l.ask(1003001, 0.74) == Say::Parried, "that frame was no swing");
        l.motion(1003002, 0, 0.1), l.motion(1003003, 0, 0.1);
        check(l.ask(1003000, 0.85) == Say::Late, "... and takes no other's place");  // (Unknown: it is forgotten)
    }
    {
        Line l;
        l.motion(1003000, 0, 0.7, 0.6), l.motion(1003000, 0, 0.2, 0.6);
        check(l.ask(1003000, 0.61) == Say::Parried, "the same blow has begun anew: the one before it");
        l.motion(8000, 0, 0.1);
        check(l.ask(1003000, 0.61) == Say::Struck, "somebody has struck it out of the blow since");
    }
    {
        Line l;
        l.motion(1003000, 0, 0.7, 0.6), l.motion(8500, 0, 0.2);
        check(l.ask(1003000, 0.61) == Say::Already, "it staggers of a parry already");
        l = Line{};
        l.motion(1003000, 0, 0.7, 0.6), l.motion(1003001, 0, 0.2, 0.733), l.motion(8500, 0, 0.1);
        check(l.ask(1003000, 0.61) == Say::Already, "... also when it was the next blow that was parried");
        l = Line{};
        l.motion(1003000, 0, 0.7, 0.6, true);
        check(l.ask(1003000, 0.61) == Say::Already, "the game has marked the swing as parried");
        l.s.see(kFoe, {1003000, 0}, false, true, l.now);  // (the mark can stand for a frame longer)
        l.motion(1003000, 0, 0.61, 0.6);
        l.s.see(kFoe, {1003000, 0.62f}, true, false, l.now);
        check(l.ask(1003000, 0.61) == Say::Parried, "... and the next one is not");
        l.s.done(kFoe, {1003000, 0.61f}, l.now);
        check(l.ask(1003000, 0.61) == Say::Already, "carried out once");
    }
    {   // a word that waits: until the blow has come so far, and no longer than its patience
        Line l;
        Asked a;
        l.motion(1003000, 0, 0.45, 0.6);
        a.add({7, kFoe, {1003000, 0.61f}, l.now});
        const auto ours = [](uint64_t) { return true; };
        const auto free = [](uint64_t) { return false; };
        check(a.settle(&l.s, ours, free, l.now).empty(), "it waits");
        l.motion(1003000, 0.45, 0.65, 0.6);
        const auto said = a.settle(&l.s, ours, free, l.now);
        check(said.size() == 1 && said[0].say == Say::Parried && said[0].parry.from == 7, "... and counts when the blow is there");
        check(a.settle(&l.s, ours, free, l.now).empty() && l.ask(1003000, 0.61) == Say::Already, "... once");
        a.add({7, kFoe, {1003009, 0.93f}, l.now});
        check(a.settle(&l.s, ours, free, l.now + 0.2).empty() && a.settle(&l.s, ours, free, l.now + 0.4).size() == 1, "a blow that never comes is dropped");
        a.add({7, kFoe, {1003000, 0.61f}, l.now});
        check(a.settle(&l.s, free, free, l.now + 0.4).empty() && a.settle(&l.s, ours, free, l.now + 0.4).empty(),
              "of an enemy that another game runs we say nothing");
    }
    {   // a friend has just begun a critical hit on it
        Line l;
        Asked a;
        const auto yes = [](uint64_t) { return true; };
        l.motion(1003000, 0, 0.7, 0.6);
        a.add({7, kFoe, {1003000, 0.61f}, l.now});
        const auto said = a.settle(&l.s, yes, yes, l.now);
        check(said.size() == 1 && said[0].say == Say::Held, "nothing during a throw or a critical hit");
    }
    {   // the first answers of a boss that takes more than one parry
        Line l;
        l.motion(1003000, 0, 0.7, 0.6), l.s.see(kFoe, {20001, 0}, false, false, l.now, true);
        check(l.ask(1003000, 0.61) == Say::Already, "it answers a parry already");
        l = Line{};
        l.motion(1003000, 0, 0.7, 0.6), l.s.see(kFoe, {20001, 0}, false, false, l.now);
        check(l.ask(1003000, 0.61) == Say::Parried, "... and with an enemy that has no such answers it is an attack");
        using namespace coop::timeact;
        check(answer(20001) && answer(5020035) && !answer(20023) && !answer(20033) && !answer(3024), "the answers' numbers");
    }
    return failed;
}

}  // namespace parries_test
