// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the dice that a boss's scripts throw. In the game's own co-op such a script runs in the game of the world's owner
// alone; in ours every co-op player's game runs it (ownworld.h). It throws with Randomly Set Event Flag In Range (2003[17]), and
// that one tells nobody which flag it took. The flags of the range, though, are put off for everybody right before it (2003[63]).
//
// The Spiritcaller Snail (m30_03). Below nine tenths of his health he comes back at another of twelve places each time he has
// vanished. 30032821 reads the last one from 30032823 to 834, puts them all off, and throws for one in the other half of the room;
// 30032838 carries him there. Of two games each took the other's flag away, and without one neither script goes on: from the second
// time on he stayed where he was (seen 12-28: one jump, then none, and the flag 839 on in one game and off in the other). So:
//
//   the flag that is thrown goes to everybody, as the scripts do it with their other flags (2003[69]): by the same packet 1A, right
//   behind the ones for the range, so in their order.
//
//   and only the game that runs him throws, and says that he has been carried. Two that throw in one moment would each end with the
//   other's place. A game that does not run him writes none of these flags in those two scripts, and tells nobody; it has them from
//   the one that does. Nobody waits for more than before: only in the game that runs him do they move him anyway (his place comes
//   from there), so where its scripts stand still, he always stayed. While nobody runs him, each writes as before. Between two who
//   take turns at him there can be one throw of both or of none, as long as a packet takes; the next one is right again.
//
//   whoever comes late leaves the fight as it is. The script that begins it (30032810) runs again for each player who comes through
//   the mist after a load of theirs, and writes for everybody what holds above nine tenths: no place, and 822 on. What ends that,
//   30032845, runs once in each game, and has by then. So below nine tenths that script writes none of these flags, and tells nobody.
//   And 30032845, which runs at once in the late one's game, does not add the first place (834) to the one that he is at.
//
// All of them are flags of the moment: no save holds them, and none goes home with a guest.
//
// No game code here: tests/er_dice_test.h plays the scripts by it. tools/check_event_lists.py holds the numbers against the game's.

#include <cstdint>

namespace coop::dice {

struct Boss {
    int health = -1, most = 0;  // as this game knows them; most 0: he is not here
    bool anothers = false;      // another player's game runs him
};

constexpr uint32_t kSnail = 30030800;
constexpr uint32_t kSnailBegins = 30032810, kSnailThrows = 30032821, kSnailCarries = 30032838, kSnailBelow = 30032845;  // scripts
constexpr uint32_t kSnailWhole = 30032822, kSnailFirst = 30032823, kSnailLast = 30032834;  // flags: above nine tenths; the places
constexpr uint32_t kSnailIsThere = 30032839;  // he has been carried to the last one thrown (nothing uses the four between)

constexpr bool snails(uint32_t flag) { return flag >= kSnailWhole && flag <= kSnailIsThere; }

// This script has changed the flag here, and nobody hears of it by itself: it is to be told to all.
constexpr bool to_be_told(uint32_t event, uint32_t flag, bool on) {
    return on && event == kSnailThrows && flag >= kSnailFirst && flag <= kSnailLast;
}
// A flag that left_out has something to say about.
constexpr bool concerns(uint32_t flag) { return snails(flag); }
// This script is about to change it, and that is neither done nor told. Asked again right behind the change, it says the same.
// `boss(entity)`: that Boss; `is_on(flag)`: here, now.
template <class Look, class Flag>
bool left_out(uint32_t event, uint32_t flag, bool on, Look&& boss, Flag&& is_on) {
    if (!snails(flag)) return false;
    if (event == kSnailThrows || event == kSnailCarries) return boss(kSnail).anothers;
    if (event == kSnailBegins) {
        const Boss b = boss(kSnail);
        return b.most > 0 && b.health >= 0 && int64_t{b.health} * 10 < int64_t{b.most} * 9;  // (30032845 asks "below 0.9")
    }
    if (event == kSnailBelow && flag == kSnailLast && on) {
        for (uint32_t f = kSnailFirst; f < kSnailLast; ++f) {
            if (is_on(f)) return true;
        }
    }
    return false;
}

}  // namespace coop::dice
