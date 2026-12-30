// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the opponents of the fights that the story stages like online ones: whoever invades the player's world, comes by
// a red sign, or is met in a person's world. The game's data calls nearly all of them ordinary enemies, for it lets nobody meet
// them with friends. In a session everybody does: an enemy's strength would be too little for them, a boss's too much, so they
// are scaled half way between the two (scalelogic.h). So are Leda and her four companions in Enir-Ilim, who are bosses by the
// game's data: they are five.
// No game code here: tests\er_team_test.cpp compiles this alone.

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace coop::storyfoes {

#include "storyfoes.inc"

constexpr bool in_order() {
    for (size_t i = 1; i < std::size(kRows); ++i) {
        if (kRows[i - 1] >= kRows[i]) return false;
    }
    return true;
}
static_assert(in_order());

inline bool is_one(int32_t npc_param) { return std::binary_search(std::begin(kRows), std::end(kRows), npc_param); }

}  // namespace coop::storyfoes
