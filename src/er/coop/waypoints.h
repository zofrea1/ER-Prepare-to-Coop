// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the co-op players of a world share the beacons on the map, their light in the world and their marks on the
// compass (waypointset.h). A guest's own ones are put aside for the visit: their save holds them all the time, and at home they
// are back. Invaders neither see the world's beacons nor lose their own.

#include <cstddef>

namespace coop::waypoints {

bool install();  // after dearxan, before the game makes its menus
void tick();     // each frame, the game's main thread
// Diagnostics (the remote control): waypoints [set X Z [LAYER] | take N]. False: another command.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::waypoints
