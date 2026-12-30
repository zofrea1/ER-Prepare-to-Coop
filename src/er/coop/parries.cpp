// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "parries.h"

#include "../protocol.h"
#include "enemies.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "session.h"
#include "signfight.h"
#include "sessionpart.h"
#include "team.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>

namespace coop::parries {

void (*on_seen)(const Seen& seen) = nullptr;

namespace {

namespace proto = coop::protocol;
using coop::session::Role;
using timeact::Motion;

#pragma pack(push, 1)
struct ParryMsg {
    proto::Header h;
    uint64_t enemy;  // its name (chrname.h)
    int32_t motion;  // on the parrier's screen
    float second;    // ... in that motion
};
#pragma pack(pop)
static_assert(sizeof(ParryMsg) == 5 + 16);

constexpr int kAction = 8, kThrow = 0x88, kDamage = 0x98;  // the character's modules+: the action, throw and damage module
constexpr uintptr_t kEffects = 0x178;          // ChrIns+: its effects, a list at +8
constexpr uintptr_t kFlags = 0x40;             // action module+: u64, the action flags; bit 10: its blow can be parried now
constexpr uintptr_t kSwing = 0x214;            // action module+: u32, bit 4: parried in this swing
constexpr uintptr_t kOnHit = 0x38;             // the damage module's vtable+: void (module, ChrIns* by, hit*)
constexpr size_t kHitSize = 0x270;             // a hit: +34h i32 its type, 40h a parry; +25Eh u16 0101h: a parry that succeeded
constexpr uintptr_t kHitType = 0x34, kHitParried = 0x25E;
constexpr double kEvery = 0.1;                 // seconds: who is loaded here is looked up so often

std::atomic<bool> g_session{false}, g_on{true};
std::mutex g_lock;            // the hits are judged on the game's own threads
std::vector<Seen> g_to_tell;  // ours, of enemies that another game runs
Swings g_swings;
Asked g_asked;
struct Loaded {
    uint64_t name;
    uintptr_t chr;
};
std::vector<Loaded> g_loaded;
double g_look_at = 0;

bool on() { return g_session && g_on && coop::session::in_session() && coop::game::in_game() && !coop::game::loading(); }

std::string text(uint64_t name, const Motion& m) {
    char s[80];
    std::snprintf(s, sizeof(s), "/%08X in %d at %.2f s", chrname::selector(name), m.number, m.second);
    return coop::game::map_name(chrname::block(name)) + s;
}

using ParriedFn = uint8_t __fastcall(uintptr_t module, uintptr_t enemy, uintptr_t hit);
ParriedFn* g_parried = nullptr;
uint8_t __fastcall hk_parried(uintptr_t module, uintptr_t chr, uintptr_t hit) {
    if (chr) {  // before the enemy takes it: its motion is still the blow's
        Seen s;
        s.enemy = enemies::name_of(chr);
        s.ours = peek::ptr_at(module + 8) == peek::player();
        const uintptr_t action = behavior::module_of(chr, kAction);
        s.again = action && (peek::value<uint32_t>(action + kSwing, 0) & 0x10);
        s.motion = enemies::motion_of(chr);
        if (on_seen) on_seen(s);
        if (g_session && g_on && s.ours && chrname::valid(s.enemy) && enemies::ai_of(chr) && s.motion.number >= 0 && !enemies::runs(chr)) {
            const std::lock_guard lock(g_lock);
            if (g_to_tell.size() < 16) g_to_tell.push_back(s);
        }
    }
    return g_parried(module, chr, hit);
}

// In a throw or a critical hit, whichever side: the game strikes no such one out of its motion (480CF0, 480D10).
bool held(uint64_t name) {
    const uintptr_t chr = enemies::loaded(name), side = chr ? peek::ptr_at(behavior::module_of(chr, kThrow) + 0x10) : 0;
    return side && coop::at<int __fastcall(uintptr_t)>(addr::kThrowSide)(side) != 0;
}

// Its motion answers a parry, but the last one is still to come. By the effects that c9997.hks asks for.
bool answers(uintptr_t chr, int motion) {
    const bool his = timeact::plain(motion) == timeact::kMargitAnswer;
    if (!his && !timeact::answer(motion)) return false;
    const auto has = [chr](int id) {  // (the list as 4FA450 and 4FB140 go through it)
        uintptr_t one = peek::ptr_at(peek::ptr_at(chr + kEffects) + 8);
        for (int i = 0; one && i < 512; ++i, one = peek::ptr_at(one + 0x30)) {
            if (peek::value<int>(one + 8, 0) == id && !(peek::value<uint32_t>(one + 0x60, 0) & 0x800C0003)) return true;
        }
        return false;
    };
    return his ? has(16247) && !has(16249) && !has(16200) : has(6030) || has(6031) || has(6032);
}

// The enemy is hit by the parry, as 44AF50 does it at 44B289 to 44B33C.
bool carry_out(uintptr_t chr, uintptr_t by) {
    const uintptr_t damage = behavior::module_of(chr, kDamage), action = behavior::module_of(chr, kAction);
    const uintptr_t on_hit = damage ? peek::ptr_at(peek::ptr_at(damage) + kOnHit) : 0;
    if (!by || !on_hit || !action || peek::health(chr, 0) <= 0) return false;
    alignas(16) uint8_t hit[kHitSize + 0x10] = {};
    const uintptr_t h = reinterpret_cast<uintptr_t>(hit);
    coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kMakeHit)(h);
    const int32_t type = 0x40;
    const uint16_t parried = 0x101;
    std::memcpy(hit + kHitType, &type, sizeof(type));
    std::memcpy(hit + kHitParried, &parried, sizeof(parried));
    reinterpret_cast<void(__fastcall*)(uintptr_t, uintptr_t, uintptr_t)>(on_hit)(damage, by, h);
    const uint32_t swing = peek::value<uint32_t>(action + kSwing, 0) | 0x10;
    coop::write(action + kSwing, &swing, sizeof(swing));
    coop::at<void __fastcall(uintptr_t)>(addr::kEndHit)(h);
    return true;
}

void on_message(uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
    ParryMsg m;
    if (!on() || coop::signfight::apart(from) || size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    if (chrname::valid(m.enemy) && m.motion >= 0 && m.second >= 0 && m.second < 1000) g_asked.add({from, m.enemy, {m.motion, m.second}, coop::game::now()});
}

void forget() {
    g_swings.clear();
    g_asked.clear();
    g_loaded.clear();
    const std::lock_guard lock(g_lock);
    g_to_tell.clear();
}

void tell() {
    std::vector<Seen> all;
    {
        const std::lock_guard lock(g_lock);
        all.swap(g_to_tell);
    }
    for (const Seen& s : all) {
        const ParryMsg m = {{proto::kMagic, proto::kParry}, s.enemy, s.motion.number, s.motion.second};
        coop::session::send(0, &m, sizeof(m));
        LOG_INFO("[coop] Parry: ours of %s; another game runs it, and is told", text(s.enemy, s.motion).c_str());
    }
}

void look(double now) {
    if (now >= g_look_at) {
        g_look_at = now + kEvery;
        g_loaded.clear();
        enemies::each([](uintptr_t chr) {
            const uint64_t name = enemies::name_of(chr);
            if (chrname::valid(name) && enemies::ai_of(chr)) g_loaded.push_back({name, chr});
        });
    }
    for (const Loaded& l : g_loaded) {
        const uintptr_t action = enemies::name_of(l.chr) == l.name ? behavior::module_of(l.chr, kAction) : 0;
        if (!action) continue;
        const Motion m = enemies::motion_of(l.chr);
        g_swings.see(l.name, m, (peek::value<uint32_t>(action + kFlags, 0) >> 10 & 1) != 0,
                     (peek::value<uint32_t>(action + kSwing, 0) & 0x10) != 0, now, answers(l.chr, m.number));
    }
    g_swings.looked(now);
}

}  // namespace

void tick() {
    if (!on()) return;
    const double now = coop::game::now();
    tell();
    look(now);
    const auto runs = [](uint64_t name) {
        const uintptr_t chr = enemies::loaded(name);
        return chr && enemies::runs(chr);
    };
    for (const Asked::Answer& a : g_asked.settle(&g_swings, runs, held, now)) {
        static const char* const kSay[] = {"carried out", "the blow has not come so far here", "that swing is parried already",
                                           "the blow could not be parried there", "something else has struck it since", "it is in a throw or a critical hit", "too late",
                                           "no such blow here"};
        const uintptr_t chr = enemies::loaded(a.parry.enemy);
        const Motion here = enemies::motion_of(chr);
        const bool good = a.say == Swings::Say::Parried, done = good && carry_out(chr, coop::game::player_of(a.parry.from));
        LOG_INFO("[coop] Parry: %s parried %s; here it is in %d at %.2f s: %s", team::name(a.parry.from).c_str(),
                 text(a.parry.enemy, a.parry.motion).c_str(), here.number, here.second,
                 good && !done ? "it has fallen, or they are not here" : kSay[static_cast<int>(a.say)]);
    }
}

bool install() {
    g_parried = reinterpret_cast<ParriedFn*>(addr::detour(addr::kParried, reinterpret_cast<void*>(&hk_parried)));
    if (!g_parried) {
        LOG_ERROR("[coop] Parry: %s was not hooked: %s; a parry counts only for who runs the enemy", addr::kParried.name, last_error());
        return false;
    }
    coop::session::Part part;
    part.name = "parries";
    part.first = part.last = proto::kParry;
    part.begin = [](Role role, uint32_t) {
        forget();
        g_session = role != Role::Invader;
    };
    part.message = &on_message;
    part.end = [] {
        g_session = false;
        forget();
    };
    coop::session::add_part(part);
    return true;
}

#if FPSU_DIAGNOSTICS
void set_on(bool on) {
    g_on = on;
    forget();
    LOG_INFO("[cmd] parries: %s", on ? "one counts for whoever makes it" : "one counts when the game that runs the enemy sees it, as in the game");
}
#endif

}  // namespace coop::parries
