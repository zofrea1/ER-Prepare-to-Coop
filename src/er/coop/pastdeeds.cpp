// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "pastdeeds.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace coop::pastdeeds {
namespace {

constexpr Row kRows[] = {
    {1100, When::Waits, 0, {}},                                      // a boss of the story is beaten: its item
    {1200, When::Waits, 0, {}},                                      // the same for those of the catacombs and caves
    {3050, When::Waits, -1, {12019280}},                             // the Discarded Palace Key, for Ranni's doll
    {3052, When::Waits, -1, {1036419209}},                           // Latenna's ashes
    {3053, When::Waits, -1, {31009218, 1038419267, 1037549213}},     // the gesture Extreme Repentance
    {3054, When::Waits, -1, {4703}},                                 // the gesture Finger Snap
    {4857, When::Waits, 0, {}},                                      // Ymir's bell bearing, as 1100
    {4858, When::Waits, 4, {}},                                      // Florissax's ashes
    {9300, When::Waits, 4, {}},                                      // the achievements for bosses and endings
    {30102490, When::Waits, -1, {30100465}},                         // the chariot of a hero's grave is destroyed
    {90005774, When::Waits, 0, {}},                                  // a second reward for a thing done
    {90005860, When::AtLoad, 0, {}},                                 // a field boss
    {90005861, When::AtLoad, 0, {}},                                 // a dragon
    {1041512800, When::AtLoad, 0, {}},                               // field bosses with events of their own
    {1048512800, When::AtLoad, 0, {}},
    {1248552800, When::AtLoad, 0, {}},
    {2046382810, When::AtLoad, -1, {2046380800}},
    {2046412810, When::AtLoad, -1, {2046410800}},
    {2046452810, When::AtLoad, -1, {2046450800}},
    {2050402600, When::Door, -1, {2050400600}},                      // a key opens it, and it gives something
    {2050472820, When::AtLoad, 0, {}},
    {2050472821, When::AtLoad, 0, {}},
    {2051442810, When::AtLoad, -1, {2051440800}},
    {2053462600, When::Door, -1, {2053460600}},                      // as 2050402600
};

}  // namespace

const Row* rows(size_t* count) {
    *count = std::size(kRows);
    return kRows;
}

const Row* find(uint32_t event) {
    const Row* const end = std::end(kRows);
    const Row* const at = std::lower_bound(std::begin(kRows), end, event, [](const Row& r, uint32_t e) { return r.event < e; });
    return at != end && at->event == event ? at : nullptr;
}

size_t flags_of(const Row& row, const uint8_t* args, size_t size, uint32_t out[3]) {
    size_t n = 0;
    if (row.arg >= 0) {
        const size_t at = static_cast<size_t>(row.arg);
        uint32_t flag = 0;
        if (args && at + sizeof(flag) <= size) std::memcpy(&flag, args + at, sizeof(flag));
        if (flag) out[n++] = flag;
    }
    for (const uint32_t flag : row.flags) {
        if (flag) out[n++] = flag;
    }
    return n;
}

bool tower_marks(const uint8_t* args, size_t size, TowerMarks* out) {
    // Its first parameter is the mark of the restored rune, 191 to 196: twenty on from that of the rune (lots 10010, 10301,
    // 10041, 10221, 10121, 10201 of ItemLotParam_map, in this order).
    uint32_t restored = 0;
    if (args && size >= sizeof(restored)) std::memcpy(&restored, args, sizeof(restored));
    *out = {restored - 20, restored};
    return restored >= 191 && restored <= 196;
}

}  // namespace coop::pastdeeds
