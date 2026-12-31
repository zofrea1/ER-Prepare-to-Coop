// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "camerafx.h"

#include "../addr.h"
#include "hook.h"
#include "log.h"
#include "peek.h"

#include <windows.h>

namespace coop::camerafx {

void tick() {
    static ULONGLONG next = 0;
    const ULONGLONG now = GetTickCount64();
    if (now < next || !peek::player()) return;
    next = now + 5000;

    int marked = 0, strange = 0;
    for (const Row& r : kRows) {
        struct {
            uintptr_t at = 0;
            int32_t id = -1;
            uint32_t found = 0;
        } row;
        coop::at<void __fastcall(void*, int32_t)>(addr::kEffectRow)(&row, r.effect);
        if (!row.at || peek::value<int32_t>(row.at + kPicture, -1) != r.picture || peek::value<uint16_t>(row.at + kStateInfo, 1) != 0) {
            ++strange;  // (another mod's data: such a row stays as it is)
            continue;
        }
        const uint8_t is = peek::value<uint8_t>(row.at + kTold, kNotTold);
        if (is & kNotTold) continue;
        const uint8_t now_is = is | kNotTold;
        if (coop::write(row.at + kTold, &now_is, sizeof(now_is))) ++marked;
    }
    if (marked) LOG_INFO("[coop] The air around the camera (leaves, ash, snow): %d effects are each player's own now", marked);
    static bool said = false;
    if (strange && !said) {
        said = true;
        LOG_ERROR("[coop] The air around the camera: %d of the game's effects are not the ones we know: friends' leaves may fly here too", strange);
    }
}

}  // namespace coop::camerafx
