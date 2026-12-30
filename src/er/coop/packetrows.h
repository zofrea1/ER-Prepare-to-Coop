// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the packets of a player of the session that our game has not read yet, as the library keeps them: for rests.cpp
// and unread.cpp.

#include "peek.h"
#include "roomlogic.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <vector>

namespace coop::packetrows {

struct Member {
    uintptr_t at;
    uint64_t id;
};
inline std::vector<Member> session_members() {
    constexpr size_t kMembers = players::kMaxPlayers;
    std::vector<Member> out;
    const uintptr_t man = peek::global(addr::kCSSessionManager);
    if (!man) return out;
    const uintptr_t end = peek::ptr_at(man + 0x80);
    for (uintptr_t m = peek::ptr_at(man + 0x78); m && m < end && out.size() < kMembers; m += 0x100) {
        out.push_back({m, peek::value<uint64_t>(m + 0x10, 0)});
    }
    return out;
}

// A list for each packet number, and one more for all that have come since they were last shared out. Their lock is the
// library's, a critical section at +1030h. Locks are taken in one order only, on every thread: this one, then WorldOrder's, then
// unreadstore.h's, and nothing under those. The game's receive function may run under it: it takes no other lock than this
// one, once more (read: 2042C50 and all that it calls). And the lists are there as long as the member has its reference to the
// connection: the session takes that, never the library's thread.
struct Way {
    static constexpr uint32_t kUnsorted = 0xFF;
    static constexpr uintptr_t kHeads = 0x28, kLock = 0x1030;
    // Of a packet. Its first eight bytes: the next one of the list. A long one lies in several pieces of the store: +8 is the
    // next piece, and each has the size of its own part.
    static constexpr uintptr_t kNextPiece = 8, kSize = 0x10, kNumber = 0x15, kData = 0x18;
    uintptr_t at;
    explicit Way(uintptr_t member) : at(0) {
        const uintptr_t connection = peek::ptr_at(member);
        at = connection ? peek::ptr_at(connection + 0x90) : 0;
    }
    // The store for one player: so many pieces, all in all (20436C0).
    uint32_t pieces() const { return at ? peek::value<uint32_t>(at + 0x14, 0) : 0; }
    uintptr_t first(uint32_t list) const { return at ? peek::ptr_at(at + kHeads + list * 8) : 0; }
    static uint32_t count(uintptr_t way, uint32_t id) {
        uint32_t n = 0;
        for (uintptr_t p = peek::ptr_at(way + kHeads + id * 8); p; p = peek::ptr_at(p)) ++n;
        for (uintptr_t p = peek::ptr_at(way + kHeads + kUnsorted * 8); p; p = peek::ptr_at(p)) n += peek::value<uint8_t>(p + kNumber, 0) == id;
        return n;
    }
};

inline thread_local int t_reading = 0;  // under such a lock nothing may be logged
struct WayLock {
    CRITICAL_SECTION* section;
    explicit WayLock(const Way& way) : section(way.at ? reinterpret_cast<CRITICAL_SECTION*>(way.at + Way::kLock) : nullptr) {
        if (section) EnterCriticalSection(section);
        ++t_reading;
    }
    ~WayLock() {
        --t_reading;
        if (section) LeaveCriticalSection(section);
    }
    WayLock(const WayLock&) = delete;
    WayLock& operator=(const WayLock&) = delete;
};

}  // namespace coop::packetrows
