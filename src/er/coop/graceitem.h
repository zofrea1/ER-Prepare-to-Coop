// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Memory of Grace in a session: the way out of anything, as the Darksign is in the other editions. The host
// and every co-op guest can use it, in the open, in a dungeon, in a boss fight and in the fight with an invader, for the
// game's own price: all runes. It takes the one who uses it to their last grace in the host's world, and nobody else. Every
// invader is sent home by it, and nobody has won. An invader cannot use it: they have the way home. Nor can anybody in the
// world of one of the story's people (signfight.h), as in the game: a fall leads out of there, and costs nothing.

#include <string>
#include <vector>

namespace coop::graceitem {

// From rules::install. Returns how many of its hooks did not go in; each is named in the log.
int install();
void tick();  // each frame, the game's main thread

// Diagnostics builds (rulescmd.h): `memory`: whether it can be used now, and what for; `memory drop METRES`: puts us so far
// above where we are, or (below 0) under it, to fall.
bool command(const std::vector<std::string>& words);

}  // namespace coop::graceitem
