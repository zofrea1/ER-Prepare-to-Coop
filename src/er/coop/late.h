// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how long a friend's character, a friend's horse and our own take into our world, and nothing that makes them
// wait there for no reason.
//
// A character is made, or called, at once; then the game reads its files and sets it up (3F8800, one step a frame), and lets it
// into the world (what a friend and a horse waited for there: mountlogic.h). Its loading threads have the lowest priority
// there is, and behind the loading screen alone loadspeed.cpp lifts it. While a friend's character is on the way, those
// threads run at the usual priority too, for ten seconds at most.
//
// The rule has no game code: tests/er_late_test.h plays it.

#include <cstdint>

namespace coop::late {

enum class Who : uint8_t { Player, Horse };

struct State {
    uintptr_t chr = 0;
    bool out = false;    // it is meant to be seen
    int step = 0;        // of its load: 4 in the world (mountlogic.h)
    int wanted = 0;      // the step the game wants
};
enum class News : uint8_t { None, Step, There };

class Way {
public:
    static constexpr double kHurry = 10.0;  // seconds

    News next(const State& s, double now) {
        if (!s.chr || !s.out) {
            *this = Way{};
            return News::None;
        }
        // (one that was in the world and is on its way there again: it was held, or too far away)
        if (s.chr != chr_ || (there_ && s.step != kThere && s.wanted == kThere)) {
            *this = Way{};
            chr_ = s.chr;
            since_ = now;
        }
        if (there_) return News::None;
        if (s.step == kThere) {
            there_ = true;
            return News::There;
        }
        if (s.wanted != kThere) wanted_ = -1;
        else if (wanted_ < 0) wanted_ = now;
        const int seen = s.step | s.wanted << 8;
        if (seen == seen_) return News::None;
        seen_ = seen;
        return News::Step;
    }
    double took(double now) const { return since_ < 0 ? 0 : now - since_; }
    // It is on the way, and the loading threads are not to stand back.
    bool hurry(double now) const { return chr_ && !there_ && wanted_ >= 0 && now - wanted_ < kHurry; }

private:
    static constexpr int kThere = 4;
    uintptr_t chr_ = 0;
    bool there_ = false;
    int seen_ = -1;
    double since_ = -1, wanted_ = -1;
};

// ---------------------------------------------------------------- in the game
// A horse, every frame out of a load (mounts.cpp). `id` 0: our own.
void see(Who who, uint64_t id, uintptr_t chr, bool out, double now);
// Game thread, every frame, after mounts.cpp: the teammates' characters, and the threads.
void tick();

}  // namespace coop::late
