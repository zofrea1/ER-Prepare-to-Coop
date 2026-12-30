// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/resetfollow.h: some players put their worlds back, each a little later than the others, and an invader
// among them hears of it by the markers alone. Every packet says which world it is about; none about an older world than the
// invader's may be taken, and none about a newer one be dropped for long.
#include "../src/er/coop/resetfollow.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <random>

namespace resetfollow_test {

struct Packet {
    double at;
    uint64_t from;
    bool marker;
    uint32_t world;
};

inline int run(int runs, unsigned seed, long* resets, long* dropped) {
    using coop::rests::ResetFollow;
    int failed = 0;
    const auto fail = [&](const char* what, unsigned s, double t) {
        if (++failed <= 10) std::printf("  an invader's world (seed %u, %.2f): %s\n", s, t, what);
    };
    for (int r = 0; r < runs; ++r) {
        const unsigned s = seed + static_cast<unsigned>(r);
        std::mt19937 dice(s);
        const auto rnd = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(dice); };
        struct Player {
            uint32_t world = 0, wanted = 0;
            double does_at = 0, last = 0, joins = 0;
        } players[4];
        const size_t many = 1 + dice() % 4;
        if (many > 1 && dice() % 2) players[many - 1].joins = rnd(5, 110);  // they load the world as it is, and send no marker for it
        std::deque<Packet> wire;
        ResetFollow follow;
        uint32_t ordered = 0, ours = 0, heard = 0;
        double busy_until = 0, loads_until = -1, changed = -10;
        for (double t = 0; t < 120; t += 1.0 / 30) {
            if (rnd(0, 1) < 0.004) {  // somebody rests
                ++ordered;
                for (size_t i = 0; i < many; ++i) {
                    players[i].wanted = ordered;
                    players[i].does_at = std::max(players[i].does_at, t + rnd(0.02, 0.3) + (rnd(0, 1) < 0.1 ? rnd(1, 9) : 0));  // (a load)
                }
            }
            for (size_t i = 0; i < many; ++i) {
                Player& p = players[i];
                if (t < p.joins) {
                    p.world = p.wanted;
                    continue;
                }
                const auto send = [&](bool marker) {
                    p.last = std::max(p.last + 1e-4, t + rnd(0.01, 0.15));
                    wire.push_back({p.last, i + 1, marker, p.world});
                };
                if (p.world < p.wanted && t >= p.does_at) {
                    p.world = p.wanted;
                    send(true);
                }
                if (rnd(0, 1) < 0.3) send(false);
            }
            const bool loading = t < loads_until;
            if (!loading && rnd(0, 1) < 0.001) loads_until = t + rnd(1, 6);
            for (size_t i = 0; i < wire.size();) {
                const Packet p = wire[i];
                if (p.at > t || loading) {  // (they wait for us in a load)
                    ++i;
                    continue;
                }
                wire.erase(wire.begin() + static_cast<std::ptrdiff_t>(i));
                if (p.marker) {
                    follow.marker(p.from, p.world);
                    heard = std::max(heard, p.world);
                } else if (follow.stale(p.from, t)) {
                    ++*dropped;
                    if (p.world >= ours && t - changed > ResetFollow::kMarkerWait) fail("a packet about our world is dropped", s, t);
                } else if (p.world < ours && t - changed < ResetFollow::kMarkerWait) {
                    fail("a packet about an older world is taken", s, t);
                }
            }
            const bool can = !loading && t >= busy_until;
            if (follow.begins(can, t)) {
                ++*resets;
                if (!can) fail("a reset while something is under way", s, t);
                if (heard <= ours) fail("a reset for nothing", s, t);
                ours = heard;
                changed = t;
                busy_until = t + rnd(0.1, 0.6);
            }
            if (can && t >= busy_until && ours < heard) fail("our world is older than the others'", s, t);
        }
    }
    return failed;
}

}  // namespace resetfollow_test
