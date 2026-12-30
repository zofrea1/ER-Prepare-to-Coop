// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the people of the world (merchants, the story's people, spirits) are for a co-op guest what they are for the
// host, as in the Dark Souls editions.
//
// The game makes a ghost of each of them in another player's world: when a character of the map is made and we are not at
// home, whoever has a WanderGhostPhantomId (NpcParam +240h; 543 of 7,045 rows) gets the character type 4. It is drawn as a
// ghost then, no weapon touches it, and it belongs to no side, so it cannot turn against anybody. A co-op guest gets the
// answer of a player at home there. What is a spirit in the host's own game stays one: its look is its own, not the type's.
//
// And the sides. The guest's team (2) is to every side of the game what the host's (1) is, but for five: to the people of the
// world (26, 27, 28; and 25, 46, which nobody has) it is nothing at all. A guest's blows would go through a friendly one as
// through a hostile one, and a hostile one would leave the guest alone. So a guest's character stands on the host's side.
//
// Invaders keep both of the game's rules, and so does the world of one of the story's people (signfight.h): nobody is at
// home there.

#include <cstdint>

namespace coop::people {

constexpr int32_t kCooperator = 1;  // the character's type of a co-op guest
constexpr uint8_t kHostsTeam = 1, kGuestsTeam = 2;

// The team that a player's character of this type and team is to have; the same: leave it alone. A script may give a player
// a third one, for a fight of the story: that one stays.
constexpr uint8_t team_for(int32_t type, uint8_t team, bool persons_world) {
    return !persons_world && type == kCooperator && team == kGuestsTeam ? kHostsTeam : team;
}

// After dearxan. What does not go in is named in the log, and that part stays the game's.
void install();
// Each frame, after the session's tick.
void tick();

}  // namespace coop::people
