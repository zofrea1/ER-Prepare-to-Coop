// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// A friend plays on while our world stands still (src/er/coop/unread.h). The library's store for one player is played as the
// game has it: a packet takes a piece for every 256 bytes, and when none is free, the link is closed.

#include "../src/er/coop/unread.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>

namespace unread_test {

constexpr int kPieces = 384;
constexpr double kFrame = 1.0 / 60;

struct Packet {
    uint32_t id;
    int number, pieces;
};
struct Told {  // what our game has read
    int place = 0, enemies = 0;  // the newest
    std::vector<int> once;       // told once, in the order in which it was read
};
struct Result {
    double closed = -1;       // s after the scene began
    double late = 0;          // the friend's place was this old in the first frame of the world, and
    double fresh = -1;        // it was right again so long after that
    int unread = 0;           // of what was told once, at the end
    bool in_order = true;
    uint32_t dropped = 0;
    bool counted = true;
    int began = 0, lasts = 0, ended = 0;
    int lost_in_play = 0;     // places that were dropped while the world ran
};

// `rate`: places a second; `enemies`: that the friend's game runs; `hits`: packets a second that are told once.
inline Result play(double scene, int rate, int enemies, double hits, bool ours) {
    using coop::unread::Still;
    Still still;
    std::deque<Packet> store;
    int used = 0, number = 0, once = 0;
    double place_due = 0, once_due = 0;
    Told told;
    Result r;
    int sent_place = 0;
    double scene_place = 0;
    const double from = 5, to = 5 + scene, end = to + 5;
    uint64_t now = 0;  // ms
    const auto come = [&](uint32_t id, int n, int pieces, bool runs) {
        if (r.closed >= 0) return;
        if (ours && still.drops(id, now)) {
            r.lost_in_play += runs;
            return;
        }
        if (used + pieces > kPieces) {
            r.closed = 0;
            return;
        }
        store.push_back({id, n, pieces});
        used += pieces;
    };
    for (long f = 0; f * kFrame < end && r.closed < 0; ++f) {
        const double t = static_cast<double>(f) * kFrame;
        const bool runs = t < from || t >= to;
        now = static_cast<uint64_t>(t * 1000);
        still.world(runs, now);  // (the game's frame decides, and in the same frame the world's tasks read)
        if (runs) {
            for (const Packet& p : store) {
                if (p.id == 1) told.place = p.number;
                else if (p.id == 4) told.enemies = p.number;
                else told.once.push_back(p.number);
            }
            store.clear();
            used = 0;
        }
        const Still::News news = still.next(t, !runs);
        r.began += news == Still::News::Began;
        r.lasts += news == Still::News::Lasts;
        if (news == Still::News::Ended) {
            ++r.ended;
            r.dropped = still.dropped();
            r.counted = still.came(1) + still.came(4) == r.dropped;
        }
        if (t >= to && r.fresh < 0) {
            if (sent_place - told.place <= 1) r.fresh = t - to;
            else if (scene_place == 0) scene_place = sent_place - told.place;
        }
        if (t >= place_due) {
            place_due += 1.0 / rate;
            sent_place = ++number;
            come(1, number, 1, runs);
            for (int left = enemies; left > 0; left -= 30) come(4, number, (left < 30 ? left : 30) * 19 / 256 + 1, runs);
        }
        if (hits > 0 && t >= once_due) {
            once_due += 1 / hits;
            come(0x12, ++once, 1, runs);
        }
        if (r.closed >= 0) r.closed = t - from;
    }
    r.unread = once - static_cast<int>(told.once.size());
    for (size_t i = 0; i < told.once.size(); ++i) r.in_order = r.in_order && told.once[i] == static_cast<int>(i) + 1;
    return r;
}

inline bool check(bool ok, const char* what, double got) {
    if (!ok) std::printf("  %s (%.2f)\n", what, got);
    return !ok;
}

inline int run() {
    int failed = 0;
    // The game alone, as on 2026-12-24: a friend without enemies, 14 places a second, the link closed after 24.5 s.
    const Result alone = play(60, 14, 0, 1.7, false);
    failed += check(alone.closed > 23 && alone.closed < 26, "the game alone must lose the friend after some 25 s", alone.closed);
    failed += check(play(20, 60, 0, 0, false).closed > 6 && play(20, 60, 0, 0, false).closed < 7, "and at 60 places a second after 6.4 s",
                    play(20, 60, 0, 0, false).closed);
    // With ours, for as long as a scene can be: nobody is lost, and what is told once is all there and in its order.
    for (const int rate : {12, 15, 30, 60}) {
        for (const int enemies : {0, 9, 80}) {
            for (const double scene : {0.05, 3.0, 45.0, 300.0}) {
                const Result r = play(scene, rate, enemies, 1, true);
                failed += check(r.closed < 0, "the friend is lost in a scene", r.closed);
                failed += check(r.unread <= 1 && r.in_order, "what is told once is lost, or out of its order", r.unread);
                failed += check(r.lost_in_play == 0, "a place was dropped while the world ran", r.lost_in_play);
                failed += check(r.fresh >= 0 && r.fresh <= 1.0 / rate + 2 * kFrame, "the friend is not where they are after the scene", r.fresh);
                failed += check(r.began == (scene > 1) && r.ended == (scene > 1) && r.lasts == static_cast<int>(scene / 10 - 0.01), "the lines in the log", r.lasts);
                failed += check(scene < 1 || std::fabs(r.dropped - scene * rate * (1 + (enemies + 29) / 30)) <= 4, "the number in the log", r.dropped);
                failed += check(r.counted, "what came is not counted", r.dropped);
            }
        }
    }
    // Our game makes no frame, and the world was running: what grows old is dropped after half a second, all else is not.
    coop::unread::Still hang;
    hang.world(true, 1000);
    failed += check(!hang.drops(1, 1016) && !hang.drops(4, 1500), "a place was dropped in play", 0);
    failed += check(hang.drops(1, 1501) && hang.drops(4, 9000) && !hang.drops(0x12, 9000), "places pile up while our game hangs", 0);
    hang.world(true, 9000);
    failed += check(!hang.drops(1, 9016), "... and are still dropped when it goes on", 0);
    return failed;
}

}  // namespace unread_test
