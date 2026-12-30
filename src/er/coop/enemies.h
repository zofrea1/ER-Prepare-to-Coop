// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the characters that are loaded here, and who runs them. On the game's main thread.

#include "behavior.h"
#include "chrname.h"
#include "peek.h"
#include "timeact.h"

#include <cstdint>

namespace coop::enemies {

constexpr uintptr_t kSets = 0x1CC58, kFirstSet = 0x1CC60, kNextSet = 0x18;  // WorldChrMan+: the sets of characters: how many, the first
constexpr uintptr_t kRoom = 0x10, kEntries = 0x18, kNextEntry = 0x10;        // a set: its room, and its entries, the character first

// Its name (chrname.h), the same in every game of a session.
inline uint64_t name_of(uintptr_t chr) { return peek::value<uint64_t>(chr + chrname::kAt, 0); }
// The one of that name; 0: it is not loaded here.
inline uintptr_t loaded(uint64_t name) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man && chrname::valid(name) ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &name) : 0;
}
// The AI of an enemy, 0 for a player (as the game asks: 2CA700). It asks one that is here for certain; ours can be on its way out,
// and has lost its mover then (4D1600).
inline uintptr_t ai_of(uintptr_t chr) {
    const uintptr_t mover_of = peek::ptr_at(peek::ptr_at(chr) + 0x1D0);
    if (!mover_of || mover_of != coop::va(addr::kEnemyMover) || !peek::ptr_at(chr + 0x580)) return 0;
    const uintptr_t mover = coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kEnemyMover)(chr);
    return mover ? peek::ptr_at(mover + 0xC0) : 0;
}
// This game runs it. (The game's own question does not ask whether the character still has its modules, ChrIns+190h: 3F43BB. One
// that is on its way out as a trip begins has none.)
inline bool runs(uintptr_t chr) {
    return peek::ptr_at(behavior::module_of(chr, 0xE8) + 0x10) && coop::at<bool __fastcall(uintptr_t)>(addr::kRunsChr)(chr);
}
// Another player's game runs it, by the last sharing-out. False while nobody does, and without a session. (Both answers are bits of
// one word, written together.)
inline bool runs_elsewhere(uintptr_t chr) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    uint32_t handle[2] = {}, again[2] = {};  // (each function keeps its own)
    if (!man || !coop::read(chr + chrname::kPacketsAt, &handle) || !coop::read(chr + chrname::kPacketsAt, &again)) return false;
    using Asks = bool __fastcall(uintptr_t, uint32_t*);
    return coop::at<Asks>(addr::kSomebodyRuns)(man, handle) && !coop::at<Asks>(addr::kWeRun)(man, again);
}
// The scripts' switch of its mind (EMEVD 2004[01]), which is each game's own. With it off a character that another game runs takes neither
// the places nor the motions that come from there, only its health: it stands where it is (3C8DB0).
inline bool mind_is_on(uintptr_t chr) { return (peek::value<uint8_t>(peek::ptr_at(chr ? chr + 0x58 : 0) + 0xE8, 0) & 0x20) != 0; }
// (Not the same as `not on`: one without that part has no such switch.)
inline bool mind_is_off(uintptr_t chr) { return peek::ptr_at(chr ? chr + 0x58 : 0) && !mind_is_on(chr); }
inline void switch_mind_on(uintptr_t chr) {
    if (chr && peek::ptr_at(chr + 0x58)) coop::at<void __fastcall(uintptr_t, uint8_t)>(addr::kSetMind)(chr, 1);
}
// The motion that it is in.
inline timeact::Motion motion_of(uintptr_t chr) {
    const uintptr_t acts = behavior::module_of(chr, 0x18);
    struct Note {
        int number;
        uint32_t from;
        float second, weight;
    };
    struct Notes {
        Note note[timeact::kRing];
        int next, first;  // +C0h, +C4h
    } notes;
    if (!acts || !coop::read(acts + 0x20, &notes, sizeof(notes))) return {};
    timeact::Motion ring[timeact::kRing];
    for (int i = 0; i < timeact::kRing; ++i) ring[i] = {notes.note[i].number, notes.note[i].second};
    return timeact::running(ring, notes.first, notes.next);
}
// Every character that stands in a set of a map: fn(character).
template <class Fn>
void each(Fn&& fn) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const int sets = man ? peek::value<int>(man + kSets, 0) : 0;
    for (int i = 0; i < sets && i < 0x200; ++i) {
        const uintptr_t set = peek::ptr_at(man + kFirstSet + i * kNextSet);
        const int room = set ? peek::value<int>(set + kRoom, 0) : 0;
        const uintptr_t entries = set ? peek::ptr_at(set + kEntries) : 0;
        for (int n = 0; entries && n < room && n < 0x2000; ++n) {
            if (const uintptr_t chr = peek::ptr_at(entries + n * kNextEntry)) fn(chr);
        }
    }
}

}  // namespace coop::enemies
