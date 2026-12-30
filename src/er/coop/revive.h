// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: is a character of the game dead, and the game's own way to let it live again, for the copies of the others'
// characters and horses in our game. Main thread only.

#include "peek.h"

namespace coop::revive {

// The mark that a death leaves ([[ChrIns+58h]+C8h]+24h bit 0; set by 3FCE20).
inline bool marked_dead(uintptr_t chr) {
    return (peek::value<uint32_t>(peek::ptr_at(peek::ptr_at(chr ? chr + 0x58 : 0) + 0xC8) + 0x24, 0) & 1) != 0;
}
// The ChrIns' table of functions, +5A0h: void (chr, place, angles, bool no first motion). It ends every effect on it, fills
// its health, clears the mark and what else a death leaves, and starts its motions anew. The game's own callers: the arena
// (658FE0, 65AFA0), the host's word that a member rises (B08780) and Torrent (65ACB0). Both vectors 16-aligned.
inline bool wake(uintptr_t chr, const float* place, const float* angles) {
    const uintptr_t fn = peek::ptr_at(peek::ptr_at(chr) + 0x5A0);
    if (!fn) return false;
    reinterpret_cast<void(__fastcall*)(uintptr_t, const float*, const float*, uint8_t)>(fn)(chr, place, angles, 0);
    return true;
}

}  // namespace coop::revive
