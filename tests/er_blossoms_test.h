// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: the price of a death (src/er/coop/blossoms.h), frame by frame, with the loads between.
#include "../src/er/coop/blossoms.h"

#include <cstdio>

namespace blossoms_test {
using coop::blossoms::Does;
using coop::blossoms::kMost;
using coop::blossoms::Rule;
using coop::blossoms::Seen;

inline int g_bad = 0;
inline void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_bad < 10) std::printf("  line %d: %s\n", line, what);
}
#define BLOSSOM(x) check((x), #x, __LINE__)

struct Player {
    Rule rule;
    Seen s;
    int given = 0, withered = 0;
    Player() { s.session = s.stands = true, run(1); }
    void run(double seconds) {
        for (const double end = s.now + seconds; s.now < end; s.now += 1.0 / 60) {
            switch (rule.tick(s)) {
                case Does::Nothing: break;
                case Does::Give: BLOSSOM(s.stands && s.session && s.held < kMost), ++s.held, ++given; break;
                case Does::Wither: BLOSSOM(s.stands && s.held > 0), s.held = 0, ++withered; break;
            }
        }
    }
    void falls() {
        ++s.falls;
        s.stands = s.kept = s.anew = false;
        run(4);
    }
    void rises(bool anew = false) {  // the reload goes, a load, and we stand
        (anew ? s.anew : s.kept) = true;
        run(8);
        s.stands = true;
        run(3);
    }
    void dies(bool anew = false) { falls(), rises(anew); }
    void rest() { rule.world_put_back(), run(1); }
};

inline int run() {
    g_bad = 0;
    for (int n = 0; n <= kMost; ++n) BLOSSOM(coop::blossoms::rate(n) > 0.999f - 0.1f * static_cast<float>(n) && coop::blossoms::rate(n) < 1.001f - 0.1f * static_cast<float>(n));
    BLOSSOM(coop::blossoms::rate(-1) == 1.0f && coop::blossoms::rate(9) == 0.5f);
    {  // one for each death, up to five; a rest takes them all, once
        Player p;
        for (int i = 1; i <= 8; ++i) p.dies(), BLOSSOM(p.s.held == (i < kMost ? i : kMost));
        BLOSSOM(p.given == kMost && p.withered == 0);
        p.rest();
        BLOSSOM(p.s.held == 0 && p.withered == 1);
        p.rest(), p.run(30);
        BLOSSOM(p.withered == 1);
        p.dies();
        BLOSSOM(p.s.held == 1);
    }
    {  // given when we stand again, not while we are down or in the load
        Player p;
        p.falls();
        p.s.kept = true;
        p.run(60);
        BLOSSOM(p.given == 0);
        p.s.stands = true;
        p.run(0.02);
        BLOSSOM(p.given == 1);
    }
    {  // the whole team falls, or nobody is with us: they wither, and that death costs none
        Player p;
        p.dies(), p.dies();
        p.dies(true);
        BLOSSOM(p.s.held == 0 && p.withered == 1 && p.given == 2);
        p.dies(true);
        BLOSSOM(p.s.held == 0 && p.withered == 1 && p.given == 2);
    }
    {  // the team beats a boss: while we are down it costs none, before and after it does
        Player p;
        p.rule.boss_beaten(), p.run(0.02);
        p.dies();
        BLOSSOM(p.s.held == 1);
        p.falls();
        p.rule.boss_beaten();
        p.rises();
        BLOSSOM(p.s.held == 1);
        p.rule.boss_beaten(), p.run(0.02);
        p.dies();
        BLOSSOM(p.s.held == 2);
        p.falls();
        p.s.kept = true, p.run(5), p.rule.boss_beaten();  // (in the load too)
        p.rises();
        BLOSSOM(p.s.held == 2);
    }
    {  // he and we fall in the same frame
        Player p;
        p.rule.boss_beaten();
        p.run(0.02);  // (a frame before: that one costs)
        p.dies();
        BLOSSOM(p.s.held == 1);
        p.rule.boss_beaten();
        ++p.s.falls, p.s.stands = p.s.kept = false;
        p.run(4);
        p.rises();
        BLOSSOM(p.s.held == 1);
    }
    {  // somebody rests while we are down: ours wither when we stand, and the death before that rest costs none
        Player p;
        p.dies();
        p.falls();
        p.rule.world_put_back();
        p.rises();
        BLOSSOM(p.s.held == 0 && p.given == 1 && p.withered == 1);
        p.falls();
        p.rule.world_put_back();  // (we had none)
        p.rises();
        BLOSSOM(p.s.held == 0 && p.given == 1 && p.withered == 1);
        p.dies();
        BLOSSOM(p.s.held == 1);
    }
    {  // a fight at a sign: nobody pays for a fall in it
        Player p;
        p.dies();
        p.s.at_sign = true;
        p.falls();
        p.s.at_sign = false;  // (let out before we stand)
        p.rises();
        BLOSSOM(p.s.held == 1);
        p.dies();
        BLOSSOM(p.s.held == 2);
    }
    {  // DeathDebuffs off: a death gives none; those of the Death Knell wither all the same
        Player p;
        p.s.pays = false;
        p.dies(), p.dies();
        BLOSSOM(p.s.held == 0);
        p.s.held = 1;
        p.dies();
        BLOSSOM(p.s.held == 1);
        p.rest();
        BLOSSOM(p.s.held == 0);
    }
    {  // the session ends: they last three seconds more. One that begins anew counts its deaths from nothing
        Player p;
        p.dies(), p.dies();
        p.s.session = false;
        p.run(2.5);
        BLOSSOM(p.s.held == 2);
        p.s.stands = false;  // (the way home)
        p.run(10);
        BLOSSOM(p.s.held == 2);
        p.s.stands = true;
        p.run(0.1);
        BLOSSOM(p.s.held == 0 && p.withered == 1);
        p.s.falls = 0, p.s.kept = false, p.s.session = true;
        p.run(5);
        BLOSSOM(p.s.held == 0 && p.given == 2);
        p.dies();
        BLOSSOM(p.s.held == 1);
    }
    {  // we fall as the session ends, and alone: neither costs one; a character that is loaded with some loses them
        Player p;
        p.falls();
        p.s.session = false;
        p.s.falls = 0;
        p.rises(true);
        BLOSSOM(p.given == 0);
        p.s.held = 3;
        p.run(1);
        BLOSSOM(p.s.held == 0);
    }
    {  // a break of a second in the session is none
        Player p;
        p.dies();
        p.s.session = false, p.run(1);
        p.s.session = true, p.run(5);
        BLOSSOM(p.s.held == 1 && p.given == 1);
    }
    return g_bad;
}

}  // namespace blossoms_test
