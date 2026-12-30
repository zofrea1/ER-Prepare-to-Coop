// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// See discovery.h. Read in 2.7.2.0's code: 687800, its two readers 5586E0 (each roll of a lot) and 6877E0 (the status screen).
#include "discovery.h"

#include "log.h"
#include "rules.h"
#include "session.h"

#include "../addr.h"

#include <atomic>
#include <cstdint>

namespace coop::discovery {

namespace {

using DiscoveryFn = float __fastcall(uintptr_t player, uintptr_t effects);  // 1.0 for 100
DiscoveryFn* g_games = nullptr;
std::atomic<int> g_points{0};

float __fastcall hk_discovery(uintptr_t player, uintptr_t effects) {
    return g_games(player, effects) + static_cast<float>(g_points.load(std::memory_order_relaxed)) / 100.0f;
}

}  // namespace

bool install() {
    return rules::detour(addr::kDiscovery, reinterpret_cast<void*>(&hk_discovery), reinterpret_cast<void**>(&g_games));
}

void tick() {
    const int points = g_games ? session::item_discovery() : 0;
    const int was = g_points.exchange(points, std::memory_order_relaxed);
    if (points != was) LOG_INFO("[coop] Item discovery: +%d for us (before: +%d)", points, was);
}

}  // namespace coop::discovery
