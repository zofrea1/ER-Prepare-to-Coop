// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "ringway.h"

#include "behavior.h"
#include "deaths.h"
#include "game.h"
#include "log.h"
#include "peek.h"
#include "rests.h"
#include "rings.h"
#include "rules.h"
#include "worldflags.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace coop::ringway {
namespace {

// ---------------------------------------------------------------- the scripts of one ring
// CSEmkSystem: +0 the scripts that run, in a chain by +28h; +18h a ring of nodes, one for each script that has ended and begins
// anew with a rest (made by 5845D0). At a rest 589C30 starts those that have ended, and has those that run begin again.
constexpr uintptr_t kRunning = 0x00, kEnded = 0x18;
constexpr uintptr_t kNextScript = 0x28, kScriptId = 0x30, kScriptOwnSize = 0xB0, kScriptOwn = 0xB8;
constexpr size_t kMost = 20000;  // of either; the whole world has fewer
constexpr int kBeginsAnew = 1;   // what a script does at a rest: the answer of its slot 6

struct Ended {  // what is left of a script (30h bytes): enough to start it again
    uint32_t id;
    int16_t order;
    uint32_t slot;
    uint32_t map, map2;
    uintptr_t own;
    uint32_t own_size;
    uintptr_t file;
};
static_assert(offsetof(Ended, slot) == 0x08 && offsetof(Ended, map) == 0x0C && offsetof(Ended, own) == 0x18 &&
              offsetof(Ended, own_size) == 0x20 && offsetof(Ended, file) == 0x28 && sizeof(Ended) == 0x30);

bool of_the_ring(const rings::Ring& ring, uint32_t id, uintptr_t own, uint32_t size) {
    uint8_t args[0x80];
    size = own ? std::min<uint32_t>(size, sizeof(args)) : 0;
    if (size && !coop::read(own, args, size)) size = 0;
    return rings::asks_way_in(id, args, size, ring);
}

// All that a rest does with the scripts of this one ring, and nothing else of it. What has ended keeps its record: the game
// starts nothing that runs already.
void begin_anew(const rings::Ring& ring) {
    const uintptr_t emk = peek::global(addr::kCSEmkSystem);
    if (!emk) return LOG_ERROR("[coop] Evergaol %u: the game has no scripts now", ring.boss);
    std::vector<uintptr_t> ended, running;
    const uintptr_t nodes = peek::ptr_at(emk + kEnded);
    uintptr_t at = peek::ptr_at(nodes);
    for (size_t n = 0; at && at != nodes && n < kMost; ++n, at = peek::ptr_at(at)) {
        const uintptr_t record = peek::ptr_at(at + 0x10);
        const Ended e = peek::value<Ended>(record, Ended{});
        if (e.file && of_the_ring(ring, e.id, e.own, e.own_size)) ended.push_back(record);
    }
    at = peek::ptr_at(emk + kRunning);
    for (size_t n = 0; at && n < kMost; ++n, at = peek::ptr_at(at + kNextScript)) {
        if (of_the_ring(ring, peek::value<uint32_t>(at + kScriptId, 0), peek::ptr_at(at + kScriptOwn),
                        peek::value<uint32_t>(at + kScriptOwnSize, 0))) {
            running.push_back(at);
        }
    }
    int started = 0, again = 0;
    for (const uintptr_t record : ended) {
        const Ended e = peek::value<Ended>(record, Ended{});
        uintptr_t script[2] = {};  // the file, and where in it this one stands
        coop::at<void* __fastcall(uintptr_t, uintptr_t*, uint32_t)>(addr::kFindScript)(e.file, script, e.id);
        if (!script[0] || !script[1]) continue;
        coop::at<void __fastcall(uintptr_t, bool, uintptr_t, const uintptr_t*, uintptr_t, uint32_t, uint32_t, uint32_t)>(addr::kStartScript)(
            emk, false, record, script, e.own, e.own_size, e.map, e.map2);
        ++started;
    }
    for (const uintptr_t script : running) {
        const uintptr_t slots = peek::ptr_at(script);
        const auto at_rest = reinterpret_cast<int(__fastcall*)(uintptr_t, uintptr_t)>(peek::ptr_at(slots + 6 * 8));
        const auto anew = reinterpret_cast<void(__fastcall*)(uintptr_t)>(peek::ptr_at(slots + 2 * 8));
        if (!at_rest || !anew || at_rest(script, 0) != kBeginsAnew) continue;
        anew(script);
        ++again;
    }
    LOG_INFO("[coop] Evergaol %u: %d of its scripts are started, %d that ran begin again", ring.boss, started, again);
}

// ---------------------------------------------------------------- the way in
// The script's own motion for it, as it asks for one (EMEVD 2003[18]). The others see it by the game's own sync.
constexpr int kKneelsDown = 60450, kStandsUp = 60451;
void stand_up() {
    const uintptr_t events = coop::behavior::module_of(peek::player(), 0x58);
    if (events) coop::at<void __fastcall(uintptr_t, const int*, bool)>(addr::kEventAnim)(events, &kStandsUp, false);
}

struct Real : rings::WayIn::Game {
    int inside() override { return worldflags::own_way().inside(); }
    int asked_for() override { return worldflags::own_way().asked_for(); }
    bool beaten(int ring) override { return worldflags::own_way().beaten(ring); }
    void takes_in(int ring) override { worldflags::own_way().takes_in(ring); }
    void begin_anew(int ring) override { ringway::begin_anew(rings::rings()[ring]); }
    void lets_go(int ring) override {
        const bool outside = inside() != ring;
        worldflags::own_way().lets_go(ring);
        if (outside && rings::rings()[ring].kneels) ringway::stand_up();
    }
    bool kneels() override { return coop::behavior::motion_now(peek::player()) == kKneelsDown; }
    void stand_up() override { ringway::stand_up(); }
    void log(int ring, const char* what) override {
        if (ring < 0) return LOG_ERROR("[coop] Evergaol: %s", what);
        LOG_INFO("[coop] Evergaol %u: %s", rings::rings()[ring].boss, what);
    }
} g_real;
rings::WayIn g_way(g_real);

// ---------------------------------------------------------------- the black over it
constexpr uintptr_t kAskedForReset = 0xC0, kWaited = 0xCC;  // of the scene's warp (CSEventFadeWarpCtrl): u8, seconds
constexpr uintptr_t kNearestReady = 0x1E531;                // WorldChrMan, u8: counted anew each frame
bool g_put_back = true;  // the world, for the way in that is under way
void(__fastcall* g_black_wait)(uintptr_t, const void*) = nullptr;
void __fastcall hk_black_wait(uintptr_t warp, const void* time) {
    const float waited = peek::value<float>(warp + kWaited, 0);
    if (waited >= 1 && coop::rules::together() && peek::value<uint8_t>(warp + kAskedForReset, 0) &&
        rings::BlackWait::over(g_put_back, waited)) {
        const uintptr_t chars = peek::global(addr::kWorldChrMan);
        const uint8_t ready = 1;
        if (chars && !peek::value<uint8_t>(chars + kNearestReady, 1) && coop::write(chars + kNearestReady, &ready, 1)) {
            LOG_INFO("[coop] Evergaol: the picture does not wait for the characters nearby: %s", g_put_back ? "10 s are over" : "nothing was put back");
        }
    }
    g_black_wait(warp, time);
}

}  // namespace

int install() {
    return !coop::rules::detour(addr::kSceneBlackWait, reinterpret_cast<void*>(&hk_black_wait), reinterpret_cast<void**>(&g_black_wait));
}

void pressed() {
    g_put_back = true;
    g_way.pressed();
}
void goes_on() {
    g_put_back = false;
    g_way.goes_on();
}
void world_put_back() {
    g_put_back = true;
    g_way.world_put_back(coop::game::now());
}
void load_begins() {
    g_way.load_begins();
    worldflags::own_way().load_begins();
}
void load_seen() { worldflags::own_way().load_seen(); }

void tick() {
    if (!coop::game::in_game() || coop::game::loading()) return;
    if (peek::health(peek::player(), 0) <= 0) return g_way.load_begins();  // (the reload of the death ends all of it)
    g_way.tick(coop::rests::resetting(), coop::game::now());
}

void our_fight(teamlogic::Fight* f) {
    const int ring = worldflags::own_way().inside();
    if (ring < 0 || worldflags::own_way().beaten(ring)) return;
    const rings::Ring& r = rings::rings()[ring];
    teamlogic::Boss boss;
    if (!coop::deaths::boss_here(r.chr, r.bar, &boss)) return;
    for (const teamlogic::Boss& b : f->boss) {
        if (b.same(boss)) return;
    }
    for (teamlogic::Boss& b : f->boss) {
        if (b.name != -1) continue;
        b = boss;
        return;
    }
}

}  // namespace coop::ringway
