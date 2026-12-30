// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "drops.h"

#include "../addr.h"
#include "../protocol.h"
#include "flagstore.h"
#include "freelists.h"
#include "game.h"
#include "handout.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "sessionpart.h"
#include "worldflags.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace coop::drops {
namespace {

#include "drops.inc"

namespace proto = coop::protocol;
using coop::session::Role;

#pragma pack(push, 1)
struct BossRunesMsg {
    proto::Header h;
    uint32_t boss;  // its row in GameAreaParam
    int32_t runes;
};
#pragma pack(pop)

constexpr double kEvery = 0.25;           // the flags are looked at so often
constexpr int kMostRunes = 100'000'000;   // more is no boss's (the last one of the last journey is far below)
constexpr uintptr_t kPlayerData = 8;      // GameDataMan+: our own PlayerGameData
constexpr uintptr_t kRunesAside = 0x94;   // PlayerGameData+: a float, what the last boss will pay
constexpr size_t kAddRunes = 0x5C8 / 8;   // PlayerIns's table: void (player, int runes, bool)

std::atomic<Role> g_role{Role::None};
std::mutex g_lock;  // the next two: the scripts' thread and the tick's
Runes g_runes;
std::vector<BossRunesMsg> g_paid;  // by our own game: the tick tells the others
Watch g_watch;
std::wstring g_character;  // whose runes are owed
double g_look_at = 0;

// We stand with the others in the host's world, or are the host in it.
bool with_them() {
    const Role role = g_role;
    return role == Role::Host ? flagstore::visiting() == 0 : role == Role::Guest && flagstore::visiting() > 0;
}
bool on(uint32_t flag) {
    bool is = false;
    return flagstore::get(flag, &is) && is;
}
void due(uint32_t lot) {
    if (!handout::has(lot)) handout::give(lot, "its one enemy has fallen, and our game has not paid us");
}

// ---------------------------------------------------------------- the boss's runes
using BossRunesFn = void __fastcall(uintptr_t, const uint32_t*);
BossRunesFn* g_boss_runes = nullptr;

void __fastcall hk_boss_runes(uintptr_t a, const uint32_t* boss) {
    uint32_t id = 0;
    coop::read(reinterpret_cast<uintptr_t>(boss), &id, sizeof(id));
    g_boss_runes(a, boss);
    if (!id || !with_them()) return;
    const uintptr_t data = peek::ptr_at(peek::global(addr::kGameDataMan) + kPlayerData);
    const float runes = peek::value<float>(data ? data + kRunesAside : 0, 0.0f);
    if (!(runes > 0) || runes > static_cast<float>(kMostRunes)) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    if (g_runes.ours(id)) {
        g_paid.push_back({{proto::kMagic, proto::kBossRunes}, id, static_cast<int32_t>(runes)});
        return;
    }
    const float none = 0;
    coop::write(data + kRunesAside, &none, sizeof(none));
    LOG_INFO("[world] The boss %u pays us now, and we have had its runes from the others' word: not again", id);
}

bool add_runes(int runes) {
    const uintptr_t player = peek::player();
    if (!player) return false;
    __try {
        (*reinterpret_cast<void(__fastcall***)(uintptr_t, int, bool)>(player))[kAddRunes](player, runes, true);  // as 5EBB90 does
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void on_message(uint64_t, uint8_t, const uint8_t* data, uint32_t size) {
    BossRunesMsg m;
    const Role role = g_role;
    // (Whoever is in a fight that began at a sign is owed them too: it is told once, and paid when they can take it.)
    if (size < sizeof(m) || (role != Role::Host && role != Role::Guest)) return;
    std::memcpy(&m, data, sizeof(m));
    if (!m.boss || m.runes <= 0 || m.runes > kMostRunes) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    g_runes.told(m.boss, m.runes, coop::game::now());
}

void runes_tick() {
    std::vector<BossRunesMsg> paid;
    uint32_t boss = 0;
    int runes = 0;
    bool pay = false;
    // (199 of the 216 bosses have the flag of their fall for their row's number. The others pay a newcomer too.)
    std::vector<uint32_t> before;
    bool can = handout::can_take();
    if (can) {
        std::vector<uint32_t> owed;
        {
            const std::lock_guard<std::mutex> hold(g_lock);
            owed = g_runes.bosses();
        }
        for (uint32_t id : owed) {
            const worldflags::Before was = worldflags::told_before_us(id);
            if (was == worldflags::Before::NotYet) can = false;
            if (was == worldflags::Before::Yes) before.push_back(id);
        }
    }
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        paid.swap(g_paid);
        for (uint32_t id : before) {
            if (g_runes.leave_out([id](uint32_t b) { return b == id; })) LOG_INFO("[world] The boss %u fell before we came: its runes are not ours", id);
        }
        pay = can && g_runes.next(coop::game::now(), &boss, &runes);
    }
    for (const BossRunesMsg& m : paid) {
        if (coop::session::send(0, &m, sizeof(m))) LOG_INFO("[world] Our game pays %d runes for the boss %u: the others are told", m.runes, m.boss);
    }
    if (!pay) return;
    if (add_runes(runes)) {
        LOG_INFO("[world] Got %d runes for the boss %u: it fell without us", runes, boss);
    } else {
        LOG_ERROR("[world] The game failed at adding %d runes for the boss %u", runes, boss);
    }
}

// What is owed is one character's.
void look_who() {
    if (!coop::game::in_game()) return;
    const std::wstring who = coop::game::own_character();
    if (who.empty() || who == g_character) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    g_runes.forget();
    g_character = who;
}

}  // namespace

void tick() {
    look_who();
    runes_tick();
    if (!with_them() || !coop::game::in_game() || coop::game::loading() || coop::game::now() < g_look_at) return;
    g_look_at = coop::game::now() + kEvery;
    g_watch.look(kRows, std::size(kRows), coop::game::now(), &on, &worldflags::before_us, &due);
}

bool install() {
    coop::session::Part part;
    part.name = "one-time rewards";
    part.first = part.last = proto::kBossRunes;
    part.begin = [](Role role, uint32_t) {
        g_role = role == Role::Invader ? Role::None : role;
        role == Role::Host ? g_watch.begin() : g_watch.begin_as_guest();
        const std::lock_guard<std::mutex> hold(g_lock);
        g_runes.begin();
        g_paid.clear();
    };
    part.message = &on_message;
    part.end = [] {
        if (g_role != Role::None) g_watch.end(kRows, std::size(kRows), &due);
        g_role = Role::None;
    };
    coop::session::add_part(part);
    freeplay::keep<g_runes, g_lock>("runes for bosses");
    freeplay::keep<g_paid, g_lock>("runes to tell of");
    freeplay::keep<g_watch>("one-time rewards");
    g_boss_runes = reinterpret_cast<BossRunesFn*>(addr::detour(addr::kBossRunes, reinterpret_cast<void*>(&hk_boss_runes)));
    if (!g_boss_runes) LOG_ERROR("[world] HOOK NOT IN: %s: a boss's runes stay with who was there", addr::kBossRunes.name);
    LOG_INFO("[world] One-time rewards for everybody in the session: %zu", std::size(kRows));
    return g_boss_runes != nullptr;
}

}  // namespace coop::drops
