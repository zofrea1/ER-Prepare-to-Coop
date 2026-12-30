// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: our own Steam id, as the game's world asks for it in a session (CSNetworkUserManager, 256000).
//
// The game holds three session libraries, each with a Steam sign-in of its own, and asks the first of them who we are. The
// co-op signs in the third alone (coop/cutoff.h), so the first one said 0. The game then took us for somebody else: no
// block of the map became ours, nobody ran the enemies that a load brought (they stood there unseen), and a guest could not
// tell which player number was its own. While the game has a session, the answer is the third library's id.
//
// And the watch over it: a second after we stand in a session's world, or stand again after a load, one line says how many
// blocks have an owner.

#include <cstdint>

namespace coop::ownid {

struct Blocks {
    int owned = -1;  // blocks of the map with an owner; -1: the game has no list
    int ours = -1;   // those of them that are ours
};
Blocks blocks();

bool install();  // after dearxan. False: no session may be made or joined
void tick();

}  // namespace coop::ownid
