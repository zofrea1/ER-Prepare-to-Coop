// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the answers a guest's scripts get, and of whose scenes and warps are shown (src/er/coop/ownworld.cpp,
// eventlists.cpp), with the game's functions replaced by our own. Built by build_flag_test.bat.
#include "../../src/er/coop/ownworld.cpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>

#define DEFINE_SITE(name) addr::Site addr::name{};
ER_ADDRESSES(DEFINE_SITE)
#undef DEFINE_SITE

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

std::map<uintptr_t, uintptr_t> g_hooks;
const char* g_no_hook = "";
std::string g_error;
coop::session::Part g_part;
int g_visiting = 0;
bool g_loading = false, g_way_home = false, g_persons_world = false;
double g_now = 1000;
}  // namespace

void log_write(const char* level, const char* fmt, ...) {
    if (level[0] != 'e') return;
    char s[500];
    va_list a;
    va_start(a, fmt);
    std::vsnprintf(s, sizeof(s), fmt, a);
    va_end(a);
    g_error = s;
}
namespace core {
uintptr_t image() { return 0; }
const char* last_error() { return "other bytes"; }
bool bytes_match(uintptr_t, const void* name, size_t) { return std::strcmp(static_cast<const char*>(name), g_no_hook) != 0; }
bool read(uintptr_t at, void* out, size_t n) {
    std::memcpy(out, reinterpret_cast<const void*>(at), n);
    return true;
}
void* detour(uintptr_t rva, const uint8_t* name, size_t, void* hook) {
    if (std::strcmp(reinterpret_cast<const char*>(name), g_no_hook) == 0) return nullptr;
    g_hooks[rva] = reinterpret_cast<uintptr_t>(hook);
    return reinterpret_cast<void*>(rva);
}
MidFn g_talk = nullptr;
bool mid_hook(uintptr_t, const uint8_t* name, size_t, MidFn fn) {
    if (std::strcmp(reinterpret_cast<const char*>(name), g_no_hook) == 0) return false;
    g_talk = fn;
    return true;
}
bool redirect_call(uintptr_t site, uintptr_t, const void* fn, uintptr_t*) {
    g_hooks[site] = reinterpret_cast<uintptr_t>(fn);
    return true;
}
}  // namespace core
namespace coop::game {
double now() { return g_now; }
bool in_game() { return true; }
bool loading() { return g_loading; }
bool way_home_begun() { return g_way_home; }
bool persons_world() { return g_persons_world; }
}  // namespace coop::game
namespace coop::team {
std::set<uint32_t> g_rooms;
void in_room(uint32_t region) { g_rooms.insert(region); }
}  // namespace coop::team
namespace coop::flagstore {
uint32_t g_dead = 0;  // this boss's flag is on
bool get(uint32_t flag, bool* on) {
    *on = flag == g_dead;
    return true;
}
int visiting() { return g_visiting; }
}  // namespace coop::flagstore
namespace coop::session {
void add_part(const Part& part) { g_part = part; }
}  // namespace coop::session
namespace coop::session {
std::vector<PeerInfo> g_peers;
const std::vector<PeerInfo>& peers() { return g_peers; }
}  // namespace coop::session
namespace coop::rules {
State& state() {
    static State s;
    return s;
}
}  // namespace coop::rules
namespace coop::rewards {
uint32_t g_old = 0;  // the event that pays for what was done before we came
bool old(uintptr_t event) {
    return g_old && std::memcmp(reinterpret_cast<const void*>(event + 0x30), &g_old, 4) == 0;
}
uint32_t g_no_rune = 0;  // the tower where we have nothing to restore
bool no_rune(uintptr_t event) {
    return g_no_rune && std::memcmp(reinterpret_cast<const void*>(event + 0x30), &g_no_rune, 4) == 0;
}
}  // namespace coop::rewards
namespace coop::takehome {
uint32_t g_not_from_us = 0;  // the event that would take something from us, whose person stands elsewhere at home
bool may_pay(uint32_t event) { return !g_not_from_us || event != g_not_from_us; }
bool g_counts = false;
bool on() { return g_counts; }
}  // namespace coop::takehome
namespace coop::guesttalks {
uint32_t g_ends = 0;  // the talk that is to end
bool ends(uint32_t talk) { return g_ends && talk == g_ends; }
}  // namespace coop::guesttalks
namespace coop::waits {
uint32_t g_follows = 0;  // the event that follows another player as a phantom does
bool as_phantom(uintptr_t event) {
    return g_follows && std::memcmp(reinterpret_cast<const void*>(event + 0x30), &g_follows, 4) == 0;
}
}  // namespace coop::waits

namespace {
using namespace coop;
using session::Role;

// ---------------------------------------------------------------- the game
struct Instruction {
    uint32_t bank = 2002, number = 3;
    uint64_t pad = 0;
    uintptr_t args = 0x77;
};
struct Event {
    uint8_t bytes[0x100] = {};
    Instruction instruction;
    explicit Event(uint32_t id, uintptr_t args = 0x55) {
        put(0x30, id);
        put(0xC8, uintptr_t{0x66});
        put(0xD0, reinterpret_cast<uintptr_t>(&instruction));
        put(0xD8, args);
    }
    Event(const Event&) = delete;
    template <class T>
    void put(size_t at, T v) {
        std::memcpy(bytes + at, &v, sizeof(v));
    }
    uintptr_t at() const { return reinterpret_cast<uintptr_t>(bytes); }
};
struct Condition {
    uint8_t bytes[0x40] = {};
    explicit Condition(uint8_t type) {
        bytes[0x28] = type;
        bytes[0x18] = 0xAA;
    }
    uintptr_t at() const { return reinterpret_cast<uintptr_t>(bytes); }
    bool yes() const {
        CHECK((bytes[0x18] & 0xFE) == 0xAA);  // the other bits are the game's
        return bytes[0x18] & 1;
    }
};
void set_answer(uintptr_t c, bool yes) {
    uint8_t& b = *reinterpret_cast<uint8_t*>(c + 0x18);
    b = static_cast<uint8_t>((b & 0xFE) | (yes ? 1 : 0));
}

bool g_own_world = true;   // what the game says
bool g_together = false;   // Multiplayer and Pending are true, Singleplayer is not
bool game_world_direct(uintptr_t, uint8_t type) { return g_own_world == (type == 0); }
void game_world_if(uintptr_t c, const void*, uintptr_t) {
    set_answer(c, g_own_world == (reinterpret_cast<const uint8_t*>(c)[0x28] == 0));
}
void game_multiplay(uintptr_t c, const void*, uintptr_t) {
    const uint8_t type = reinterpret_cast<const uint8_t*>(c)[0x28];
    set_answer(c, type == 4 ? !g_together : g_together);
}
bool g_white = true;  // our player is a white phantom
bool g_away = false;  // our game is in another's world
bool game_away(uintptr_t party) {
    CHECK(party == 9);
    return g_away;
}
void game_chr_type(uintptr_t c, const void*, uintptr_t) { set_answer(c, g_white); }
int g_risen_at = 0;
void game_respawn(const uint32_t* place) { g_risen_at = static_cast<int>(*place); }
int g_waited = 0, g_played = 0, g_warps = 0, g_names = 0, g_sent_home = 0;
uintptr_t g_play_args = 0;
uint8_t game_scenes(uintptr_t, float, uintptr_t) {
    ++g_waited;
    return 9;
}
uint8_t game_play(uintptr_t a, int* scene, float time, uintptr_t, uint32_t number, uintptr_t args, uint8_t wait) {
    CHECK(a == 7 && scene && time == 0.5f && number == 3 && wait == 1);
    g_play_args = args;
    ++g_played;
    return 5;
}
uintptr_t game_args(uintptr_t data, uintptr_t offset) { return data * 1000 + offset; }
void game_warp(uint8_t, uint8_t, uint8_t, uint8_t, const uint32_t*) { ++g_warps; }
void game_name(int) { ++g_names; }
void game_lua(uintptr_t, uint32_t, uint64_t, uint64_t) { ++g_sent_home; }
bool g_watches = false;  // our player has fallen, and watches the others
int g_floor_warps = 0;
void game_floor_warp(uintptr_t man, uint32_t who, uint8_t kind, uint32_t goal, uint32_t part, uint32_t floor, bool g, bool h) {
    CHECK(man == 7 && (who == 10000 || who == 25000800) && kind == 2 && goal == 25002600 && part == 0xFFFFFFFF);
    CHECK(floor == 25000800 && !g && h);
    ++g_floor_warps;
}
bool game_own_world() { return g_own_world; }
bool g_fight = false;
uintptr_t g_sound = 0x50D, g_sound_ptr = reinterpret_cast<uintptr_t>(&g_sound), g_no_sound = 0;
bool game_in_combat(uintptr_t sound) {
    CHECK(sound == g_sound_ptr);
    return g_fight;
}
uint32_t g_region = 0;  // where our player stands
uint32_t g_near = 0;    // what it is near to
float g_metres = 0;     // and how far from it
int game_count_in(const uint32_t* who, const uint32_t* region) { return *who == 10000 && *region == g_region; }
int game_count_near(const uint32_t* who, const uint32_t* what, float m) {
    return *who == 10000 && *what == g_near && g_metres <= m;
}

template <class R, class... A, class... B>
R through(uintptr_t at, R (*)(A...), B... b) {
    return reinterpret_cast<R (*)(A...)>(g_hooks.at(at))(static_cast<A>(b)...);
}
uintptr_t g_emk[0x140 / 8];
uintptr_t g_emk_ptr = reinterpret_cast<uintptr_t>(g_emk);
int g_fades = 0, g_boxes = 0, g_moves = 0;
void game_fade(uintptr_t a, float dark, float seconds, bool hold, float after) {
    CHECK(a == 7 && dark == 0 && seconds == 0.25f && after == -1);
    g_fades += hold ? 1 : 100;
}
void game_dialog(uintptr_t a, uint32_t b, const void*, int message, int kind, int buttons, const uint32_t* entity, float m,
                 bool i) {
    CHECK(a == 7 && b == 0x1018 && message == 20700 && kind == 1 && buttons == 6 && *entity == 0 && m == 5 && i);
    ++g_boxes;
}
void game_animation(const uint32_t*, int animation, bool loop, bool d) {
    CHECK(animation == 60451 && !loop && d);
    ++g_moves;
}
int g_fade_site = 0, g_dialog_site = 0, g_animation_site = 0;
int g_seconds_site = 0, g_frames_site = 0, g_real_frames_site = 0;
int g_warp_site = 0, g_name_site = 0, g_home_site = 0, g_rise_site = 0;  // their addresses stand for the call sites
int g_floor_site = 0, g_stain_site = 0;

bool direct(uint32_t event, uint8_t type) {
    const Event e(event);
    return through(reinterpret_cast<uintptr_t>(&game_world_direct), &game_world_direct, e.at(), type);
}
bool asked(uint32_t event, uint8_t type) {
    const Event e(event);
    const Condition c(type);
    through(reinterpret_cast<uintptr_t>(&game_world_if), &game_world_if, c.at(), nullptr, e.at());
    return c.yes();
}
bool state(uint32_t event, uint8_t type) {
    const Event e(event);
    const Condition c(type);
    through(reinterpret_cast<uintptr_t>(&game_multiplay), &game_multiplay, c.at(), nullptr, e.at());
    return c.yes();
}
// An Evergaol's stone, in our session: no other player is there, until the ring's boss is dead. Then we are never alone, also
// for the script's second look, after the box.
void state_of_stone(uint32_t boss, bool ours) {
    const auto stone = [boss](uint32_t id, uint8_t type, uint32_t size = 4) {
        Event e(id);
        e.put(0xB0, size);
        e.put(0xB8, reinterpret_cast<uintptr_t>(&boss));
        const Condition c(type);
        through(reinterpret_cast<uintptr_t>(&game_multiplay), &game_multiplay, c.at(), nullptr, e.at());
        return c.yes();
    };
    for (const uint32_t id : {90005881u, 90005883u, 1039502575u, 1042332576u}) {
        for (const uint32_t dead : {0u, boss + 1, boss}) {
            flagstore::g_dead = dead;
            const bool in = ours && dead != boss;
            CHECK(stone(id, 2) == !in && !stone(id, 3) == ours && stone(id, 4) == in);
        }
        CHECK(stone(id, 4, 0) == ours && stone(id, 2, 3) == !ours);  // its parameters cannot be read
    }
    flagstore::g_dead = 2049440800;  // the gaol's script has no parameters
    CHECK(state(2049442801, 2) && !state(2049442801, 4));
    flagstore::g_dead = 1033420800;
    CHECK(state(90005500, 2) == state(90005501, 2));  // no stone
    flagstore::g_dead = 0;
    CHECK(state(2049442801, 4) == ours);
}
// What the event does to our player besides, as a sum: 1 holds it, 2 a box, 4 moves it. It is let go in any case.
int touches(uint32_t event, uint32_t who = 10000) {
    const Event e(event);
    g_emk[0x120 / 8] = e.at();
    g_fades = g_boxes = g_moves = 0;
    const uint32_t none = 0;
    through(reinterpret_cast<uintptr_t>(&g_fade_site), &game_fade, 7, 0.f, 0.25f, true, -1.f);
    through(reinterpret_cast<uintptr_t>(&g_dialog_site), &game_dialog, 7, 0x1018, nullptr, 20700, 1, 6, &none, 5.f, true);
    through(reinterpret_cast<uintptr_t>(&g_animation_site), &game_animation, &who, 60451, false, true);
    const int held = g_fades;
    through(reinterpret_cast<uintptr_t>(&g_fade_site), &game_fade, 7, 0.f, 0.25f, false, -1.f);
    CHECK(g_fades == held + 100);
    g_emk[0x120 / 8] = 0;
    return held + 2 * g_boxes + 4 * g_moves;
}
enum class Did { Waited, Played, Skipped };
Did scene(uint32_t event, uintptr_t args = 0x55) {
    const Event e(event, args);
    const int waited = g_waited, played = g_played;
    const uint8_t r = through(reinterpret_cast<uintptr_t>(&game_scenes), &game_scenes, 7, 0.5f, e.at());
    if (g_waited > waited) return Did::Waited;
    if (g_played > played) {
        CHECK(r == 5);
        return Did::Played;
    }
    CHECK(r == 1);  // the script goes on
    return Did::Skipped;
}
bool warp(uint32_t event, uint32_t goal) {
    const Event e(event);
    g_emk[0x120 / 8] = e.at();
    const int warps = g_warps, names = g_names;
    through(reinterpret_cast<uintptr_t>(&g_warp_site), &game_warp, 60, 33, 42, 0, &goal);
    through(reinterpret_cast<uintptr_t>(&g_name_site), &game_name, 4);
    g_emk[0x120 / 8] = 0;
    CHECK(g_warps - warps == g_names - names);
    return g_warps > warps;
}
bool floor_warp(uint32_t event, uint32_t who = 10000) {
    const Event e(event);
    g_emk[0x120 / 8] = e.at();
    const int before = g_floor_warps;
    through(reinterpret_cast<uintptr_t>(&g_floor_site), &game_floor_warp, 7, who, 2, 25002600, 0xFFFFFFFF, 25000800, false,
            true);
    g_emk[0x120 / 8] = 0;
    return g_floor_warps > before;
}
bool stain_moves() { return through(reinterpret_cast<uintptr_t>(&g_stain_site), &game_own_world); }

// Count Ymir's bell: whoever stands at it goes, on its feet. Any other such warp asks for its player itself.
void bell(bool ours) {
    constexpr uint32_t kBell = 2051452600;
    g_near = 0;
    CHECK(floor_warp(kBell) == !ours && floor_warp(90005881) && floor_warp(kBell, 25000800));
    g_near = 2051451600;
    g_metres = 30;
    CHECK(floor_warp(kBell));
    g_metres = 31;
    CHECK(floor_warp(kBell) == !ours);
    g_metres = 5;
    g_watches = true;
    CHECK(floor_warp(kBell) == !ours && floor_warp(90005881));
    g_watches = false;
    g_near = 0;
    g_metres = 0;
}
// The way to the fallen star waits for the end of the host's fight; nothing else does.
void star(bool waits) {
    constexpr uint32_t kStar = 910;
    g_fight = true;
    CHECK(asked(kStar, 0) == (g_own_world && !waits) && asked(kStar, 1) == !g_own_world);
    CHECK(asked(kStar + 1, 0) && !asked(kStar + 1, 1) && direct(kStar, 0) == g_own_world);
    g_fight = false;
    CHECK(asked(kStar, 0) == g_own_world);
    g_fight = true;
    std::swap(g_sound_ptr, g_no_sound);
    CHECK(asked(kStar, 0) == g_own_world);
    std::swap(g_sound_ptr, g_no_sound);
    g_fight = false;
}

bool white(uint32_t event) {
    const Event e(event);
    const Condition c(1);
    through(reinterpret_cast<uintptr_t>(&game_chr_type), &game_chr_type, c.at(), nullptr, e.at());
    return c.yes();
}
bool kind(uint32_t event, uint32_t who, uint8_t asked, bool game) {  // "is this character one of that kind?"
    const Event e(event);
    Condition c(0);
    std::memcpy(c.bytes + 0x28, &who, 4);
    c.bytes[0x2C] = asked;
    g_white = game;
    through(reinterpret_cast<uintptr_t>(&game_chr_type), &game_chr_type, c.at(), nullptr, e.at());
    g_white = true;
    return c.yes();
}
// A wall of mist asks for each kind of guest. `ours`: until its boss is beaten, we are none.
bool walls(bool ours) {
    const uint32_t boss = 31150800;
    bool ok = true;
    for (const uint32_t id : {9005811u, 9005812u, 9005813u, 12032842u, 28002815u, 31002832u, 31002872u}) {
        for (const uint8_t asked : {uint8_t{1}, uint8_t{17}, uint8_t{2}, uint8_t{15}, uint8_t{16}, uint8_t{18}}) {
            for (const uint32_t dead : {0u, boss + 15, boss}) {
                for (const uint32_t size : {22u, 0u}) {
                    Event e(id);
                    e.put(0xB0, size);
                    e.put(0xB8, reinterpret_cast<uintptr_t>(&boss));
                    Condition c(0);
                    c.bytes[0x2C] = asked;
                    flagstore::g_dead = dead;
                    for (const bool game : {true, false}) {
                        g_white = game;
                        through(reinterpret_cast<uintptr_t>(&game_chr_type), &game_chr_type, c.at(), nullptr, e.at());
                        const bool changed = ours && size && dead != boss && (asked == 1 || asked == 17);
                        ok = ok && c.yes() == (game && !changed);
                    }
                }
            }
        }
    }
    flagstore::g_dead = 0;
    g_white = true;
    return ok;
}
bool rolls_no_time() {  // each of the three random waits: "are we away from home?"
    bool all = true, none = true;
    for (int* site : {&g_seconds_site, &g_frames_site, &g_real_frames_site}) {
        const bool away = through(reinterpret_cast<uintptr_t>(site), &game_away, uintptr_t{9});
        all = all && away;
        none = none && !away;
    }
    CHECK(all || none);
    return all;
}
void ambushes(bool ours) {  // the game's word for our player: a white phantom, no owner
    g_away = true;
    CHECK(rolls_no_time() == !ours);
    g_away = false;
    CHECK(!rolls_no_time());
    CHECK(kind(1042392200, 10000, 0, false) == ours && kind(1037512350, 10000, 0, false) == ours);
    CHECK(kind(90015502, 10000, 0, false) == ours && !kind(10003738, 10000, 0, false));
    CHECK(kind(1042392200, 10000, 1, true) == !ours);  // with it, no phantom of any kind
    CHECK(kind(1042392200, 1042390252, 0, true) && !kind(1042392200, 1042390252, 0, false));  // of the enemy itself
    CHECK(!kind(90005500, 10000, 0, false) && kind(90005500, 10000, 1, true));
}
// ---- "outside": a region of 10 m around (100, 0, 0) of map 1, and one of the story's people at the same place
struct Region {
    virtual ~Region() {}
    virtual void unused() {}
    virtual bool contains(const float* p) {
        CHECK((reinterpret_cast<uintptr_t>(p) & 15) == 0 && p[3] == 1);
        return p[0] > 1090 && p[0] < 1110;
    }
} g_the_region;
uintptr_t g_region_man = 0x5150, g_region_man_ptr = reinterpret_cast<uintptr_t>(&g_region_man);
constexpr uint32_t kRegion = 1035422160, kPerson = 1052390200;
uintptr_t game_find_region(uintptr_t man, uint32_t id) {
    CHECK(man == g_region_man_ptr);
    return id == kRegion ? reinterpret_cast<uintptr_t>(&g_the_region) : 0;
}
bool game_place_of(float* to, const uint32_t* entity) {
    if (*entity != kPerson) return false;
    to[0] = 1100, to[1] = to[2] = 0;
    return true;
}
bool game_block_to_world(float* to, const float* in, const uint32_t* map) {
    if (*map != 1 && *map != 2) return false;  // a dungeon that is not loaded
    to[0] = in[0] + 1000 * static_cast<float>(*map), to[1] = in[1], to[2] = in[2];
    return true;
}
bool g_we_are_away = true;
void game_side(uintptr_t c, const void*, uintptr_t) {  // both questions in small, of our own player
    set_answer(c, g_we_are_away == (*reinterpret_cast<const uint8_t*>(c + 0x29) == 0));
}
int g_distances = 0;  // (so the linker does not make one function of the two)
void game_distance(uintptr_t c, const void* t, uintptr_t e) {
    ++g_distances;
    game_side(c, t, e);
}
bool over(bool region, uint32_t event, uint32_t who = 10000, uint32_t from = 0, uint8_t inside = 0, uint8_t how = 0) {
    const Event e(event);
    Condition c(how);
    const uint32_t v[2] = {who, from ? from : region ? kRegion : kPerson};
    const float n[2] = {region ? 1.f : 60.f, 1.f};
    c.bytes[0x29] = inside;
    std::memcpy(c.bytes + 0x2C, v, 8);
    std::memcpy(c.bytes + 0x34, n, 8);
    if (region) {
        through(reinterpret_cast<uintptr_t>(&game_side), &game_side, c.at(), nullptr, e.at());
    } else {
        through(reinterpret_cast<uintptr_t>(&game_distance), &game_distance, c.at(), nullptr, e.at());
    }
    return c.yes();
}
session::PeerInfo& friend_at(int map, float x) {
    session::g_peers.resize(1);
    session::PeerInfo& p = session::g_peers[0];
    p = {};
    p.arrived = true;
    p.map = map;
    p.pos[0] = x;
    ownworld::tick();
    return p;
}
constexpr uint64_t kNobody = ~0ull;
uint64_t g_down = kNobody;
void who_fights() {  // in a map, for what its start forgets (worldflags.cpp)
    static constexpr int kMap = 0x14010000;
    const auto there = [] { return ownworld::friend_fights_in(kMap); };
    const auto fighter_at = [](int map) -> session::PeerInfo& {
        session::PeerInfo& p = friend_at(map, 95);
        p.id = 5;
        p.fights = true;
        ownworld::tick();
        return p;
    };
    session::g_peers.clear();
    ownworld::tick();
    CHECK(!there());
    friend_at(kMap, 95);
    CHECK(!there());  // beside the fight, or back at the grace after it
    fighter_at(kMap);
    CHECK(there() && !ownworld::friend_fights_in(kMap + 1));
    g_down = 6;
    ownworld::tick();
    CHECK(there());
    g_down = 5;  // fallen
    ownworld::tick();
    CHECK(!there());
    fighter_at(-1);
    CHECK(!there());
    g_down = kNobody;
    ownworld::tick();
    CHECK(there());  // in the fight, and nobody knows where: in doubt it is this one
    friend_at(-1, 0);
    CHECK(!there());
    for (int i = 0; i < 6; ++i) {  // who loads, is on the way in or invades is in none, wherever they were
        session::PeerInfo& p = fighter_at(i < 3 ? kMap : -1);
        if (i % 3 == 0) p.loading = true;
        if (i % 3 == 1) p.arrived = false;
        if (i % 3 == 2) p.invader = true;
        ownworld::tick();
        CHECK(!there());
    }
    fighter_at(kMap + 1);
    CHECK(!there());
    session::g_peers.push_back(session::g_peers[0]);
    session::g_peers[1].map = kMap;
    ownworld::tick();
    CHECK(there());
    session::g_peers.clear();
    ownworld::tick();
    CHECK(!there());
}
void in_a_persons_world() {  // who is in there (signfight.h) is in no fight and in no region of the world outside
    constexpr uint32_t kHelper = 90005783;
    constexpr int kMap = 0x14010000;
    g_we_are_away = true;
    session::PeerInfo& p = friend_at(1, 95);
    p.fights = true;
    CHECK(!over(true, kHelper));
    p.elsewhere = true;
    ownworld::tick();
    CHECK(over(true, kHelper) && !ownworld::friend_fights_in(1));
    p.map = -1;
    ownworld::tick();
    CHECK(!ownworld::friend_fights_in(kMap));
    session::g_peers.clear();
    ownworld::tick();
    g_we_are_away = false;
}
void away(bool ours) {  // the story's helper goes home when the last of us has gone
    constexpr uint32_t kHelper = 90005783, kFestival = 1252392600;
    g_we_are_away = true;
    session::g_peers.clear();
    ownworld::tick();
    CHECK(over(true, kHelper) && over(false, kFestival, kPerson, 10000));
    friend_at(1, 95);  // beside it
    CHECK(over(true, kHelper) == !ours && over(false, kHelper) == !ours && over(false, kFestival, kPerson, 10000) == !ours);
    // Every script that sends one of the story's people home for it, the invaders' too (90005793: round 9, part A).
    for (const uint32_t e : {13002660u, 16002185u, 20002199u, 90005785u, 90005793u, 1252382600u, 2044462550u}) {
        CHECK(over(true, e) == !ours && over(false, e) == !ours);
    }
    CHECK(over(true, 90005500) && over(false, 90005500));       // no other event
    CHECK(over(true, 2046402500));                              // the first morning ends with the first who goes
    CHECK(over(true, kHelper, kPerson) && over(false, kHelper, kPerson, kPerson));  // not of our player
    CHECK(over(true, kHelper, 10000, 5) && over(false, kHelper, 10000, 5));         // not loaded here
    CHECK(over(true, kHelper, 10000, 0, 0, 1));                 // "has it changed": the game's
    CHECK(!over(true, kHelper, 10000, 0, 1));                   // inside, asked of us alone: we are away
    g_we_are_away = false;
    CHECK(!over(true, kHelper) && !over(false, kHelper) && over(true, kHelper, 10000, 0, 1) && over(false, kHelper, 10000, 0, 1));
    g_we_are_away = true;
    friend_at(1, 150);  // out of the region, but within the 60 m
    CHECK(over(true, kHelper) && over(false, kHelper) == !ours);
    friend_at(1, 161);
    CHECK(over(false, kHelper));
    friend_at(2, 95);  // the next map, 1000 m on
    CHECK(over(true, kHelper) && over(false, kHelper));
    friend_at(3, 95);  // a dungeon that is not loaded here
    CHECK(over(true, kHelper) && over(false, kHelper));
    friend_at(2, -900);  // over the border of the next map, and beside it all the same
    CHECK(over(true, kHelper) == !ours && over(false, kHelper) == !ours);
    for (int i = 0; i < 4; ++i) {  // nobody waits for one who loads, is on the way, invades or has no map
        session::PeerInfo& p = friend_at(1, 95);
        if (i == 0) p.loading = true;
        if (i == 1) p.arrived = false;
        if (i == 2) p.invader = true;
        if (i == 3) p.map = -1;
        ownworld::tick();
        CHECK(over(true, kHelper) && over(false, kHelper));
    }
    friend_at(1, 95);
    session::g_peers.resize(3);  // one of several is enough, wherever in the list
    std::swap(session::g_peers[0], session::g_peers[2]);
    ownworld::tick();
    CHECK(over(true, kHelper) == !ours);
    session::g_peers.clear();  // they have left
    ownworld::tick();
    CHECK(over(true, kHelper) && over(false, kHelper));
}
bool late_door() {  // Count Ymir's wall lets us in: the script goes on in another's world, for a white phantom
    g_white = false;
    const bool yes = direct(2051452841, 1) && !direct(2051452841, 0) && white(2051452841);
    g_white = true;
    return yes;
}
bool rises(uint32_t event, uint32_t place) {  // the script moves the place where our player rises
    const Event e(event);
    g_emk[0x120 / 8] = e.at();
    g_risen_at = 0;
    through(reinterpret_cast<uintptr_t>(&g_rise_site), &game_respawn, &place);
    g_emk[0x120 / 8] = 0;
    CHECK(g_risen_at == 0 || g_risen_at == static_cast<int>(place));
    return g_risen_at != 0;
}
// WorldChrMan -> our character -> its modules -> its data, with the health.
std::vector<uint8_t> g_world_chr(0x1E600), g_chr(0x200), g_data(0x200);
uintptr_t g_world_chr_ptr, g_modules[1];
void health(int32_t v) { std::memcpy(g_data.data() + 0x138, &v, sizeof(v)); }
template <class T, class V>
void point(T* at, const V& to) {
    const uintptr_t v = reinterpret_cast<uintptr_t>(to);
    std::memcpy(at, &v, sizeof(v));
}

bool sends_home() {
    const Event e(12052500);
    g_emk[0x120 / 8] = e.at();
    const int before = g_sent_home;
    through(reinterpret_cast<uintptr_t>(&g_home_site), &game_lua, 1, 0x1011, 0, 0);
    g_emk[0x120 / 8] = 0;
    return g_sent_home > before;
}
void begin(Role role) {
    g_part.begin(role, 1);
    g_own_world = role == Role::Host;
    g_visiting = role == Role::Host ? 0 : 1;
    g_together = true;
    ownworld::tick();
}
void home() {
    g_part.end();
    g_visiting = 0;
    g_own_world = true;
    g_together = false;
    ownworld::tick();
}
void load() {  // a load screen, start to end
    g_loading = true;
    ownworld::tick();
    g_loading = false;
    ownworld::tick();
}

constexpr uint32_t kDoor = 90005500;  // on no list
constexpr uint32_t kHosts = 900;      // list 1
constexpr uint32_t kWaygate = 90005605;
constexpr uint32_t kLesson = 1720;      // a help box, for a player alone in their own world
constexpr uint32_t kStatue = 90005620;  // an imp's: it takes a key, then sets its flag

// A script that another player let past its wait, and which has words of its own for a phantom (waits.h): not our own world.
void follows_another() {
    waits::g_follows = kDoor;
    CHECK(!direct(kDoor, 0) && direct(kDoor, 1) && !asked(kDoor, 0) && asked(kDoor, 1));
    CHECK(direct(kDoor + 1, 0) && asked(kDoor + 1, 0));
    waits::g_follows = 0;
    CHECK(direct(kDoor, 0) && !direct(kDoor, 1) && asked(kDoor, 0) && !asked(kDoor, 1));
}

// ---------------------------------------------------------------- the tests
void lists() {
    CHECK(eventlists::keeps_world_answer(700) && eventlists::keeps_world_answer(3119));
    // Whom a guest strikes turns against everybody, and the guest's own copy with them.
    for (const uint32_t e : {90005700u, 90005701u, 90005703u, 90005704u}) CHECK(!eventlists::keeps_world_answer(e));
    CHECK(!eventlists::keeps_world_answer(710) && !eventlists::keeps_world_answer(0));
    // Where the story's people stand is worked out by the host alone; that one of them died, by whoever saw it.
    CHECK(eventlists::keeps_world_answer(3119) && eventlists::keeps_world_answer(4739));
    CHECK(eventlists::keeps_world_answer(20010197) && eventlists::keeps_world_answer(60701) && !eventlists::keeps_world_answer(90005702));
    CHECK(eventlists::writes_from_own_marks(16003704) && !eventlists::writes_from_own_marks(3119));
    CHECK(!eventlists::writes_from_own_marks(20010738));  // a rule of its own
    CHECK(eventlists::hidden_from_guests(1000, 1054532702));  // a grace: "is this the one before the forge"
    CHECK(!eventlists::hidden_from_guests(1000, 110) && !eventlists::hidden_from_guests(3000, 1054532702));
    // Melina's ride to the Roundtable: the script that waits for it (945) would take the host there. Every way to the question is
    // shut, at the grace and in her own talk; "is this the Roundtable" and all other people's questions stay.
    for (const uint32_t f : {10000851u, 3062u, 3063u, 3064u, 3065u}) {
        CHECK(eventlists::hidden_from_guests(1000, f) && eventlists::hidden_from_guests(3000, f) && !eventlists::hidden_from_guests(348006000, f));
    }
    CHECK(eventlists::hidden_from_guests(1000, 10009655) && eventlists::hidden_from_guests(3000, 10009656));
    CHECK(eventlists::hidden_from_guests(3000, 1054539215) && !eventlists::hidden_from_guests(3000, 108));
    CHECK(!eventlists::hidden_from_guests(1000, 3061) && !eventlists::hidden_from_guests(1000, 3066));
    CHECK(eventlists::counts_as_alone(711) && eventlists::counts_as_alone(2050432801));
    CHECK(!eventlists::counts_as_alone(11002699) && !eventlists::counts_as_alone(1702));  // a colosseum, a lesson
    size_t n = 0;
    const eventlists::Scene* s = eventlists::scenes(&n);
    CHECK(std::is_sorted(s, s + n, [](const auto& a, const auto& b) { return a.event < b.event; }));
}

void alone() {  // no session: everything is the game's
    for (const bool own : {true, false}) {
        g_own_world = own;
        for (const uint32_t e : {kDoor, kHosts}) {
            CHECK(direct(e, 0) == own && direct(e, 1) == !own && asked(e, 0) == own && asked(e, 1) == !own);
        }
    }
    g_own_world = true;
    g_together = true;
    CHECK(state(kWaygate, 2) && state(kWaygate, 3) && !state(kWaygate, 4));
    g_together = false;
    CHECK(scene(10002811) == Did::Waited && warp(90005880, 5) && sends_home());
    CHECK(white(9005801) && white(33) && rises(14002800, 14003900) && rises(910, 1052382020));
    CHECK(!late_door() && direct(2051452841, 1) && walls(false));  // but it waits, for a session
    CHECK(touches(31003707) == 7 && touches(16009000) == 7);
    bell(false);
    star(false);
    CHECK(stain_moves());
}

// A talk asks for a flag that is on.
bool talk_hears(uint32_t talk, uint32_t flag, bool is_on = true) {
    uint32_t env[8] = {}, stack[32] = {};
    env[4] = talk;
    stack[0x58 / 4] = flag;
    Regs r{};
    r.rdi = reinterpret_cast<uintptr_t>(env);
    r.rsp = reinterpret_cast<uintptr_t>(stack);
    r.rax = 0x1234567890ABCD00 + is_on;
    g_talk(r);
    CHECK(r.rax >> 8 == 0x1234567890ABCD && r.rip == 0);
    return (r.rax & 0xFF) != 0;
}
constexpr uint32_t kForge = 1054532702;
// Another player has settled something with somebody: our own talk with them hears that somebody rests, for a moment.
void settled(bool heard) {
    constexpr uint32_t kSmith = 226006000, kRests = 9000;
    CHECK(!talk_hears(kSmith, kRests, false) && talk_hears(kSmith, kRests));
    guesttalks::g_ends = kSmith;
    CHECK(talk_hears(kSmith, kRests, false) == heard && !talk_hears(kSmith + 1000, kRests, false));
    CHECK(!talk_hears(kSmith, kRests + 1, false) && talk_hears(kSmith, kRests));
    guesttalks::g_ends = 0;
}

void guest() {
    begin(Role::Guest);
    ambushes(true);
    away(true);
    who_fights();
    in_a_persons_world();
    bell(true);
    star(true);
    CHECK(stain_moves());
    CHECK(!talk_hears(1000, kForge) && talk_hears(1000, 108) && talk_hears(3000, kForge));
    settled(true);
    CHECK(direct(kDoor, 0) && !direct(kDoor, 1) && asked(kDoor, 0) && !asked(kDoor, 1));
    CHECK(!direct(kHosts, 0) && direct(kHosts, 1) && !asked(kHosts, 0) && asked(kHosts, 1));
    CHECK(!state(kWaygate, 2) && !state(kWaygate, 3) && state(kWaygate, 4));
    CHECK(state(kDoor, 2) && state(kDoor, 3) && !state(kDoor, 4));  // on no list
    CHECK(state(kWaygate, 5) && state(kWaygate, 0));                // the others are the game's
    rewards::g_old = 1100;  // a boss that was beaten before we came: its reward's script sees another's world, as a phantom's
    CHECK(!direct(1100, 0) && direct(1100, 1) && !asked(1100, 0) && asked(1100, 1) && direct(1200, 0) && asked(1200, 0));
    rewards::g_old = 0;
    rewards::g_no_rune = 1100;
    CHECK(!direct(1100, 0) && direct(1100, 1) && !asked(1100, 0) && asked(1100, 1) && direct(1200, 0) && asked(1200, 0));
    rewards::g_no_rune = 0;
    takehome::g_not_from_us = 1100;  // its button does nothing for us; a run that has begun goes on as in our own world
    CHECK(!asked(1100, 0) && asked(1100, 1) && direct(1100, 0) && !direct(1100, 1) && asked(1200, 0) && direct(1200, 0));
    takehome::g_not_from_us = 0;
    CHECK(asked(1100, 0));
    // The player's own burns and eyes: the host's marks come with the arrival, and that is no change of ours. The script begins as
    // in our own world, or it would not see what we do here.
    for (const uint32_t face : {1800u, 1801u}) {
        CHECK(direct(face, 0) && !direct(face, 1) && !asked(face, 0) && asked(face, 1));
        takehome::g_counts = true;
        CHECK(direct(face, 0) && !direct(face, 1) && asked(face, 0) && !asked(face, 1));
        takehome::g_counts = false;
    }
    CHECK(!direct(921, 0) && direct(921, 1) && !asked(921, 0));  // the needle asks for the host's brand
    follows_another();
    CHECK(direct(1100, 0) && !direct(1100, 1) && asked(1100, 0) && !asked(1100, 1));
    CHECK(!sends_home());
    CHECK(!white(9005801) && !white(31002831) && !white(22002830) && !white(12032840));  // the guests' doors are shut
    CHECK(white(13002846) && white(9005811));
    CHECK(walls(true));  // where nobody has been yet, we walk in as the owner does
    CHECK(late_door());
    // On the way home, and after the session's end, the guest still stands there. Whose world it is, is the game's to say
    // again: a statue takes no key that nobody hears of. All the rest stays until its own flags are in use.
    const auto still_there = [] {
        CHECK(!direct(kStatue, 0) && direct(kStatue, 1) && !asked(kStatue, 0) && asked(kStatue, 1));
        CHECK(!direct(kHosts, 0) && !asked(kHosts, 0));
        CHECK(!state(kWaygate, 2) && scene(1) == Did::Played && !white(9005801) && !talk_hears(1000, kForge) && !sends_home());
    };
    CHECK(direct(kStatue, 0) && asked(kStatue, 0));
    rules::state().leaving = true;
    still_there();
    rules::state().leaving = false;
    CHECK(direct(kStatue, 0) && asked(kStatue, 0));
    // The host has ended it: our game knows before our session does, and a lesson would open in that moment.
    CHECK(direct(kLesson, 0) && asked(kLesson, 0));
    g_way_home = true;
    still_there();
    CHECK(!direct(kLesson, 0) && !asked(kLesson, 0));
    g_way_home = false;
    CHECK(direct(kStatue, 0) && asked(kStatue, 0) && asked(kLesson, 0));
    // In a fight begun at a sign the world is that person's, for the host as for us: the scripts there get the game's word.
    g_persons_world = true;
    still_there();
    g_persons_world = false;
    CHECK(direct(kStatue, 0) && asked(kStatue, 0) && asked(kLesson, 0));
    g_part.end();
    ownworld::tick();
    still_there();
    CHECK(stain_moves());
    home();
    g_own_world = false;
    CHECK(!stain_moves());
    CHECK(!direct(kDoor, 0) && white(9005801) && talk_hears(1000, kForge));
    g_own_world = true;
    ambushes(false);
    away(false);
    CHECK(scene(1) == Did::Waited && sends_home());
}

void host() {
    begin(Role::Host);
    ambushes(false);
    away(true);
    who_fights();
    in_a_persons_world();
    bell(true);
    star(true);
    CHECK(stain_moves());
    follows_another();
    CHECK(talk_hears(1000, kForge) && talk_hears(1000, 10009655));
    settled(true);
    CHECK(direct(kDoor, 0) && !direct(kDoor, 1) && direct(kHosts, 0) && asked(kHosts, 0));
    CHECK(!state(kWaygate, 2) && state(kWaygate, 4) && state(kDoor, 2));
    CHECK(!sends_home() && white(9005801) && late_door() && walls(false));
    state_of_stone(1033420800, true);
    home();
}

void invader() {
    CHECK(g_part.invaders);  // it hears of an invader's session
    begin(Role::Invader);
    settled(false);
    ambushes(false);
    away(false);
    bell(true);
    CHECK(!stain_moves());  // its lost runes stay as the game has them
    CHECK(!direct(kDoor, 0) && direct(kDoor, 1) && !asked(kDoor, 0) && state(kWaygate, 2) && !state(kWaygate, 4));
    CHECK(scene(1) == Did::Played);  // it waits for no packet: nobody sends one
    CHECK(white(9005801) && !late_door() && walls(false));
    state_of_stone(1033420800, false);
    home();
}

void scenes() {
    begin(Role::Guest);
    CHECK(scene(1) == Did::Played && g_play_args == 0x55);
    CHECK(scene(1, 0) == Did::Played && g_play_args == 0x66 * 1000 + 0x77);
    // A boss's second part: for the one who has come in by its door.
    CHECK(scene(10002811) == Did::Skipped);
    g_region = 10002800;
    ownworld::tick();
    g_region = 0;  // in the middle of the hall
    ownworld::tick();
    CHECK(scene(10002811) == Did::Played && scene(14002811) == Did::Skipped);
    load();  // the scene may end in a load to another part of the fight
    CHECK(scene(10002811) == Did::Played);
    g_now += 1000;
    load();  // the player's death: outside again
    CHECK(scene(10002811) == Did::Skipped);
    g_region = 20002801;  // two rows, and before the tick has seen it
    CHECK(scene(20002810) == Did::Played);
    g_region = 0;
    g_now += 1000;
    load();
    CHECK(scene(20002810) == Did::Skipped);
    g_region = 1052532801;  // the Fire Giant's: by the second of his two walls
    ownworld::tick();
    g_region = 0;
    CHECK(scene(1052522811) == Did::Played && warp(1052522811, 1052522810));
    g_now += 1000;
    load();
    CHECK(scene(1052522811) == Did::Skipped && !warp(1052522811, 1052522810));
    // Set down on his ground, or beside a friend who fights: as if by the door, and until the next load.
    for (const uint32_t b : {1052522811u, 10002811u, 19002812u}) {
        CHECK(scene(b) == Did::Skipped);
        ownworld::set_down_in(b == 1052522811 ? 1052532800 : b == 10002811 ? 10002800 : 19002130);
        CHECK(scene(b) == Did::Played && warp(b, b));
        g_now += 1000;
        load();
        CHECK(scene(b) == Did::Skipped);
    }
    // Rykard and the Elden Beast: by the regions where players stand, not by those of their doors' scripts.
    for (const auto& b : {std::pair<uint32_t, uint32_t>{16002811, 16002801}, {19002812, 19002130}}) {
        g_region = b.second;
        ownworld::tick();
        g_region = 0;
        CHECK(scene(b.first) == Did::Played && warp(b.first, b.first + 1));
        g_now += 1000;
        load();
        CHECK(scene(b.first) == Did::Skipped);
    }
    // A boss begins for the whole map, by packet 31: only who is behind the door sees it and is put in their place.
    const uint32_t begins[][2] = {{10002810, 10002800}, {11002810, 11002800}, {11052810, 11052801}, {12052810, 12052801},
                                  {13002811, 13002800}, {14002810, 14002801}, {15002810, 15002800}, {20012810, 20012800},
                                  {21012810, 21012800}};
    for (const auto& b : begins) {
        g_region = 0;
        CHECK(scene(b[0]) == Did::Skipped && !warp(b[0], b[0] + 1) && touches(b[0]) == 0);
        g_region = b[1];
        CHECK(scene(b[0]) == Did::Played && warp(b[0], b[0] + 1) && touches(b[0]) == 7);
        g_region = 0;
    }
    g_near = 12050800;  // hit from afar
    g_metres = 40;
    CHECK(scene(12052810) == Did::Played);
    g_near = 21011800;  // Messmer's begins with the door: for who opens it and who stands beside them, still outside
    g_metres = 3;
    g_now += 1000;
    load();
    team::g_rooms.clear();
    CHECK(scene(21012811) == Did::Skipped && team::g_rooms.empty());
    CHECK(scene(21012810) == Did::Played && warp(21012810, 21012811) && touches(21012810) == 7);
    // It puts them down past the region of the door: they are in his fight all the same, and his second part is theirs too.
    CHECK(team::g_rooms == std::set<uint32_t>{21012800} && scene(21012811) == Did::Played);
    g_now += 1000;
    load();
    team::g_rooms.clear();
    g_metres = 12;
    CHECK(scene(21012810) == Did::Skipped && !warp(21012810, 21012811) && touches(21012810) == 0);
    CHECK(scene(21012811) == Did::Skipped && team::g_rooms.empty());
    g_near = 12032859;  // Fia's dream: whoever is far off in the Depths stays there
    g_metres = 199;
    CHECK(warp(12032859, 12032859) && warp(12032850, 12032858));
    g_metres = 201;
    CHECK(!warp(12032859, 12032859) && !warp(12032850, 12032858));
    g_near = 0;
    // Only for who stands there now.
    CHECK(scene(1051362220) == Did::Skipped);
    g_region = 1051362220;
    ownworld::tick();
    CHECK(scene(1051362220) == Did::Played);
    g_region = 0;
    CHECK(scene(1051362220) == Did::Skipped);
    // Near.
    g_near = 10000850;
    g_metres = 59;
    CHECK(scene(10002860) == Did::Played);
    g_metres = 61;
    CHECK(scene(10002860) == Did::Skipped);
    // Where the warp leads.
    g_near = 1033422805;
    g_metres = 20;
    CHECK(warp(90005880, 1033422805) && !warp(90005880, 1036502805) && warp(33, 1036502805));
    // Our own deed, once.
    CHECK(!warp(1038503703, 16002701));
    ownworld::changed_here(1038519205, true);
    CHECK(warp(1038503703, 16002701) && !warp(1038503703, 16002701) && warp(1038513703, 16002701));
    ownworld::changed_here(1038519205, true);
    ownworld::changed_here(1038519205, false);
    CHECK(!warp(1038503703, 16002701));
    // What they do to the player besides. The chest holds whoever is at it, and nobody else.
    g_near = 31001700;
    g_metres = 2;
    CHECK(touches(31003707) == 7 && warp(31003707, 1045372710));
    g_metres = 4;
    CHECK(touches(31003707) == 0 && !warp(31003707, 1045372710) && touches(1042322510) == 7);
    CHECK(touches(31003707, 31001700) == 4);  // a thing moves everywhere
    // A deed: before its scene, and after it, for the one who did it.
    CHECK(touches(16009000, 20000) == 0 && scene(16009000) == Did::Skipped && touches(16009000, 20000) == 0);
    ownworld::changed_here(16009213, true);
    CHECK(touches(16009000, 20000) == 7 && scene(16009000) == Did::Played);
    ownworld::changed_here(16009213, false);  // by the script itself
    CHECK(touches(16009000, 20000) == 7);
    CHECK(scene(16009000) == Did::Skipped && touches(16009000, 20000) == 0);  // then somebody else's
    home();
    // The host has come in before the first friend is there.
    g_region = 15002800;
    ownworld::tick();
    g_region = 0;
    session::g_peers.assign(1, {});  // on the way in
    ownworld::tick();
    begin(Role::Host);
    CHECK(scene(15002811) == Did::Played && scene(10002811) == Did::Skipped);
    session::g_peers.clear();
    home();
    g_now += 1000;
    load();
}

// Nobody else of the co-op is in our world: every scene and warp is ours, wherever we stand, as in the game by itself.
void nobody_else() {
    constexpr uint32_t kAll[] = {16002811, 19002812, 1052522811, 10002810, 21012810, 12032859, 1051362220, 10002860, 16009000};
    const auto all = [&](bool ours) {
        for (const uint32_t e : kAll) {
            CHECK((scene(e) == Did::Played) == ours && warp(e, e) == ours && touches(e) == (ours ? 7 : 0));
        }
        CHECK(rises(14002800, 14003900) == ours && scene(1) == Did::Played && warp(33, 5));
    };
    const auto forget = [] {  // whoever was shown a scene is in that fight until a load
        g_now += 1000;
        load();
    };
    g_region = g_near = 0;
    begin(Role::Host);
    session::g_peers.clear();
    g_now += 1000;
    ownworld::tick();
    all(true);
    load();
    all(true);
    CHECK(warp(1038503703, 16002701) && warp(90005880, 1036502805));
    for (const bool by_health : {true, false}) {  // not for the fallen, all the same
        if (by_health) health(0); else g_watches = true;
        CHECK(scene(16002811) == Did::Skipped && !warp(16002811, 16002811) && touches(16002811) == 0);
        health(100);
        g_watches = false;
    }
    session::g_peers.assign(1, {});
    session::g_peers[0].invader = true;  // invaders set no scene off
    ownworld::tick();
    all(true);
    session::g_peers.push_back({});  // a friend, from the moment they are on the way in
    forget();
    all(false);
    session::g_peers[1].arrived = true;
    g_now += 1000;
    ownworld::tick();
    all(false);
    session::g_peers.clear();  // they have left; what they had begun ends without us
    ownworld::tick();
    all(false);
    g_now += 29;
    ownworld::tick();
    all(false);
    g_now += 1;
    ownworld::tick();
    all(true);
    home();
    forget();
    // A guest is never alone, and an invader's game shows none.
    for (const Role role : {Role::Guest, Role::Invader}) {
        session::g_peers.assign(role == Role::Invader ? 1 : 0, {});  // the host
        begin(role);
        g_now += 1000;
        ownworld::tick();
        CHECK(role == Role::Invader || (scene(16002811) == Did::Skipped && !warp(16002811, 16002811)));
        home();
    }
    session::g_peers.clear();
    begin(Role::Host);  // home from another's world a moment ago
    CHECK(scene(16002811) == Did::Skipped);
    g_now += 30;
    ownworld::tick();
    CHECK(scene(16002811) == Did::Played);
    home();
    g_now += 1000;
    load();
}

void fallen() {
    for (const Role role : {Role::Host, Role::Guest}) {
        session::g_peers.assign(1, {});
        ownworld::tick();
        begin(role);
        // Elsewhere in the same map: no scene, no way back, and the place to rise stays.
        CHECK(scene(14002811) == Did::Skipped && !warp(14002800, 14003900) && !rises(14002800, 14003900));
        CHECK(!rises(11002800, 11002020) && rises(1045370720, 1045372710));  // on no list: its own deed
        g_region = 14002800;
        ownworld::tick();
        CHECK(scene(14002811) == Did::Played && warp(14002800, 14003900) && rises(14002800, 14003900));
        for (const bool by_health : {true, false}) {
            if (by_health) health(0); else g_watches = true;
            CHECK(scene(14002811) == Did::Skipped && !warp(14002800, 14003900));
            CHECK(rises(14002800, 14003900));                    // where the others are then
            CHECK(warp(33, 5) && scene(1) == Did::Played);       // on no list: the game's
            CHECK(touches(14002800) == 0 && touches(33) == 7);
            health(100);
            g_watches = false;
        }
        CHECK(warp(14002800, 14003900));
        g_now += 1000;
        // Fallen, and then the load that ends it: what was not shown to it carries nothing over.
        ownworld::tick();
        health(0);
        CHECK(!warp(14002800, 14003900));
        g_region = 0;
        load();
        health(100);
        CHECK(scene(14002811) == Did::Skipped);
        session::g_peers.clear();
        home();
        g_now += 1000;
        load();
    }
}
}  // namespace

int main() {
    const auto put = [](addr::Site* s, uintptr_t rva, const char* name) {
        *s = addr::Site{rva, reinterpret_cast<const uint8_t*>(name), 5, false, name};
    };
#define PUT(site, thing) put(&addr::site, reinterpret_cast<uintptr_t>(thing), #site)
    PUT(kWorldTestDirect, &game_world_direct);
    PUT(kWorldTestIf, &game_world_if);
    PUT(kMultiplayState, &game_multiplay);
    PUT(kEventScenes, &game_scenes);
    PUT(kTalkIsFlag, &talk_hears);  // any address: a stand-in
    PUT(kPlayScene, &game_play);
    PUT(kEventArgs, &game_args);
    PUT(kWarpPlayer, &game_warp);
    PUT(kNextPlaceName, &game_name);
    PUT(kLuaEvent, &game_lua);
    PUT(kChrTypeTest, &game_chr_type);
    PUT(kRespawnPoint, &game_respawn);
    PUT(kRespawnPointCall, &g_rise_site);
    PUT(kFade, &game_fade);
    PUT(kFadeCall, &g_fade_site);
    PUT(kDialog, &game_dialog);
    PUT(kDialogCall, &g_dialog_site);
    PUT(kAnimation, &game_animation);
    PUT(kAnimationCall, &g_animation_site);
    PUT(kRandomSecondsCall, &g_seconds_site);
    PUT(kRandomFramesCall, &g_frames_site);
    PUT(kRandomRealFramesCall, &g_real_frames_site);
    PUT(kPartyAway, &game_away);
    PUT(kRegionSideTest, &game_side);
    PUT(kDistanceTest, &game_distance);
    PUT(kFindRegion, &game_find_region);
    PUT(kEntityPosition, &game_place_of);
    PUT(kBlockToWorld, &game_block_to_world);
    PUT(kCSEventRegionMan, &g_region_man_ptr);
    PUT(kWorldChrMan, &g_world_chr_ptr);
    point(&g_world_chr_ptr, g_world_chr.data());
    point(g_world_chr.data() + 0x1E508, g_chr.data());
    point(g_chr.data() + 0x190, g_modules);
    point(g_modules, g_data.data());
    health(100);
    PUT(kCountInRegion, &game_count_in);
    PUT(kCountNear, &game_count_near);
    PUT(kCSEmkSystem, &g_emk_ptr);
    PUT(kWarpPlayerCall, &g_warp_site);
    PUT(kWarpPlayerName, &g_name_site);
    PUT(kSendHomeCall, &g_home_site);
    PUT(kFloorWarp, &game_floor_warp);
    PUT(kFloorWarpCall, &g_floor_site);
    PUT(kIsOwnWorld, &game_own_world);
    PUT(kMoveStainAsksWorld, &g_stain_site);
    PUT(kInCombat, &game_in_combat);
    PUT(kCSSound, &g_sound_ptr);
    for (const char* name : {"kWorldTestDirect", "kWorldTestIf", "kMultiplayState", "kEventScenes", "kWarpPlayerCall",
                             "kWarpPlayerName", "kSendHomeCall", "kChrTypeTest", "kRespawnPointCall", "kFadeCall", "kDialogCall",
                             "kAnimationCall", "kTalkIsFlag", "kRandomSecondsCall", "kRandomFramesCall",
                             "kRandomRealFramesCall", "kRegionSideTest", "kDistanceTest", "kFloorWarpCall",
                             "kMoveStainAsksWorld"}) {
        g_no_hook = name;
        CHECK(!ownworld::install() && g_error.find(std::string("HOOK NOT IN: ") + name) != std::string::npos);
        g_hooks.clear();
    }
    g_no_hook = "";
    CHECK(ownworld::install() && g_hooks.size() == 19);
    ownworld::set_absent([] { return g_watches; });
    ownworld::set_fallen([](uint64_t id) { return id == g_down; });
    lists();
    alone();
    guest();
    host();
    invader();
    scenes();
    fallen();
    nobody_else();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "ownworld: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
