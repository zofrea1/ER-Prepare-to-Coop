// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what a player is to have and their own game did not give them. The one place of ours that has the game give
// something: give(). And the gifts for everybody in the session (gifts.h says which): the game's own calls that give a lot or a
// gesture, in a talk and in a script, are watched; what they give is told to the other co-op players' games, and each of them
// gives the same to its own player.
//
// A gift is given by the game's own award (55DC70): it rolls the lot, shows the item box, puts the thing into the bag, else
// into the chest, else on the ground before the player's feet, and sets the lot's flag, its mark, in the player's own world
// (taken.h). Nothing of ours puts an item anywhere.
//
// Dark Souls III's module of this name is something else: how enemies are dealt out among more than six players. This edition
// has no use for it.

#include "gifts.h"

#include <cstdint>
#include <string>
#include <vector>

namespace coop::handout {

// After dearxan, and after taken.cpp's. False: a hook is not in; the log names it, and what that way gives stays with who got it.
bool install();
void tick();  // the co-op's tick, after the session's

// ---------------------------------------------------------------- the giver
// Whose lots: what lies in the world and what scripts and talks give (ItemLotParam_map), or what an enemy carries
// (ItemLotParam_enemy). The game's award knows the first only; for the second it is told so while we call it.
enum class Table : uint8_t { Enemy = 0, Map = 1 };

// Our own player is to have this item lot (ItemLotParam_map) with all rows that follow it, unless every one of its marks is on
// in their own world. It is given when they stand in the world, alive, in no load and no cutscene, one gift a frame; until then
// it waits, through loads, deaths and the end of the session, at home if need be. Only another character (or the end of the
// game) ends the wait. Asked again for a lot that waits or that they have: nothing more happens. From any thread.
// `why`: for the log, a text that stays.
// A lot without a mark is never given (an error in the log): nobody could say whether they have had it. Nor is one of two
// rewards that exclude each other, when they have the other. Of an enemy's lot, name the row that always falls: the rows
// before it are its ordinary drops, rolled by chance, and have no mark.
void give(uint32_t lot, const char* why, Table table = Table::Map);
void give_gesture(uint32_t gesture, const char* why);
// The other co-op players are to have it as well, as if our game had just given it to us. `by`: the script or the talk, for the
// log. From any thread.
void tell(uint32_t lot, uint32_t by);
void tell_gesture(uint32_t gesture, uint32_t by);
void tell_mark(uint32_t mark, uint32_t by);  // gifts.h, fought
// The visit is over: of rewards that exclude each other the side that our player has not got is shut at home (gifts.h). Done again
// for what they are given at home after it. The game's thread.
void shut_other_sides();
std::vector<gifts::Shut> other_sides();  // ... what that would write now
// TestNoHomeWrites (takehome.h): the log says what would be shut, and nothing is.
void only_say(bool yes);
// Something is to be ours and has not come yet. The co-op's tick and the session's calls.
bool waits();
// Every mark of the lot is on in our player's own world: they have had it. False for a lot without marks. The game's thread.
bool has(uint32_t lot, Table table = Table::Map);
// Its marks; none for a lot that give() would refuse. The game's thread.
std::vector<uint32_t> marks(uint32_t lot, Table table = Table::Map);
// Our player could take something now. The game's thread.
bool can_take();
// What an ordinary enemy leaves, by chance, into our player's inventory at once: for killpay.cpp, which knows that they have not
// had it. No mark is asked for (one that the lot has is the game's to heed). Only when can_take(). False: the award failed.
bool draw(uint32_t lot, Table table);
// Told of each lot that was asked for by give() or by another player's game, once its marks are on: it has just been given, or
// the player had it already. Not of an enemy's lot. From tick().
void on_given(void (*fn)(uint32_t lot));

// ---------------------------------------------------------------- the gifts for everybody
// Asked by rewards.cpp, which has the hook, before a script gives a lot in our game: true: it gives us nothing: we are in
// another's world and have the other side's reward, or this side was shut when a visit ended.
bool withheld(uint32_t event, uint32_t lot);
// And after it.
void by_script(uint32_t event, uint32_t lot);

// Diagnostics:
//   gift                      what is still to be given to us
//   gift lot|gesture N        our game gives it now, as a talk would, and the others are told
//   gift enemy N              our game gives an enemy's lot now; nobody is told
//   gift told lot|gesture N   as if another player's game had told it
//   gift wait SECONDS         nothing is given for so long, as if we were loading
void command(const std::vector<std::string>& words);

}  // namespace coop::handout
