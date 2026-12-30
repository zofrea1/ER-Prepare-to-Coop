// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Prepare to Co-op's own items, with the names and numbers they have in its other editions. Read in the game's
// code of 2.7.2.0 (er-port/items-design.md).
//
// Their EquipParamGoods rows are ours (itemrows.h), given when the game looks one up and has none; their texts come through
// text.h. No file and no table of the game's is changed. The save holds an item's number alone: a game without our rows (the
// co-op switched off, a version of the game we do not know) keeps the items and shows them without a name. So wherever our
// hooks go in the rows go in; a switch may keep the items from being given or used, never take a row away.

#include "coopmenu.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace coop::items {

enum Id : int32_t {
    kHost = 389000,     // Hearth Bell: create a session
    kJoin = 389001,     // Pilgrim's Lantern: join one
    kInvade = 389002,   // Baleful Eye Orb: invade one; there, look for another player to hunt
    kLeave = 389003,    // Vesper Crystal: leave it, or disband it as its host
    kTome = 389004,     // Ominous Tome: turns the page of the world's rules; in free play, our hand for a duel (tome.h)
    // 389005 Dried Fingers (the game's own Taunter's Tongue has the taunt here: items.cpp), 389006 Cursed Pendant, 389008 Parchment of Deliverance: other editions'
    // items. Nobody gets one here, so they have no row.
    kBlossom = 389007,  // Crimson Blossom: counts one's deaths
    kKnell = 389009,    // Death Knell: go to another player
    kBloody = 389010,   // Bloody Mary: counts the session's deaths
    kVigil = 389011,    // Vigil Soapstone: a sign for the others' Death Knells
};

// After the texts (text.h) and before a save is loaded. `act`: what the Co-op page and the hotkeys call as well, so an item
// never does anything else than they do. False: the items are not in, and none is given.
bool install(void (*act)(coopmenu::Action));
void tick();  // each frame, the game's main thread
// Whenever the character has rested at a site of grace and stands up, it gives those that are neither in the bag nor in the
// storage box, as far as the bag has room. False: it gives none, because the rows, the texts or the use are not in.
bool given();

// The game takes our row for this item. False: an update of the game's or another mod has one with its number, and whatever lies in
// the bag under it is not ours to count or to take. The game's main thread.
bool is_ours(int32_t id);
// How many of an item our character carries; in the storage box: `box`. The game's main thread.
int count(int32_t id, int* box = nullptr);
// Into the bag, by the game's own award, whose pop-up shows them; up to ten things. False: the bag has no room for one of them,
// and none is given. The game's main thread.
struct Thing {
    int32_t id;
    int number;
};
bool give(const std::vector<Thing>& things);
int take_all(int32_t id);  // out of the bag again, every one of this item; how many. The game's main thread

// Test commands (the remote control; carried out in tick, the answer in the log):
//   coopitem state             the hooks, and whether each item's row and texts are ours
//   coopitem count             how many of each are carried and in the storage box
//   coopitem give [all | ID]   those a site of grace gives, each that is missing; every one with a row; this one
//   coopitem take [all | ID]   out of the bag again
//   coopitem can               whether each can be used now: the co-op's answer, and the game's with it
//   coopitem use ID            what this item's animation sets off, without the animation
//   coopitem anim ID N         another animation (goodsUseAnim) for this item, until the game ends
// False: not one of these.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::items
