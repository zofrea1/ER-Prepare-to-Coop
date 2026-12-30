// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how a co-op guest is drawn. A guest's character has the co-operator's type and keeps it (rules.cpp says why),
// and by that type the game draws it golden, with "Furled Finger" over its name. Here only the drawing changes: a co-op
// guest has their own colours on every screen, their own included, and over a player's head stands the name alone.
//
// Where the game has it from (er-port/status-ui.md, "The guest's look"): the row of RoleParam for the character's type. The
// colour's number (its phantomParamId) is asked anew in every frame, by one function for every character; so nothing the
// guest does, no armour, load or death, brings the gold back. Invaders, duelists and hunters have rows of their own and
// keep their colours, and so do the game's own summoned characters and the spirits.

#include <cstdint>

namespace coop::look {

// THE SWITCH: true, co-op guests look like themselves; false, golden as in the game.
constexpr bool kGuestsOwnColours = true;
// Over a player's head and beside the edge of the screen: the name without "Furled Finger" and "Host of Fingers".
constexpr bool kNameAlone = true;

// A row of RoleParam: covenant * 10000 + the character's type. Is it a co-operator's, in any covenant?
constexpr bool cooperator_row(int32_t id) { return id > 0 && id < 1000000 && id % 10000 == 1; }
// The types whose title is left out: 0 a player in their own world (the host, for the others), 1 a co-operator.
constexpr bool no_title(int32_t type) { return type == 0 || type == 1; }

// After dearxan. What does not go in is named in the log, and that part stays the game's.
void install();

}  // namespace coop::look
