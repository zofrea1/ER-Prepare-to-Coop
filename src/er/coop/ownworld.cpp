// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "ownworld.h"

#include "../addr.h"
#include "eventlists.h"
#include "flagstore.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "guesttalks.h"
#include "hook.h"
#include "log.h"
#include "rewards.h"
#include "rings.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "takehome.h"
#include "team.h"
#include "talkrules.h"
#include "waits.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace coop::ownworld {
namespace {

using coop::session::Role;
using eventlists::Scene;
using eventlists::Where;

// A running event (the objects of CSEmkSystem) and its instruction; a condition of one.
constexpr uintptr_t kEmkRunning = 0x120;                           // CSEmkSystem: the event that runs now
constexpr uintptr_t kEventOwnSize = 0xB0, kEventOwn = 0xB8;         // the event's own parameters, as its maker gave them
constexpr uintptr_t kEventId = 0x30, kEventData = 0xC8, kEventInstruction = 0xD0, kEventArgsReady = 0xD8;
constexpr uintptr_t kInstructionNumber = 0x4, kInstructionArgs = 0x10;
constexpr uintptr_t kConditionAnswer = 0x18, kConditionType = 0x28;  // bit 0; u8
constexpr uintptr_t kConditionInside = 0x29, kConditionFirst = 0x2C;  // of "in that region", "that near"; kConditionType there: how
constexpr size_t kRegionContains = 2;                                // a region's virtual function: (this, place) -> bool
constexpr uintptr_t kConditionWho = 0x28, kConditionKind = 0x2C;     // of the question for a character's kind: entity; u8
constexpr uint8_t kAlive = 0;                                      // EMEVD's TargetType: the owner of the world
constexpr uint8_t kWhitePhantom = 1, kBluePhantom = 17;
constexpr uint8_t kOwnWorldType = 0;                               // EMEVD's WorldType: 0 own, 1 another's
constexpr uint8_t kMultiplayer = 2, kPending = 3, kSingle = 4;     // EMEVD's MultiplayerState
constexpr uint32_t kPlayer = 10000, kAllPlayers = 20000;           // the entity that is our own player in every game
constexpr uintptr_t kOwnPlayer = 0x1E508, kChrModules = 0x190, kHealth = 0x138;  // [[[WorldChrMan+]+]+0]+
constexpr double kCarry = 240.0;  // seconds: a scene and the load it may end in
constexpr double kAlone = 30.0;   // seconds without another co-op player: what one of them began before they left has ended

using WorldDirectFn = bool(__fastcall*)(uintptr_t event, uint8_t type);
using ConditionFn = void(__fastcall*)(uintptr_t condition, const void* time, uintptr_t event);
using ScenesFn = uint8_t(__fastcall*)(uintptr_t, float time, uintptr_t event);
WorldDirectFn g_world_direct = nullptr;
ConditionFn g_world_if = nullptr, g_multiplay = nullptr, g_chr_type = nullptr, g_region_side = nullptr, g_distance = nullptr;
ScenesFn g_scenes = nullptr;

std::atomic<Role> g_role{Role::None};
// A co-op guest, from the host's welcome until its own flags are in use again: after the session's end it may stand in
// the host's world for some seconds more.
std::atomic<bool> g_guest{false};
bool in_session() { return g_role != Role::None || g_guest; }
bool co_op() { return g_guest || g_role == Role::Host || g_role == Role::Guest; }  // no invader
// A guest on its way home, or whose session is over: what a script changes in the host's world now reaches nobody. Whose
// world it is, is the game's to say again, as for its own phantoms: the scripts that wait for the owner take nothing more
// from the player (the imp statue its key: 90005620), and the lesson "Summoning Other Players" (1720) waits for home. It
// opens as soon as nobody else is there, and a lesson stops the world of a player who is alone, with the five seconds
// after which the game goes home. So the game's own word that the host is gone counts too: ours may come a moment later.
// And in the world of one of the story's people the scripts get the game's own answers.
bool leaving() {
    return g_role == Role::None || coop::rules::state().leaving || game::way_home_begun() || game::persons_world();
}

// What eventlists' rows need to know, one place for each row.
constexpr size_t kMaxRows = 64;
std::atomic<bool> g_marks[kMaxRows];  // Boss: our player has stood there. Deed: our game set the flag
std::atomic<double> g_carry_until{0};
std::atomic<double> g_company{-kAlone};  // when another co-op player was last in our session, on the way in included
uint32_t g_deed_event = 0;  // main thread: our deed set this one off, and its scene or warp has been shown
double g_deed_until = 0;
bool (*g_absent)() = nullptr;

// A talk script asks whether a flag is on: rdi its environment, [rsp+58h] the flag, al the answer.
void on_talk_flag(coop::Regs& r) {
    uint32_t talk = 0, flag = 0;
    if (!co_op() || !coop::read32(r.rdi + 0x10, &talk) || !coop::read32(r.rsp + 0x58, &flag)) return;
    const uintptr_t rest = r.rax & ~static_cast<uintptr_t>(0xFF);
    if (g_guest && eventlists::hidden_from_guests(talk, flag)) {
        r.rax = rest;
    } else if (flag == talkrules::kSomebodyRests && guesttalks::ends(talk)) {
        r.rax = rest | 1;  // another player has settled something with the same person: this talk ends, and its menu shuts
    }
}

#if FPSU_DIAGNOSTICS
std::mutex g_seen_lock;
std::set<std::pair<int, uint32_t>> g_seen;  // {what, event}: one log line each
std::atomic<int> g_own_answers{0}, g_alone_answers{0};
void note(int what, uint32_t event) {
    static const char* const kText[] = {"still sees another's world", "is told that no other player is there",
                                        "is the guests' door: only the owner's works for us",
                                        "pays for what was done before we came, or restores a rune we have not: it sees another's world",
                                        "waits for the owner of the world: our player counts as one",
                                        "would be over with our player away: it waits for the last one of us",
                                        "would take us away from a fight: it waits until that is over",
                                        "lets nobody into the ring any more: its boss is dead",
                                        "takes nothing from us: at home its person stands elsewhere",
                                        "has the owner's wall for us: until somebody has been in there, none"};
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    if (g_seen.size() < 500 && g_seen.insert({what, event}).second) LOG_INFO("[world] Event %u %s", event, kText[what]);
}
#else
void note(int, uint32_t) {}
#endif

uint32_t event_id(uintptr_t event) {
    uint32_t id = 0;
    return event && coop::read32(event + kEventId, &id) ? id : 0;
}
// The first of the event's own parameters. Returns its size, 0: it has none.
size_t first_parameter(uintptr_t event, uint8_t (&args)[4]) {
    uint32_t size = 0;
    uintptr_t at = 0;
    if (!coop::read32(event + kEventOwnSize, &size) || !coop::read_ptr(event + kEventOwn, &at) || !at ||
        !coop::read(at, args, sizeof(args))) {
        return 0;
    }
    return std::min<size_t>(size, sizeof(args));
}
// A wall of mist whose boss (its first parameter) still lives.
bool boss_lives(uintptr_t event) {
    uint8_t args[4] = {};
    uint32_t boss = 0;
    if (first_parameter(event, args) != sizeof(args)) return false;
    std::memcpy(&boss, args, sizeof(boss));
    bool beaten = false;
    return boss && flagstore::get(boss, &beaten) && !beaten;
}
// The stone, or the gaol's door, of a ring whose boss is dead.
bool ring_is_over(uintptr_t event, uint32_t id) {
    uint8_t args[4] = {};
    const size_t size = first_parameter(event, args);
    const uint32_t boss = rings::boss_behind(id, args, size);
    bool dead = false;
    return boss && flagstore::get(boss, &dead) && dead;
}
uint32_t running_event() {
    uintptr_t emk = 0, event = 0;
    if (!coop::read_ptr(coop::va(addr::kCSEmkSystem), &emk) || !emk || !coop::read_ptr(emk + kEmkRunning, &event)) return 0;
    return event_id(event);
}

int count_in(uint32_t region) {
    using Fn = int(__fastcall*)(const uint32_t*, const uint32_t*);
    return coop::at<std::remove_pointer_t<Fn>>(addr::kCountInRegion)(&kPlayer, &region);
}
int count_near(uint32_t entity, float metres) {
    using Fn = int(__fastcall*)(const uint32_t*, const uint32_t*, float);
    return coop::at<std::remove_pointer_t<Fn>>(addr::kCountNear)(&kPlayer, &entity, metres);
}

bool absent() {
    if (g_absent && g_absent()) return true;
    uintptr_t p = 0;
    int32_t health = 1;
    return coop::read_ptr(coop::va(addr::kWorldChrMan), &p) && p && coop::read_ptr(p + kOwnPlayer, &p) && p &&
           coop::read_ptr(p + kChrModules, &p) && p && coop::read_ptr(p, &p) && p &&
           coop::read(p + kHealth, &health) && health <= 0;
}

// The question that shuts the map in a fight. The game asks it with the music's manager there; without it: no fight.
bool in_combat() {
    uintptr_t sound = 0;
    return coop::read_ptr(coop::va(addr::kCSSound), &sound) && sound &&
           coop::at<bool __fastcall(uintptr_t)>(addr::kInCombat)(sound);
}

// ---------------------------------------------------------------- whose scene or warp it is
// In our own world with nobody else of the co-op there: whatever sets a scene off is ours, as in the game by itself. So one
// that begins without our having stood where its row says (put down in the middle of a hall) never leaves a fight without
// its second part. An invader's game shows no scene, and they set none off.
bool alone() { return g_role == Role::Host && game::now() - g_company >= kAlone; }
// `goal`: where a warp leads, 0 for a scene. `look`: only asks, and our own deed is not used up.
bool is_ours(uint32_t event, uint32_t goal, bool look = false) {
    size_t n = 0;
    const Scene* rows = eventlists::scenes(&n);
    bool listed = false;
    for (size_t i = 0; i < n; ++i) {
        const Scene& r = rows[i];
        if (r.event != event) continue;
        listed = true;
        bool yes = false;
        switch (r.where) {
            case Where::Boss: yes = g_marks[i] || count_in(r.id) > 0; break;
            case Where::In: yes = count_in(r.id) > 0; break;
            case Where::Near: yes = count_near(r.id, r.metres) > 0; break;
            case Where::Goal: yes = goal == 0 || count_near(goal, r.metres) > 0; break;
            case Where::Deed:
                yes = look ? g_marks[i] || (g_deed_event == event && game::now() < g_deed_until) : g_marks[i].exchange(false);
                if (!look) {
                    g_deed_event = yes ? event : 0;
                    g_deed_until = game::now() + kCarry;
                }
                break;
        }
        if (yes) return true;
    }
    return !listed || alone();
}
// Those of the list are of a fight, or carry off. Not while our player has fallen.
bool is_shown(uint32_t event, uint32_t goal) {
    if (!is_ours(event, goal)) return false;
    size_t n = 0;
    const Scene* const rows = eventlists::scenes(&n);
    const Scene* const row = std::find_if(rows, rows + n, [&](const Scene& r) { return r.event == event; });
    if (row == rows + n) return true;
    if (absent()) return false;
    if (row->where == Where::Boss) g_carry_until = game::now() + kCarry;  // it may end in a load, to the fight's next part
    return true;
}
// Whoever is shown a boss's scene is in his fight, wherever it puts them down, and what comes later in it is theirs too.
void in_the_fight(uint32_t event) {
    size_t n = 0;
    const Scene* const rows = eventlists::scenes(&n);
    for (size_t i = 0; i < n; ++i) {
        if (rows[i].event != event || rows[i].where != Where::Boss) continue;
        team::in_room(rows[i].id);
        for (size_t k = 0; k < n; ++k) {
            if (rows[k].where == Where::Boss && rows[k].id == rows[i].id) g_marks[k] = true;
        }
    }
}
// What such an event does to our player besides: holds it still, moves it, shows a box.
bool is_touched(uint32_t event) {
    size_t n = 0;
    const Scene* const rows = eventlists::scenes(&n);
    if (std::none_of(rows, rows + n, [&](const Scene& r) { return r.event == event; })) return true;
    return is_ours(event, 0, true) && !absent();
}

// ---------------------------------------------------------------- the hooks
bool __fastcall hk_world_direct(uintptr_t event, uint8_t type) {
    const bool game = g_world_direct(event, type);
    const uint32_t id = event_id(event);
    // It asks when the map loads, perhaps long before the session. Without one it waits, for a white phantom.
    if (eventlists::late_door(id)) return type != kOwnWorldType;
    if (waits::as_phantom(event)) return type != kOwnWorldType;
    if (!g_guest || leaving()) return game;
    if (eventlists::keeps_world_answer(id)) {
        note(0, id);
        return game;
    }
    if (rewards::old(event) || rewards::no_rune(event)) {
        note(3, id);
        return game;
    }
#if FPSU_DIAGNOSTICS
    ++g_own_answers;
#endif
    return type == kOwnWorldType;
}

void answer(uintptr_t condition, bool yes) {
    uint8_t& b = *reinterpret_cast<uint8_t*>(condition + kConditionAnswer);
    b = static_cast<uint8_t>((b & ~1) | (yes ? 1 : 0));
}
uint8_t type_of(uintptr_t condition) { return *reinterpret_cast<const uint8_t*>(condition + kConditionType); }

void __fastcall hk_world_if(uintptr_t condition, const void* time, uintptr_t event) {
    g_world_if(condition, time, event);
    if (waits::as_phantom(event)) return answer(condition, type_of(condition) != kOwnWorldType);
    const uint32_t id = event_id(event);
    if (!g_guest) {
        if (eventlists::after_the_fight(id) && co_op() && in_combat()) {
            note(6, id);
            answer(condition, false);
        }
        return;
    }
    if (leaving()) return;
    if (eventlists::keeps_world_answer(id)) {
        note(0, id);
        return;
    }
    if (rewards::old(event) || rewards::no_rune(event)) {
        note(3, id);
        return;
    }
    if (eventlists::paints_the_face(id) && !takehome::on()) return answer(condition, type_of(condition) != kOwnWorldType);
    if (!takehome::may_pay(id)) {  // (the questions behind the button are asked the other way: a run is not cut in two)
        note(8, id);
        return;
    }
#if FPSU_DIAGNOSTICS
    ++g_own_answers;
#endif
    answer(condition, type_of(condition) == kOwnWorldType);
}

void __fastcall hk_multiplay(uintptr_t condition, const void* time, uintptr_t event) {
    g_multiplay(condition, time, event);
    const uint8_t type = type_of(condition);
    if (type < kMultiplayer || type > kSingle || !co_op()) return;
    const uint32_t id = event_id(event);
    if (!eventlists::counts_as_alone(id)) return;
    if (ring_is_over(event, id)) {
        note(7, id);
        return answer(condition, type == kMultiplayer);
    }
    note(1, id);
#if FPSU_DIAGNOSTICS
    ++g_alone_answers;
#endif
    answer(condition, type == kSingle);
}

// "Is our player a white phantom?": what the guests' doors ask before all else.
void __fastcall hk_chr_type(uintptr_t condition, const void* time, uintptr_t event) {
    g_chr_type(condition, time, event);
    if (!co_op()) return;
    const uint32_t id = event_id(event);
    if (eventlists::late_door(id)) answer(condition, true);
    if (!g_guest) return;
    if (eventlists::waits_for_owner(id) && *reinterpret_cast<const uint32_t*>(condition + kConditionWho) == kPlayer) {
        note(4, id);
        return answer(condition, *reinterpret_cast<const uint8_t*>(condition + kConditionKind) == kAlive);
    }
    if (eventlists::owners_wall(id)) {
        const uint8_t kind = *reinterpret_cast<const uint8_t*>(condition + kConditionKind);
        if ((kind != kWhitePhantom && kind != kBluePhantom) || !boss_lives(event)) return;
        note(9, id);
        return answer(condition, false);
    }
    if (!eventlists::guests_door(id)) return;
    note(2, id);
    answer(condition, false);
}

// ---- "Is our player outside that region?", "is it so far away?", for what is over when the last of us has gone.
// Both questions: +28h how it is asked (0: as it is now), +29h 0 outside, 1 inside, +2Ch who. Then the region, or the other
// one and the metres.
struct Spot {
    uint32_t map = 0;
    float pos[3] = {};
    bool fights = false;  // alive, in a fight that a map's start would forget
};
std::mutex g_others_lock;
std::vector<Spot> g_others;  // where the other players of our session stand, alive or dead; not who loads or is on the way
bool g_somewhere = false;    // one of them fights so, and we do not know where
bool (*g_fallen)(uint64_t) = nullptr;

void others_tick() {
    const std::lock_guard<std::mutex> hold(g_others_lock);
    g_others.clear();
    g_somewhere = false;
    if (g_guest) g_company = game::now();
    if (g_role == Role::None && !g_guest) return;
    const bool elsewhere = game::persons_world();
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (!p.invader) g_company = game::now();
        if (!p.arrived || p.invader || p.loading || p.elsewhere != elsewhere) continue;
        // (an invader's game hears nothing of the team, but the session says who is down)
        const bool fights = p.fights && !(g_role == Role::Invader ? p.down : g_fallen && g_fallen(p.id));
        if (p.map != -1) {
            g_others.push_back({static_cast<uint32_t>(p.map), {p.pos[0], p.pos[1], p.pos[2]}, fights});
        } else if (fights) {
            g_somewhere = true;
        }
    }
}
// One of them is where `inside` says yes, in our game's own measure. A dungeon that is not loaded here has no place in it.
template <typename Fn>
bool another_is(Fn&& inside) {
    const std::lock_guard<std::mutex> hold(g_others_lock);
    return std::any_of(g_others.begin(), g_others.end(), [&](const Spot& s) {
        alignas(16) float to[4] = {}, in[4] = {s.pos[0], s.pos[1], s.pos[2], 1};
        if (!coop::at<bool __fastcall(float*, const float*, const uint32_t*)>(addr::kBlockToWorld)(to, in, &s.map)) return false;
        to[3] = 1;
        return inside(to);
    });
}
bool asks_all(uintptr_t condition, uintptr_t event) {
    const uint8_t* const c = reinterpret_cast<const uint8_t*>(condition);
    if (!co_op() || !(c[kConditionAnswer] & 1) || c[kConditionType] != 0 || c[kConditionInside] != 0) return false;
    return eventlists::until_nobody(event_id(event));
}

void __fastcall hk_region_side(uintptr_t condition, const void* time, uintptr_t event) {
    g_region_side(condition, time, event);
    if (!asks_all(condition, event)) return;
    const uint32_t* const c = reinterpret_cast<const uint32_t*>(condition + kConditionFirst);  // who, the region
    uintptr_t man = 0;
    if (c[0] != kPlayer || !coop::read_ptr(coop::va(addr::kCSEventRegionMan), &man) || !man) return;
    const uintptr_t region = coop::at<uintptr_t __fastcall(uintptr_t, uint32_t)>(addr::kFindRegion)(man, c[1]);
    if (!region) return;
    using ContainsFn = bool(__fastcall*)(uintptr_t, const float*);
    const auto contains = (*reinterpret_cast<ContainsFn* const*>(region))[kRegionContains];
    if (!another_is([&](const float* p) { return contains(region, p); })) return;
    note(5, event_id(event));
    answer(condition, false);
}
void __fastcall hk_distance(uintptr_t condition, const void* time, uintptr_t event) {
    g_distance(condition, time, event);
    if (!asks_all(condition, event)) return;
    const uint32_t* const c = reinterpret_cast<const uint32_t*>(condition + kConditionFirst);  // who, from whom, metres
    const uint32_t* const from = c[0] == kPlayer ? c + 1 : c;
    if (c[0] != kPlayer && c[1] != kPlayer) return;
    const float metres = *reinterpret_cast<const float*>(c + 2);
    alignas(16) float at[4] = {};
    if (!coop::at<bool __fastcall(float*, const uint32_t*)>(addr::kEntityPosition)(at, from)) return;
    if (!another_is([&](const float* p) {
            const float x = p[0] - at[0], y = p[1] - at[1], z = p[2] - at[2];
            return x * x + y * y + z * z <= metres * metres;
        })) {
        return;
    }
    note(5, event_id(event));
    answer(condition, false);
}

// A main wait for a random time. A game away from home never passes one by itself: it waits for packet 31 from the owner's
// game, which rolls the time. Ours may be the only one that has the place loaded, so it rolls too, and the first one lets the
// others past.
bool __fastcall hk_random_away(uintptr_t party) {
    using Fn = bool(__fastcall*)(uintptr_t);
    return !g_guest && coop::at<std::remove_pointer_t<Fn>>(addr::kPartyAway)(party);
}

// The game's third way of the three (573960), the one for a player who is alone: shows it here, and tells and awaits
// nobody. 1: the script goes on.
uint8_t __fastcall hk_scenes(uintptr_t a, float time, uintptr_t event) {
    if (!in_session()) return g_scenes(a, time, event);
    const uint32_t id = event_id(event);
    const uintptr_t instruction = *reinterpret_cast<const uintptr_t*>(event + kEventInstruction);
    const uint32_t number = *reinterpret_cast<const uint32_t*>(instruction + kInstructionNumber);
    if (!is_shown(id, 0)) {
        LOG_INFO("[world] Event %u: its scene (2002[%02u]) is for the players who are there, on their feet; not shown here",
                 id, number);
        return 1;
    }
    uintptr_t args = *reinterpret_cast<const uintptr_t*>(event + kEventArgsReady);
    if (!args) {
        using ArgsFn = uintptr_t(__fastcall*)(uintptr_t, uintptr_t);
        args = coop::at<std::remove_pointer_t<ArgsFn>>(addr::kEventArgs)(
            *reinterpret_cast<const uintptr_t*>(event + kEventData),
            *reinterpret_cast<const uintptr_t*>(instruction + kInstructionArgs));
    }
    LOG_INFO("[world] Event %u shows a scene (2002[%02u])", id, number);
    in_the_fight(id);
    using PlayFn = uint8_t(__fastcall*)(uintptr_t, int*, float, uintptr_t, uint32_t, uintptr_t, uint8_t);
    int scene = -1;
    return coop::at<std::remove_pointer_t<PlayFn>>(addr::kPlayScene)(a, &scene, time, event, number, args, 1);
}

thread_local bool t_warp_left_out = false;  // the call after it names the place the load would show

void __fastcall hk_warp(uint8_t area, uint8_t block, uint8_t region, uint8_t index, const uint32_t* place) {
    t_warp_left_out = false;
    if (in_session()) {
        const uint32_t id = running_event(), goal = place ? *place : 0;
        if (!is_shown(id, goal)) {
            t_warp_left_out = true;
            LOG_INFO("[world] Event %u: its warp to %u is for the players who are there, on their feet; we stay", id, goal);
            return;
        }
        LOG_INFO("[world] Event %u carries us to %u (m%02u_%02u_%02u_%02u)", id, goal, area, block, region, index);
    }
    using Fn = void(__fastcall*)(uint8_t, uint8_t, uint8_t, uint8_t, const uint32_t*);
    coop::at<std::remove_pointer_t<Fn>>(addr::kWarpPlayer)(area, block, region, index, place);
}
void __fastcall hk_warp_name(int message) {
    if (std::exchange(t_warp_left_out, false)) return;
    using Fn = void(__fastcall*)(int);
    coop::at<std::remove_pointer_t<Fn>>(addr::kNextPlaceName)(message);
}

// EMEVD's "warp character and copy floor" (2004[74]), the short way within what is loaded. A character of the script's goes
// in any case.
void __fastcall hk_floor_warp(uintptr_t man, uint32_t who, uint8_t kind, uint32_t goal, uint32_t part, uint32_t floor,
                              bool g, bool h) {
    if (who == kPlayer && in_session()) {
        if (const uint32_t id = running_event(); !is_shown(id, goal)) {
            LOG_INFO("[world] Event %u: its warp to %u is for the players who are there, on their feet", id, goal);
            return;
        }
    }
    using Fn = void(__fastcall*)(uintptr_t, uint32_t, uint8_t, uint32_t, uint32_t, uint32_t, bool, bool);
    coop::at<std::remove_pointer_t<Fn>>(addr::kFloorWarp)(man, who, kind, goal, part, floor, g, h);
}

// EMEVD's "move bloodstain" (2003[35]): out of a hall that is shut for good. It does so in our own world alone, but the
// runes that a guest of ours has lost lie in the host's.
bool __fastcall hk_stain_world() { return g_guest || coop::at<bool __fastcall()>(addr::kIsOwnWorld)(); }

// EMEVD's "set player respawn point": our last grace is that place from now on. Also for whoever has fallen there: the
// others go on from it.
void __fastcall hk_respawn_point(const uint32_t* place) {
    if (in_session()) {
        const uint32_t id = running_event();
        if (!is_ours(id, *place)) {
            LOG_INFO("[world] Event %u: to rise at %u is for the players who are there; ours stays as it was", id, *place);
            return;
        }
    }
    using Fn = void(__fastcall*)(const uint32_t*);
    coop::at<std::remove_pointer_t<Fn>>(addr::kRespawnPoint)(place);
}

// The rest of what the listed events do to our player. A fade that lets it go again always comes through.
void __fastcall hk_fade(uintptr_t a, float dark, float seconds, bool hold, float after) {
    if (in_session() && (hold || dark > 0)) {
        if (const uint32_t id = running_event(); !is_touched(id)) {
            LOG_INFO("[world] Event %u would hold our player: that is for the players who are there", id);
            return;
        }
    }
    using Fn = void(__fastcall*)(uintptr_t, float, float, bool, float);
    coop::at<std::remove_pointer_t<Fn>>(addr::kFade)(a, dark, seconds, hold, after);
}
void __fastcall hk_dialog(uintptr_t proxy, uint32_t what, const void* c, int message, int kind, int buttons,
                          const uint32_t* entity, float metres, bool i) {
    if (in_session()) {
        if (const uint32_t id = running_event(); !is_touched(id)) {
            LOG_INFO("[world] Event %u: its box %d is for the players who are there", id, message);
            return;
        }
    }
    using Fn = void(__fastcall*)(uintptr_t, uint32_t, const void*, int, int, int, const uint32_t*, float, bool);
    coop::at<std::remove_pointer_t<Fn>>(addr::kDialog)(proxy, what, c, message, kind, buttons, entity, metres, i);
}
void __fastcall hk_animation(const uint32_t* entity, int animation, bool loop, bool d) {
    if (in_session() && (*entity == kPlayer || *entity == kAllPlayers)) {
        if (const uint32_t id = running_event(); !is_touched(id)) {
            LOG_INFO("[world] Event %u: animation %d is for the players who are there", id, animation);
            return;
        }
    }
    using Fn = void(__fastcall*)(const uint32_t*, int, bool, bool);
    coop::at<std::remove_pointer_t<Fn>>(addr::kAnimation)(entity, animation, loop, d);
}

// EMEVD's "send all phantoms home", before a story warp: in a session of ours the others stay (E40: they follow by the
// same way, by a last grace or by the Death Knell).
void __fastcall hk_send_home(uintptr_t proxy, uint32_t event, uint64_t c, uint64_t d) {
    if (co_op()) {
        LOG_INFO("[world] Event %u would send every other player home: it does not, in a session of ours", running_event());
        return;
    }
    using Fn = void(__fastcall*)(uintptr_t, uint32_t, uint64_t, uint64_t);
    coop::at<std::remove_pointer_t<Fn>>(addr::kLuaEvent)(proxy, event, c, d);
}

// ---------------------------------------------------------------- the session (sessionpart.h)
void part_begin(Role role, uint32_t) {
    g_role = role;
    g_guest = role == Role::Guest;
}
void part_end() { g_role = Role::None; }  // g_guest: tick()

template <typename Fn>
bool put_in(const addr::Site& site, Fn hook, Fn* old) {
    *old = reinterpret_cast<Fn>(addr::detour(site, reinterpret_cast<void*>(hook)));
    if (!*old) LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return *old != nullptr;
}
bool redirect(const addr::Site& site, const addr::Site& target, const void* fn) {
    if (addr::matches(site) && coop::redirect_call(site, target, fn)) return true;
    LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return false;
}
bool put_in(const addr::Site& site, coop::MidFn hook) {
    if (addr::mid_hook(site, hook)) return true;
    LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return false;
}

}  // namespace

bool install() {
    size_t n = 0;
    eventlists::scenes(&n);
    if (n > kMaxRows) return false;
    // Without a session every one of them does what the game does, so one that is in while a later one is not changes
    // nothing: no session begins then.
    const bool ok = put_in<WorldDirectFn>(addr::kWorldTestDirect, &hk_world_direct, &g_world_direct) &&
                    put_in<ConditionFn>(addr::kWorldTestIf, &hk_world_if, &g_world_if) &&
                    put_in<ConditionFn>(addr::kMultiplayState, &hk_multiplay, &g_multiplay) &&
                    put_in<ConditionFn>(addr::kChrTypeTest, &hk_chr_type, &g_chr_type) &&
                    put_in<ConditionFn>(addr::kRegionSideTest, &hk_region_side, &g_region_side) &&
                    put_in<ConditionFn>(addr::kDistanceTest, &hk_distance, &g_distance) &&
                    put_in<ScenesFn>(addr::kEventScenes, &hk_scenes, &g_scenes) &&
                    put_in(addr::kTalkIsFlag, &on_talk_flag) &&
                    redirect(addr::kWarpPlayerCall, addr::kWarpPlayer, reinterpret_cast<const void*>(&hk_warp)) &&
                    redirect(addr::kWarpPlayerName, addr::kNextPlaceName, reinterpret_cast<const void*>(&hk_warp_name)) &&
                    redirect(addr::kRespawnPointCall, addr::kRespawnPoint,
                             reinterpret_cast<const void*>(&hk_respawn_point)) &&
                    redirect(addr::kFadeCall, addr::kFade, reinterpret_cast<const void*>(&hk_fade)) &&
                    redirect(addr::kDialogCall, addr::kDialog, reinterpret_cast<const void*>(&hk_dialog)) &&
                    redirect(addr::kAnimationCall, addr::kAnimation, reinterpret_cast<const void*>(&hk_animation)) &&
                    redirect(addr::kRandomSecondsCall, addr::kPartyAway, reinterpret_cast<const void*>(&hk_random_away)) &&
                    redirect(addr::kRandomFramesCall, addr::kPartyAway, reinterpret_cast<const void*>(&hk_random_away)) &&
                    redirect(addr::kRandomRealFramesCall, addr::kPartyAway, reinterpret_cast<const void*>(&hk_random_away)) &&
                    redirect(addr::kFloorWarpCall, addr::kFloorWarp, reinterpret_cast<const void*>(&hk_floor_warp)) &&
                    redirect(addr::kMoveStainAsksWorld, addr::kIsOwnWorld,
                             reinterpret_cast<const void*>(&hk_stain_world)) &&
                    redirect(addr::kSendHomeCall, addr::kLuaEvent, reinterpret_cast<const void*>(&hk_send_home));
    if (!ok) return false;
    coop::session::Part part;
    part.name = "a guest's scripts";
    part.invaders = true;  // (their scripts wait for nothing that our host does not send)
    part.begin = &part_begin;
    part.end = &part_end;
    coop::session::add_part(part);
    LOG_INFO("[world] The scripts' questions whose world it is, their scenes and their warps: in");
    return true;
}

void set_absent(bool (*fn)()) { g_absent = fn; }
void set_fallen(bool (*fn)(uint64_t)) { g_fallen = fn; }
bool friend_fights_in(uint32_t map) {
    const std::lock_guard<std::mutex> hold(g_others_lock);
    return g_somewhere || std::any_of(g_others.begin(), g_others.end(), [map](const Spot& s) { return s.fights && s.map == map; });
}

bool near_us(uint32_t entity, float metres) { return count_near(entity, metres) > 0; }

bool guest() { return g_guest; }

void carried_on() { g_carry_until = game::now() + kCarry; }

void set_down_in(uint32_t region) {
    size_t n = 0;
    const Scene* const rows = eventlists::scenes(&n);
    for (size_t i = 0; i < n; ++i) {
        if (rows[i].where == Where::Boss && rows[i].id == region) g_marks[i] = true;
    }
}

void changed_here(uint32_t flag, bool on) {
    size_t n = 0;
    const Scene* rows = eventlists::scenes(&n);
    for (size_t i = 0; i < n; ++i) {
        if (rows[i].where == Where::Deed && rows[i].id == flag) g_marks[i] = on;
    }
}

void tick() {
    if (g_guest && g_role == Role::None && flagstore::visiting() == 0) g_guest = false;
    others_tick();
    size_t n = 0;
    const Scene* rows = eventlists::scenes(&n);
    static bool was_loading = true;
    const bool loading = !game::in_game() || game::loading();
    if (loading && !was_loading && game::now() > g_carry_until) {
        for (size_t i = 0; i < n; ++i) {
            if (rows[i].where == Where::Boss) g_marks[i] = false;
        }
    }
    was_loading = loading;
    if (loading) return;
    // Also without a session: the fight may be on when the first friend comes.
    for (size_t i = 0; i < n; ++i) {
        if (rows[i].where != Where::Boss || g_marks[i] || count_in(rows[i].id) <= 0) continue;
        g_marks[i] = true;
#if FPSU_DIAGNOSTICS
        LOG_INFO("[world] We stand in region %u: event %u is for us too, until the next load", rows[i].id, rows[i].event);
#endif
    }
}

#if FPSU_DIAGNOSTICS
void command(const std::vector<std::string>& words) {
    const auto number = [&](size_t i) { return std::strtoul(words[i].c_str(), nullptr, 10); };
    if (words.size() > 1) {
        const uint32_t id = number(1);
        if (!game::in_game() || game::loading()) {
            LOG_INFO("[cmd] ownworld: no world is loaded");
        } else if (words.size() == 2) {
            LOG_INFO("[cmd] ownworld: our player in region %u: %d", id, count_in(id));
        } else {
            LOG_INFO("[cmd] ownworld: our player within %lu m of %u: %d", number(2), id,
                     count_near(id, static_cast<float>(number(2))));
        }
        return;
    }
    static const char* const kRoles[] = {"no session", "host", "guest", "invader"};
    LOG_INFO("[cmd] ownworld: %s; the scripts get %s; answered \"own world\" %d times, \"nobody else is there\" %d times",
             kRoles[static_cast<int>(g_role.load())], g_guest ? "our answers" : "the game's answers", g_own_answers.load(),
             g_alone_answers.load());
    size_t n = 0;
    const Scene* rows = eventlists::scenes(&n);
    for (size_t i = 0; i < n; ++i) {
        if (g_marks[i]) LOG_INFO("[cmd] ownworld: marked: event %u (%u)", rows[i].event, rows[i].id);
    }
}
#else
void command(const std::vector<std::string>&) {}
#endif

}  // namespace coop::ownworld
