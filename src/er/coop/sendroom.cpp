// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "sendroom.h"

#include <algorithm>
#include <atomic>

#include <windows.h>

#include "../addr.h"
#include "log.h"
#include "packetrows.h"
#include "peek.h"
#include "steam.h"

namespace coop::sendroom {
namespace {

constexpr uintptr_t kAll = 0x2C, kEachAt = 0x30;  // of the session's settings
constexpr uintptr_t kWaiting = 0xF0;              // of a member's connection: pieces that wait
constexpr uint32_t kGames = 256;
constexpr uint64_t kLittle = 5 * 1024 * 1024;  // a third of it: worth a line

using FillFn = void (*)(uintptr_t man, uintptr_t settings, uint8_t kind, int most, uintptr_t more);
FillFn g_fill = nullptr;

// Free bytes in the game's memory for the network (15 MB), all that waits lies in it. With less than 64 KB the game leaves the
// session by itself (CB37BC).
uint64_t free_memory() {
    const uintptr_t area = peek::global(addr::kNetworkMemory), table = peek::ptr_at(area);
    const uintptr_t ask = table ? peek::ptr_at(table + 0x30) : 0;
    return ask ? reinterpret_cast<uint64_t (*)(uintptr_t)>(ask)(area) : 0;
}

// Each packet for a player goes through here, on whatever thread sends it. The peaks last a few milliseconds: only here are
// they seen.
using QueueFn = bool (*)(uintptr_t connection, uint8_t number, const void* bytes, uint32_t size, uint8_t how);
QueueFn g_queue = nullptr;
std::atomic<uint32_t> g_most{0}, g_refused{0};
std::atomic<uintptr_t> g_whose{0};

bool hk_queue(uintptr_t connection, uint8_t number, const void* bytes, uint32_t size, uint8_t how) {
    const bool taken = g_queue(connection, number, bytes, size, how);
    const uint32_t n = peek::value<uint32_t>(connection + kWaiting, 0);
    if (n > g_most.load(std::memory_order_relaxed)) g_most = n, g_whose = connection;
    if (!taken) ++g_refused;
    return taken;
}

// Creating and joining a session both ask it.
void hk_fill(uintptr_t man, uintptr_t settings, uint8_t kind, int most, uintptr_t more) {
    g_fill(man, settings, kind, most, more);
    uint32_t* const all = reinterpret_cast<uint32_t*>(settings + kAll);
    uint32_t* const each = reinterpret_cast<uint32_t*>(settings + kEachAt);
    const uint32_t was_all = *all, was = *each;
    if (widen(all, each)) {
        LOG_INFO("[coop] Session: room for %u pieces that wait to be sent to each player (the game: %u), %u in all; %llu KB of the network's memory free",
                 *each, was, *all, static_cast<unsigned long long>(free_memory() / 1024));
    }
    else LOG_ERROR("[coop] Session: the room for what waits to be sent is not as known (%u for each, %u in all): left alone", was, was_all);
}

}  // namespace

void tick() {
    static uint64_t since = 0, asked = 0, least = ~0ull;
    static uintptr_t connection = 0;
    static uint64_t who = 0;
    const uintptr_t whose = g_whose;
    bool others = false;
    for (const packetrows::Member& m : packetrows::session_members()) {
        if (!m.id || m.id == steam::self()) continue;
        others = true;
        if (whose && whose != connection && peek::ptr_at(m.at) == whose) connection = whose, who = m.id;
    }
    const uint64_t now = GetTickCount64();
    if (others && now - asked >= 1000) least = (std::min)(least, free_memory()), asked = now;
    if (now - since < 60000) return;
    since = now;
    const uint32_t most = g_most.exchange(0), refused = g_refused.exchange(0);
    if (refused) LOG_ERROR("[coop] Session: %u packets found no room among those that wait to be sent (at most %u pieces)", refused, most);
    else if (most > kGames) LOG_INFO("[coop] Session: up to %u pieces waited to be sent to %s in the last minute, more than the game has room for", most, whose == connection ? steam::tag(who).c_str() : "a player");
    if (least < kLittle) LOG_INFO("[coop] Session: only %llu KB of the network's memory were free in the last minute", static_cast<unsigned long long>(least / 1024));
    g_whose = 0;
    least = ~0ull;
}

bool install() {
    if (addr::matches(addr::kSessionSettings)) g_fill = reinterpret_cast<FillFn>(addr::detour(addr::kSessionSettings, reinterpret_cast<void*>(&hk_fill)));
    if (!g_fill) LOG_ERROR("[coop] Session: the room for what waits to be sent stays the game's: a hook did not go in");
    if (addr::matches(addr::kQueuePacket)) g_queue = reinterpret_cast<QueueFn>(addr::detour(addr::kQueuePacket, reinterpret_cast<void*>(&hk_queue)));
    if (!g_queue) LOG_ERROR("[coop] Session: the log does not say how much waits to be sent: a hook did not go in");
    return g_fill != nullptr;
}

}  // namespace coop::sendroom
