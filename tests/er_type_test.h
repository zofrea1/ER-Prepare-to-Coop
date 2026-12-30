// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Our own character's type through the loads of a session: the game's own steps as read in 2.7.2.0, with typeatload.h in
// front of the one at a load.

#include "../src/er/coop/typeatload.h"

#include <cstdio>
#include <random>

namespace type_test {

using namespace coop::typeatload;

struct Game {
    bool mended;
    int character = kOwnWorld, record = kOwnWorld, noted = kNoNote;
    bool guest = false;

    void death() { noted = kOwnWorld; }     // 5FD3C0 -> 5F5A50: the runes are left behind
    void reload() { record = character; }   // 5F8E70: the character's type goes into the record
    void load(bool join, bool into_own) {   // AF40A0 -> AFE540, then AFD940: a new character by the record
        if (join) {
            record = kFriend;  // A61B10: by the join type; the note is not looked at, and stays
            guest = true;
        } else {
            if (mended) noted = note(guest && !into_own, into_own, noted, record);
            if (noted != kNoNote) record = noted;
            noted = kNoNote;
        }
        if (into_own) guest = false;
        character = record;
    }
};

// How many times a load gave the wrong type.
inline int play(unsigned seed, bool mended, long* loads) {
    std::mt19937 random(seed);
    Game g{mended};
    int wrong = 0;
    for (int i = 0; i < 200; ++i) {
        if (random() % 3 == 0) g.death();
        g.reload();
        if (g.guest) {
            g.load(false, random() % 6 == 0);  // home: we leave, or the session ends as the load begins
        } else {
            const bool join = random() % 3 == 0;  // (also with the note of a death at home still there)
            g.load(join, !join);
        }
        ++*loads;
        wrong += g.character != (g.guest ? kFriend : kOwnWorld);
    }
    return wrong;
}

inline int run(int runs, unsigned seed, long* loads) {
    int failed = 0, without = 0;
    long other = 0;
    for (int i = 0; i < runs; ++i) {
        failed += play(seed + static_cast<unsigned>(i), true, loads);
        without += play(seed + static_cast<unsigned>(i), false, &other);
    }
    if (failed) std::printf("  a load gave the wrong type %d times\n", failed);
    if (!without) std::printf("  the game without the mend gave no wrong type: this test shows nothing\n");
    // A host's own loads and deaths, and a note of the game's that is not ours to change.
    const bool rest = note(false, true, kNoNote, kOwnWorld) == kNoNote && note(false, true, kOwnWorld, kOwnWorld) == kOwnWorld &&
                      note(false, true, 5, kFriend) == 5 && note(false, false, kNoNote, kInvader) == kNoNote &&
                      note(false, true, kNoNote, kInvader) == kOwnWorld;
    if (!rest) std::printf("  a note was changed that is not a guest's\n");
    return failed + !without + !rest;
}

}  // namespace type_test
