// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a character's behavior graph and the motions it is in. For knell.cpp and mounts.cpp.

#include "peek.h"

namespace coop::behavior {

inline uintptr_t module_of(uintptr_t chr, int offset) { return peek::ptr_at(peek::ptr_at(chr ? chr + 0x190 : 0) + offset); }

// The motions as the time act notes them: ten of them in a ring. `see(motion, second)` for each.
constexpr int kNoted = 10;
template <typename See>
inline void each_motion(uintptr_t chr, See&& see) {
    const uintptr_t acts = module_of(chr, 0x18);
    for (int i = 0; acts && i < kNoted; ++i) {
        see(peek::value<int>(acts + 0x20 + i * 0x10, 0), peek::value<float>(acts + 0x28 + i * 0x10, 0));
    }
}
// The one that runs, 0 while a character stands on foot; -1: none.
inline int motion_now(uintptr_t chr) {
    const uintptr_t acts = module_of(chr, 0x18);
    const int at = acts ? peek::value<int>(acts + 0xC4, -1) : -1;
    return at >= 0 && at < kNoted ? peek::value<int>(acts + 0x20 + at * 0x10, -1) : -1;
}
// The second of the motion that a character is in, of those numbered from .. to; below 0: it is in none of them. The ring above
// holds the motions of the last frames: those of this one lie between +C4h and +C0h (430BC0), and a motion that stands still is
// among them. Between two steps of a character nothing does; then the last four are looked at.
inline float second_of(uintptr_t chr, int from, int to) {
    const uintptr_t acts = module_of(chr, 0x18);
    const int head = acts ? peek::value<int>(acts + 0xC0, -1) : -1;
    int at = acts ? peek::value<int>(acts + 0xC4, -1) : -1;
    if (head < 0 || head >= kNoted || at < 0 || at >= kNoted) return -1;
    if (at == head) at = (head + kNoted - 4) % kNoted;
    float second = -1;
    for (; at != head; at = (at + 1) % kNoted) {
        const int id = peek::value<int>(acts + 0x20 + at * 0x10, -1);
        if (id >= 0 && id % 1000000 >= from && id % 1000000 <= to) second = peek::value<float>(acts + 0x28 + at * 0x10, -1);
    }
    return second;
}
// An event into the graph, as the behavior scripts do it (hkbFireEvent).
inline bool fire(uintptr_t chr, const wchar_t* event) {
    const uintptr_t behavior = module_of(chr, 0x28);
    if (!behavior) return false;
    uintptr_t graph[4] = {};
    coop::at<uintptr_t* __fastcall(uintptr_t, uintptr_t*)>(addr::kBehaviorOf)(behavior, graph);
    if (!graph[0]) return false;
    coop::at<void __fastcall(uintptr_t*, const wchar_t*)>(addr::kFireByName)(graph, event);
    return true;
}

}  // namespace coop::behavior
