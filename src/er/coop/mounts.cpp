// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "mounts.h"

#include "../protocol.h"
#include "behavior.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "goodsrow.h"
#include "ground.h"
#include "horsebody.h"
#include "horseplace.h"
#include "late.h"
#include "log.h"
#include "mountlogic.h"
#include "netrate.h"
#include "peek.h"
#include "../loadspeed.h"
#include "revive.h"
#include "rules.h"
#include "runners.h"
#include "session.h"
#include "sessionpart.h"
#include "team.h"
#include "visible.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>

namespace coop::mounts {
namespace {

namespace proto = coop::protocol;
using coop::session::Role;

constexpr uintptr_t kPlayerData = 0x580;  // PlayerIns+: PlayerGameData*
constexpr uintptr_t kHorseHandle = 0x950;  // PlayerGameData+: u64, that player's horse
constexpr uintptr_t kFlagsAt = 0x10;       // ChrIns+: an object, +0Ah bit 0: switched off
constexpr uintptr_t kGone = 0x20;          // ChrIns+: u8, 1: it fades out, and is then switched off
constexpr uintptr_t kPending = 0x18;       // ChrIns+: an object, +84h: 5 waits to be seated, 6 waits for a rider
constexpr uintptr_t kActive = 0x1C8;       // ChrIns+: bit 4
constexpr uintptr_t kReach = 0x1A8;        // ChrIns+: float[2], a script's distances, squared: in the world nearer than, out of it beyond
constexpr uintptr_t kOrigin = 0x80;        // ChrIns+: float[4], what its place is counted from on the wire (horseplace.h)
constexpr uintptr_t kHeldBack = 0x1CA;     // ChrIns+: bit 0: not shown, it waits to be seated or for its rider
constexpr uintptr_t kMoves = 0x414;        // ChrIns+: how it is moved in this frame: 0 whole, 1 in part, 2 not at all
constexpr int kNotAtAll = 2;
constexpr uintptr_t kSelector = 0x74;      // ChrIns+: u32, the second half of its handle
constexpr uintptr_t kInBlock = 0x6D0;      // PlayerIns+: u32, the map block it stands in
constexpr uintptr_t kWhistled = 0x69C;     // PlayerIns+: bit 5: the whistle's effect is on (661030)

#pragma pack(push, 1)
struct MountMsg {
    proto::Header h;
    uint8_t horse;   // Horse
    uint8_t ridden;
    Origins origins;
};
#pragma pack(pop)
static_assert(sizeof(MountMsg) == 35);

bool g_in = false;
std::atomic<bool> g_session{false};  // a session of ours is up, or we are on the way into one
std::map<uint64_t, Word> g_said;     // by the teammates, about their own
std::map<uint64_t, Follower> g_followers;
std::map<uint64_t, OnNothing> g_on_nothing;
std::map<uint64_t, Astray> g_astray;
int g_astray_lines = 0;
Word g_told;                         // by us, to them
double g_tell_at = 0, g_whistle_at = 0;

std::map<uint64_t, Origins> g_origins;  // by the teammates, of their own horse
std::mutex g_slots_lock;
Origins g_slots[kHorseSlots];           // the same by the horse's slot, for the characters' own threads
OwnHorse g_own;
Halves g_halves;
Curtain g_curtain;

uintptr_t chr_of(uint64_t handle) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man && static_cast<uint32_t>(handle) != 0xFFFFFFFF
               ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &handle)
               : 0;
}
uint64_t horse_handle(uintptr_t player) {
    const uintptr_t data = player ? peek::ptr_at(player + kPlayerData) : 0;
    return data ? peek::value<uint64_t>(data + kHorseHandle, ~0ull) : ~0ull;
}
uintptr_t ride_of(uintptr_t chr) { return peek::ptr_at(peek::ptr_at(chr ? chr + 0x190 : 0) + 0xE8); }
bool dead(uintptr_t horse) {
    return peek::health(horse, 1) <= 0 || coop::revive::marked_dead(horse);
}
bool shown(uintptr_t horse) {
    return (peek::value<uint8_t>(peek::ptr_at(horse + kFlagsAt) + 0x0A, 1) & 1) == 0 && peek::value<uint8_t>(horse + kGone, 1) == 0;
}
bool rides(uintptr_t rider, uintptr_t horse) {
    const uintptr_t ride = ride_of(rider);
    return ride && coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kMountOf)(ride) == horse;
}
bool active(uintptr_t chr) { return (peek::value<uint8_t>(chr + kActive, 0) & 0x10) != 0; }
bool waits_for_saddle(uintptr_t rider) { return peek::value<int>(peek::ptr_at(rider + kPending) + 0x84, 0) == 5; }

Word own_word() {
    Word w;
    const uintptr_t me = coop::game::in_game() && !coop::game::loading() ? peek::player() : 0;
    const uintptr_t horse = me ? chr_of(horse_handle(me)) : 0;
    if (!horse) return w;
    w.horse = dead(horse) ? Horse::Dead : shown(horse) ? Horse::Out : Horse::None;
    w.ridden = w.horse == Horse::Out && rides(me, horse);
    return w;
}
struct Pair {
    uintptr_t rider = 0, horse = 0;
};
Pair pair_of(uint64_t id) {
    Pair p;
    p.rider = coop::game::player_of(id);
    p.horse = p.rider ? chr_of(horse_handle(p.rider)) : 0;
    if (p.horse && horse_handle(p.rider) == horse_handle(peek::player())) p.horse = 0;  // (never: the host deals the slots out)
    return p;
}
Copy copy_of(const Pair& p) {
    Copy c;
    c.here = p.rider && p.horse;
    if (!c.here) return c;
    c.shown = shown(p.horse);
    c.dead = dead(p.horse);
    c.waits = waits_for_saddle(p.rider);
    c.ready = active(p.rider) && active(p.horse);
    c.ridden = c.waits || rides(p.rider, p.horse);
    return c;
}

// As the game does it at a member's arrival (B091A0) and for our own horse at the whistle (661030). A dead one it would wake
// with a flask out of the rider's bag; the teammate has paid that at home, so it is woken here first.
void show(const Pair& p, bool seat) {
    alignas(16) float place[4] = {}, turn[4] = {};
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(p.rider, place);
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrTurn)(p.rider, turn);
    alignas(16) const float angles[4] = {0.0f, turn[1], 0.0f, 0.0f};
    if (dead(p.horse) && !coop::revive::wake(p.horse, place, angles)) return;
    coop::at<void __fastcall(uintptr_t, const float*, const float*, uint8_t, uint8_t)>(addr::kHorseShow)(p.rider, place, angles,
                                                                                                      seat ? 1 : 0, 0);
}
// A rider who waits for a horse that cannot be seen yet is held back, not shown and not moved, and so is a horse that waits
// (4752F0). The game lets them go when they come together; when the waiting itself is called off (3F76A0 with 0, by packet
// 12's kind 4 or by us) it forgets them.
void let_go(const Pair& p) {
    for (const uintptr_t chr : {p.rider, p.horse}) {
        if (!(peek::value<uint8_t>(chr + kHeldBack, 0) & 1) || peek::value<int>(peek::ptr_at(chr + kPending) + 0x84, 1) != 0) continue;
        coop::at<void __fastcall(uintptr_t, uint8_t)>(addr::kHoldBack)(chr, 0);
        LOG_INFO("[coop] Torrent: a %s waited for nothing any more and is shown again", chr == p.rider ? "rider" : "horse");
    }
}
void unseat(const Pair& p) {
    if (waits_for_saddle(p.rider)) {
        coop::at<void __fastcall(uintptr_t, uintptr_t, uint8_t)>(addr::kRidePending)(p.rider, p.horse, 0);
    }
    const uintptr_t ride = ride_of(p.rider);
    if (ride && rides(p.rider, p.horse)) coop::at<void __fastcall(uintptr_t, uint8_t)>(addr::kRideOff)(ride, 0);
}

void reach(const Pair& p, const Word& said, const Copy& c) {
    const float want = reach2(said, c), to[2] = {want, want};
    float is[2] = {};
    if (coop::read(p.horse + kReach, is, sizeof(is)) && (is[0] != want || is[1] != want)) coop::write(p.horse + kReach, to, sizeof(to));
}

// (Whose character is not in our world has no motions, and nobody sees them: they are not asked. H in a cave and G on their
// horse outside: a line every 0.25 s in round 8b.)
std::map<uint64_t, bool> g_no_graph;
void stand_up(uint64_t id, const Pair& p, const Word& said, const Copy& c, double now) {
    const uintptr_t ride = ride_of(p.rider);
    const bool on_foot = active(p.rider) && (!said.ridden || g_followers[id].let_go()) && !c.ridden && ride && coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kMountOf)(ride) == 0;
    if (!g_on_nothing[id].next(on_foot, coop::behavior::motion_now(p.rider) == kSaddlePose, now)) return;
    const bool did = coop::behavior::fire(p.rider, L"W_Idle");
    if (did || !g_no_graph[id]) LOG_INFO("[coop] Torrent: %s sat there without a horse and stands up%s", team::name(id).c_str(), did ? "" : ": NO GRAPH");
    g_no_graph[id] = !did;
}

// Riders who are drawn on foot (mountlogic.h, on_floor), by their slot among the players.
struct OnFoot {
    float floor = kNoFloor;   // the ground under them, for the characters' own threads
    float saddle[3] = {};     // where their game says they are
    double at = -1;           // ... and when it said so
};
OnFoot g_on_foot[kHorseSlots];     // under g_slots_lock
float g_floors[kHorseSlots];       // of this tick
int set_slot(uintptr_t man, uint32_t selector, int behind);
void on_the_ground(uint64_t id, const Pair& p, double now) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const int slot = man ? set_slot(man, peek::value<uint32_t>(p.rider + kSelector, ~0u), 0) : -1;
    if (slot < 0) return;
    OnFoot s;
    {
        const std::lock_guard<std::mutex> lock(g_slots_lock);
        s = g_on_foot[slot];
    }
    alignas(16) float at[4] = {}, hit[4] = {};
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(p.rider, at);
    const float* from = now - s.at < 0.5 ? s.saddle : at;
    // (from 0.3 m above the place to 3.7 m below it: not onto a roof over them)
    const float below[4] = {from[0], from[1] - 1.7f, from[2], 1.0f};
    if (!coop::ground::under(below, hit)) return;
    g_floors[slot] = hit[1];
    if (s.floor == kNoFloor) {
        LOG_INFO("[coop] Torrent: %s is drawn on the ground, %.1f m under the place their game tells", team::name(id).c_str(), from[1] - hit[1]);
    }
    if (on_floor(at[1], hit[1]) == at[1]) return;
    at[1] = hit[1];
    coop::at<void __fastcall(uintptr_t, const float*)>(addr::kChrPut)(p.rider, at);
}
void place_of(uintptr_t chr, float to[4]);
// Is the figure where their game says they are? (Astray)
void look_for_astray(uint64_t id, const Word& said, double now) {
    const Pair p = pair_of(id);
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const int slot = man && p.rider ? set_slot(man, peek::value<uint32_t>(p.rider + kSelector, ~0u), 0) : -1;
    if (slot < 0) return;
    OnFoot s;
    {
        const std::lock_guard<std::mutex> lock(g_slots_lock);
        s = g_on_foot[slot];
    }
    alignas(16) float at[4] = {}, horse_at[4] = {};
    place_of(p.rider, at);
    const uintptr_t ride = ride_of(p.rider);
    const uintptr_t on = ride ? coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kMountOf)(ride) : 0;
    Astray::Look l;
    const int moves = peek::value<int>(p.rider + kMoves, kNotAtAll), every = netrate::every(p.rider);
    l.counts = now - s.at < 0.5 && active(p.rider) && every <= 1 && moves != kNotAtAll && peek::health(p.rider, 0) > 0;
    l.metres = std::hypot(at[0] - s.saddle[0], at[2] - s.saddle[2]);
    l.rides = said.ridden;
    l.bound = on != 0;
    l.to_theirs = on && on == p.horse;
    const Astray::Does does = g_astray[id].next(l, now);
    if (does == Astray::Does::Nothing) return;
    if (g_astray_lines < 40) {
        ++g_astray_lines;
        if (p.horse) place_of(p.horse, horse_at);
        const uintptr_t bound_to = on ? on : p.horse;
        LOG_ERROR("[coop] Torrent: %s stands %.1f m (%.1f m up) from where their game says they are. By their word: horse %d, %s. Here: on %s; "
                 "their horse %s%s%s%s, %.1f m from the told place, moved every %d frames; waits %d, held back %d and %d; health of %08X %d%s",
                 team::name(id).c_str(), l.metres, at[1] - s.saddle[1], static_cast<int>(said.horse), said.ridden ? "in the saddle" : "on foot",
                 !on ? "no horse" : l.to_theirs ? "their horse" : "ANOTHER HORSE", p.horse ? "is known" : "is NOT KNOWN",
                 p.horse && shown(p.horse) ? ", shown" : "", p.horse && active(p.horse) ? ", in the world" : "", p.horse && dead(p.horse) ? ", dead" : "",
                 p.horse ? std::hypot(horse_at[0] - s.saddle[0], horse_at[2] - s.saddle[2]) : -1.0f, p.horse ? netrate::every(p.horse) : 0,
                 peek::value<int>(peek::ptr_at(p.rider + kPending) + 0x84, 0), peek::value<uint8_t>(p.rider + kHeldBack, 0) & 1,
                 p.horse ? peek::value<uint8_t>(p.horse + kHeldBack, 0) & 1 : 0, bound_to ? peek::value<uint32_t>(bound_to + kSelector, 0) : 0,
                 bound_to ? peek::health(bound_to, -1) : -1, does == Astray::Does::TakeOff ? ": they are taken off it" : "");
    }
    if (does == Astray::Does::TakeOff) coop::at<void __fastcall(uintptr_t, uint8_t)>(addr::kRideOff)(ride, 0);
}
void share_floors(bool any) {
    const std::lock_guard<std::mutex> lock(g_slots_lock);
    for (int i = 0; i < kHorseSlots; ++i) g_on_foot[i].floor = any ? g_floors[i] : kNoFloor;
}

void follow(uint64_t id, const Word& said, double now) {
    const Pair p = pair_of(id);
    const Copy c = copy_of(p);
    if (c.here) reach(p, said, c), let_go(p), stand_up(id, p, said, c, now);
    if (c.here && !c.ridden && active(p.rider) && g_followers[id].let_go()) on_the_ground(id, p, now);
    const Step step = g_followers[id].next(said, c, now);
    if (step == Step::None) return;
    g_on_nothing[id].after(step, now);
    static const char* const kDoes[] = {"", "appears", "appears with them in the saddle", "has no rider any more", "leaves",
                                        "is not there yet: its rider is drawn on foot"};
    // (Who rides in a map that is not loaded here is "not there yet" for as long as that lasts, and nobody sees them: 2027-01-01.)
    LOG_INFO("[coop] Torrent: %s's horse %s%s", team::name(id).c_str(), kDoes[static_cast<int>(step)],
             c.dead && step == Step::Show ? " (it was dead here)" : step == Step::LetGo && !active(p.rider) ? " (they are in a map that is not loaded here)" : "");
    switch (step) {
        case Step::Show: show(p, false); break;
        case Step::Seat: show(p, true); break;
        case Step::Unseat:
        case Step::LetGo: unseat(p); break;
        case Step::Hide: {
            const uint8_t yes = 1;
            coop::write(p.horse + kGone, &yes, 1);  // (as 65BC30 at the effect that sends it away)
            break;
        }
        default: break;
    }
}

// ---------------------------------------------------------------- the whistle
constexpr int kWhistles[] = {130, 181};
void free_whistles() {
    namespace goods = coop::goodsrow;
    for (const int id : kWhistles) {
        const uintptr_t row = goods::row_of(id);
        if (!row || !(peek::value<uint8_t>(row + 0x6F, 0) & 4)) continue;  // (bit 2 isSummonHorse; a mod's data without it)
        if (goods::allow(row, goods::kByGuest | goods::kInSession)) {
            LOG_INFO("[coop] Torrent: the whistle %d can be used in our session", id);
        }
    }
}

// ---------------------------------------------------------------- where a horse is (horseplace.h)
bool world_of(uint32_t block, const float at[3], float to[3]) {
    return coop::at<bool __fastcall(float*, const float*, const uint32_t*)>(addr::kBlockToWorld)(to, at, &block);
}
void place_of(uintptr_t chr, float to[4]) { coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(chr, to); }

// Our own horse's origin follows us. True: the others have to know.
bool own_origin(const Word& own, double now) {
    const uintptr_t me = peek::player(), horse = me ? chr_of(horse_handle(me)) : 0;
    float origin[3];
    if (!horse || !coop::read(horse + kOrigin, origin, sizeof(origin))) return false;
    const bool out = own.horse != Horse::None;
    alignas(16) float at[4] = {};
    place_of(out ? horse : me, at);
    const int did = g_own.next(world_of, peek::value<uint32_t>(me + kInBlock, kNoBlock), out, at, origin, now);
    if (did & OwnHorse::kMoved) coop::write(horse + kOrigin, origin, sizeof(origin));
    return did != OwnHorse::kNothing;
}
// Which player this is, by the place among the players (`behind` 0), or whose horse, in their second character set (2); -1: none.
int set_slot(uintptr_t man, uint32_t selector, int behind) {  // (bits 0 to 10 the slot, 11 to 18 the set)
    const int at = static_cast<int>(selector & 0x7FF), player = behind ? players::horse_of(at) : at;
    if (selector == 0xFFFFFFFF || player < 0 || player >= kHorseSlots) return -1;
    const uintptr_t sets = peek::ptr_at(man + 0x10D90);
    const int first = sets ? peek::value<int>(sets + 0x140, -1) : -1;
    return first >= 0 && (selector >> 11 & 0xFF) == static_cast<uint32_t>(first + behind) ? player : -1;
}
int horse_slot(uintptr_t man, uint32_t selector) { return set_slot(man, selector, 2); }
void share_origins() {
    Origins slots[kHorseSlots];
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    for (const auto& [id, origins] : g_origins) {
        const Pair p = pair_of(id);
        const int slot = man && p.horse ? horse_slot(man, peek::value<uint32_t>(p.horse + kSelector, ~0u)) : -1;
        if (slot >= 0) slots[slot] = origins;
    }
    const std::lock_guard<std::mutex> lock(g_slots_lock);
    std::memcpy(g_slots, slots, sizeof(slots));
}
// A character another game moves has its next place out of a packet: `way` from its origin. Any thread.
constexpr uintptr_t kNextPlace = 0xC0;  // of the manipulator: float[4], where the character is to be at the next packet
void(__fastcall* g_take_place)(uintptr_t manipulator, const float* way) = nullptr;
void __fastcall hk_take_place(uintptr_t manipulator, const float* way) {
    if (g_session) {
        const uintptr_t chr = peek::ptr_at(manipulator + 0xA8), man = peek::global(addr::kWorldChrMan);
        const int slot = chr && man ? horse_slot(man, peek::value<uint32_t>(chr + kSelector, ~0u)) : -1;
        Origins o;
        if (slot >= 0) {
            const std::lock_guard<std::mutex> lock(g_slots_lock);
            o = g_slots[slot];
        }
        alignas(16) float was[4] = {};
        float origin[3];
        if (slot >= 0) place_of(chr, was);
        if (slot >= 0 && origin_of_packet(world_of, o, way, was, origin)) coop::write(chr + kOrigin, origin, sizeof(origin));
    }
    g_take_place(manipulator, way);
    if (!g_session) return;
    const uintptr_t chr = peek::ptr_at(manipulator + 0xA8), man = peek::global(addr::kWorldChrMan);
    const int rider = chr && man ? set_slot(man, peek::value<uint32_t>(chr + kSelector, ~0u), 0) : -1;
    float to[3];
    if (rider < 0 || !coop::read(manipulator + kNextPlace, to, sizeof(to))) return;
    const double now = coop::game::now();
    float floor;
    {
        const std::lock_guard<std::mutex> lock(g_slots_lock);
        OnFoot& s = g_on_foot[rider];
        std::memcpy(s.saddle, to, sizeof(to));
        s.at = now;
        floor = s.floor;
    }
    const float y = on_floor(to[1], floor);
    if (y != to[1]) coop::write(manipulator + kNextPlace + 4, &y, 4);
}

// ---------------------------------------------------------------- a horse that is called
// Its body in the physics world stays where the horse was parked until its first full frame, and nothing says that its first
// frame is one. The game's own mark for a character just made says so (horsebody.h).
struct Called {
    std::atomic<bool> news{false};
    std::atomic<int> rate{0};
    std::atomic<float> body{0};
} g_called;
void(__fastcall* g_show_horse)(uintptr_t rider, const float* place, const float* angles, uint8_t seat, uint8_t asks) = nullptr;
void __fastcall hk_show_horse(uintptr_t rider, const float* place, const float* angles, uint8_t seat, uint8_t asks) {
    g_show_horse(rider, place, angles, seat, asks);
    if (!g_session) return;
    const uintptr_t horse = chr_of(horse_handle(rider)), body = coop::horsebody::of(horse);
    if (!body) return;
    if (rider == peek::player()) {
        const coop::horsebody::Note n = coop::horsebody::look(horse, 0);
        g_called.rate = n.rate;
        g_called.body = n.body;
        g_called.news = true;
    }
    const uint8_t yes = 1;
    coop::write(body + coop::horsebody::kFirstFrame, &yes, 1);
}

// What our own whistle did, for the log: at once and two seconds later, and frame by frame when the horse fell.
bool g_whistled = false;
double g_look_at = 0;
coop::horsebody::Trace g_trace;
void look_at_whistle(double now) {
    const uintptr_t me = peek::player();
    const bool on = (peek::value<uint8_t>(me + kWhistled, 0) >> 5 & 1) != 0, began = on && !g_whistled;
    g_whistled = on;
    if (began) g_look_at = now + 2.0, g_trace.begin(now);
    if (g_look_at == 0) return;
    const uintptr_t horse = chr_of(horse_handle(me));
    if (!horse) return;
    alignas(16) float mine[4] = {}, its[4] = {};
    place_of(me, mine), place_of(horse, its);
    g_trace.frame(coop::horsebody::look(horse, mine[1]), now);
    if (!began && now < g_look_at) return;
    if (!began) g_look_at = 0;
    if (g_called.news.exchange(false)) {
        LOG_INFO("[coop] Torrent: as it was called its body lay %.1f m above it, its rate was %d", g_called.body.load(), g_called.rate.load());
    }
    LOG_INFO("[coop] Torrent: %s: the horse is %s%s, %.1f m from us, %.1f m higher", began ? "our whistle" : "two seconds after it",
             dead(horse) ? "dead" : shown(horse) ? "here" : "NOT here", rides(me, horse) ? ", ridden" : "",
             peek::metres_between(horse, me), its[1] - mine[1]);
    if (!began && its[1] < mine[1] - 3.0f) g_trace.write();
}

// ---------------------------------------------------------------- into the world, past the enemies (mountlogic.h)
std::atomic<int> g_players_set{-1};
std::atomic<bool> g_queue{false};  // diagnostics: `mount queue 1`, as the game does it
void(__fastcall* g_load_step)(uintptr_t chr, float seconds, Limit* limit) = nullptr;
// Every character, every frame, on the main thread.
void __fastcall hk_load_step(uintptr_t chr, float seconds, Limit* limit) {
    const int players = g_players_set.load(std::memory_order_relaxed);
    if (players < 0 || !chr || !no_queue(*reinterpret_cast<const uint32_t*>(chr + kSelector), players)) {
        coop::runners::load_step_begins(chr);
        g_load_step(chr, seconds, limit);
        return coop::runners::load_step_ends(chr);
    }
    if (chr == peek::player()) return g_load_step(chr, seconds, limit);  // (our own character comes as the game has it)
    Limit none;
    g_load_step(chr, seconds, &none);
}

// ---------------------------------------------------------------- what a horse wears (mountlogic.h)
constexpr uintptr_t kLook = 0x960;  // PlayerGameData+: u8
uint64_t(__fastcall* g_take_clothes)(uintptr_t data, const uint8_t* packet) = nullptr;
uint64_t __fastcall hk_take_clothes(uintptr_t data, const uint8_t* packet) {
    const uint64_t taken = g_take_clothes(data, packet);
    if (data && packet) {
        const uint8_t look = look_in(packet);
        coop::write(data + kLook, &look, 1);
    }
    return taken;
}
uintptr_t g_made_for = 0;  // a teammate's data, while the game makes their character and their horse out of it
void(__fastcall* g_make_player)(uintptr_t step, uintptr_t data, uintptr_t member) = nullptr;
void __fastcall hk_make_player(uintptr_t step, uintptr_t data, uintptr_t member) {
    g_made_for = data;
    g_make_player(step, data, member);
    g_made_for = 0;
}
// Our own look is the game's affair: it takes it from the flags 6700 to 6703 in every frame in which Torrent is put away,
// and only when Steam says that the account has the regalia (AFF360); else the look is 0, whatever the flags say.
std::atomic<int> g_look_shown{-1};  // diagnostics: `mount look N`, teammates' horses only, as if their games had told it
void on_horse_look(coop::Regs& r) {  // (rcx: our own player's data)
    if (!g_made_for) return;
    if (const int shown = g_look_shown; shown >= 0) {
        const uint8_t look = static_cast<uint8_t>(shown);
        coop::write(g_made_for + kLook, &look, 1);
    }
    r.rcx = g_made_for;
    LOG_INFO("[coop] Torrent: a teammate's horse is made, its look is %d", peek::value<uint8_t>(r.rcx + kLook, 0));
}
// Chosen anew in our session: the others are told, as the game does when we change our clothes. They see it when they make
// the horse the next time, after a load.
int g_look_told = -1;
void look_at_look() {
    const uintptr_t data = peek::ptr_at(peek::player() + kPlayerData);
    const int look = data ? peek::value<uint8_t>(data + kLook, 0) : g_look_told;
    if (look == g_look_told) return;
    uint64_t none = 0;
    if (g_look_told >= 0 && coop::at<uint8_t __fastcall(void*)>(addr::kTellClothes)(&none)) {
        LOG_INFO("[coop] Torrent: our horse's look is %d now; the others are told", look);
    }
    g_look_told = look;
}

// ---------------------------------------------------------------- who runs a horse (mountlogic.h)
// The slots 0 to 13h of the players' second character set belong to the session's host by the game's rule. The first six are
// the horses (more: roomlogic.h). Any thread.
int own_horse_slot(uintptr_t man) {
    const uint64_t own = horse_handle(peek::ptr_at(man + 0x1E508));
    return static_cast<uint32_t>(own) == 0xFFFFFFFF ? -1 : players::horse_of(coop::at<int __fastcall(const uint64_t*)>(addr::kHandleSlot)(&own));
}
bool(__fastcall* g_authority)(uintptr_t man, uint32_t* handle) = nullptr;
bool __fastcall hk_authority(uintptr_t man, uint32_t* handle) {
    const uint32_t selector = handle ? handle[1] : 0xFFFFFFFF;
    const bool game = g_authority(man, handle);
    const int slot = g_session ? horse_slot(man, selector) : -1;
    if (slot < 0) return game;
    return horse_is_ours(slot, own_horse_slot(man));
}
// The two questions to the table of who runs which character.
std::atomic<uint64_t> g_with_rider{0};
std::atomic<bool> g_shared_out{false};  // diagnostics: `mount shared 1`, as the game does it
bool(__fastcall* g_somebody_runs)(uintptr_t man, uint32_t* handle) = nullptr;
bool __fastcall hk_somebody_runs(uintptr_t man, uint32_t* handle) {
    const int slot = g_session && !g_shared_out && handle ? horse_slot(man, handle[1]) : -1;
    if (slot >= 0) return has_runner(g_with_rider, slot, own_horse_slot(man));
    const bool runs = g_somebody_runs(man, handle);
    if (!runs) coop::runners::nobody_runs();  // (an enemy whose load asks waits for that: runners.h)
    return runs;
}
bool(__fastcall* g_we_run)(uintptr_t man, uint32_t* handle) = nullptr;
bool __fastcall hk_we_run(uintptr_t man, uint32_t* handle) {
    const int slot = g_session && !g_shared_out && handle ? horse_slot(man, handle[1]) : -1;
    return slot < 0 ? g_we_run(man, handle) : horse_is_ours(slot, own_horse_slot(man));
}
// By the teammates' words, also while we load.
void look_at_runners() {
    const uintptr_t man = peek::global(addr::kWorldChrMan), sets = man ? peek::ptr_at(man + 0x10D90) : 0;
    uint64_t with = 0;
    for (const auto& [id, said] : g_said) {
        const uintptr_t horse = man ? pair_of(id).horse : 0;
        if (horse) with = with_rider(with, horse_slot(man, peek::value<uint32_t>(horse + kSelector, ~0u)), coop::visible::hides(id) ? Word{} : said);
    }
    g_with_rider = with;
    g_players_set = sets && !g_queue ? peek::value<int>(sets + 0x140, -1) : -1;
}

// ---------------------------------------------------------------- the session
void on_begin(Role, uint32_t) {
    g_said.clear();
    g_followers.clear();
    g_on_nothing.clear();
    g_origins.clear();
    g_own.reset();
    g_halves = {};
    g_curtain = {};
    g_look_told = -1;
    g_no_graph.clear();
    share_floors(false);
    share_origins();
    g_told = Word{};
    g_tell_at = 0;
    g_session = true;
}
void on_arrived(uint64_t) { g_tell_at = 0; }
void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    MountMsg m;
    if (type != proto::kMount || size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    if (m.horse > static_cast<uint8_t>(Horse::Dead)) return;
    g_said[from] = {static_cast<Horse>(m.horse), m.ridden != 0};
    if (m.origins.block == kNoBlock) return;
    for (const auto& origin : m.origins.at) {
        for (const float f : origin) {
            if (!std::isfinite(f)) return;
        }
    }
    g_origins[from] = m.origins;
}
void on_left(uint64_t id) {
    g_said.erase(id);
    g_origins.erase(id);
    g_followers.erase(id);
    g_on_nothing.erase(id);
    g_astray.erase(id);
}
void on_end() {
    g_session = false;
    g_with_rider = 0;
    g_players_set = -1;
    share_floors(false);
    g_said.clear();
    g_origins.clear();
    g_followers.clear();
    g_astray.clear();
    g_astray_lines = 0;
    g_on_nothing.clear();
}

const char* horse_name(Horse h) { return h == Horse::Out ? "out" : h == Horse::Dead ? "dead" : "not called"; }

}  // namespace

uintptr_t horse_of(uintptr_t player) { return chr_of(horse_handle(player)); }

// The player's own script gets off the horse in every frame that says "multiplayer", for a host alone in an open world too.
// In a session of ours everybody rides; an invader does not, as in the game.
bool __fastcall ride_multiplayer(uintptr_t party) {
    return !coop::rules::together() && coop::at<bool __fastcall(uintptr_t)>(addr::kIsMultiplayer)(party);
}

void install() {
    if (!coop::rules::redirect(addr::kAskRideMultiplayer, addr::kIsMultiplayer, reinterpret_cast<const void*>(&ride_multiplayer))) {
        LOG_ERROR("[coop] Torrent: nobody stays in the saddle in our session");
    }
    g_authority = reinterpret_cast<decltype(g_authority)>(addr::detour(addr::kIsMyAuthority, reinterpret_cast<void*>(&hk_authority)));
    if (!g_authority) {
        LOG_ERROR("[coop] Torrent: %s was not hooked: %s; nobody can ride in our session", addr::kIsMyAuthority.name, last_error());
        return;
    }
    g_take_place = reinterpret_cast<decltype(g_take_place)>(addr::detour(addr::kTakePlace, reinterpret_cast<void*>(&hk_take_place)));
    if (!g_take_place) {
        LOG_ERROR("[coop] Torrent: %s was not hooked: %s; a teammate who rides is seen in the wrong place", addr::kTakePlace.name, last_error());
    }
    g_show_horse = reinterpret_cast<decltype(g_show_horse)>(addr::detour(addr::kHorseShow, reinterpret_cast<void*>(&hk_show_horse)));
    if (!g_show_horse) {
        LOG_ERROR("[coop] Torrent: %s was not hooked: %s; a horse can fall through the ground when it is called", addr::kHorseShow.name, last_error());
    }
    g_load_step = reinterpret_cast<decltype(g_load_step)>(addr::detour(addr::kChrLoadStep, reinterpret_cast<void*>(&hk_load_step)));
    if (!g_load_step) {
        LOG_ERROR("[coop] Torrent: %s was not hooked: %s; a friend waits behind the enemies before they are seen", addr::kChrLoadStep.name, last_error());
    }
    g_somebody_runs = reinterpret_cast<decltype(g_somebody_runs)>(addr::detour(addr::kSomebodyRuns, reinterpret_cast<void*>(&hk_somebody_runs)));
    if (!g_somebody_runs) {
        LOG_ERROR("[coop] Torrent: %s was not hooked: %s; a teammate's horse comes up to 8 s after their whistle", addr::kSomebodyRuns.name, last_error());
    }
    g_we_run = reinterpret_cast<decltype(g_we_run)>(addr::detour(addr::kWeRun, reinterpret_cast<void*>(&hk_we_run)));
    if (!g_we_run) {
        LOG_ERROR("[coop] Torrent: %s was not hooked: %s; a teammate's horse can be run by two games", addr::kWeRun.name, last_error());
    }
    g_take_clothes = reinterpret_cast<decltype(g_take_clothes)>(addr::detour(addr::kTakeClothes, reinterpret_cast<void*>(&hk_take_clothes)));
    g_make_player = reinterpret_cast<decltype(g_make_player)>(addr::detour(addr::kMakePlayer, reinterpret_cast<void*>(&hk_make_player)));
    if (!g_take_clothes || !g_make_player || !addr::mid_hook(addr::kHorseLook, &on_horse_look)) {
        LOG_ERROR("[coop] Torrent: %s was not hooked: %s; a teammate's horse wears what ours does", addr::kHorseLook.name, last_error());
    }
    coop::session::Part part;
    part.name = "Torrent";
    part.first = part.last = proto::kMount;
    part.invaders = true;  // (they see who rides)
    part.begin = &on_begin;
    part.arrived = &on_arrived;
    part.message = &on_message;
    part.left = &on_left;
    part.end = &on_end;
    coop::session::add_part(part);
    g_in = true;
}

void tick() {
    if (!g_in || !g_session) return;
    const double now = coop::game::now();
    if (g_halves.between(peek::half_moved(), now)) return;  // (the next frame does it)
    if (now >= g_whistle_at && coop::game::in_game()) {
        g_whistle_at = now + 1.0;
        free_whistles();
    }
    if (rules::state().active) {
        const Word own = own_word();
        const bool here = coop::game::in_game() && !coop::game::loading() && peek::player();
        const bool moved = here && own_origin(own, now);
        if (here) look_at_whistle(now), look_at_look();
        if (moved || !(own == g_told) || now >= g_tell_at) {
            MountMsg m = {{proto::kMagic, proto::kMount}, static_cast<uint8_t>(own.horse), static_cast<uint8_t>(own.ridden ? 1 : 0), {}};
            if (here) m.origins = g_own.word(world_of, peek::value<uint32_t>(peek::player() + kInBlock, kNoBlock));
            coop::session::send(0, &m, sizeof(m));
            g_told = own;
            g_tell_at = now + 2.0;
        }
    }
    look_at_runners();
    const bool loading = coop::game::loading();
    if (!g_curtain.open(loading, loadspeed::screen_up()) || !coop::game::in_game()) {
        // What the game knows of the others after a load is old, as it is for somebody who comes: nothing of it is waited for.
        g_followers.clear();
        g_on_nothing.clear();
        share_floors(false);
        return;
    }
    share_origins();
    std::fill(std::begin(g_floors), std::end(g_floors), kNoFloor);
    // (one whose rider is out of sight here goes too, and comes back with them)
    for (const auto& [id, said] : g_said) follow(id, coop::visible::hides(id) ? Word{} : said, now);
    share_floors(true);
    if (!loading) {
        for (const auto& [id, said] : g_said) {
            if (!coop::visible::hides(id)) look_for_astray(id, said, now);
        }
    }
    if (loading) return;  // (late.cpp counts from the load's end)
    for (const auto& [id, said] : g_said) {
        const Pair p = pair_of(id);
        coop::late::see(coop::late::Who::Horse, id, p.horse, p.horse && shown(p.horse), now);
    }
    const uintptr_t own = peek::player(), horse = own ? chr_of(horse_handle(own)) : 0;
    coop::late::see(coop::late::Who::Horse, 0, horse, horse && shown(horse), now);
}

bool command(const std::vector<std::string>& words) {
    if (words.size() == 3 && words[1] == "shared") {
        g_shared_out = words[2] != "0";
        LOG_INFO("[cmd] mount: %s", g_shared_out ? "who runs a horse is shared out, as in the game" : "a horse is run by its rider's game");
        return true;
    }
    if (words.size() == 3 && words[1] == "queue") {
        g_queue = words[2] != "0";
        LOG_INFO("[cmd] mount: players and horses go into the world %s", g_queue ? "after the enemies, as in the game" : "at once");
        return true;
    }
    if (words.size() == 3 && words[1] == "look") {
        const bool one = words[2].size() == 1 && words[2][0] >= '0' && words[2][0] <= '3';
        if (!one && words[2] != "off") return false;
        g_look_shown = one ? words[2][0] - '0' : -1;
        LOG_INFO("[cmd] mount: teammates' horses are made with %s", one ? ("look " + words[2] + ", from the next load on").c_str() : "the look their games tell");
        return true;
    }
    if (words.size() != 1) return false;
    LOG_INFO("[cmd] mount: our horse's look is %d", peek::value<uint8_t>(peek::ptr_at(peek::player() + kPlayerData) + kLook, 0));
    const auto line = [](const char* who, const Pair& p, const char* word) {
        if (!p.horse) {
            LOG_INFO("[cmd] mount: %s has no horse here; %s", who, word);
            return;
        }
        LOG_INFO("[cmd] mount: %s's horse (slot %d) is %s%s%s, at step %d of its load, health %d of %d, %.1f m from its rider, %.1f m from us%s; we %s its "
                 "health, %.0f m from its origin; %s",
                 who, static_cast<int>(peek::value<uint32_t>(p.horse + 0x74, 0) & 0x7FF), shown(p.horse) ? "on" : "off",
                 dead(p.horse) ? ", dead" : "",
                 rides(p.rider, p.horse) ? ", ridden" : waits_for_saddle(p.rider) ? ", waiting for its rider" : "",
                 peek::value<uint8_t>(peek::ptr_at(p.horse + kFlagsAt) + 8, 0xFF), peek::health(p.horse, -1),
                 peek::max_health(p.horse, -1), peek::metres_between(p.horse, p.rider), peek::metres_between(p.horse, peek::player()),
                 peek::value<uint8_t>(p.horse + kActive, 0) & 0x10 ? "" : ", not active",
                 [&] {
                     uint32_t handle[2] = {};
                     const uintptr_t man = peek::global(addr::kWorldChrMan);
                     return man && coop::read(p.horse + 0x70, handle, sizeof(handle)) &&
                            coop::at<bool __fastcall(uintptr_t, uint32_t*)>(addr::kIsMyAuthority)(man, handle);
                 }() ? "decide" : "do not decide",
                 [&] {
                     alignas(16) float at[4] = {}, origin[4] = {};
                     place_of(p.horse, at);
                     coop::read(p.horse + kOrigin, origin, sizeof(origin));
                     return std::sqrt(metres2(at, origin));
                 }(),
                 word);
    };
    const uintptr_t me = peek::player();
    const Word own = own_word();
    line("our own", {me, me ? chr_of(horse_handle(me)) : 0},
         own.horse == Horse::Out && own.ridden ? "we say: out, ridden" : own.horse == Horse::Out ? "we say: out" : own.horse == Horse::Dead ? "we say: dead" : "we say: not called");
    for (const auto& [id, said] : g_said) {
        const std::string word = std::string("they say: ") + horse_name(said.horse) + (said.ridden ? ", ridden" : "");
        line(team::name(id).c_str(), pair_of(id), word.c_str());
    }
    if (!g_in) LOG_INFO("[cmd] mount: THE HOOK IS NOT IN: nobody can ride in a session");
    return true;
}

}  // namespace coop::mounts
