// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a place of the world as our game has it now, and how our character stands: for the Death Knell (knell.cpp), the
// summon signs (signs.cpp) and the camera (spectate.cpp). Places travel between the games as a block and a position in it: every
// game has its own middle of the world, and moves it, so a place in the world is asked for anew each time it is needed.

#include "game.h"
#include "peek.h"
#include "../addr.h"

#include <cstdint>

namespace coop::ground {

using coop::game::Place;

// The game's own two questions about a block (4DF450): is it in this world now, and is it loaded.
inline bool loaded(uint32_t block) {
    const uintptr_t all = peek::ptr_at(peek::global(addr::kFieldArea) + 0x18);
    if (!all || block == 0xFFFFFFFF) return false;
    const uintptr_t one = coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kBlockRes)(all, &block);
    return one && peek::value<uint8_t>(one + 0xB8, 0) != 0;
}
// The number that an open tile has in this world now. 48 of the small ones exist twice, m60_44_36_00 and m60_44_36_10: before and
// after the meteor or the burning. The game's own answer (it goes by the changes of the world that are in force); any other
// block's is its number.
inline uint32_t tile_now(uint32_t block) {
    const uint32_t area = block >> 24;
    if (area != 60 && area != 61) return block;
    const uint32_t first = block & 0xFFFFFF0F;
    uint32_t now = first;
    coop::at<uint32_t* __fastcall(uint32_t*, const uint32_t*, bool)>(addr::kTileNow)(&now, &first, false);
    return now;
}
// A place of a block in this game's world now. An open tile's is known also when the tile is not loaded.
inline bool in_world(const Place& p, float to[4]) {
    alignas(16) const float in[4] = {p.pos[0], p.pos[1], p.pos[2], 1.0f};
    return coop::at<bool __fastcall(float*, const float*, const uint32_t*)>(addr::kBlockToWorld)(to, in, &p.map);
}
// As the game's own creatures ask before they warp (CSGoalToTargetWarp): from two metres above, four down.
inline bool under(const float place[4], float hit[4]) {
    const uintptr_t havok = peek::ptr_at(peek::global(addr::kCSHavokMan) + 0x98);
    if (!havok) return false;
    alignas(16) const float from[4] = {place[0], place[1] + 2.0f, place[2], 1.0f};
    alignas(16) const float way[4] = {0.0f, -4.0f, 0.0f, 0.0f};
    return coop::at<bool __fastcall(uintptr_t, uint32_t, const float*, const float*, float*, float*, void*)>(addr::kRay)(
        havok, 0x16, from, way, hit, nullptr, nullptr);
}

// ---------------------------------------------------------------- our own character
// The horse we sit on, 0: none.
inline uintptr_t mount_of(uintptr_t chr) {
    const uintptr_t ride = peek::ptr_at(peek::ptr_at(chr + 0x190) + 0xE8);
    return ride ? coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kMountOf)(ride) : 0;
}
inline bool mounted(uintptr_t chr) { return mount_of(chr) != 0; }
// On a ladder, in a fall, or on the way into the saddle.
inline bool off_ground() {
    const uintptr_t chr = peek::player(), modules = peek::ptr_at(chr + 0x190);
    const uintptr_t fall = peek::ptr_at(modules + 0x70), ladder = peek::ptr_at(modules + 0x78), ride = peek::ptr_at(modules + 0xE8);
    const auto asks = [](const addr::Site& question, uintptr_t of) { return coop::at<bool __fastcall(uintptr_t)>(question)(of); };
    if (!fall || !ladder || !ride) return true;
    // (a rider falls when the horse does: +136h, the scripts' question 537)
    const bool falls = mounted(chr) ? peek::value<uint8_t>(ride + 0x136, 0) != 0 : asks(addr::kIsFalling, fall);
    return falls || asks(addr::kIsOnLadder, ladder) || asks(addr::kIsMounting, ride);
}
// The floor under us takes a summon sign: the game's own two answers. It notes for each character, whenever the floor under
// it changes, whether a sign may lie there (+2E7h, bit 3; 3F67E0: any ground of the map, and of the objects those whose row
// in AssetEnvironmentGeometryParam says isEnableSignPreBreak or ...PostBreak: 100 of the 107 that move do not), and in each
// frame whether it is carried by an object that can move (+1C7h, bit 6; 3FFC20: isMoveObj), also while that one stands still.
inline bool takes_a_sign(uintptr_t chr) {
    return (peek::value<uint8_t>(chr + 0x2E7, 0) & 0x08) && !(peek::value<uint8_t>(chr + 0x1C7, 0x40) & 0x40);
}
inline bool stands_where_a_sign_may_lie() {
    const uintptr_t chr = peek::player(), horse = chr ? mount_of(chr) : 0;
    return chr && takes_a_sign(horse ? horse : chr);
}

}  // namespace coop::ground
