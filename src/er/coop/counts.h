// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a number that a script keeps in flags, and that would miss what a friend did.
//
// Some scripts count in flags (EMEVD 2003[31]: so many flags, the first one the lowest bit). The game writes them past its own
// setter, so no packet has them, and the co-op does not send them either: the script runs in every game, and each counts for
// itself. That is right for all of them but one (the list: the port's papers, gaps.md 8).
//
// The one: how often Fire Knight Queelign has been beaten (4861, four flags), who comes in Belurat and at the Church of the
// Crusade. The script of a place (90005755) counts when it sees that place's flag go on, and a second victory gives the
// Prayer Room Key and the ash of war where the first gave the insignia. The flags of the two places travel and go home, the
// number does not. So where a friend beat him the first time while we were elsewhere, or the first time was on a visit, the
// second victory passes for the first. And on a visit it is the host's number that says which of the two rewards falls: who
// has had that one gets nothing, and the other would never be had in that world.
//
// Which reward a victory brings is therefore left to the script. But once he has been beaten at both places, nothing of him is
// to come any more: then each game
// - puts the number and the flag for "all" right, in the flags that it uses;
// - and in the player's own world has the game give what they have not had of the two rewards. Each has its own mark, so
//   nothing is had twice, whatever the order was. That mends characters too whom an earlier build left without one.
// Only when both flags have been on for some seconds: right after a victory the scripts are about to count and to give.
// (The number alone is not raised to 1 for a single place: a player who had the second reward on a visit would then get it
// again at home, which is nothing, and the first never.)
//
// No game code here: tests\er\counts_test.cpp compiles this alone.

#include <cstdint>

namespace coop::counts {

constexpr uint32_t kFirst = 4861, kFlags = 4;  // the number
constexpr uint32_t kDeeds[] = {4875, 4876};    // what it counts: beaten in Belurat, at the Church of the Crusade
constexpr uint32_t kAll = 4860;                // the script puts this on with the last of them: he prays in the Shadow Keep then
// What he leaves (90005768): the Crusade Insignia; the ash of war Flame Skewer with the Prayer Room Key.
constexpr uint32_t kRewards[] = {106920, 106930};
// One of the flags that `put` below may be asked for.
constexpr bool of_a_count(uint32_t flag) { return flag == kAll || flag - kFirst < kFlags; }

struct Game {
    virtual ~Game() = default;
    // The flags in use.
    virtual int get(uint32_t flag) = 0;  // 1 on, 0 off, -1: no such block now
    virtual bool put(uint32_t flag, bool on) = 0;
    // Our own player's item lots (handout.h).
    virtual bool had(uint32_t lot) = 0;
    virtual void give(uint32_t lot) = 0;
};
enum class Flags : uint8_t { Others, Hosts, Own };  // whose are in use: not for us to touch; a host's whom we visit; our own world's

constexpr double kSettles = 5.0;  // seconds

class Keeper {
public:
    explicit Keeper(Game* game) : game_(game) {}
    // Now and then. True: the number was put right.
    bool tick(double now, Flags whose) {
        if (whose != whose_) {  // another world: the five seconds are for its scripts, and begin again
            whose_ = whose;
            since_ = -1;
            gave_ = false;
        }
        bool both = whose != Flags::Others;
        for (const uint32_t deed : kDeeds) both = both && game_->get(deed) > 0;
        if (!both) {
            since_ = -1;
            gave_ = false;
            return false;
        }
        if (since_ < 0 || now < since_) since_ = now;
        if (now - since_ < kSettles) return false;
        if (whose == Flags::Own && !gave_) {
            gave_ = true;
            for (const uint32_t lot : kRewards) {
                if (!game_->had(lot)) game_->give(lot);
            }
        }
        return !gave_up_ && put_right();
    }

private:
    bool put_right() {
        constexpr uint32_t kDone = sizeof(kDeeds) / sizeof(kDeeds[0]);
        uint32_t number = 0;
        for (uint32_t i = 0; i < kFlags; ++i) {
            const int on = game_->get(kFirst + i);
            if (on < 0) return false;
            number |= static_cast<uint32_t>(on) << i;
        }
        const bool low = number < kDone;
        if (!low && game_->get(kAll) != 0) return false;
        bool in = true;
        for (uint32_t i = 0; low && i < kFlags; ++i) in = game_->put(kFirst + i, (kDone >> i & 1) != 0) && in;
        in = game_->put(kAll, true) && in;
        gave_up_ = !in;  // refused: not asked for again every second
        return in;
    }

    Game* game_;
    Flags whose_ = Flags::Others;  // at the last look
    double since_ = -1;  // both have been on
    bool gave_ = false;  // looked for what is missing, in this stay
    bool gave_up_ = false;
};

}  // namespace coop::counts
