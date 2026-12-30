// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: who leaves the host's world right after a boss, for rules.cpp and game.cpp; without the game, so that the offline
// test (tests/er_fightend_test.h) runs this very code.
//
// The game's scripts keep a word of bits. Bit 1: a way home has begun; each of them sets it first, so that no second one begins.
// The end of a won boss fight (BlockClear2) sets bits 1, 2 and 8, and its last step comes up to fifteen seconds after the
// victory. For the game's own phantoms that end IS the way home. So when the session is over (OnRoomDisappeared, 5A0FF0) and
// bit 1 is set, the game does nothing: they are on their way already.
//
// A co-op guest of ours stays after a boss: at every step the answer is "a player in their own world" (rules.cpp), and nobody
// goes home. A guest who left meanwhile, or whose host did, therefore stood there until the last step, which found a phantom
// again and took them home, fifteen seconds after the victory (the log of 2026-12-24 fits to 0.2 s). Now the fight's end gives
// its bits back when the session is over: the game begins its own five seconds, as at any other time, and what is left of the
// fight's end does nothing any more. The boss's runes are not lost: what is not paid yet, the game pays in the next load
// (g_Initialize).
//
// Bit 2 alone says nothing: a death's start sets it too, and it is what keeps the start from running twice (deaths.cpp). Taken
// from somebody who is dying, they would die once more. Bit 8 stays after a boss until the next load, so a death after a boss
// has all three as well, once its way home has begun: whether a death has begun is asked beside the bits.

#include <cstdint>

namespace coop::fightend {

constexpr uint32_t kHomeBegun = 1, kEnds = 2, kAll = 0xB;  // (kAll: the end of a won boss fight sets these)

inline bool way_home_begun(uint32_t bits) { return (bits & (kHomeBegun | kEnds)) == kHomeBegun; }

// Our guest's session is over, and the game is about to look at bit 1. `dying`: a death of ours has begun, and no load yet.
inline uint32_t session_over(uint32_t bits, bool dying) { return (bits & kAll) == kAll && !dying ? bits & ~kAll : bits; }

// The later steps ask: is our guest a player in their own world (the end goes on), or a white phantom (home by it)? Never a
// phantom; and once a way home has begun neither of the two, and the step does nothing.
inline bool own_world_player(uint32_t bits) { return !way_home_begun(bits); }
constexpr bool white_phantom() { return false; }

}  // namespace coop::fightend
