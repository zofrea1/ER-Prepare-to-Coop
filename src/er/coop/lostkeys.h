// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the key things that earlier builds lost on a visit come back, once.
//
// Up to 2026-12-24 a guest had the game's list of key things for a visit (guestshare.h). What was put into it was gone with
// the visit, and the mark "taken" went home: a bell bearing, a map, a Memory Stone that nobody can pick up a second time.
//
// At home that can be seen. A thing's mark is the player's own and is set by getting it, by nothing else. So where a mark is on
// and the thing is in neither the bag nor the box, it is lost, if nothing in the game ever takes it (maps, cookbooks,
// whetblades, Memory Stones, Talisman Pouches, crystal tears, pots, most keys) or if what takes it leaves a flag behind, and
// that flag is off (bell bearings, scrolls and prayerbooks, letters, needles). A new journey takes the story's things out of
// the bag and clears their marks in the same moment (B10350), so a later one makes no difference.
// What is used up without a trace (Stonesword Keys, Larval Tears, Dragon Hearts, ..) cannot be told from what is lost: the log
// says how many were got and how many are here, and nobody gets anything.
//
// Each character is looked at once, standing at home; a flag in the own save says that it is done (kLooked). A new journey
// clears it, and then there is nothing to find. With a mod that puts other things into the item lots the marks mean something
// else: then nothing is given at all.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace coop::lostkeys {

// In the block of the item marks, as those of gifts.inc: saved, and never used by the game. The last one, far from theirs.
constexpr uint32_t kLooked = 400999;

constexpr uint8_t kNoLot = 0, kMapLot = 1, kEnemyLot = 2;  // the list's own numbers, not the game's (handout.h)
struct Flag {
    uint32_t flag;
    uint32_t lot;   // which gives the thing with this mark
    uint8_t table;  // its table: ItemLotParam_map (1) or _enemy (2); 0: no lot
};
struct Thing {
    uint32_t goods;
    uint8_t most;          // one has no more of it
    uint16_t first;        // in the list of flags: first its marks, then those that say that it is gone
    uint8_t marks, gone;
};
struct Lost {
    uint32_t goods;
    int number;
};
struct Used {
    uint32_t goods;
    int got, here;  // by the marks; in the bag and the box
};

// The player's game, as the look asks it.
class Game {
public:
    virtual ~Game() = default;
    virtual bool on(uint32_t flag) = 0;    // in the own world; a mark that only says "not for us" (gifts.h) is off
    virtual int here(uint32_t goods) = 0;  // in the bag and the box
    virtual bool gives(uint32_t lot, uint8_t table, uint32_t goods) = 0;  // this lot has this thing in it
};

int lost(const Thing& t, const Flag* flags, Game& game);  // how many of it are lost
bool lots_are_the_games(Game& game);  // every lot of the list still gives what it does in the game
std::vector<Lost> all_lost(Game& game);
std::vector<Used> used_up(Game& game);  // those with more marks than are here

void tick();  // the game's main thread
void command(const std::vector<std::string>& words);  // lostkeys [again]

}  // namespace coop::lostkeys
