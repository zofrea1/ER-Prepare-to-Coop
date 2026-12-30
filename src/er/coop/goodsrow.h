// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: where an item may be used, in the game's own data in memory (EquipParamGoods). The game's check (68F310) then
// says yes wherever it is asked; everything else that it asks for stays as it is.

#include "peek.h"

namespace coop::goodsrow {

// The row, 0 when there is none. New after the game has loaded its data again: not to be kept.
inline uintptr_t row_of(int id) {
    struct {
        int32_t id = 0;
        uint32_t pad = 0;
        uintptr_t row = 0;
    } at;
    coop::at<void __fastcall(void*, int)>(addr::kGoodsRow)(&at, id);
    return at.row;
}

constexpr uint8_t kByGuest = 0x04;      // +48h bit 2 enable_friendly: a guest is a friendly phantom to the game
constexpr uint8_t kInSession = 0x10;    // +48h bit 4 enable_multi
// True when the row did not have them all and has them now.
inline bool allow(uintptr_t row, uint8_t bits) {
    const uint8_t has = row ? peek::value<uint8_t>(row + 0x48, 0xFF) : 0xFF;
    if ((has & bits) == bits) return false;
    const uint8_t now = has | bits;
    return coop::write(row + 0x48, &now, 1);
}

}  // namespace coop::goodsrow
