// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: the first part of the twin of src/ds3/coop/achievements.cpp: the test runs' achievement swallow, which the
// FPS Unlock has (fps-unlock-er/src/er/core/testawards.cpp).
//
// Bosses that another player's game felled need nothing here, unlike in Dark Souls III: the game awards by the common event 9300
// (own world, the boss's flag on; it runs anew after every load), and that event runs in a co-op guest's game too. Measured on two
// PCs, 2026-12-25/26: 10000850 (ACH25) and 12020800 (ACH24) were awarded in the guest's game within 0.2 s of the host's, and
// again at home, which Steam takes as nothing new.
//
// NOT PORTED (empty here): the game's own award function as a second layer of the swallow, and the "ach" test commands.
#include "achievements.h"

#include "../addr.h"
#include "core/testawards.h"
#include "freeplay.h"
#include "hook.h"
#include "log.h"

#include <cstdio>

namespace coop::achievements {

// The game awards by CSTrophy_Unlock (0xE75460), which calls slot 5 of its platform object, CSTrophyPlatformImp_forSteam:
// Steam's SetAchievement and StoreStats. The slot is the one way to them (0xE76790 has no other reference).
constexpr uintptr_t kUnlockSlot = 5 * sizeof(void*);
using UnlockFn = void (*)(void* platform, const int* id);
UnlockFn g_unlock = nullptr;
void hk_unlock(void* platform, const int* id) {
    if (freeplay::armed()) {
        LOG_INFO("[coop] Free play: an achievement of the game (%d) is not awarded: nothing done here is kept", id ? *id : -1);
        return;
    }
    g_unlock(platform, id);
}

bool hold_in_free_play() {
    if (g_unlock) return true;
    if (!addr::matches(addr::kTrophyUnlock)) return false;
    uintptr_t old = 0;
    g_unlock = reinterpret_cast<UnlockFn>(va(addr::kTrophyUnlock));  // (before the slot: another thread may award at once)
    if (swap_pointer(addr::kTrophySteamVtable + kUnlockSlot, addr::kTrophyUnlock, reinterpret_cast<const void*>(&hk_unlock), &old)) return true;
    g_unlock = nullptr;
    return false;
}

void test_swallow_start() { core::testawards::start(); }
void test_swallow_steam(const char* where) { core::testawards::steam(where); }

void tick(bool enabled) {
    (void)enabled;
    core::testawards::keep();
}

bool witnessed_award(int) { return false; }  // (the game does it: above)
void witnessed(int, const char*) {}
bool can_open_web() { return false; }            // (as on Dark Souls III)
bool open_web(const char*) { return false; }
void test(const char*, char* reply, size_t size) { std::snprintf(reply, size, "ach: not ported to Elden Ring yet"); }

}  // namespace coop::achievements
