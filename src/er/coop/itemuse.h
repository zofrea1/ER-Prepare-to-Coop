// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: when our own items (items.h) can be used, the way of a use from the animation to what it does, and when a site
// of grace gives them. Nothing of the game is asked in here, so tests/er/items_test.cpp can play it through.
//
// The game asks whether an item can be used for the quick bar, for its menus and once more at the moment of the effect, and
// runs its characters on more than one thread. So tick, on the main thread, asks the co-op once a frame and keeps the answer;
// a use waits for the next tick, which asks again and then acts.

#include "items.h"
#include "itemrows.h"

#include <atomic>
#include <cstdint>

namespace coop::itemuse {

// What the co-op says in this frame.
struct Now {
    bool active;  // session::active(): a session of ours, or one is being looked for or joined
    bool knell;   // knell::can_use()
    bool sign;    // signs::can_leave()
    bool tome;    // session::can_use_tome()
    bool hunt;    // the orb has work in a session: another player to hunt (session::hunt_refusal has nothing to say), or as host our
                  // party's invasion (session::can_group_invade)
};

constexpr bool usable(int32_t id, const Now& now) {
    switch (id) {
        case items::kHost:
        case items::kJoin: return !now.active;  // as the Co-op page offers them
        case items::kInvade: return !now.active || now.hunt;  // from the own world, and in the invaded one for another player
        case items::kLeave: return now.active;
        case items::kKnell: return now.knell;
        case items::kVigil: return now.sign;
        case items::kTome: return now.tome;
        default: return false;  // the prices of deaths: not in Elden Ring's co-op yet
    }
}

class Uses {
public:
    // The game's main thread: the answers from now on.
    void feed(const Now& now) {
        uint32_t can = 0;
        for (int i = 0; i < itemrows::kCount; ++i) can |= usable(itemrows::kDefs[i].id, now) ? 1u << i : 0u;
        can_.store(can);
    }
    bool can(int i) const { return (can_.load() >> i & 1) != 0; }
    // The animation's event for our own character. Some animations have one that lasts and comes again in each frame: only its
    // first frame is a use. True: it is one, and the game may end it.
    bool event(int i, bool first) {
        if (!first || !can(i)) return false;
        int none = -1;
        waiting_.compare_exchange_strong(none, i);
        return true;
    }
    // The game's main thread: the use that waits, once. -1: none.
    int take() { return waiting_.exchange(-1); }

private:
    std::atomic<uint32_t> can_{0};
    std::atomic<int> waiting_{-1};
};

// A site of grace gives what is missing, once each time the character rests at one: when they are on their feet again. The game
// keeps a box for every new item until the player closes it (CSItemGetMenuMan: 77B270 takes one off for each press), and has it
// on the screen whenever that shows the play. Given to somebody who has just sat down, all of them come at once, go when the
// grace's menu opens, and come again after it.
class Giving {
public:
    // Each frame. `ready`: our character stands in the world, no load, no reset of the world after the rest. `leaving`: to the
    // title. True: look now, and give.
    bool now(bool seated, bool ready, bool leaving) {
        if (seated) due_ = true;
        if (leaving) due_ = false;  // the next character has not rested
        if (!due_ || seated || !ready) return false;
        due_ = false;
        return true;
    }

private:
    bool due_ = false;
};
// `works`: its row is ours, and it has its texts and its use.
constexpr bool gives(const itemrows::Def& d, bool works, int carried, int in_box) {
    return d.given && works && carried == 0 && in_box == 0;
}

// The numbers Seamless Co-op (by Yui) gives its items (seen in saves: 8380001 to 8380006 and 8380012). The game has no row for them,
// so in a save that was played with it and copied (saveimport.h) they are entries nothing can be done with. With a row: another
// mod's, and in use.
constexpr int32_t kLeftOverFirst = 8380000, kLeftOverLast = 8380099;
constexpr bool left_over(int32_t id, bool has_row) { return id >= kLeftOverFirst && id <= kLeftOverLast && !has_row; }

}  // namespace coop::itemuse
