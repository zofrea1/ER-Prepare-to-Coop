// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Death Knell, the only way straight to another player, or to the summon sign that one of them has left
// (signs.h); the map leads to anybody's last grace. It knows no combat, as in the other editions (knellway.h). The view on the
// teammates and the signs (knellview.h), our character held in the ring meanwhile (knellhold.h), the question to the game of the
// one who is chosen and the launch (knellask.h), the way there (knellway.h), the arrival and its price (knellarrive.h). Still to come: the price's debuff. The item is made elsewhere and calls in here.
//
// An invader sees where the co-op players are and goes to none of them; to their signs it may go, and pays nothing. That is so in
// the other editions too.
//
// Test commands of the diagnostics build (rulescmd.h: a line in fpsu-cmd.txt, the answer in the log):
//   knell                     what is in the way, the marked place, and which way it would go
//   knell mark                marks the place we stand at
//   knell go [place|load]     there; `place`, `load`: this way, whichever the co-op would take
//   knell arrive [N]          the arrival where we stand, and its price; N: motion 63010 or 63020
//   knell price               the price alone: it halves the runes that lie where we fell
//   knell stagger EVENT       another stagger, to look at it: W_DamageLv2_Middle, W_DamageWeak, ...; the launch: W_DamageLv9_Upper
//   knell view                opens the view, as the item will; without the ring nobody is held
//   knell mates N             the N nearest living characters stand in for teammates in it; 0: none. Who chooses one of them
//                             asks our own game, whose answer is the marked place. With them the item can be used alone too
//   knell sign [take | mine 0|1], knell signs    the summon signs (signs.h)
// Without a session `knell go` and `knell view` work too, so that one player can try them.

#include "game.h"

#include <string>
#include <vector>

namespace coop::knell {

// For the items (items.cpp), on the game's main thread. can_...: may the item be used now; the game asks for the quick bar,
// the menus and once more at the moment of the effect, so it may be called often and changes nothing. The other one: it has
// been used; it asks again by itself and does nothing when the answer has become no.
bool can_use();
void use();
bool view_is_open();
// From the trip to a teammate or a sign until its price: the motion of that arrival is ours to ask for (knellarrive.h).
bool on_the_way();

// For whoever else would take the player away, not for the Knell: combat (the world map's own lock); a menu, a shop or a question is open.
bool fighting();
bool menu_is_open();
// A co-op player could go somewhere now, by the rules above: not in a fight, not in the world of one of the story's people. For
// the game's own item that travels (multiuse.h). The game's main thread.
bool road_is_open();

// The co-op itself sets our player down in a fight that goes on elsewhere (fightplace.h): by the Knell's two ways, in place or through
// a load, and with neither its rules for fights nor its motion and price. False: not now.
bool carry(const game::Place& to, bool load, bool* loads);

bool install();
void tick();
// The Knell's price on soul level (DeathKnellSoulLevel of the other editions). Not used yet.
void set_soul_level_price(bool on);
bool command(const std::vector<std::string>& words);

}  // namespace coop::knell
