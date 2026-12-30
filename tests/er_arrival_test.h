// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/knellarrive.h: the arrival with the Death Knell and its price, after a warp and after a load, as a
// host and as a guest, with the game's own motions coming in between, and ended by whatever can end it.
#include "../src/er/coop/knellarrive.h"

#include <cmath>
#include <cstdio>
#include <random>

namespace arrival_test {

using namespace coop::knell;

struct Game {
    double now = 0;
    bool stands = true, falls = false, is_guest = false, takes = true;
    Motion m;
    int asked = 0, ends = 0, wanted = 0;
    Arrived how = Arrived::TooLong;
    double ended = 0, asked_first = 0;
    double own_at = -1;  // the game's own motion comes then
    int own = 0;
    Arrival<Game> arrival{*this};

    bool standing() const { return stands; }
    bool fallen() const { return falls; }
    bool visitor() const { return is_guest; }
    Motion motion() const { return m; }
    void appear(int motion) {
        if (!asked++) asked_first = now;
        wanted = motion;
    }
    void over(Arrived a) { ++ends, how = a, ended = now; }

    void step() {
        now += 1.0 / 60;
        arrival.tick(now);
        // The character's update: one request a frame, the last one. The game's own stands behind ours in the frame.
        if (own_at >= 0 && now >= own_at) wanted = own, own_at = -1;
        if (m.id) m.at += 1.0f / 60;
        if (m.id && m.at > (m.id == kRise ? 2.5f : 8.0f)) m = {};
        if (wanted && takes) m = {wanted, 0};
        if (!stands) m = {};  // (a load: another character)
        wanted = 0;
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) step();
    }
    void load(double seconds) {
        run(0.2);
        stands = false;
        m = {};
        run(seconds);
        stands = true;
    }
    void rise(double in, int motion = kRise) { own_at = now + in, own = motion; }
};

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok && ++failed <= 8) std::printf("FAILED: %s\n", what);
    };
    const auto near_to = [](double a, double b) { return std::fabs(a - b) < 0.1; };
    for (const Appearing& a : kAppearing) {
        for (const bool load : {false, true}) {
            Game g;
            g.arrival.begin(load, a.motion, g.now);
            if (load) g.load(20);
            check(!g.asked && !g.ends, "nothing before we stand there");
            const double there = g.now;
            g.run(1);
            check(g.asked == 1 && g.m.id == a.motion && !g.ends, "we appear, once");
            g.run(20);
            check(g.asked == 1 && g.ends == 1 && g.how == Arrived::Paid && near_to(g.ended, there + a.lets_go) && g.arrival.idle(),
                  "the price when the motion lets go, once");
        }
    }
    {
        Game g;
        g.arrival.begin(true, 63010, 0);
        g.run(300);
        check(!g.asked && g.ends == 1 && g.how == Arrived::NoLoad && g.ended < 21, "no load, no price");
        Game h;
        h.arrival.begin(true, 63010, 0);
        h.load(400);
        h.run(20);
        check(!h.asked && h.ends == 1 && h.how == Arrived::TooLong, "a load without an end");
    }
    // The game's own rise after a load: before ours, in the same frame, and over it.
    for (double in = 0; in < 3; in += 1.0 / 60) {
        Game g;
        g.arrival.begin(true, 63020, 0);
        g.load(5);
        const double there = g.now;
        g.rise(in);
        g.run(1.2 + in);
        check(g.m.id == 63020 && g.asked <= 2, "ours comes after the game's own rise");
        g.run(20);
        check(g.ends == 1 && g.how == Arrived::Paid && g.ended > there + 5.6 && g.ended < there + in + 0.6 + 5.7, "... and the price after that");
    }
    // A guest's game has it appear by itself.
    for (double in = 0.1; in < 2.9; in += 0.1) {
        Game g;
        g.is_guest = true;
        g.arrival.begin(true, 63020, 0);
        g.load(5);
        const double there = g.now;
        g.rise(in, 63010);
        g.run(20);
        check(!g.asked && g.ends == 1 && g.how == Arrived::Paid && near_to(g.ended, there + in + 3.9), "a guest appears once");
    }
    {
        Game g;
        g.is_guest = true;
        g.arrival.begin(true, 63020, 0);
        g.load(5);
        const double there = g.now;
        g.run(30);
        check(g.asked == 1 && near_to(g.asked_first, there + 3) && g.ends == 1 && g.how == Arrived::Paid, "... or we ask");
        Game h;  // set down in place: no load, so the game does nothing by itself
        h.is_guest = true;
        h.arrival.begin(false, 63020, 0);
        h.run(0.5);
        check(h.asked == 1 && h.m.id == 63020, "a guest set down in place");
    }
    {   // The game takes none of ours: the price is not lost with the motion.
        Game g;
        g.takes = false;
        g.arrival.begin(false, 63010, 0);
        g.run(60);
        check(g.ends == 1 && g.how == Arrived::Paid && g.ended < 8.1 && g.asked > 1 && g.asked < 20, "no motion at all");
    }
    // Something ends it on the way.
    for (double in = 0.1; in < 3.8; in += 0.1) {
        for (int what = 0; what < 4; ++what) {
            Game g;
            g.arrival.begin(what == 3, 63010, 0);
            if (what == 3) g.load(5);
            const double there = g.now;
            g.run(in);
            if (what == 0) g.m = {};  // a hit
            if (what == 1) g.falls = true;
            if (what >= 2) g.stands = false;
            g.run(1);
            g.stands = true, g.falls = false;
            g.run(20);
            check(g.ends == 1 && g.arrival.idle() && g.asked == 1, "it ends once, and does not begin again");
            if (what == 0) check(g.how == Arrived::Paid && near_to(g.ended, there + 3.9), "a hit does not save the price");
            if (what == 1) check(g.how == Arrived::Fell, "no price for the fallen");
            if (what >= 2) check(g.how == Arrived::Taken, "no price after another load");
        }
    }
    // Anything in any order: one end for each beginning, and a price only for who stood there long enough, alive.
    std::mt19937 dice(5);
    const auto roll = [&dice](int n) { return static_cast<int>(dice() % static_cast<unsigned>(n)); };
    int paid = 0, unpaid = 0;
    for (int n = 0; n < 4000; ++n) {
        Game g;
        g.is_guest = roll(2) != 0;
        g.takes = roll(20) != 0;
        const bool load = roll(2) != 0;
        g.arrival.begin(load, kAppearing[roll(2)].motion, 0);
        double alive_since = 0;
        bool left = !load;
        for (int i = 0; i < 60 * 40 && !g.ends; ++i) {
            if (roll(400) == 0) g.stands = !g.stands;
            if (load && !g.stands && roll(60) == 0) g.stands = true;
            if (roll(1500) == 0) g.falls = !g.falls;
            if (roll(500) == 0) g.m = {};
            if (roll(500) == 0) g.rise(0, roll(2) ? kRise : 63010);
            if (!g.stands) left = true;
            if (!g.stands || g.falls || !left) alive_since = g.now;
            g.step();
        }
        g.run(1);
        check(g.ends <= 1 && g.arrival.idle() == (g.ends == 1), "one end");
        if (g.ends && g.how == Arrived::Paid) {
            ++paid;
            check(g.ended - alive_since > 3.8, "a price only for who arrived");
        } else {
            ++unpaid;
        }
    }
    if (paid < 500 || unpaid < 500) std::printf("(%d paid, %d not)\n", paid, unpaid);
    check(paid >= 500 && unpaid >= 500, "the random arrivals end both ways");

    check(half_left(true, 1001) == 500 && half_left(true, 2) == 1 && half_left(true, 1) == 0, "half, rounded down");
    check(half_left(true, 0) == -1 && half_left(true, -1) == -1 && half_left(false, 5000) == -1, "nothing lies anywhere");
    return failed;
}

}  // namespace arrival_test
