// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the summon signs that the Vigil Soapstone leaves (signbook.h has the rules). One of each co-op player, free; the
// others see it on the ground with the player's name, and the Death Knell offers it beside the players (knell.cpp). It is gone
// when its owner leaves another or leaves the session, and with the session. Invaders leave none; they see the others' signs and
// may go to them, as in the other editions, but for those in a region where the game knows no invasions.
//
// The picture is one of the game's effects, played on the ground by itself: no sign of the game's own is made, none can be
// touched, and nothing of it goes anywhere but over our own channel (kSign).

#include "signbook.h"

#include <cstdint>
#include <string>
#include <vector>

namespace coop::signs {

// The Vigil Soapstone, on the game's main thread (items.cpp).
bool can_leave();
void leave();

// For the Knell. The others' signs, by their owners' ids. (An invader's: those that are for invaders.)
std::vector<Sign> others();
const Sign* find(uint64_t id);  // by id_of(); null: gone
std::wstring name(const Sign& s);  // of who left it
std::string name_for_log(const Sign& s);
// A boss is being fought in the hall it lies in: nobody comes in there.
bool closed(const Sign& s);

bool install();
void tick(bool view_open);  // after the Knell's: its view uses the same box for a line on the screen

// Test commands: `knell sign` leaves one as the item does, also without a session; `knell sign take` takes ours away;
// `knell sign mine 1`: ours counts as another player's (its look, its name on the screen, the Knell's view); `knell signs` tells
// them all.
bool command(const std::vector<std::string>& words);

}  // namespace coop::signs
