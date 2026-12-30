// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "bossmusic.h"

#include "game.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "sessionpart.h"
#include "team.h"

#include <atomic>

namespace coop::bossmusic {
namespace {

// The scripts of a boss room's music: the common ones, Midra's, Patches' two. The third of their own numbers is the fight's
// flag. Any other script's music (a story scene, the duels of the Land of Shadow) starts as the game has it.
constexpr uint32_t kScripts[] = {9005822, 9005823, 9005824, 28002830, 31002833, 31002873};
constexpr uintptr_t kEmkRunning = 0x120, kEventId = 0x30, kEventArgsSize = 0xB0, kEventArgs = 0xB8;
constexpr uintptr_t kFightFlag = 8;

using OrderFn = void(__fastcall*)(uint32_t music, int32_t state);

std::atomic<bool> g_session{false};  // host or co-op guest
Held g_held;

void now(uint32_t music, int32_t state) { coop::at<std::remove_pointer_t<OrderFn>>(addr::kBossMusic)(music, state); }

// 0: none of these scripts runs now.
uint32_t fight_of_script() {
    const uintptr_t event = peek::ptr_at(peek::global(addr::kCSEmkSystem) + kEmkRunning);
    if (!event) return 0;
    const uint32_t id = peek::value<uint32_t>(event + kEventId, 0);
    for (const uint32_t script : kScripts) {
        if (id != script) continue;
        const uintptr_t args = peek::ptr_at(event + kEventArgs);
        if (!args || peek::value<uint32_t>(event + kEventArgsSize, 0) < kFightFlag + 4) return 0;
        return peek::value<uint32_t>(args + kFightFlag, 0);
    }
    return 0;
}

void __fastcall hk_order(uint32_t music, int32_t state) {
    const uint32_t fight = g_session ? fight_of_script() : 0;
    if (!fight) return now(music, state);
    if (g_held.order(fight, music, state, coop::team::came_into_room(fight))) return now(music, state);
    if (state == 0) LOG_INFO("[coop] Boss music: the fight of %u goes on without us; it waits until we come in", fight);
    if (state < 0) LOG_INFO("[coop] Boss music: the fight of %u is over, and we were not in it", fight);
}

void on_begin(coop::session::Role role, uint32_t) { g_session = role != coop::session::Role::Invader; }
void on_end() { g_session = false; }

}  // namespace

void install() {
    if (!coop::rules::redirect(addr::kOrderBossMusic, addr::kBossMusic, reinterpret_cast<const void*>(&hk_order))) {
        LOG_ERROR("[coop] Boss music: a teammate's boss fight counts as combat for everybody near it");
        return;
    }
    coop::session::Part part;
    part.name = "boss music";
    part.begin = &on_begin;
    part.end = &on_end;
    coop::session::add_part(part);
}

// What waits is played also after the session: the fight that our world's script has begun is still there.
void tick() {
    if (g_held.empty()) return;
    if (!coop::game::in_game() || coop::game::loading()) return g_held.clear();
    g_held.tick([](uint32_t fight) { return coop::team::came_into_room(fight); },
                [](uint32_t fight, uint32_t music, int32_t state) {
                    LOG_INFO("[coop] Boss music: we have come into the fight of %u", fight);
                    now(music, state);
                });
}
void scripts_begin_again() { g_held.clear(); }

}  // namespace coop::bossmusic
