// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "crypters.h"

#include <windows.h>

#include "../addr.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"

namespace coop::crypters {
namespace {

constexpr uintptr_t kObjects[] = {0x240, 0x248};  // CSSessionManager
constexpr int kDelete = 0, kFree = 0x68 / 8;      // the object's own table, its allocator's

void(__fastcall* g_abort)(uintptr_t, bool) = nullptr;
Aside g_aside;  // (the game's main thread alone: its session's tick, and ours)
bool g_as_the_game = false;

void __fastcall hk_abort(uintptr_t manager, bool how) {
    const bool leave_it = g_as_the_game;
    g_as_the_game = false;
    for (const uintptr_t at : kObjects) {
        const uintptr_t object = leave_it || !manager ? 0 : peek::value<uintptr_t>(manager + at, 0);
        if (!object) continue;
        *reinterpret_cast<uintptr_t*>(manager + at) = 0;  // (the abort leaves 0 there too)
        g_aside.put(object, game::now());
    }
    g_abort(manager, how);
}

// As the abort does it (CB6A48 to CB6A7D).
void let_go(uintptr_t object) {
    const uintptr_t allocator = coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kAllocatorOf)(object);
    if (!allocator) return;
    const auto method = [](uintptr_t of, int i) { return (*reinterpret_cast<const uintptr_t* const*>(of))[i]; };
    reinterpret_cast<void(__fastcall*)(uintptr_t, uint32_t)>(method(object, kDelete))(object, 0);
    reinterpret_cast<void(__fastcall*)(uintptr_t, uintptr_t)>(method(allocator, kFree))(allocator, object);
}

}  // namespace

bool install() {
    g_abort = reinterpret_cast<decltype(g_abort)>(addr::detour(addr::kSessAbort, reinterpret_cast<void*>(&hk_abort)));
    return g_abort != nullptr;
}

void tick() {
    while (const uintptr_t object = g_aside.next(game::now())) let_go(object);
}

void as_the_game_once() { g_as_the_game = true; }

}  // namespace coop::crypters
