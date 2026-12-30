// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how many blocks of the map may have an owner (map-world.md 1).
//
// In a session every block that somebody has loaded has an owner, whose game runs its enemies' health and deaths. The host
// hands them out, and every game keeps the whole list. The game takes 128 (C96BB0), enough for players who stay together: one
// player has 19 to 25 in the open (our logs), so six who are far apart have up to 150. With the list full the game writes
// nothing any more, neither an owner for a new block nor the next owner of one whose owner has left. Then every game takes the
// block for somebody else's: its enemies stand still and lose no health, and it stays so until the block is loaded anew with
// room in the list. The lists are trees without a size of their own, and all who read them go through them node by node, so
// the number in the one comparison is all there is to change.
//
// The two other limits of 128 stay: the blocks that one player has loaded, and those that are ours. Nobody comes near them.

#include <cstdint>

namespace coop::blockowners {

constexpr uint32_t kGames = 128;
constexpr uint32_t kOurs = 4096;  // 64 players far apart have 1600 (25 each); six with the 128 that each may have loaded, 768

// cmp qword [rbx+10h], kOurs; the game's own has kGames there (addr::kBlocksWithOwner)
constexpr uint8_t kCode[] = {0x48, 0x81, 0x7B, 0x10, kOurs & 0xFF, kOurs >> 8 & 0xFF, kOurs >> 16 & 0xFF, kOurs >> 24 & 0xFF};
constexpr uint32_t number_in(const uint8_t* code) { return code[4] | code[5] << 8 | code[6] << 16 | uint32_t{code[7]} << 24; }

}  // namespace coop::blockowners
