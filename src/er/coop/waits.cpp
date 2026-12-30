// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "waits.h"

#include "../addr.h"
#include "flagstore.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "ownworld.h"
#include "peek.h"
#include "rewards.h"
#include "rings.h"
#include "sessionpart.h"
#include "waitrules.h"

#include <atomic>
#include <set>
#include <utility>

namespace coop::waits {
namespace {

using coop::session::Role;

// A running event (the objects of CSEmkSystem): its id, the line after its main wait, the same line once another game's packet
// has let it past, and who let it past the last one.
constexpr uintptr_t kEventId = 0x30, kEventNext = 0x68, kEventLetPast = 0x6C, kEventPlayer = 0x78;
constexpr uintptr_t kEventOwnSize = 0xB0, kEventOwn = 0xB8;  // its own parameters, as its maker gave them
constexpr uintptr_t kRunning = 0x00, kEventAfter = 0x28;      // CSEmkSystem: those that run, in a chain

std::atomic<bool> g_session{false};
waitrules::Doers g_doers;  // the game's thread: the scripts and their packets run on it

#if FPSU_DIAGNOSTICS
std::set<std::pair<uint32_t, uint32_t>> g_seen;  // {event, line}: one log line each
void note(uint32_t event, uint32_t line, bool sent) {
    if (g_seen.size() < 500 && g_seen.insert({event, line}).second) {
        LOG_INFO("[world] Event %u: each game passes the wait in line %u by itself, packet 31 is not %s", event, line,
                 sent ? "sent" : "taken");
    }
}
#else
void note(uint32_t, uint32_t, bool) {}
#endif

struct Wait {
    uint32_t event = 0, line = 0;
};
bool in_session() { return g_session || flagstore::visiting() > 0; }
bool wait_of(uintptr_t event, Wait* w) {
    if (!in_session()) {
        g_doers.clear();
        return false;
    }
    uint32_t next = 0;
    if (!coop::read32(event + kEventId, &w->event) || !coop::read32(event + kEventNext, &next) || !next) return false;
    w->line = next - 1;
    return true;
}

void (*g_told)(uintptr_t script, uint32_t event, uint32_t line, bool own) = nullptr;
void tell(uintptr_t event, bool own) {
    uint32_t id = 0, next = 0;
    if (g_told && coop::read32(event + kEventId, &id) && coop::read32(event + kEventNext, &next) && next) g_told(event, id, next - 1, own);
}

// ---------------------------------------------------------------- the Evergaols
bool (*g_free)() = nullptr;
bool stands_beside(uintptr_t event) {
    const uint32_t stone = parameter(event, waitrules::kStoneIn);
    return stone && ownworld::near_us(stone, waitrules::kBeside) && (!g_free || g_free());
}

// The boss of a ring is out in our game.
struct BossOut {
    alignas(16) uint8_t event[0x88];  // the script's object as it was then, as far as the sender of packet 31 reads it
    uint32_t flag = 0;                // on as long as the boss is out, and after its death for the rest of the session; 0: none
    uint32_t won = 0;                 // ... and this one from its death on
    bool seen = false;                // ... it was on
    double next = 0, until = 0;
} g_boss;
constexpr double kAgain = 0.5, kSoon = 5.0;
void boss_comes_out(uintptr_t event, const Wait& w) {
    BossOut b;
    if (waitrules::brings_boss(w.event, w.line)) {
        b.flag = parameter(event, waitrules::kBossOutIn);
        b.won = parameter(event, waitrules::kRingWonIn);
    } else if (waitrules::brings_gaols_boss(w.event, w.line)) {
        b.flag = rings::of_boss(waitrules::kGaol)->boss_out;
        b.won = waitrules::kGaol;
    }
    if (!b.flag || !coop::read(event, b.event, sizeof(b.event))) return;
    b.next = game::now() + kAgain;
    b.until = game::now() + kSoon;
    g_boss = b;
}

// Another game has passed this wait.
using ReleasedFn = void(__fastcall*)(uintptr_t event, uintptr_t from, uintptr_t packet);
ReleasedFn g_released = nullptr;
void __fastcall hk_released(uintptr_t event, uintptr_t from, uintptr_t packet) {
    Wait w;
    if (!wait_of(event, &w)) return g_released(event, from, packet);
    if (rewards::takes_no_release(event)) return;
    if (waitrules::alone(w.event, w.line)) return note(w.event, w.line, false);
    if (waitrules::asks(w.event, w.line)) {
        if (!stands_beside(event)) return;
        g_released(event, from, packet);
        uint32_t to = 0;  // the packet may have been for another line of the script
        if (!coop::read32(event + kEventLetPast, &to) || to != w.line + 1) return;
        *reinterpret_cast<uint32_t*>(event + kEventPlayer) = waitrules::kSelf;
        LOG_INFO("[world] Event %u: a teammate has pressed the stone beside us, so we are asked too", w.event);
        return;
    }
    g_released(event, from, packet);
    boss_comes_out(event, w);
    uint32_t who = 0, past = 0;
    if (coop::read32(event + kEventLetPast, &past) && past == w.line + 1) tell(event, false);
    if (coop::read32(event + kEventPlayer, &who)) g_doers.released(event, w.event, who);
}

// Our own game has passed it: 10000 is our own player now, and the others are told.
using PassedFn = void(__fastcall*)(uintptr_t event);
PassedFn g_passed = nullptr;
void __fastcall hk_passed(uintptr_t event) {
    tell(event, true);
    Wait w;
    if (!wait_of(event, &w)) return g_passed(event);
    if (const uint32_t who = g_doers.passed(event, w.event, w.line)) *reinterpret_cast<uint32_t*>(event + kEventPlayer) = who;
    if (waitrules::alone(w.event, w.line)) return note(w.event, w.line, true);
    g_passed(event);
    boss_comes_out(event, w);
}

template <typename Fn>
bool put_in(const addr::Site& site, Fn hook, Fn* old) {
    *old = reinterpret_cast<Fn>(addr::detour(site, reinterpret_cast<void*>(hook)));
    if (!*old) LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return *old != nullptr;
}

}  // namespace

bool as_phantom(uintptr_t event) {
    uint32_t id = 0, who = 0;
    return in_session() && coop::read32(event + kEventId, &id) && coop::read32(event + kEventPlayer, &who) &&
           waitrules::as_phantom(id, who);
}

void set_free(bool (*fn)()) { g_free = fn; }
void set_passed(void (*fn)(uintptr_t, uint32_t, uint32_t, bool)) { g_told = fn; }

uint32_t parameter(uintptr_t event, uint32_t at) {
    uint32_t size = 0, value = 0;
    uintptr_t own = 0;
    return coop::read32(event + kEventOwnSize, &size) && size >= at + 4 && coop::read_ptr(event + kEventOwn, &own) && own &&
                   coop::read32(own + at, &value)
               ? value
               : 0;
}

int next_line(uintptr_t script, uint32_t event) {
    const uintptr_t emk = peek::global(addr::kCSEmkSystem);
    uintptr_t at = peek::ptr_at(emk ? emk + kRunning : 0);
    for (size_t n = 0; at && n < 20000; ++n, at = peek::ptr_at(at + kEventAfter)) {
        if (at == script) return peek::value<uint32_t>(at + kEventId, 0) == event ? peek::value<int32_t>(at + kEventNext, -1) : -1;
    }
    return -1;
}

void tick() {
    if (!g_boss.flag || game::now() < g_boss.next) return;
    const auto on = [](uint32_t flag) {
        bool is = false;
        return flagstore::get(flag, &is) && is;
    };
    if (on(g_boss.won)) {
        g_boss.flag = 0;
        return;
    }
    const bool out = in_session() && on(g_boss.flag);
    // Let past by another's packet, our script goes on in its next turn, and puts the flag on then.
    if (!out && (g_boss.seen || !in_session() || game::now() > g_boss.until)) g_boss.flag = 0;
    if (!out) return;
    g_boss.seen = true;
    g_boss.next = game::now() + kAgain;
    g_passed(reinterpret_cast<uintptr_t>(g_boss.event));
}

bool install() {
    if (!put_in<ReleasedFn>(addr::kWaitReleased, &hk_released, &g_released) ||
        !put_in<PassedFn>(addr::kWaitPassed, &hk_passed, &g_passed)) {
        return false;
    }
    coop::session::Part part;
    part.name = "the waits of the map scripts";
    part.begin = [](Role, uint32_t) { g_session = true; };
    part.end = [] { g_session = false; };
    coop::session::add_part(part);
    LOG_INFO("[world] The scripts' waits that are one player's own: in");
    return true;
}

}  // namespace coop::waits
