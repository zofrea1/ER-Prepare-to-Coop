// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Steam client's pauses do not reach the frame.
//
// Steam's Windows client asks Windows about the Wi-Fi every five seconds or so, on the thread that answers games: 15 ms on some
// PCs, and every Steam call a game makes meanwhile waits for it. The game calls Steam in each frame (SteamAPI_RunCallbacks),
// so on such a PC one frame in five seconds comes late. (Found and measured for the Dark Souls editions, whose rule and
// numbers these are.)
//
// A thread of ours asks Steam the time every 10 ms. The game's call goes ahead only in the moment after a quick answer;
// otherwise Steam keeps its callbacks for a later frame. All this only while Steam has paused in the last minute: on every
// other PC each frame calls as it always did. The session's own packets have a thread of their own (steam.cpp).

#include <algorithm>
#include <atomic>

namespace coop::steamguard {

// ---------------------------------------------------------------- the rule (tests\er_steamguard_test.h plays it)
// All times in milliseconds on one clock. `asks` and `answered` are the asking thread's, `may_call` the game's.
class Gate {
public:
    static constexpr double kSlow = 4.0;          // an answer that took this long: Steam has paused
    static constexpr double kInForce = 60000.0;   // the gate holds this long after the last pause
    static constexpr double kWindow = 1.5;        // after a quick answer the call goes ahead for so long ...
    static constexpr double kWaited = 50.0;       // ... and one that has waited this long
    static constexpr double kWideWindow = 5.0;    // for so long
    static constexpr double kNoQuick = 500.0;     // no quick answer for so long (Steam is slow altogether):
    static constexpr double kStarve = 150.0;      // the call goes ahead this often, unless a question is stuck just then
    static constexpr double kMost = 500.0;        // and it never waits for longer, if the frames keep missing the window
    static constexpr double kStuck = 1.0;
    static constexpr double kEvery = 10.0, kIdle = 25.0;  // how often Steam is asked, while the gate holds and else

    void asks(double now) {
        asked_ = now;
        out_ = true;
    }
    void answered(double now) {
        out_ = false;
        const double took = now - asked_;
        if (took <= stuck_) quick_ = now;
        if (took >= kSlow) paused_ = now;
        // No longer than that is quick: 1 ms, or three times the usual answer where Steam is slower altogether.
        recent_[count_++ % kKept] = took;
        if (count_ >= 2 * kKept) count_ -= kKept;
        double sorted[kKept];
        const int n = std::min(count_, kKept);
        std::copy(recent_, recent_ + n, sorted);
        std::sort(sorted, sorted + n);
        stuck_ = std::max(kStuck, 3 * sorted[n / 2]);
    }
    bool holds(double now) const { return paused_ >= 0 && now - paused_ <= kInForce; }
    bool may_call(double now) {
        const double since = now - quick_, waited = now - called_;
        const bool stuck = out_ && now - asked_ >= stuck_;
        const bool go = !holds(now) || since <= (waited >= kWaited ? kWideWindow : kWindow) ||
                        (!stuck && waited >= (since >= kNoQuick ? kStarve : kMost));
        if (go) called_ = now;
        return go;
    }

private:
    static constexpr int kKept = 32;
    double recent_[kKept] = {};
    int count_ = 0;
    std::atomic<double> asked_{0}, quick_{0}, paused_{-1}, stuck_{kStuck};
    std::atomic<bool> out_{false};
    double called_ = 0;
};

// ---------------------------------------------------------------- in the game
// Once Steam is ready: `ask` is the question (a call that Steam answers), asked on a thread of ours. Not under Proton: the Steam
// Deck's client has no such pause.
void start(void (*ask)());
// The game's thread, in each frame: SteamAPI_RunCallbacks may be called now.
bool may_call();
// The game shuts Steam down: no question is asked after this. False: the thread did not end within `wait_ms`.
bool stop(unsigned long wait_ms);

}  // namespace coop::steamguard
