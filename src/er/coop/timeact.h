// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: which motion a character is in, from its time act's notes. No game code (enemies.h reads them).

#include <cstdint>

namespace coop::timeact {

struct Motion {
    int number = -1;
    float second = 0;
};

// A motion's number without the set it was taken from (a005_003000 is 5003000).
constexpr int plain(int motion) { return motion < 0 ? -1 : motion % 1000000; }
constexpr bool stagger(int motion) { return plain(motion) == 8500 || plain(motion) == 8501; }  // of a parry (c9997.hks)
// How a boss that takes two or three parries answers the first ones (c9997.hks, ExecTypeDamage). For other enemies, and for
// Messmer (20023, 20033), such numbers can be attacks: so only of one that has the effect as well.
constexpr bool answer(int motion) {
    const int m = plain(motion);
    return m == 20000 || m == 20001 || m == 20005 || m == 20010 || m == 20011 || m == 20015 || m == 20035;
}
constexpr int kMargitAnswer = 3024;  // his in the first phase, with effects of its own

// The time act's ring of ten: each frame writes an entry for every motion that runs. With an enemy that is an overlay too (a
// shield held up, 43000), and it comes first. This frame's stand from `first` (+C4h) up to `next` (+C0h, the next free one).
// The one that counts is found as the game finds a player's (430BC0): the first that is no overlay.
constexpr int kRing = 10;
constexpr bool overlay(int motion) { return plain(motion) >= 40000 && plain(motion) < 50000; }
inline Motion running(const Motion (&ring)[kRing], int first, int next) {
    if (first < 0 || first >= kRing || next < 0 || next >= kRing) return {};
    if (first == next) first = (next + kRing - 1) % kRing;  // nothing was written in this frame: the last that was
    for (int i = first; i != next; i = (i + 1) % kRing) {
        if (!overlay(ring[i].number)) return ring[i];
    }
    return ring[first];
}

// The same motion goes on; else it is another, or the same begun anew.
inline bool goes_on(const Motion& before, const Motion& now) {
    return before.number == now.number && now.second >= before.second - 0.02f;
}

}  // namespace coop::timeact
