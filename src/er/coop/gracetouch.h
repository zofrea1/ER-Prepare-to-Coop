// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <cstdint>

// Elden Ring: a guest who touches a grace, or sits down at one, has it on their map, in the visit and at home. The game
// lights the mark only for a player in their own world (CSLuaEventConditionBonfire, 5AB0F5), and only at the first touch, so
// a grace that the host lit long ago would never be a guest's. What we take instead is the moment at which the grace's talk
// makes it the last grace: it does so after the touch and at each rest, for the player who did it alone.

namespace coop::gracetouch {

bool install();
uint32_t mark_on_map(uint32_t entity);  // a grace's flag on the map (BonfireWarpParam), 0: it has none. The game's main thread

// The grace burns in this game, as after a touch; its mark on the map is not this. Every game keeps that for itself: no packet
// tells the others, and a guest's is made anew at each load from what the host sent at the join. True: it did not burn before.
// The main thread.
bool kindle(uint32_t entity);

}  // namespace coop::gracetouch
