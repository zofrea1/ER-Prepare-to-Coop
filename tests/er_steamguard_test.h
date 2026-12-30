// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: a Steam client that pauses, and the game's call in each frame (src/er/coop/steamguard.h).
#include "../src/er/coop/steamguard.h"

#include <cstdio>
#include <random>

namespace steamguard_test {

using coop::steamguard::Gate;

struct Steam {
    double every = 5000, lasts = 15, answer = 0.1;  // a pause, and an answer outside one; 0: no pauses
    double next = 3000;
    // When a call that is made now comes back.
    double back(double now) const { return now >= next && now < next + lasts ? next + lasts + answer : now + answer; }
    void pass(double now) {
        if (every > 0 && now >= next + lasts) next += every;
    }
};
struct Result {
    int calls = 0, frames = 0, late = 0;  // late: frames that waited 4 ms and more for Steam
    double gap = 0;                       // the longest time without a call
};
// `minutes` of a game at `fps`. The asking thread sleeps a little longer than it asked for, as Windows has it.
inline Result play(Steam steam, double fps, double minutes, bool guarded, unsigned seed) {
    std::mt19937 rng(seed);
    if (steam.every <= 0) steam.next = 1e18;
    Gate gate;
    Result r;
    double ask_at = 0, answer_at = -1, frame_at = 0, last = 0;
    for (double t = 0; t < minutes * 60000; t += 0.05) {
        steam.pass(t);
        if (answer_at < 0 && t >= ask_at) {
            gate.asks(t);
            answer_at = steam.back(t);
        } else if (answer_at >= 0 && t >= answer_at) {
            gate.answered(t);
            ask_at = t + (gate.holds(t) ? Gate::kEvery : Gate::kIdle) + static_cast<double>(rng() % 100) / 100;
            answer_at = -1;
        }
        if (t >= frame_at) {
            ++r.frames;
            frame_at = t + 1000 / fps;
            if (!guarded || gate.may_call(t)) {
                const double back = steam.back(t);
                ++r.calls;
                r.gap = std::max(r.gap, t - last);
                last = t;
                if (back - t >= 4) ++r.late;
                frame_at = std::max(frame_at, back);
            }
        }
    }
    return r;
}

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("FAILED: %s\n", what);
    };
    for (const double fps : {60.0, 120.0, 240.0}) {
        const Result bare = play({}, fps, 10, false, 1), good = play({}, fps, 10, true, 1);
        check(bare.late > 60, "without the guard the frames wait for Steam");
        check(good.late * 5 < bare.late, "with it hardly one does");
        check(good.gap < 200, "Steam's callbacks are fetched several times a second all the same");
        const Result calm = play({0}, fps, 2, true, 1);
        check(calm.calls == calm.frames, "a Steam client that never pauses is called in every frame");
        const Result slow = play({0, 0, 6}, fps, 2, true, 1);
        check(slow.gap < 1000, "one that is slow altogether is still called");
    }
    {   // a minute after the last pause the gate is open again
        Gate g;
        g.asks(990);
        g.answered(990.1);
        check(g.may_call(990.2), "no pause yet");
        g.asks(1000);
        g.answered(1015);
        check(g.holds(1016) && !g.may_call(1016), "a pause shuts the gate");
        check(!g.holds(1015 + Gate::kInForce + 1) && g.may_call(1015 + Gate::kInForce + 1), "a minute without one opens it");
    }
    return failed;
}

}  // namespace steamguard_test
