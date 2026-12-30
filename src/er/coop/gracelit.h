// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a site of grace that a co-op player lights is lit for every co-op player of the session, and the others read who has
// lit which (USER, 2026-12-29). The mark on the map is each player's own, and so is whether the grace burns in their game: each game
// sets both for itself (takehome::lit_by_another, gracetouch::kindle). At a guest's home it stays or goes off like one that they
// touched themselves (homegraces.h). Who has the grace on their own map already reads nothing.
// What was lit before a player came is not theirs by coming.

#include <cstdint>

namespace coop::gracelit {

bool install();
// We have lit the grace with this mark (71000 to 76999): it has just come on on our map, or it is on there already and our touch has
// made the grace burn that was dark in this world. On any thread; both may say it of one.
void lit(uint32_t flag);
void tick();  // each frame, the game's main thread

}  // namespace coop::gracelit
