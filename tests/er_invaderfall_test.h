// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/invaderfall.h: an invader falls, alone or while others of their side stand, and whatever ends it.
#include "../src/er/coop/invaderfall.h"

#include <cstdio>
#include <set>

namespace invaderfall_test {

using namespace coop::deaths;
using coop::invasion::Outcome;

struct Eyes {
    std::set<uint64_t> unseen;
    uint64_t camera = 0;
    int began = 0, ended = 0, moves = 0, wrong = 0;
    bool can_show(uint64_t id) const { return !unseen.count(id); }
    void show(uint64_t id) {
        wrong += id == camera;
        camera = id;
        ++moves;
    }
    void waits(bool yes) {
        ++(yes ? began : ended);
        wrong += !yes && camera;  // the camera is ours before the death goes on
    }
};
struct Play {
    Eyes eyes;
    InvaderFall<Eyes> fall{eyes};
    coop::invasion::View v;
    double now = 100;
    bool dead = false, asked = false;  // asked: the death has gone on
    int waited = 0;

    explicit Play(std::initializer_list<uint64_t> invaders) {
        v.on = true;
        v.number = 1;
        v.who.push_back({1, false, true, false, true});
        for (uint64_t id : invaders) v.who.push_back({id, true, true, false, false});
    }
    coop::invasion::Fighter& who(uint64_t id) {
        for (auto& f : v.who) {
            if (f.id == id) return f;
        }
        return v.who[0];
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            fall.tick(dead, v, 10, now);
            if (dead && !asked) (fall.waits(dead, v, 10, now) ? (void)++waited : (void)(asked = true));
        }
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok && ++failed <= 20) std::printf("  a fallen invader: %s\n", what);
    };
    {
        Play p{10};
        p.dead = true;
        p.run(1);
        check(p.asked && !p.waited && !p.eyes.began, "the only invader does not wait");
    }
    {
        Play p{10, 11, 12};
        p.dead = true;
        p.run(2.5);
        check(!p.asked && p.eyes.began == 1 && !p.eyes.camera, "with others it waits, and sees its own fall");
        p.who(10).fell = true;  // the host has heard of it
        p.run(1);
        check(p.eyes.camera == 11 && p.fall.choices(p.v, 10).size() == 2, "then it watches one of them, no co-op player");
        p.fall.next(1, p.v, 10);
        check(p.eyes.camera == 12, "the next one");
        p.fall.next(1, p.v, 10);
        check(p.eyes.camera == 11, "and round");
        p.fall.next(-1, p.v, 10);
        check(p.eyes.camera == 12, "the other way");
        p.eyes.unseen = {12};
        p.run(0.1);
        check(p.eyes.camera == 11, "one who cannot be shown makes room");
        p.eyes.unseen = {11, 12};
        p.run(0.1);
        check(!p.eyes.camera && !p.asked, "with nobody to show the camera is ours, and it waits");
        p.eyes.unseen = {};
        p.run(0.1);
        p.who(11).fell = true;
        p.run(0.1);
        check(p.eyes.camera == 12 && !p.asked, "one falls: the other");
        p.who(12).fell = true;
        p.run(0.1);
        check(p.asked && !p.eyes.camera && p.eyes.ended == 1 && !p.eyes.wrong, "both down: it goes on");
    }
    for (const int how : {0, 1, 2, 3, 4}) {
        Play p{10, 11};
        p.dead = true;
        p.run(5);
        check(p.eyes.camera == 11, "it watches");
        if (how == 0) p.v.outcome = Outcome::Won;
        if (how == 1) p.v.outcome = Outcome::Repelled;
        if (how == 2) p.v.on = false;
        if (how == 3) p.v.who.pop_back();
        if (how == 4) p.v = {};  // the session is over
        p.run(0.1);
        check(p.asked && !p.eyes.camera && p.eyes.ended == 1 && !p.eyes.wrong, "decided, or the other one gone: it goes on");
    }
    {
        Play p{10, 11};
        p.dead = true;
        p.run(5);
        p.dead = false;  // a load has taken us away, or the way home has begun
        p.run(0.1);
        check(!p.asked && !p.eyes.camera && p.eyes.ended == 1 && !p.eyes.wrong, "taken away: nothing waits any more");
        p.run(5);
        check(p.eyes.moves == 2, "and the camera stays with us");
        check(!p.fall.waits(false, p.v, 10, p.now) && p.eyes.began == 1, "nor does a death wait that we are taken away from");
    }
    {
        Play p{10, 11};
        p.dead = true;
        p.run(599);
        check(!p.asked, "for ten minutes");
        p.run(2);
        check(p.asked && !p.eyes.camera, "and no longer");
    }
    {
        using coop::invasion::keeps_grace_dark;
        check(keeps_grace_dark(false, 500, -1000), "an invader beside a grace keeps it dark");
        check(!keeps_grace_dark(true, 500, -1000) && !keeps_grace_dark(true, 500, 489), "not once a rest ends the invasion");
        check(keeps_grace_dark(true, 500, 495), "but a fight does");
    }
    return failed;
}

}  // namespace invaderfall_test
