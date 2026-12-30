// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// ELDEN RING: NOT PORTED. This is Dark Souls III's header, taken over so that the co-op's start runs with stubs
// (tools/make_er_stubs.py). What it says about the game, its addresses included, is Dark Souls III's. The agent who
// ports the module rewrites it for Elden Ring and takes these lines out.

// A character keeps a plain pointer to the floor collision it stands on. When that floor's map leaves our game (we
// walked on, or the view of a far teammate ended), the collision's memory is freed and another player's character,
// which has no ground here any more, still points into it: the game reads through the pointer every update and in some
// thirty other places. Dark Souls 1 crashed there in play (src/dsr/coop/world.cpp hk_param_row).
//  * The floors of a block are taken from every character but ours as the game frees them, whatever let the block go
//    (Dark Souls 1's view took back the one it had given; here the ground gives them, view or not).
//  * The character update's read (Dark Souls 1's crash) is guarded besides: a floor that is none of a loaded block's
//    goes the game's own way for "no floor", and is taken from any character but ours.

#include <cstddef>
#include <cstdint>

namespace coop::floors {

bool install();
// A floor collision of a block loaded here; safe with a pointer to freed memory, and cheap for one asked before.
bool usable(uintptr_t floor);

// Diagnostics builds, `floortest`: an enemy near us as the stand-in for another player's character, its ground lookup
// finding nothing (as for one whose map is not loaded here).
//   floortest give MAPHEX [HANDLE]   a floor of that map (loaded: `spectest want`) becomes its floor
//   floortest page [HANDLE]          a floor in a page of our own that cannot be read, put there at the guarded read
//   floortest guard off|on, floortest free off|on   the guarded read, the taking back at the free
//   floortest cost | end | (nothing: the state)
bool remote(const char* line, char* reply, size_t size);
void tick();

}  // namespace coop::floors
