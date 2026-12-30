// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the fights that begin at a sign. The game loads the player into the world of one of the story's people, as an
// invader or a helper there: the same map, with an empty store of flags. The session lives on, and whoever stays outside
// plays on in the host's world.
//
// Leda's people are fought by a party. The game takes the session's first two members along, wherever they are (packet 74).
// The other sixteen (signplaces.inc: the manor's letters, Millicent, Varre and the rest) it knows for one player alone, and
// refuses them in a session. In a session of ours every friend who stands at rest beside the host (signway.h) comes along
// to each of them, through the game's own way in and on the host's side. An invader is asked along by nobody, and whoever is in
// there is as safe from the invaders as in a boss fight. The host's meeting with Ensha is the one that the host goes to alone.
//
// It is won or lost by all of them together, and nobody pays for a fall (teamlogic.h). Whoever falls, the host too, lies there
// and watches while another one stands. The victory is everybody's. When all are down the host's death goes on as the game has
// it and takes everybody back beside the sign, alive and with their runes, and they may try again.
//
// In there the co-op players' weapons hurt each other, whatever holds outside, until the fight is decided (invaderside.cpp).
//
// Nothing of that empty world goes home by itself. The mark of the victory does, by its own rule (signway::stays_out), each
// player has the reward once (gifts.h), and who died is dead in every friend's world when the host's scripts say so.

#include "signway.h"

#include <cstdint>

namespace coop::signfight {

// From rules::install. Returns how many of its hooks did not go in; each is named in the log.
int install();
void tick();  // each frame, the game's main thread, also during loads

// A guest: gone along into the host's fight, from the yes to the way back.
bool along();

// The fight we are in: it goes on, or it is won or lost and the way back is still to come. None: we are in none, or still on
// the way in. It asks nothing about our own character, who may lie there. Any thread; as of this frame.
signway::Stand stand();

// The fight we are in, by its number, from the yes until the way back begins; 0: none.
uint32_t fight();
// This game says that it is won: the mark of the victory has come on, or the scripts have ended it.
bool won();
// We are in a person's world, and came there in a session of ours, whether it still lives or not: no runes are lost.
bool keeps_runes();

// This player is in a person's world and we are not, or the other way round: nothing of theirs is here.
bool apart(uint64_t id);

}  // namespace coop::signfight
