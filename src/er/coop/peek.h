// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: guarded reads of the game's memory, for rules.cpp, team.cpp, deaths.cpp and rests.cpp. A wrong address gives
// the value for "nothing", never a crash.

#include "../addr.h"

#include <cmath>
#include <cstdint>

namespace coop::peek {

// A field of an object that is not there: its pointer was 0, so the address is the field's offset. Windows never has memory
// in the first 64 KB; a guarded read there would only fill the log with caught faults (every load did, 2026-12-23).
inline bool nowhere(uintptr_t addr) { return addr < 0x10000; }

inline uintptr_t ptr_at(uintptr_t addr) {
    uintptr_t p = 0;
    return !nowhere(addr) && coop::read_ptr(addr, &p) ? p : 0;
}
inline uintptr_t global(uintptr_t rva) { return rva ? ptr_at(coop::va(rva)) : 0; }
template <typename T>
inline T value(uintptr_t addr, T none) {
    T v{};
    return !nowhere(addr) && coop::read(addr, &v) ? v : none;
}
// Our character (its PlayerIns), 0 while there is none.
inline uintptr_t player() {
    const uintptr_t man = global(addr::kWorldChrMan);
    return man ? ptr_at(man + 0x1E508) : 0;
}
// A character's health, `none` when it cannot be read.
inline int health(uintptr_t chr, int none) {
    const uintptr_t data = ptr_at(ptr_at(chr ? chr + 0x190 : 0));
    return data ? value<int>(data + 0x138, none) : none;
}
inline int max_health(uintptr_t chr, int none) {
    const uintptr_t data = ptr_at(ptr_at(chr ? chr + 0x190 : 0));
    return data ? value<int>(data + 0x13C, none) : none;
}
// The middle of the world is moving, and only the first half of it is done (horseplace.h): in our tick, for one frame.
inline bool half_moved() { return value<uint8_t>(global(addr::kFieldArea) + 0x241, 0) != 0; }
// How far apart two characters are, below 0 when one of them stands nowhere.
inline float metres_between(uintptr_t one, uintptr_t other) {
    if (!one || !other || !ptr_at(one + 0x58) || !ptr_at(other + 0x58)) return -1;
    alignas(16) float a[4] = {}, b[4] = {};  // (the game writes a whole vector with an aligned store)
    const auto where = coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition);
    where(one, a);
    where(other, b);
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

}  // namespace coop::peek
