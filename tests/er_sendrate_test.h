// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// How often our game tells where everybody is (sendrate.h): the clock at every frame rate, evenly and with frames that vary,
// and which enemies are left out of a round.

#include "../src/er/coop/sendrate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

namespace sendrate_test {

using coop::sendrate::Due;
using coop::sendrate::Moved;

// The game's own clock (CB7EB0) with ours behind it, as hk_clock turns them. The slow clock: 1D8h, 5 s.
struct Clocks {
    float place = 0, slow = 0;
    void game(float dt) {
        if (place >= 0.067f) {
            if (slow >= 5.0f) slow = 0;
            place = 0;
        }
        place += dt;
        slow += dt;
    }
};

inline int clock() {
    int bad = 0;
    std::mt19937 random(5);
    for (const double fps : {20.0, 30.0, 40.0, 59.94, 60.0, 72.0, 90.0, 120.0, 144.0, 240.0, 1000.0}) {
        for (const int rate : {16, 20, 30, 45, 60}) {
            for (const double uneven : {0.0, 0.2}) {
                Clocks c;
                Due due;
                double t = 0, last = 0, longest = 0;
                int sent = 0, frames = 0, slow = 0;
                while (t < 60) {
                    const double dt = (1 + std::uniform_real_distribution<>(-uneven, uneven)(random)) / fps;
                    c.game(static_cast<float>(dt));
                    const bool now = due.frame(dt, rate);
                    c.place = now ? 0.1f : 0.0f;
                    t += dt;
                    ++frames;
                    if (!now) continue;
                    slow += c.slow >= 5.0f;
                    longest = std::max(longest, t - last);
                    last = t;
                    ++sent;
                }
                const double want = std::min<double>(rate, frames / 60.0), got = sent / 60.0;
                // At most half a frame early or late at each end, and the slow clock at its own pace.
                const double most = std::max(1.0 / rate, 1 / fps) + (1 + 2 * uneven) / fps + 0.001;
                if (std::fabs(got - want) > want * 0.02 || longest > most || slow < 11 || slow > 12) {
                    std::printf("    %.0f FPS, %d a second: %.1f sent, %.1f ms the longest gap, the slow clock %d times\n", fps, rate, got,
                                longest * 1000, slow);
                    ++bad;
                }
            }
        }
    }
    // A long frame is not made up for with a row of updates.
    Due due;
    for (int i = 0; i < 100; ++i) due.frame(1 / 240.0, 30);
    due.frame(1.0, 30);
    int soon = 0;
    for (int i = 0; i < 8; ++i) soon += due.frame(1 / 240.0, 30);
    if (soon > 2) ++bad;
    return bad;
}

inline int moved() {
    Moved m;
    Moved::Pose stands{{1, 2, 3, 0, 0.6f, 0, 0.8f}}, walks = stands, turns = stands;
    int bad = 0, told = 0;
    for (int i = 0; i < 600; ++i) told += m.tell(7, stands, 1 + i / 60.0);  // 10 s
    if (told < 38 || told > 41) ++bad;
    told = 0;
    for (int i = 0; i < 60; ++i) {
        walks.at[2] += 0.02f;  // 1.2 m/s
        turns.at[4] = std::sin(0.6f + 0.01f * i), turns.at[6] = std::cos(0.6f + 0.01f * i);
        told += m.tell(8, walks, 20 + i / 60.0) + m.tell(9, turns, 20 + i / 60.0);
    }
    if (told != 120) ++bad;
    // One that creeps is told as soon as it is half a centimetre off what the others know, not never.
    Moved::Pose creeps = stands;
    float known = creeps.at[0], off = 0;
    for (int i = 0; i < 600; ++i) {
        creeps.at[0] += 0.0004f;
        if (m.tell(10, creeps, 40 + i / 60.0)) known = creeps.at[0];
        off = std::max(off, creeps.at[0] - known);
    }
    if (off > 0.0055f) ++bad;
    m.clear();
    if (m.known() || !m.tell(7, stands, 50.001)) ++bad;
    return bad;
}

// The speed that one goes on with when another game takes it over. The middle of our world moves at any frame before that: its way
// (8 to 40 m) is never taken for a speed. A flying dragon's own one (its fastest motion: 106 m/s) is.
inline int speed() {
    int bad = 0, known = 0, all = 0;
    for (const float runs : {5.0f, 106.0f}) {
        for (const int every : {1, 5}) {  // our game moves it, and so tells it, in every so many frames
            for (const float way : {8.0f, 40.0f}) {
                for (int before = -1; before < 12; ++before) {  // -1: not at all
                    Moved m;
                    Moved::Pose p{{0, 2, 3, 0, 0.6f, 0, 0.8f}};
                    double now = 1;
                    int last = 0, last_but_one = 0;
                    for (int f = 0; f <= 42; ++f, now += 1 / 60.0) {
                        if (before >= 0 && f == 42 - before) m.world_moves(now), p.at[0] -= way;
                        if (f % every == 0) p.at[0] += runs * every / 60;
                        if (f % every == 0 && m.tell(7, p, now + 0.004)) last_but_one = last, last = f;
                    }
                    float to[3] = {};
                    const bool is = m.speed(7, now, to);
                    ++all, known += is;
                    bad += is && std::fabs(to[0] - runs) > 0.02f * runs;
                    bad += is == (before >= 0 && last_but_one < 42 - before && 42 - before <= last);
                }
            }
        }
    }
    std::printf("  the speed of one that is taken over: known in %d of %d, wrong in %d\n", known, all, bad);
    return bad;
}

inline int run() { return clock() + moved() + speed(); }

}  // namespace sendrate_test
