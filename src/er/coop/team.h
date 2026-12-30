// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the team's rules for deaths and rests (teamlogic.h) put to the session and the game: the messages (kTeam),
// what our game does each frame, and who is meant in the log. deaths.cpp and rests.cpp hold the hooks and ask here.
// Main thread only.

#include "teamlogic.h"

#include <cstdint>
#include <string>

namespace coop::team {

void install();  // registers the part of the session (sessionpart.h)
void tick();
teamlogic::Team& logic();
std::string name(uint64_t id);  // for the log
// Has our player stood in the room of this fight since the last load? `fight`: the flag the scripts set for it.
bool came_into_room(uint32_t fight);
void in_room(uint32_t region);  // a scene of the boss behind this region is shown to our player: they are in his fight
teamlogic::Boss bar(int place);  // the boss's bar that the screen shows in this place, 0 to 2; name -1: none
void take_bar_down(int place);
void world_put_back();  // all scripts of the world are about to begin anew: a fight that has not begun yet begins later
// Our character has been put somewhere else without a load: whoever lands in a boss's hall beside a teammate who fights there
// is in the fight (bossrooms.h).
void set_down();
// The host's last grace, for a guest that has just arrived (deaths.cpp). False: not known.
bool host_respawn(int32_t* id, uint8_t* flag);

// Diagnostics (rulescmd.h): a boss fight that no boss is in.
struct TestFight {
    teamlogic::Fight fight;
    bool up = false, dead = false;
};
TestFight& test_fight();
// ... and a game that is slow: for this long it starts no reset of the world, as one that loads.
void test_late(double seconds);

}  // namespace coop::team
