// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the death text of a team. "YOUR TEAM DIED" instead of "YOU DIED" when every co-op player is down at once and
// the world starts over (teamlogic.h). Any other death keeps the game's own words, and every death its own time: a death
// that waits for a teammate's fight (deaths.cpp) has not asked for its banner yet. In a fight at a sign the team is who is in
// there, and a friend is shown the banner by us.
//
// On the other games the words are a picture. Here the banner is a row of FeTextEffectParam (5, or 50 in some places) with
// a text of the menu's table, 331305, that the game asks for when the banner starts. So text.cpp answers with ours.

#include <cstddef>

namespace coop::deathtext {

// After dearxan. False: every death says YOU DIED (the log names the place).
bool install();
// The game's main thread, each frame: once the player stands in the world again, the words are the game's.
void tick();

// Test command: `deathteam 1` makes the next deaths a team's, `deathteam 0` ends that. `deathteam` alone: the state.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::deathtext
