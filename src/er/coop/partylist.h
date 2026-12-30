// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <cstdint>

// Elden Ring: the game's party record with room for more than six (partylist.cpp).
namespace coop::partylist {

constexpr int kGameEntries = 6;
constexpr int kWide = 72;  // 64 players, five of the game's own characters, and three to spare
constexpr int kNpcHandles = 5;  // the game's own characters that can be summoned at a time

// The record's fields by the game's own offsets.
constexpr uint32_t kEntries = 0x28, kEntry = 0x30;                 // the entries: {u64 handle, +8 kind, +Ch step, ..}
constexpr uint32_t kFieldsFrom = 0x148, kFieldsEnd = 0x1A8;        // the fields behind the six entries, to the record's end
constexpr uint32_t kBefore = kFieldsEnd - kFieldsFrom;             // ... stand in front of the record in the wide one
constexpr uint32_t kBytes = kBefore + kEntries + kWide * kEntry;   // the wide record with them
static_assert(kBytes % 8 == 0 && kFieldsFrom == kEntries + kGameEntries * kEntry);

// Where a field lies: the game's offset in, today's out.
constexpr int32_t moved(int32_t offset) {
    return offset >= static_cast<int32_t>(kFieldsFrom) && offset < static_cast<int32_t>(kFieldsEnd) ? offset - static_cast<int32_t>(kFieldsEnd) : offset;
}
// Is there a place for one more: an entry; for one of the game's own characters (kind 2) also one of the five handles, unless
// it has one. The game asks for less than six in all, the players' limit; here nobody takes a player's place.
constexpr bool room_for(int entries_in_use, int kind, int handles_in_use, bool has_handle) {
    return entries_in_use < kWide && (kind != 2 || has_handle || handles_in_use < kNpcHandles);
}

// All of the places or none; before the game makes the record (GameMan's constructor). False: it keeps its six entries.
bool install();
void put_back();   // everything as it was: only while the game has not made the record
int entries();     // kWide after install(), else six
int field(int offset);  // moved() after install(), else the same
int sites();       // how many places install() changes
// Diagnostics (crowd.cpp): any number of kind 2.
void set_npc_test(bool on);

}  // namespace coop::partylist
