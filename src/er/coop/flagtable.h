// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: which event flag is whose in a shared world. The numbers come from the game's data (flagtable.inc, made by
// tools/make_er_flags.py); the groups are Prepare to Co-op's rules (er-port\events-design.md; Dark Souls III's
// rules.cpp shared_flag, own_copy_flag, player_flag_group and its world_flags.inc in one table).
//
// A flag's number: below 10,000,000 it belongs to no map; else it is AABB0CDDD, a dungeon's (m AA_BB), or 1XXYY0CDDD /
// 2XXYY0CDDD, an open tile's (m60_XX_YY, m61_XX_YY). C, the thousands digit, says how the game keeps it: 2, 3 and 5 are
// of the moment (cleared by a rest and a load), the others are saved.
//
// No game code and no game memory here: the tests compile this file alone.

#include <cstddef>
#include <cstdint>

namespace coop::flagtable {

enum Group : uint8_t {
    kUnknown = 0,         // nothing in the game's data sets it: `lasting_world` has a rule for its number
    kWorldStays = 1,      // the world's, saved; never goes home with a guest (the burned Erdtree, the festival, the lap)
    kWorldDeed = 2,       // the world's, saved; goes home when the guest's own game did it
    kWorldWitnessed = 3,  // the world's, saved; goes home whoever did it (a boss, a named event), only when it goes on
    kWorldNpcStep = 4,    // the world's, saved; an NPC's step: home only when the NPC stands alike in both worlds
    kMoment = 5,          // the world's, of the moment: the game's own packets carry it
    kOwn = 6,             // the player's own (taken, bought, learned, lit)
    kTalk = 7,            // what an NPC has said: the world's memory, one for all who play in it
    kMachine = 8,         // this game's alone (a lift is in place, a box was answered, the clock)
    kOwner = 9,           // of the game that owns the map (an NPC's sign)
    kEnding = 10,         // an ending or the next journey: held, never passed on
    kPulse = 11,          // no state but a call: one of the story's people is to be looked at anew. The person's own script,
                          // which only the host's game runs, takes it off at once and waits for the next one
    kWorldHosts = 12,     // the world's, saved; the host's game alone changes it: the burning of the Erdtree is decided, and
                          // what a talk reads off the player who speaks. Never goes home
    kGroups
};
const char* name(Group g);

struct Entry {
    Group group = kUnknown;
    bool game_sends = false;  // the game itself tells everyone of a change (EMEVD 2003[69], packet 1A)
};
Entry of(uint32_t flag);

// The world's and saved: what a guest must see as the host has it, and what the host must learn from a guest. For a
// number the data does not know: a map's flag whose digit the game keeps and hands over as the world's (0, 1, 4, 8).
bool lasting_world(uint32_t flag);
// What goes between the games of a session as a state: the above, and what has been said (kTalk). All of a world's memory
// or nothing: a person who had greeted one player only would shut their shop to the next.
bool shared(uint32_t flag);
// The calls (kPulse), ascending.
const uint32_t* pulses(size_t* count);
// A flag of the moment that a talk sets and the scripts wait for. The talk runs in the game of whoever speaks: the others, whose
// own scripts move the same people, and the host's, which alone runs some of the scripts, have to be told.
bool told_moment(uint32_t flag);
// One of these that a script sets or takes off, for another that runs in the host's game alone.
bool told_by_scripts(uint32_t flag);
// The flags of the moment (kMachine) by which the menu of every grace knows where this player is, and what was said to them there,
// ascending: the Roundtable's table, the graces where Melina, Ranni or the Forge has something to say. And the one by which the event
// of Placidusax knows that this player has lain down: while it is on, nobody is offered to lie down.
const uint32_t* of_own_place(size_t* count);
// Of the flags that stay by their group (kWorldStays, kWorldHosts): goes home with a guest all the same, with the victory it
// belongs to or as a step of a story (homerules.h): the burning and the sealing tree, Radahn's festival, the Roundtable, the bells.
bool goes_along(uint32_t flag);
// The bosses and named events (kWorldWitnessed), ascending.
const uint32_t* witnessed(size_t* count);
// Saved with the game, by the number alone (5D2B70: 5000-5999 and the maps' digits 2, 3 and 5 are not).
bool saved(uint32_t flag);

// The blocks of 1000 (flag / 1000) that hold a `shared` flag the data knows, ascending: what the full copy at a join is
// made of.
const uint32_t* world_blocks(size_t* count);
// The blocks of 1000 that hold nothing but a player's own flags and that the game does not leave with the player
// itself: every map's digit 7 (taken), 100-599 (taken and bought), 700 to 720 (the tutorial's hints), ascending.
const uint32_t* own_blocks(size_t* count);

constexpr uint32_t kFlagsPerBlock = 1000;
constexpr uint32_t kBlockBytes = 125;
// The place of a flag in its block's bytes: the highest bit first (5FA700).
// Whether a flag is one of a map's own. A tile of the open world may be a big one (its last byte: 1 is two by two of the small ones, 2
// four by four); the numbers of the flags name small ones. (homerules.h map_of: the other way round.)
inline bool of_map(uint32_t flag, uint32_t map) {
    const uint32_t area = map >> 24, x = map >> 16 & 0xFF, y = map >> 8 & 0xFF, size = map & 0xF;
    if (area != 60 && area != 61) return flag >= 10000000 && flag < 100000000 && flag / 1000000 == area && flag / 10000 % 100 == x;
    return flag / 1000000000 == area - 59 && flag / 1000000 % 100 >> size == x && flag / 10000 % 100 >> size == y;
}
inline uint32_t byte_of(uint32_t flag) { return (flag % kFlagsPerBlock) >> 3; }
inline uint8_t bit_of(uint32_t flag) { return static_cast<uint8_t>(0x80 >> (flag % kFlagsPerBlock & 7)); }

}  // namespace coop::flagtable
