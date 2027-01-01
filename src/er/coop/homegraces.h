// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the graces that are lit for a guest in the host's world, by them or by a teammate. Their marks on the map
// (71000 to 76999) are each player's own, on a visit too, so what is lit is lit at home. When the visit ends two rules are asked,
// of each grace that is lit now and was not before (takehome.cpp keeps the list):
//
//   1. it stands in the room of a boss who is alive at home: the way there would lead past the fight;
//   2. it stands in a place that the player's own story has not opened: the ashen capital before the Erdtree burns, Farum
//      Azula before the forge is lit, the Mountaintops before the medallion is given.
//
// Then its mark goes off again. All others stay, and so does the grace where the player rested last in their own world.
//
// Plain logic, without the game: home_test.cpp. The table: tools/make_er_homegraces.py.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace coop::homegraces {

constexpr uint32_t kFirst = 71000, kLast = 76999;
inline bool is_grace(uint32_t flag) { return flag >= kFirst && flag <= kLast; }

struct Row {
    uint32_t flag;   // the mark on the map
    uint32_t grace;  // its entity
    uint32_t boss;   // whose room it is in, 0 nobody's
    uint32_t place;  // the flag that opens its place, 0 none
};
const Row* rows(size_t* count);  // sorted by flag
const Row* row(uint32_t flag);   // nullptr: it stays wherever it was lit

enum class Answer { Stays, GoesOff, Unknown };
// `home`: a flag of the player's own world; false: it cannot be read. Unknown: nothing is to be written.
Answer ask(uint32_t flag, const std::function<bool(uint32_t flag, bool* on)>& home, std::string* why);

// On the visit itself a grace that is lit at home can stand in the room of a boss who still lives in the host's world: the map would take
// the player past the door, into the fight. There it counts as not lit, until he is beaten. `world`: a flag of the world we are in;
// what cannot be read shuts nothing.
bool shut(uint32_t flag, const std::function<bool(uint32_t flag, bool* on)>& world);

}  // namespace coop::homegraces
