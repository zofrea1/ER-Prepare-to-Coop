// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the camera on a teammate, for a player who has fallen in a boss fight and waits for its end. Whom it shows,
// from when and until when is teamlogic.h's to say (Team::choose, Team::show); here is what the game does for it. The Death
// Knell's view has it too, for a teammate and for a place where a summon sign lies (knell.cpp). Main thread.
//
// The fallen can lock on as well: the search for foes begins at the one they watch.

#include "game.h"

#include <cstdint>
#include <string>
#include <vector>

namespace coop::spectate {

// After dearxan. The camera's three places in the game or none: without them the fallen see their own body, as in the game,
// and the co-op goes on. False: not in (the log names the place). The lock-on's four are a set of their own.
bool install();

// This player's character can be shown: it is here, and stands where our game has the ground loaded.
bool can_show(uint64_t id);
// The camera goes to this player with its next update; 0: back to our own body. The character is asked for anew at each
// update, and never written to. One that is gone by then: our own body.
void look_at(uint64_t id);
// The camera turns around this place, as around a character who stands there, for as long as its block is loaded here;
// otherwise it is on our own body. look_at(0) ends it.
void look_at_place(const coop::game::Place& at);
bool can_show(const coop::game::Place& at);

// Each frame: the D-pad or the arrow keys, left and right, choose another one.
void tick();

// Diagnostics: the living characters around us but ourselves, by handle, the nearest first; and the camera on one of them
// (0: back to our own body).
std::vector<uint64_t> nearest(size_t most);
void look_at_character(uint64_t handle);
// Diagnostics (rulescmd.h): `spectate`, `spectate nearest [N]`, `spectate off`, `spectate next | last`.
bool command(const std::vector<std::string>& words);

}  // namespace coop::spectate
