// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: where a teammate's Torrent is seen (src/er/coop/horseplace.h). Two games whose worlds have their
// middles in different places and move them, in two halves as the game does; a player who loads, walks, rides for kilometres, sends the horse away and calls
// it. The horse's place goes over the wire as the game does it: the way from its origin, 15 times a second, late. Our word
// comes on a channel of its own, sooner or later than the packets.
#include "../src/er/coop/horseplace.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>

namespace horse_test {

using namespace coop::mounts;

struct Point {
    double x = 0, y = 0, z = 0;
};
inline double metres(const Point& a, const Point& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

// One game's world: the map in tiles of 256 m; its middle is the middle of a tile, and moves when the player is far from it.
struct Map {
    Point middle;
    static Point tile(uint32_t block) { return {(block >> 16) * 256.0, 0, (block & 0xFFFF) * 256.0}; }
    static uint32_t block_at(const Point& p) {
        return static_cast<uint32_t>(std::lround(p.x / 256)) << 16 | static_cast<uint32_t>(std::lround(p.z / 256));
    }
    bool operator()(uint32_t block, const float at[3], float to[3]) const {
        const Point t = tile(block);
        to[0] = static_cast<float>(at[0] + (t.x - middle.x));
        to[1] = static_cast<float>(at[1] + (t.y - middle.y));
        to[2] = static_cast<float>(at[2] + (t.z - middle.z));
        return true;
    }
    void here(const Point& p, float to[3]) const {
        to[0] = static_cast<float>(p.x - middle.x), to[1] = static_cast<float>(p.y - middle.y), to[2] = static_cast<float>(p.z - middle.z);
    }
    Point there(const float p[3]) const { return {p[0] + middle.x, p[1] + middle.y, p[2] + middle.z}; }
};

struct Two {
    struct Way {
        double at;
        float way[3];
        Point truth;
    };
    struct Said {
        double at;
        Origins origins;
        bool out;
    };
    double now = 0, send_at = 0, tell_at = 0, packet_delay = 0.05, word_delay = 0.05;
    bool words = true;
    // the rider's game
    Map ours;             // the blocks' numbers
    Point chars;          // the characters' middle: one half of a move behind (horseplace.h)
    Halves halves;
    bool asks_halves = true, stuck = false;  // stuck: the game's mark stays up
    double packet_every = 1.0 / 15, far = 32, last_shift = -1;
    bool shifts = true;
    int shifted = 0;
    Point me, horse, origin;  // (origin: ChrIns+80h, as a place that stays when the middle moves)
    OwnHorse own;
    bool out = false, told_out = false;
    double longest = 0;
    int moves = 0;
    // the other one
    Map theirs;
    std::deque<Way> packets;
    std::deque<Said> said;
    Origins origins;
    Point copy, copy_origin;
    bool shown = false;   // their game has our word that the horse is out: only that switches the copy on
    bool stands = false;  // and it was put to its rider (mountlogic.h Show), who is seen by packets of their own
    double worst = 0;  // how far off the horse was seen, against the place it was at when the packet left

    void we_load(const Point& p) {
        me = horse = p;
        chars = ours.middle = Map::tile(Map::block_at(p));
        horse = origin = ours.middle;
        out = stands = false;
        packets.clear();  // (a rider who loads is not seen)
    }
    void they_load(const Point& p) {
        theirs.middle = Map::tile(Map::block_at(p));
        copy = copy_origin = theirs.middle;
        packets.clear();
        stands = false;
    }
    // The end of a frame: the player is far from the middle, and the blocks move, in steps of 8 m.
    void shift() {
        const auto step = [](double d) { return std::round(d / 8) * 8; };
        ours.middle.x += step(me.x - ours.middle.x), ours.middle.y += step(me.y - ours.middle.y), ours.middle.z += step(me.z - ours.middle.z);
        last_shift = now;
        ++shifted;
    }
    void tick(const Point& step) {
        now += 1.0 / 60;
        // our tick (mounts.cpp own_origin and tick), the first thing in the frame
        float at[3], from[3];
        const Map before{chars};
        if (out) horse = me;  // (it comes to its rider)
        const bool half = stuck || metres(chars, ours.middle) > 0;
        if (!asks_halves || !halves.between(half, now)) {
            before.here(out ? horse : me, at);
            before.here(origin, from);
            const int did = own.next(ours, Map::block_at(me), out, at, from, now);
            if (did & OwnHorse::kMoved) origin = before.there(from), ++moves;
            if (did != 0 || out != told_out || now >= tell_at) {
                said.push_back({std::max(now + word_delay, said.empty() ? 0 : said.back().at), words ? own.word(ours, Map::block_at(me)) : Origins{}, out});
                told_out = out;
                tell_at = now + 2;
            }
        }
        chars = ours.middle;  // the second half
        me.x += step.x, me.y += step.y, me.z += step.z;
        if (out) horse = me;
        if (now >= send_at) {
            send_at = now + packet_every;
            ours.here(horse, at);
            ours.here(origin, from);
            Way w{std::max(now + packet_delay, packets.empty() ? 0 : packets.back().at), {at[0] - from[0], at[1] - from[1], at[2] - from[2]}, horse};
            if (out) longest = std::max(longest, metres(horse, origin));
            if (out) packets.push_back(w);
        }
        // theirs (the word, then hk_take_place and 3D4540)
        while (!said.empty() && said.front().at <= now) origins = said.front().origins, shown = said.front().out, stands = stands && shown, said.pop_front();
        while (!packets.empty() && packets.front().at <= now) {
            const Way w = packets.front();
            packets.pop_front();
            if (!shown) continue;
            if (!stands) copy = {w.truth.x + 3, w.truth.y, w.truth.z}, stands = true;
            float was[3], base[3];
            theirs.here(copy, was);
            if (origin_of_packet(theirs, origins, w.way, was, base)) copy_origin = theirs.there(base);
            theirs.here(copy_origin, base);
            const float seen[3] = {base[0] + w.way[0], base[1] + w.way[1], base[2] + w.way[2]};
            copy = theirs.there(seen);
            worst = std::max(worst, metres(copy, w.truth));
        }
        if (shifts && metres(me, ours.middle) > far) shift();
    }
    void run(double seconds, const Point& speed = {}) {
        for (const double end = now + seconds; now < end;) tick({speed.x / 60, speed.y / 60, speed.z / 60});
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok && ++failed <= 20) std::printf("  where a horse is seen: %s\n", what);
    };
    const Point grace{44 * 256.0 - 16, 70, 35 * 256.0 + 21}, elsewhere{43 * 256.0 + 9, 76, 35 * 256.0 - 30};
    for (const bool words : {false, true}) {  // as in the round of 2026-12-24: two loads at two graces, a horse called after the join
        Two w;
        w.words = words;
        w.they_load(elsewhere);
        w.we_load(grace);
        w.run(20);
        w.out = true;
        w.run(10, {8, 0, 4});
        check(words ? w.worst < 0.1 : w.worst > 100, words ? "the horse is where it is, whoever loaded where" : "without our word it is off, as it was seen");
    }
    {   // hours in the saddle
        for (const double word : {0.0, 0.3, 1.5}) {
            for (const double packet : {0.0, 0.3, 1.5}) {
                Two w;
                w.packet_delay = packet, w.word_delay = word;
                w.they_load(elsewhere);
                w.we_load(grace);
                w.run(5);
                w.out = true;
                w.run(400, {15, 0.1, 6});
                check(w.worst < 0.1, "a long ride is seen without a jump");
                check(w.longest < 320 && w.moves > 20, "and its way on the wire stays short");
            }
        }
    }
    {   // on foot for kilometres, then the whistle: the origin has come along
        Two w;
        w.they_load(elsewhere);
        w.we_load(grace);
        w.run(900, {5, 0, 0});
        w.out = true;
        w.run(3);
        check(w.worst < 0.1 && w.longest < 100, "called far from the load");
        w.they_load({60 * 256.0, 100, 35 * 256.0});  // they load while we ride
        w.run(20, {15, 0, 0});
        check(w.worst < 0.1, "who loads sees it in its place");
        w.we_load(elsewhere);
        w.run(1);
        w.out = true;
        w.run(20, {0, 0, 15});
        check(w.worst < 0.1, "and after a load of the rider's");
    }
    // Moves of the middle beside a place, a word, a second move and a load, at every frame of the way. Without the question the
    // horse is seen aside, by the way of the move.
    for (const bool asks : {false, true}) {
        double worst = 0;
        int seen = 0, shifted = 0;
        for (const double packet : {1.0 / 60, 1.0 / 15}) {
            for (int word = 0; word <= 4; ++word) {
                for (int frame = 0; frame < 8; ++frame) {
                    for (const int again : {0, 1, 2, 5}) {  // a second one so many frames later
                        Two w;
                        w.asks_halves = asks, w.shifts = false, w.packet_every = packet, w.packet_delay = 1.0 / 60, w.word_delay = word / 60.0;
                        w.they_load(elsewhere);
                        w.we_load(grace);
                        w.run(3);
                        w.out = true;
                        w.run(2, {14, 0, 6});
                        for (int f = 0; f <= frame; ++f) w.tick({14 / 60.0, 0, 6 / 60.0});
                        w.shift();
                        for (int f = 0; f < again; ++f) w.tick({0.5, 0.1, 0.5});
                        if (again) w.me.x += 9, w.horse = w.me, w.shift();
                        w.run(1, {14, 0, 6});
                        worst = std::max(worst, w.worst), seen += w.worst > 7, shifted += w.shifted;
                    }
                }
            }
        }
        std::printf("  the middle moves in two halves, %s: %.1f m aside at most, in %d of 320 rides\n", asks ? "asked for" : "not asked for", worst, seen);
        check(shifted == 560, "the middle has moved in each ride");
        check(asks ? worst < 0.1 : seen > 100, asks ? "a move of the middle tells nothing wrong" : "without the question the test sees the fault");
    }
    for (int apart = -3; apart <= 3; ++apart) {  // a load makes the horse anew, some frames before or after a move
        Two w;
        w.they_load(elsewhere);
        w.we_load(grace);
        w.run(3);
        w.out = true;
        w.run(5, {14, 0, 6});
        if (apart > 0) w.we_load(elsewhere);
        else w.shift();
        for (int f = 0; f < std::abs(apart); ++f) w.tick({});
        if (apart > 0) w.shift();
        else w.we_load(elsewhere);
        w.run(0.1);
        w.out = true;
        w.worst = 0;
        w.run(10, {14, 0, 6});
        check(w.stands && w.worst < 0.1, "a horse made anew beside a move is told");
    }
    {   // the mark stays up (a load in between): the word is late, not silent
        Two w;
        w.they_load(elsewhere);
        w.we_load(grace);
        w.stuck = true;
        w.run(1);
        w.out = true;
        w.run(20, {14, 0, 6});
        check(w.shown && w.worst < 0.1, "a mark that stays up does not silence the word for good");
        w.stuck = false;
        w.run(20, {14, 0, 6});
        check(w.worst < 0.1, "and all is well after it");
    }
    long moves = 0;
    for (unsigned seed = 1; seed <= 200; ++seed) {
        std::mt19937 rng{seed};
        const auto roll = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
        Two w;
        w.they_load(elsewhere);
        w.we_load(grace);
        w.run(1);
        for (int i = 0; i < 60; ++i) {
            w.packet_delay = roll(4) / 10.0, w.word_delay = roll(4) / 10.0;
            const Point place{(30 + roll(30)) * 256.0 + roll(256), roll(300) * 1.0, (30 + roll(30)) * 256.0 + roll(256)};
            switch (roll(8)) {
                case 0: w.we_load(place); break;
                case 1: w.they_load(place); break;
                default: w.out = !w.out; break;
            }
            w.run(1);  // (the horse appears a moment after the whistle)
            const double speed = w.out ? 15 : 5;
            w.run(roll(40), {speed * (roll(3) - 1), 0, speed * (roll(3) - 1)});
        }
        check(w.worst < 0.1, "random rides, loads and walks");
        moves += w.moves;
    }
    check(moves > 2000, "the random runs move the origin");
    return failed;
}

}  // namespace horse_test
