// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the game's own characters that are summoned into a world, invaders and helpers, in each player's list of them:
// a friend's follows the host's (summonlist.h says why and how).

namespace coop::summoned {

// From rules::install. Returns how many of its hooks did not go in; each is named in the log.
int install();
void tick();  // each frame, the game's main thread
// A reset of the world is to begin. True: not in this frame, an invader's fall ends first.
bool falls_end_first();
// A rest begins here, in every game of a session for itself, before the flags of the moment go: the invaders leave the list.
void world_put_back();

// How many invaders this game's list counts, the game's own and players. With one in it the game refuses every fight at a sign.
int invaders();

}  // namespace coop::summoned
