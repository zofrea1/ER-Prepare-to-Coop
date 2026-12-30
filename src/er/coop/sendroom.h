// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <cstdint>

// Elden Ring: room for what waits to be sent. The game's library keeps at most 256 pieces of 127 bytes for each player until
// the layer below it has taken them (2641700), and lets a player go for whom a packet that must arrive finds no room there
// (23F7C60, reason 8101000100000000). At the end of a load that everybody makes together 211 to 268 pieces go out within a few
// frames, and every 3 s some 70 more, whatever else happens: when the two met, a guest was thrown out of the session (four
// times in one night, 2026-12-25). So there is four times the room, and the store for all of them grows as much. The other end
// can take it: it has room for 2048 pieces from each player, and the way between for 256 KB. Each game lets the others go by
// its own room: both sides need this.
namespace coop::sendroom {

constexpr uint32_t kEach = 1024;  // the game: 256

// The session's settings as the game has filled them in: pieces for all players, and for each. False: they are not as known,
// and stay as they are.
constexpr bool widen(uint32_t* all, uint32_t* each) {
    constexpr uint32_t kGames = 256;
    if (*each != kGames || *all < kGames || *all % kGames || *all > 64 * kGames) return false;
    *all = *all / kGames * kEach;
    *each = kEach;
    return true;
}

bool install();  // without it: the game's own room
void tick();     // each frame in a session: one line a minute when more waited than the game has room for

}  // namespace coop::sendroom
