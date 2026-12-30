// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the way into an Evergaol in which a friend fights (src/er/coop/ringway.cpp), with the game's scripts, flags and
// characters replaced by our own in the game's layout: which scripts begin anew, with what, and who counts as in the fight.
// Built by build_flag_test.bat.
#include "../../src/er/coop/ringway.cpp"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

#define DEFINE_SITE(name) addr::Site addr::name{};
ER_ADDRESSES(DEFINE_SITE)
#undef DEFINE_SITE

using namespace coop;
using ringway::Ended;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

double g_now = 100;
bool g_loading = false, g_resetting = false;
int g_errors = 0;

struct Store : rings::Flags {
    std::map<uint32_t, bool> on;
    int get(uint32_t flag) override { return on[flag]; }
    void put(uint32_t flag, bool value, const char*) override { on[flag] = value; }
} g_store;
rings::OwnWay g_own(&g_store);
void script_sets(uint32_t flag, bool on) { g_store.on[flag] = on, g_own.set_here(flag, on, true); }

constexpr uint32_t kBoss = 1044350800, kGoingIn = 1044350805, kInside = 1044352800;

// ---------------------------------------------------------------- the game's scripts
constexpr uintptr_t kFileA = 0xAAAA0000, kFileB = 0xBBBB0000;
struct Script {  // a running one
    void* const* slots;
    uint8_t to_next[0x20];
    Script* next;     // +28h
    uint32_t id;      // +30h
    uint8_t to_size[0x7C];
    uint32_t size;    // +B0h
    const void* own;  // +B8h
    int at_rest, anew;
};
static_assert(offsetof(Script, next) == 0x28 && offsetof(Script, id) == 0x30 && offsetof(Script, size) == 0xB0 && offsetof(Script, own) == 0xB8);
int __fastcall at_rest(Script* s, uintptr_t) { return s->at_rest; }
void __fastcall begins_anew(Script* s) { ++s->anew; }
void __fastcall never(Script*) { CHECK(!"a slot that nobody asks for"); }
void* const kSlots[] = {reinterpret_cast<void*>(&never), reinterpret_cast<void*>(&never), reinterpret_cast<void*>(&begins_anew),
                        reinterpret_cast<void*>(&never), reinterpret_cast<void*>(&never), reinterpret_cast<void*>(&never),
                        reinterpret_cast<void*>(&at_rest)};
struct Node {
    Node *next, *prev;
    const void* record;
};
struct Emk {
    Script* running;
    Script* soon;
    void* allocator;
    Node* ended;
    size_t count;
} g_emk{};
Node g_head{};
struct Started {
    uint32_t id, slot, size, map, map2;
    const void* own;
    uintptr_t file;
    bool on_the_way;  // what it reads in its first lines
};
std::vector<Started> g_started;
void* __fastcall find_script(uintptr_t file, uintptr_t* found, uint32_t id) {
    found[0] = found[1] = 0;
    CHECK(file != 0);
    if (id != 1053562820) found[0] = file, found[1] = file + id % 1000;  // (one that its file does not have)
    return found;
}
void __fastcall start_script(uintptr_t emk, bool now, uintptr_t id, const uintptr_t* script, uintptr_t own, uint32_t size, uint32_t map, uint32_t map2) {
    const Ended e = *reinterpret_cast<const Ended*>(id);
    CHECK(emk == reinterpret_cast<uintptr_t>(&g_emk) && !now && script[1] == script[0] + e.id % 1000);
    g_started.push_back({e.id, e.slot, size, map, map2, reinterpret_cast<const void*>(own), script[0], g_store.on[kGoingIn]});
}

std::deque<Ended> g_records;
std::deque<Node> g_nodes;
void ended(uint32_t id, uint32_t slot, const void* own, uint32_t size, uintptr_t file) {
    g_records.push_back({id, 0, slot, 0x3C2C2300, 0x3C2C2301, reinterpret_cast<uintptr_t>(own), size, file});
    g_nodes.push_back({&g_head, g_head.prev, &g_records.back()});
    g_head.prev->next = &g_nodes.back();
    g_head.prev = &g_nodes.back();
}

// ---------------------------------------------------------------- the characters
uint8_t g_world[0x1F000];
struct Chr {
    uint8_t bytes[0x200] = {}, data[0x200] = {};
    uintptr_t modules[16] = {};
    int acts[0x40] = {};  // the time act: the motion that runs is the first of the ten
    explicit Chr(int health, uint32_t selector) {
        const uintptr_t m = reinterpret_cast<uintptr_t>(modules), d = reinterpret_cast<uintptr_t>(data);
        std::memcpy(bytes + 0x190, &m, 8);
        modules[0] = d;
        modules[0x18 / 8] = reinterpret_cast<uintptr_t>(acts);
        modules[0x58 / 8] = 0x77770000;  // (its events, for the motion)
        set(health);
        const uint32_t name[] = {selector, 0x3C2C2300};
        std::memcpy(bytes + 8, name, 8);
    }
    void set(int health) { std::memcpy(data + 0x138, &health, 4); }
    void moves(int motion) { acts[0x20 / 4] = motion; }
    uintptr_t at() { return reinterpret_cast<uintptr_t>(bytes); }
} g_me(900, 0x10000000), g_boss(4000, 0x10000123);
bool g_boss_loaded = true;
std::vector<int> g_motions;
void __fastcall motion(uintptr_t events, const int* id, bool) {
    CHECK(events == 0x77770000);
    g_motions.push_back(*id);
}

// The last step of the scene's warp, as the game has it (601D20).
struct Warp {
    uint8_t bytes[0x100] = {};
} g_warp;
bool g_together = true, g_picture = false;
void(__fastcall* g_black_hook)(uintptr_t, const void*) = nullptr;
void __fastcall black_wait(uintptr_t warp, const void*) {
    float waited;
    std::memcpy(&waited, reinterpret_cast<const void*>(warp + 0xCC), 4);
    waited += 1.0f / 60;
    std::memcpy(reinterpret_cast<void*>(warp + 0xCC), &waited, 4);
    const bool ready = !*reinterpret_cast<const uint8_t*>(warp + 0xC0) || g_world[0x1E531];
    if (ready && waited > 1) g_picture = true;
}
}  // namespace

void log_write(const char* level, const char*, ...) { g_errors += level[0] == 'e'; }
namespace core {
uintptr_t image() { return 0; }
const char* last_error() { return ""; }
bool read(uintptr_t at, void* out, size_t n) {
    if (at < 0x10000) return false;
    std::memcpy(out, reinterpret_cast<const void*>(at), n);
    return true;
}
bool write(uintptr_t at, const void* in, size_t n) {
    std::memcpy(reinterpret_cast<void*>(at), in, n);
    return true;
}
}  // namespace core
namespace coop::rules {
bool together() { return g_together; }
bool detour(const addr::Site& site, void* hook, void** original) {
    CHECK(&site == &addr::kSceneBlackWait);
    g_black_hook = reinterpret_cast<void(__fastcall*)(uintptr_t, const void*)>(hook);
    *original = reinterpret_cast<void*>(&black_wait);
    return true;
}
}  // namespace coop::rules
namespace coop::game {
double now() { return g_now; }
bool in_game() { return true; }
bool loading() { return g_loading; }
}  // namespace coop::game
namespace coop::deaths {
bool boss_here(uint32_t entity, int32_t bar, teamlogic::Boss* b) {
    if (entity != kBoss || !g_boss_loaded || peek::health(g_boss.at(), 0) <= 0) return false;
    *b = {bar, 0x10000123, 0x3C2C2300};
    return true;
}
}  // namespace coop::deaths
namespace coop::rests {
bool resetting() { return g_resetting; }
}  // namespace coop::rests
namespace coop::worldflags {
rings::OwnWay& own_way() { return g_own; }
}  // namespace coop::worldflags

namespace {
template <typename T>
uintptr_t fn(T* f) { return reinterpret_cast<uintptr_t>(f); }
void run(double seconds) {
    for (int i = 0; i < seconds * 60; ++i) {
        g_now += 1.0 / 60;
        g_own.tick();
        ringway::tick();
    }
}

const uint32_t kAppears[] = {kBoss, kGoingIn, kInside, kBoss, 1044352806, 1044355810, 1044351800, 0, 0, 904290520};
const uint32_t kBeaten[] = {kBoss, kGoingIn, 1044352803};
const uint32_t kMusic[] = {kBoss, 0, 1044352806};
const uint32_t kOther[] = {1033420800, 1033420805, 1033422800};
const uint32_t kStone[] = {kBoss, kGoingIn, 1044351805};

void scripts() {
    g_head = {&g_head, &g_head, nullptr};
    g_emk.ended = &g_head;
    static Script look{kSlots, {}, nullptr, 90005883, {}, sizeof(kStone), kStone, 1, 0};
    static Script goes_away{kSlots, {}, &look, 90005884, {}, sizeof(kStone), kStone, 2, 0};
    static Script plays{kSlots, {}, &goes_away, 90005885, {}, sizeof(kMusic), kMusic, 1, 0};
    static Script without{kSlots, {}, &plays, 700, {}, 0, nullptr, 1, 0};
    g_emk.running = &without;
    ended(90005882, 1044350803, kOther, sizeof(kOther), kFileA);
    ended(90005880, 1044350801, kBeaten, sizeof(kBeaten), kFileA);
    ended(300, 0, nullptr, 0, kFileB);
    ended(90005882, 1044350804, kAppears, sizeof(kAppears), kFileB);
    ended(1053562820, 0, kStone, sizeof(kStone), kFileB);   // not in its file: nothing to start
    ended(1053562820, 0, kStone, sizeof(kStone), 0);        // its map is gone, and the file with it
    ended(90005881, 1044355002, kStone, sizeof(kStone), 0);  // its map is gone

    // Refused: this ring's scripts alone, with what they had.
    script_sets(kGoingIn, true);
    ringway::pressed();
    run(1);
    CHECK(g_started.empty());
    ringway::goes_on();
    run(0.1);
    CHECK(g_started.size() == 2);
    if (g_started.size() == 2) {
        const Started &a = g_started[0], &b = g_started[1];
        CHECK(a.id == 90005880 && a.slot == 1044350801 && a.own == kBeaten && a.size == sizeof(kBeaten) && a.file == kFileA);
        CHECK(b.id == 90005882 && b.slot == 1044350804 && b.own == kAppears && b.size == sizeof(kAppears) && b.file == kFileB);
        CHECK(a.map == 0x3C2C2300 && a.map2 == 0x3C2C2301);
    }
    CHECK(look.anew == 1 && goes_away.anew == 0 && plays.anew == 0 && without.anew == 0 && g_head.next != &g_head);
    script_sets(kInside, true);
    script_sets(kGoingIn, false);
    run(5);
    CHECK(g_started.size() == 2 && g_motions.empty() && g_errors == 0);
}

// A friend's reset has taken our player in before our own scene asks (seen on two PCs, 2026-12-25): a line, and nothing begins anew.
void in_there_already() {
    const size_t started = g_started.size();
    ringway::pressed();
    ringway::goes_on();
    run(5);
    CHECK(g_started.size() == started && g_motions.empty() && g_errors == 0 && g_own.inside() >= 0);
}

// Two pressed the stone a second apart: a friend's reset takes our player in while they kneel down, and the script's own ask for
// the rise goes by.
void kneels_still() {
    ringway::load_begins();
    g_motions.clear();
    script_sets(kInside, false);
    script_sets(kGoingIn, true);
    g_me.moves(60450);
    ringway::world_put_back();
    run(0.1);
    script_sets(kInside, true);
    script_sets(kGoingIn, false);
    run(0.8);
    CHECK(g_motions.empty());
    run(0.5);
    CHECK(g_motions == std::vector<int>{60451});
    g_me.moves(60451);
    run(5);
    CHECK(g_motions.size() == 1);
    g_me.moves(0);
    g_motions.clear();
}

void the_fight() {
    const auto in = [] {
        teamlogic::Fight f;
        ringway::our_fight(&f);
        return f;
    };
    const teamlogic::Fight f = in();
    CHECK(f.boss[0].name == 904290520 && f.boss[0].selector == 0x10000123 && f.boss[0].block == 0x3C2C2300 && f.boss[1].name == -1);
    teamlogic::Fight bar = f;  // his bar is up: the same one
    ringway::our_fight(&bar);
    CHECK(bar.equal(f));
    teamlogic::Fight another;
    another.boss[0] = {900000001, 5, 6};
    ringway::our_fight(&another);
    CHECK(another.boss[0].name == 900000001 && another.boss[1].same(f.boss[0]) && another.boss[2].name == -1);
    g_boss.set(0);
    CHECK(!in().on());
    g_boss.set(1);
    g_boss_loaded = false;
    CHECK(!in().on());
    g_boss_loaded = true;
    CHECK(in().on());
    g_store.on[kBoss] = true;
    CHECK(!in().on());
    g_store.on[kBoss] = false;
    ringway::load_begins();
    CHECK(!in().on() && !g_store.on[kInside]);
}

void nobody_comes() {
    g_started.clear();
    script_sets(kGoingIn, true);
    ringway::pressed();
    ringway::goes_on();
    run(1.5);
    CHECK(g_started.size() == 4 && g_motions.empty());  // once more
    run(1);
    CHECK(g_motions == std::vector<int>{60451} && !g_store.on[kGoingIn]);
    // The stone lights up again: its scripts begin anew once more, now that nobody is on the way in.
    CHECK(g_started.size() == 6 && g_started[3].on_the_way && !g_started[4].on_the_way && !g_started[5].on_the_way);
    g_started.clear();
    // Dead before it is said: the death goes its own way, with no motion of ours.
    g_motions.clear();
    script_sets(kGoingIn, true);
    ringway::pressed();
    run(0.5);
    g_me.set(0);
    run(0.1);
    ringway::goes_on();
    run(5);
    CHECK(g_started.empty() && g_motions.empty());
    g_me.set(900);
    // A load runs: nothing is touched. No scripts there at all: a line, and no more.
    script_sets(kGoingIn, true);
    ringway::pressed();
    ringway::goes_on();
    g_loading = true;
    run(2);
    CHECK(g_started.empty());
    g_loading = false;
    addr::kCSEmkSystem.rva = 0;
    run(3);
    CHECK(g_started.empty() && g_errors > 0 && g_motions == std::vector<int>{60451});
}

// How long the picture stays black, up to a minute; `ready`: from when on the characters nearby are there, -1: never.
double black(bool asked_for_reset, double ready) {
    g_warp = {};
    g_warp.bytes[0xC0] = asked_for_reset;
    g_picture = false;
    for (int i = 1; i <= 3600; ++i) {
        g_world[0x1E531] = ready >= 0 && i / 60.0 >= ready;  // (counted anew each frame)
        g_black_hook(reinterpret_cast<uintptr_t>(g_warp.bytes), nullptr);
        if (g_picture) return i / 60.0;
    }
    return 60;
}
void the_black() {
    CHECK(ringway::install() == 0 && g_black_hook);
    if (!g_black_hook) return;
    ringway::pressed();
    CHECK(black(true, 0) < 1.1 && black(true, 3) > 2.9 && black(true, 3) < 3.1);  // as the game has it
    const double most = black(true, -1);
    CHECK(most > 9.9 && most < 10.1);  // put back, and one never comes: the rest's own limit
    ringway::goes_on();
    CHECK(black(true, -1) < 1.1 && black(true, 0) < 1.1);  // refused: nothing to wait for
    ringway::world_put_back();
    CHECK(black(true, 3) > 2.9);  // a friend's reset, later
    ringway::goes_on();
    ringway::pressed();
    CHECK(black(true, 3) > 2.9);  // the next way in is a new one
    CHECK(black(false, -1) < 1.1);
    ringway::goes_on();
    g_together = false;
    CHECK(black(true, -1) == 60);  // alone: all is the game's
    g_together = true;
}
}  // namespace

int main() {
    static uintptr_t emk = reinterpret_cast<uintptr_t>(&g_emk), man = reinterpret_cast<uintptr_t>(g_world);
    const uintptr_t me = g_me.at();
    std::memcpy(g_world + 0x1E508, &me, 8);
    addr::kCSEmkSystem.rva = reinterpret_cast<uintptr_t>(&emk);
    addr::kWorldChrMan.rva = reinterpret_cast<uintptr_t>(&man);
    addr::kFindScript.rva = fn(&find_script);
    addr::kStartScript.rva = fn(&start_script);
    addr::kEventAnim.rva = fn(&motion);
    scripts();
    in_there_already();
    kneels_still();
    the_fight();
    nobody_comes();
    the_black();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "ringway: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
