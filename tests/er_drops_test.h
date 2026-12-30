// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: the one-time rewards and the bosses' runes (src/er/coop/drops.h) in the games of a host and two guests,
// with the game's own scripts paying whoever is near.
#include "../src/er/coop/drops.h"

#include <cstdio>
#include <random>

namespace drops_test {

using namespace coop::drops;

constexpr Row kRows[] = {{1, 101}, {2, 102}, {3, 103}, {4, 104}, {5, 105}, {5, 106}, {6, 107}, {7, 107}};
constexpr size_t kCount = sizeof(kRows) / sizeof(kRows[0]);
constexpr int kBosses = 8;  // the flags 1 to 7

struct World {
    struct Player {
        bool in = false, loading = false, near_it = true;
        std::set<uint32_t> marks, before;  // lots they have had, in their own world; the flags that were on when they came
        std::map<uint32_t, int> times;     // how often each lot came
        int runes = 0;
        Watch watch;
        Runes sums;
        std::vector<std::pair<double, uint32_t>> scripts;  // an award that runs at that time
    } p[3];
    std::set<uint32_t> flags;  // of the host's world
    double now = 0;

    void got(Player& a, uint32_t lot) {
        if (a.marks.insert(lot).second) ++a.times[lot];
    }
    void comes(int i) {
        Player& a = p[i];
        a.in = true;
        if (i) a.before = flags;  // (at home nothing was before us: worldflags::before_us)
        i ? a.watch.begin_as_guest() : a.watch.begin();
        a.sums.begin();
    }
    void leaves(int i) {
        Player& a = p[i];
        a.watch.end(kRows, kCount, [&](uint32_t lot) { got(a, lot); });
        a.in = false;
    }
    // A boss falls: whoever is near and not in a load is paid by their own game, five seconds later at most.
    void falls(uint32_t flag, double script) {
        if (!flags.insert(flag).second) return;
        for (Player& a : p) {
            if (!a.in || a.loading || !a.near_it) continue;
            for (const Row& r : kRows) {
                if (r.flag == flag) a.scripts.push_back({now + script, r.lot});
            }
            if (a.sums.ours(flag)) {
                a.runes += 1000;
                for (Player& b : p) {
                    if (&b != &a && b.in) b.sums.told(flag, 1000, now);
                }
            }
        }
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) {
            now += 0.25;
            for (Player& a : p) {
                for (size_t i = 0; i < a.scripts.size();) {
                    if (a.scripts[i].first > now) {
                        ++i;
                        continue;
                    }
                    got(a, a.scripts[i].second);
                    a.scripts.erase(a.scripts.begin() + static_cast<long>(i));
                }
                uint32_t boss = 0;
                int runes = 0;
                if (!a.loading && a.sums.next(now, &boss, &runes)) a.runes += runes;
                if (!a.in || a.loading) continue;
                a.watch.look(kRows, kCount, now, [&](uint32_t f) { return flags.count(f) != 0; }, [&](uint32_t f) { return a.before.count(f) != 0; },
                             [&](uint32_t lot) { got(a, lot); });
            }
        }
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("FAILED: %s\n", what);
    };
    {
        World w;
        w.flags = {1};
        w.comes(0);
        w.run(20);
        w.comes(1);
        w.run(20);
        check(w.p[0].marks.empty() && w.p[1].marks.empty(), "what was done before is paid to nobody");
        w.p[0].near_it = false;  // the guest kills it far from the host
        w.falls(2, 0);
        w.run(5);
        check(w.p[1].times[102] == 1 && w.p[1].runes == 1000 && !w.p[0].marks.count(102), "who was there is paid at once");
        w.run(5);
        check(w.p[0].times[102] == 1 && w.p[0].runes == 1000, "the host far away has it eight seconds later");
        w.run(60);
        check(w.p[0].times[102] == 1 && w.p[1].times[102] == 1 && w.p[1].runes == 1000, "and nobody twice");
        w.p[1].loading = true;
        w.p[0].near_it = true;
        w.falls(5, 5);
        w.run(30);
        check(w.p[1].runes == 1000, "nothing in a load");
        w.p[1].loading = false;
        w.run(12);
        check(w.p[1].times[105] == 1 && w.p[1].times[106] == 1 && w.p[1].runes == 2000, "but after it, with both lots of the flag");
        w.comes(2);
        w.run(20);
        check(w.p[2].marks.empty() && w.p[2].runes == 0, "who comes later gets nothing for it");
        w.p[2].near_it = false;
        w.falls(3, 0);
        w.run(2);
        w.leaves(2);
        w.run(20);
        check(w.p[2].times[103] == 1 && w.p[2].runes == 1000, "who leaves right after it is not forgotten");
    }
    {   // its flag was on when the host's world opened, and is put back while it is open
        World w;
        w.flags = {1};
        w.comes(0);
        w.run(20);
        w.flags.clear();
        w.run(1);
        w.p[0].near_it = false;
        w.comes(1);
        w.falls(1, 0);
        w.run(20);
        check(w.p[0].times[101] == 1, "a boss that is there again pays the host far away like any other");
    }
    {   // two flags with one lot, and one who has had it in their own world
        World w;
        w.comes(0);
        w.comes(1);
        w.run(1);
        w.p[1].marks.insert(107);
        w.p[0].near_it = w.p[1].near_it = false;
        w.falls(6, 0);
        w.run(20);
        w.falls(7, 0);
        w.run(20);
        check(w.p[0].times[107] == 1 && w.p[1].times[107] == 0, "one lot, once");
    }
    {   // the word first, our own game after it
        Runes r;
        uint32_t boss = 0;
        int runes = 0;
        r.told(9, 500, 0);
        check(!r.next(7, &boss, &runes) && r.next(8, &boss, &runes) && runes == 500, "due after eight seconds");
        check(!r.ours(9), "then our own game pays no more");
        r.told(9, 500, 20);
        check(!r.next(40, &boss, &runes), "nor does a second word");
        r.begin();
        check(r.ours(9), "in the next session it may");
    }
    {   // a newcomer hears of two bosses: one fell before they came, one after
        Runes r;
        uint32_t boss = 0;
        int runes = 0;
        r.told(9, 500, 0);
        r.told(10, 700, 1);
        check(r.bosses() == std::vector<uint32_t>{9, 10}, "both are owed as long as nobody knows better");
        check(r.leave_out([](uint32_t b) { return b == 9; }) == 1 && r.owed() == 1, "the first is not theirs");
        check(r.next(20, &boss, &runes) && boss == 10 && runes == 700 && !r.next(40, &boss, &runes), "the second is, once");
        check(r.ours(9), "their own game may still pay the first");
    }
    std::mt19937 rng{3};
    long paid = 0;
    for (int seed = 0; seed < 500; ++seed) {
        World w;
        const auto roll = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
        w.comes(0);
        w.run(1);
        std::set<uint32_t> owed[3];
        int runes[3] = {};
        for (int i = 0; i < 40; ++i) {
            const int who = roll(3);
            World::Player& a = w.p[who];
            switch (roll(5)) {
                case 0: if (who && !a.in) w.comes(who); break;
                case 1: a.loading = !a.loading; break;
                case 2: a.near_it = !a.near_it; break;
                default: {
                    const uint32_t flag = 1 + static_cast<uint32_t>(roll(kBosses - 1));
                    if (w.flags.count(flag)) break;
                    bool somebody = false;
                    for (const auto& b : w.p) somebody = somebody || (b.in && !b.loading && b.near_it);
                    if (!somebody) break;
                    for (int k = 0; k < 3; ++k) {
                        if (!w.p[k].in) continue;
                        runes[k] += 1000;
                        for (const Row& r : kRows) {
                            if (r.flag == flag) owed[k].insert(r.lot);
                        }
                    }
                    w.falls(flag, roll(6));
                }
            }
            w.run(roll(40) / 4.0);
        }
        for (auto& a : w.p) a.loading = false;
        w.run(12);
        for (int k = 0; k < 3; ++k) {
            bool once = w.p[k].marks == owed[k];
            for (const auto& [lot, n] : w.p[k].times) once = once && n <= 1;
            check(once, "everybody has each reward of their time there, once");
            check(w.p[k].runes == runes[k], "and each boss's runes once");
            paid += static_cast<long>(w.p[k].marks.size());
        }
    }
    check(paid > 2000, "the random runs do something");
    return failed;
}

}  // namespace drops_test
