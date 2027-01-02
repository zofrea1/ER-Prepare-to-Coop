// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Torrent in a co-op session. The game has a horse for every member of a session and sends how it is ridden, but
// it lets nobody call one there. What is changed (er-port, status-rules.md):
//  - the whistle's two rows say that it can be used in a session, and by a guest: two bits of the game's data in memory. The
//    game's own check then says yes wherever it is asked; the places where Torrent may not go stay as they are;
//  - each game tells the others how its own horse is, and shows theirs (mountlogic.h);
//  - each game says where the place of its own horse is counted from (horseplace.h): the game leaves that to chance;
//  - a horse's health is decided by its rider's game, not by the host's.
// Each player's Torrent looks like our own (the game asks our own save for the look). Invaders cannot ride: their bit in the
// rows is left alone.

#include <cstdint>
#include <string>
#include <vector>

namespace coop::mounts {

// After dearxan. When a hook does not go in, the log names it, the whistle stays the game's, and the co-op goes on.
void install();
void tick();
// This player's own horse, as it is loaded here; 0: none.
uintptr_t horse_of(uintptr_t player);
// `mount`: how every player's horse is in our game, and what its owner's game says.
bool command(const std::vector<std::string>& words);

}  // namespace coop::mounts
