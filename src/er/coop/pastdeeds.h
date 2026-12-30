// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the scripts that pay a player for the state of the world alone, by their ids in the game's event files.
//
// Nobody has to do anything for these rewards: the script waits until a lasting flag of the world is on, or finds it on when
// the map loads, and gives. In the player's own world that is the boss it has just beaten. In a host's world every flag that
// the host has ever set is on from the first frame, so a guest would be paid for all of the host's story by joining: 52
// bosses of the story, 59 of the catacombs and caves, 86 in the open field, 32 achievements (on Steam, for good), and the
// marks for it all in the guest's own save. So the question is not "is it on" but "has it come on since we are here" (rewards.h).
//
// No game code here: tests\er\rewards_test.cpp compiles this alone. The list is held against the event files by a tool of the
// port's workspace (er-port, tools/data/pastpay.py), which plays every script that gives anything for a guest that stands
// still in the world of a host further on.

#include <cstddef>
#include <cstdint>

namespace coop::pastdeeds {

enum class When : uint8_t {
    Waits,   // it waits for the flag, and for nothing that happens near the player: only the flag lets it go on
    AtLoad,  // it finds the flag on when the map loads; else it waits for the deed itself (the boss's death), and pays that
    Door,    // as AtLoad, but its first question is whose world it is, and then it takes a door out of use that is open: it
             // must run, and only the reward is refused
};
struct Row {
    uint32_t event;
    When when;
    int16_t arg;        // the flag is a parameter of the event, at this byte of its parameters; -1: it is written here
    uint32_t flags[3];  // one of them is enough
};

// Sorted by event.
const Row* rows(size_t* count);
// Null: the script is none of these.
const Row* find(uint32_t event);
// The flags that this event's reward stands for. `args`: the event's own parameters. Returns how many.
size_t flags_of(const Row& row, const uint8_t* args, size_t size, uint32_t out[3]);

// The six towers where a great rune gets its power back (90005110): the script asks whether the rune's owner is dead, takes
// the rune away and gives the restored one. In the player's own world whoever has beaten the owner has the rune. A guest may
// stand there without one, and the script would give them the restored rune for nothing.
constexpr uint32_t kRuneTower = 90005110;
// Two marks of the player's own: they have got the rune (171 to 176), and this tower has restored it (191 to 196). False: the
// parameters are not a tower's.
struct TowerMarks {
    uint32_t rune, restored;
};
bool tower_marks(const uint8_t* args, size_t size, TowerMarks* out);

}  // namespace coop::pastdeeds
