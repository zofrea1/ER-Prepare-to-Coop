// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/owngraces.h: a guest's own last grace over visits, deaths, travels and the title, as the
// game's code of 2.7.2.0 does them, with saves at any moment. What must hold: every save has the character's own grace, a
// load never has a place of another map, and no character ever gets another one's.
#include "../src/er/coop/owngraces.h"

#include <cstdio>
#include <random>

namespace graces_test {

using coop::deaths::Graces;
using coop::deaths::OwnGraces;

struct Game {
    std::mt19937 rng;
    unsigned seed;
    long* ends;
    int failed = 0, t = 0;

    // GameMan
    Graces live;
    bool own_world = true, in_game = true, loading = false;
    // a load: when the world's byte changes, when the place is looked up, when it ends (in ticks)
    int turns = 0, looks = 0, done = 0;
    bool to_own = true, by_grace = false;
    int32_t map = 0;

    bool over = false;     // the session is gone, or the player goes
    int who = 0;           // the character
    Graces truth[2];       // each one's own last grace
    OwnGraces own;

    Game(unsigned s, long* e) : rng(s), seed(s), ends(e) {
        truth[0] = {1001, 1, 2001};
        truth[1] = {1002, 1, 2002};
        live = truth[0];
    }
    int rnd(int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); }
    bool one_in(int n) { return rnd(1, n) == 1; }
    void fail(const char* what) {
        if (++failed <= 3) std::printf("FAILED (graces, seed %u, tick %d): %s\n", seed, t, what);
    }

    void save() {
        const Graces saved = own.guards(!own_world) ? own.own() : live;
        if (saved != truth[who]) fail("a save has another grace than the character's own");
        ++ends[2];
    }
    void rest(bool at_home) {
        live = {at_home ? 1100 + rnd(0, 50) : 5000 + rnd(0, 50), 1, static_cast<uint32_t>(rnd(6000, 6050))};
        if (at_home) truth[who] = live;
    }
    // A load that is asked for now. By the grace (a death): its map is that of the last grace as it is now.
    void load(bool into_own, bool grace) {
        loading = true;
        to_own = into_own;
        by_grace = grace;
        map = live.respawn;
        turns = t + rnd(2, 30);
        looks = turns + rnd(1, 30);
        done = looks + rnd(1, 30);
    }
    // One frame: the game's part, and ours as deaths.cpp's see_the_end has it.
    void tick() {
        ++t;
        if (loading) {
            in_game = t >= looks && in_game;
            if (t == turns) own_world = to_own, in_game = false;
            if (t == looks) {
                in_game = true;
                if (by_grace && live.respawn != map) fail("the load looks for a place of another map");
            }
            if (t >= done) loading = false;
        }
        OwnGraces::Now now;
        now.live = live;
        now.own_world = own_world;
        now.in_game = in_game;
        now.loading = loading;
        now.over = over;
        if (own.tick(now)) {
            if (loading) fail("written during a load");
            if (!in_game) fail("written without a character");
            live = own.own();
        }
        if (one_in(20)) save();
    }
    void ticks(int n) {
        while (n-- > 0) tick();
    }
    void through() {
        while (loading) tick();
    }

    void at_home() {
        for (int n = rnd(0, 4); n > 0; --n) {
            ticks(rnd(1, 40));
            if (one_in(2)) rest(true);
            if (one_in(4)) {  // travels to a grace
                rest(true);
                load(true, false);
                through();
            }
            if (one_in(4)) {  // dies
                load(true, true);
                through();
            }
        }
        ticks(rnd(1, 5));
    }
    void to_the_title() {
        // The character's save on the way, then no character, then the in-game step's end.
        over = true;
        ticks(rnd(1, 30));
        save();
        in_game = false;
        ticks(rnd(0, 5));
        own_world = true;
        ticks(rnd(1, 30));
        own.end();
        ticks(rnd(1, 30));
        ++ends[1];
        // Another character, or the same one again.
        who = rnd(0, 1);
        live = truth[who];
        over = false;
        load(true, false);
        through();
    }
    void visit() {
        over = false;
        own.begin(true, live);
        for (int n = rnd(0, 60); n > 0; --n) {  // while the host is asked: still at home, and free
            tick();
            if (one_in(30)) rest(true);
        }
        if (one_in(6)) {  // it comes to nothing
            own.end();
            return ticks(rnd(1, 20));
        }
        load(false, false);
        if (one_in(6)) {  // the host is lost while we load
            ticks(rnd(1, 20));
            over = true;
        }
        through();
        if (!over) {
            ticks(rnd(0, 3));
            live.respawn = 5000, live.flag = static_cast<uint8_t>(rnd(0, 1));  // the host's last grace is taken
        }
        for (int n = over ? 0 : rnd(0, 6); n > 0; --n) {
            ticks(rnd(1, 60));
            const int what = rnd(1, 3);
            if (what == 1) rest(false);
            if (what == 2) rest(false), load(false, false);  // a travel in the host's world
            if (what == 3) load(false, true);                // a death there
            if (one_in(8)) ticks(rnd(1, 20)), over = true;   // (perhaps the session ends in the load)
            through();
            if (over) break;
        }
        ticks(rnd(0, 20));
        if (one_in(3)) return to_the_title();
        over = true;
        // Five seconds more in the host's world; whatever the player can do there.
        for (int n = rnd(1, 300); n > 0; --n) {
            tick();
            if (one_in(100)) {
                rest(false);
                ++ends[3];
            }
            if (one_in(400)) return to_the_title();
            if (one_in(300)) {  // travels by the map: into our own world
                rest(false);
                load(true, false);
                break;
            }
            if (one_in(300)) {  // dies: in our own world at our own last grace
                tick();
                load(true, true);
                if (map != truth[who].respawn) fail("a death on the way home rises at the host's grace");
                break;
            }
        }
        if (!loading) tick(), load(true, false);
        const bool early = one_in(2);
        through();
        if (early) own.end();
        tick();
        if (live != truth[who]) fail("at home, and the last grace is not our own");
        own.end();
        over = false;
        ++ends[0];
    }
};

inline int run(unsigned seed, long* ends) {
    Game g(seed, ends);
    for (int i = 0; i < 6; ++i) {
        g.at_home();
        g.visit();
    }
    g.at_home();
    if (g.own.kept()) g.fail("something is still kept at the end");
    return g.failed;
}

}  // namespace graces_test
