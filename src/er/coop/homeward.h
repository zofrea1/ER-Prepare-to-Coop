// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a guest's load that begins when the host's session has just ended, for deaths.cpp; without the game, so that the
// offline test (tests/er_home_test.h) runs this very code.
//
// A load has a target from the moment it is asked for: a grace, the place of a death's reload, the Death Knell's place. Which
// world it loads is decided when it begins, by the session's state at that time (AF40A0): on a trip the host's, else our own.
// When the session ends in the second between the two, the target is a place in the host's world and the world is our own. We
// would stand where the friend was, perhaps in a region we have never reached, still with a visitor's character type, and the
// save would keep that.
//
// The game's own ways home set a mark first, and then every step of the load takes the place we came from. So we do the same
// where the game reads the target, before anything of the load has begun.
//
// In a fight that began at a sign (signfight.h) there is a second mark: back into the host's world. It is no way home: once the
// session is over it would put us, in our own world, where we stood in the host's.

#include <cstdint>

namespace coop::deaths {

constexpr int kJoins = 4, kTrip = 7;  // the session's protocol state: the load that joins, a trip of the session

// The game: bool visiting() (the last world was another player's), int protocol(), bool marked() (the game goes home by
// itself: the first mark), bool to_the_title(), uint32_t target() (-1: no load is asked for), uint32_t own_map() (the one we
// came from), void mark(), void no_other_place() (no grace, no stake, no way back into the host's world), void own_type(),
// void set_target(uint32_t map).
// True: this load takes us home, and the game does not know it.
template <class G>
bool send_home(G& g) {
    if (!g.visiting() || g.protocol() == kJoins || g.protocol() == kTrip || g.marked() || g.to_the_title()) return false;
    const uint32_t map = g.own_map();
    if (g.target() == 0xFFFFFFFF || map == 0xFFFFFFFF) return false;
    g.mark();  // (first: with it the target is taken as it is)
    g.no_other_place();
    g.own_type();
    g.set_target(map);
    return true;
}

}  // namespace coop::deaths
