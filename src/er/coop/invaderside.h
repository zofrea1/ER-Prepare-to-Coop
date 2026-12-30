// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <cstdint>

// Elden Ring: what is different in the game of an invader of ours (invaderside.cpp): the game's own ways to end an invasion
// are off, for our host alone ends it (invasion.h), and the invader's weapon leaves alone whom an invader may not hurt. The
// last goes for everybody's game: who fights a boss takes nothing from an invader. In a fight that began at a sign the co-op
// players' weapons hurt each other until it is decided (signway::blow). And beside a grace, for the co-op players:
// once their rest ends the invasion, an invader who only stands there does not keep it dark (invasion::keeps_grace_dark).
// However an invasion ends, it has cost the invader nothing: the runes stay in the pocket at a death, and the own last grace
// is the own world's.

namespace coop::invaderside {

// Our player is an invader of ours in the host's world: from the load on, before the session calls it arrived, for the world's
// scripts run by then. No longer once it leaves: the game's own way home may run.
bool here();
// The same, and on the way home too, as long as the host's world is loaded: nothing that a script or a person gives there is
// an invader's (rewards.cpp, handout.cpp).
bool visits();

// A blow of this player's has hit our own character, as their game says (packet Fh; rests.cpp). Any thread.
void hit_by(uint64_t member);
// Such a blow, of a friend's in a fight at a sign that is decided here already: it is not to be taken any more. `hit`: the
// packet, whole. Any thread.
bool too_late(const void* hit);
// A blow of an invader's on one of the world's peaceful people: it is not taken here. The invader's own game leaves them alone
// already (invaderside.cpp, spared); this is for a game that was tampered with. `handle`: the victim's, in the packet.
bool on_the_peaceful(uint64_t from, const void* handle);

int install();  // how many hooks could not go in (each is named in the log)
void tick();    // each frame, after the session's tick

}  // namespace coop::invaderside
