// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: items of the game's own that it allows to nobody while others are in the world, and that work in a session of
// ours. Which of them, for whom and when: plain logic for graceitem.cpp, which sits at the two places where the game asks
// (EquipParamGoods: enable_multi for everybody, enable_friendly for a guest). tests/er_multiuse_test.h.
//
//   The Memory of Grace          always: the way out of anything (graceitem.h).
//   Pureblood Knight's Medal     takes the one who uses it to Mohgwyn Palace: a trip of one's own, so it is held to the map's
//                                rules. Not in a fight, not in the room of a boss, not while invaded, not for who has fallen.
//
// Miquella's Needle is not one of them: it takes the Frenzied Flame from a player's journey, which is each player's own
// (DECISIONS E180). It stays shut while others are there, and its description says so (itemrows.h).

#include <cstdint>

namespace coop::multiuse {

constexpr int32_t kMemory = 115, kMedal = 2160;
constexpr int kGuest = 1;  // the character type of a co-op guest

struct Here {
    bool ours;  // a world where somebody of ours may use such a thing: a session of ours, not the world of a person of the story
    bool road;  // our own character could travel by the map now
};
// May it be used although others are there. `own`: our own character asks. Another player's is asked about for its motion
// alone: whether it could travel its own game knows, and has allowed.
constexpr bool with_others(int32_t goods, bool own, const Here& h) {
    return h.ours && (goods == kMemory || (goods == kMedal && (!own || h.road)));
}
// May it be used by a character of this type. An invader (another type) has the game's no.
constexpr bool by_type(int32_t goods, int type, const Here& h) {
    return h.ours && type == kGuest && (goods == kMemory || goods == kMedal);
}

}  // namespace coop::multiuse
