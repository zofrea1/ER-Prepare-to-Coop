// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: rests in a session (rests.h). Read in the game's code of 2.7.2.0 (er-port/map-world.md, world-design.md 4.1).
//
// A rest calls one function (kWorldReset): the stores of the unloaded blocks are emptied, and over the next frames every
// enemy, object and event starts again. The game never does it with other players in the world, so it has no message for it:
// ours is the host's word (teamlogic.h).
#include "rests.h"

#include "aimemory.h"
#include "blossoms.h"
#include "blockanswer.h"
#include "bossmusic.h"
#include "deadbook.h"
#include "flagstore.h"
#include "flagtable.h"
#include "game.h"
#include "helpsigns.h"
#include "invaderside.h"
#include "log.h"
#include "packetrows.h"
#include "netrate.h"
#include "peek.h"
#include "resetfollow.h"
#include "ringway.h"
#include "rules.h"
#include "session.h"
#include "signfight.h"
#include "steam.h"
#include "summoned.h"
#include "team.h"
#include "text.h"
#include "unread.h"
#include "worldorder.h"

#include "lang.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <intrin.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <vector>

namespace coop::rests {

namespace {

using coop::rules::together;
using coop::rules::together_as_guest;

// ---------------------------------------------------------------- the reset
void(__fastcall* g_reset)() = nullptr;
void __fastcall hk_reset() {
    const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress());
    if (!together()) return g_reset();
    using teamlogic::Why;
    const Why why = from == coop::va(addr::kResetAtTime) + 5 ? Why::Time : Why::Rest;
    // One scene does it, a warp with the look of a rest (EMEVD 2004[74]), and only the Evergaols and the gaol have it (rings.h).
    const bool scene = from == coop::va(addr::kResetByScene) + 5;
    LOG_INFO("[coop] Rests: our game wants the world put back (%s)",
             why == Why::Time ? "time has passed at a grace" : scene ? "a scene" : "a rest");
    if (scene) {
        coop::ringway::pressed();
        return team::logic().want_reset_for_scene();
    }
    // (An invader has come near while we sat at the grace. Nobody sits down with one near: may_rest.)
    if (session::no_rest()) {
        LOG_INFO("[coop] Rests: it stays as it is: an invader is near");
        return coop::text::show(tr(L"Not while an invader is in your world"));
    }
    team::logic().want_reset(why);
}

// ---------------------------------------------------------------- packets about the world before it, and after it
// A game that has put its world back must not take a dead enemy, a hit or a broken object from one that has not. And one that
// has still to do it must not lose what is told of the new world meanwhile (worldorder.h). All of these packets are read
// through one function, which asks for one member's next packet at one place. The packets about players pass. What a player is
// told who loads a block (43) is in blockanswer.h; the enemies' places and effects (37, 5E) come with the answer of a block's
// owner, and once more when that one is asked again.
constexpr uint32_t kPlaces = 4;  // where enemies are: netrate.cpp asks who has sent it
constexpr uint32_t kMarkerPacket = 0x6E, kMarkerMagic = 0x4D435450;  // "PTCM"; see "the marker" below
constexpr uint32_t kFlagsMagic = 0x46435450;                         // "PTCF": the flags' own
struct Marker {
    uint32_t magic, number;
};

constexpr int kMembers = players::kMaxPlayers;
std::atomic<uint64_t> g_stale[kMembers];  // the players whose world is older than ours (the game may read on another thread)
std::atomic<uint64_t> g_elsewhere[kMembers];  // the players who are in another world than we are (worldorder.h, other_world)
std::atomic<uint32_t> g_dropped{0};
uint32_t g_dropped_said = 0;

using packetrows::Member;
using packetrows::session_members;
using packetrows::Way;
using packetrows::WayLock;
ResetFollow g_follow;  // an invader's game

// The unread packets of this number: those that we have taken out of the library (unread.h), and those that lie in it.
uint32_t unread_ones(uintptr_t way, uint32_t id) { return unread::count(way, id) + Way::count(way, id); }
WorldOrder g_order;
// Each packet that comes in, on the library's thread and under the member's lock, right before it goes into its list.
void on_arrival(coop::Regs& r) {
    if ((r.r13 & 0xFF) != kMarkerPacket || peek::value<uint32_t>(r.rbx + Way::kSize, 0) != sizeof(Marker)) return;
    const Marker p = peek::value<Marker>(r.rbx + Way::kData, Marker{});
    const uintptr_t way = peek::ptr_at(r.rdi + 0x90);
    if (!way || (p.magic != kMarkerMagic && p.magic != kFlagsMagic)) return;
    g_order.marker(way, p.number, p.magic == kFlagsMagic, [way](uint32_t id) { return unread_ones(way, id); });
}

std::mutex g_reading;     // for these three: the game may read on another thread. Nothing of the game's is called under it.
Worlds g_worlds;          // as of this tick
bool g_following = false; // we are an invader
Kept g_kept;
size_t g_kept_most = 0;

void publish() {
    const bool invading = coop::invaderside::here();
    const std::vector<Member> members = session_members();
    std::vector<uintptr_t> ways;
    for (const Member& m : members) {
        const Way way(m.at);
        if (!m.id || m.id == coop::steam::self() || !way.at) continue;
        ways.push_back(way.at);
        if (const uint32_t last = invading ? 0 : g_order.last(way.at)) team::logic().marker(m.id, last);
    }
    g_order.only([&](uintptr_t way) { return std::find(ways.begin(), ways.end(), way) != ways.end(); });
    int n = 0;
    if (team::logic().active() || invading) {
        for (const Member& m : members) {
            const bool old = invading ? g_follow.stale(m.id, coop::game::now()) : team::logic().stale(m.id);
            if (m.id && n < kMembers && old) g_stale[n++].store(m.id, std::memory_order_relaxed);
        }
    }
    for (; n < kMembers; ++n) g_stale[n].store(0, std::memory_order_relaxed);
    n = 0;
    for (const Member& m : members) {
        if (m.id && m.id != coop::steam::self() && n < kMembers && coop::signfight::apart(m.id)) g_elsewhere[n++].store(m.id, std::memory_order_relaxed);
    }
    for (; n < kMembers; ++n) g_elsewhere[n].store(0, std::memory_order_relaxed);

    Worlds now = team::logic().worlds();
    now.away = now.away || coop::game::persons_world();
    for (Worlds::One& o : now.others) {
        o.elsewhere = coop::signfight::apart(o.id);
        o.apart = o.apart || o.elsewhere;
    }
    for (const Member& m : members) {
        const Way way(m.at);
        if (!way.at || !now.comes(m.id, g_worlds)) continue;  // (g_worlds: only this thread writes it)
        WayLock lock(way);
        g_order.come(way.at, [&](uint32_t id) { return unread_ones(way.at, id); });
    }
    std::lock_guard<std::mutex> lock(g_reading);
    g_following = invading;
    if (!now.active || invading) g_kept.clear();
    for (const Worlds::One& o : g_worlds.others) {
        if (!now.find(o.id)) g_kept.left(o.id, &o);
    }
    g_worlds = std::move(now);
}
bool stale(uint64_t id) {
    for (const auto& s : g_stale) {
        if (id && s.load(std::memory_order_relaxed) == id) return true;
    }
    return false;
}

bool elsewhere(uint64_t id) {
    for (const auto& s : g_elsewhere) {
        const uint64_t is = s.load(std::memory_order_relaxed);
        if (!is) return false;  // (they stand in a row)
        if (is == id) return true;
    }
    return false;
}

// Is this hit's target a player? The players' handles name the area index the character manager has for them.
bool at_player(const uint8_t* packet, uint32_t selector_at) {
    const uint32_t selector = peek::value<uint32_t>(reinterpret_cast<uintptr_t>(packet) + selector_at, 0);
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const uintptr_t players = man ? peek::ptr_at(man + 0x10D90) : 0;
    return players && (selector >> 11 & 0xFF) == peek::value<uint32_t>(players + 0x140, 0xFFFFFFFF);
}
bool about_the_world(uint32_t id, const void* packet, int size) {
    const uint8_t* p = static_cast<const uint8_t*>(packet);
    switch (id) {
        case kDeadEnemies: case kEnemyHealth: case kHitObject: case kObjects: return true;
        case kEnemyPlaces: case kEnemyEffects: case kFlagsUntilRest: return true;
        case kHit: return size >= 0x130 && !at_player(p, 0x12C);
        case kHitNumbers: case kHitEffect: return size >= 8 && !at_player(p, 4);
        case kOneFlag: return size >= 5 && !flagtable::saved(peek::value<uint32_t>(reinterpret_cast<uintptr_t>(p), 0));
        default: return false;
    }
}
using ReceiveFn = int(__fastcall*)(uintptr_t man, uintptr_t member, uint32_t id, void* buffer, uint32_t room, uint8_t early);
ReceiveFn receive_fn() {
    return coop::at<int __fastcall(uintptr_t, uintptr_t, uint32_t, void*, uint32_t, uint8_t)>(addr::kSessionReceive);
}

// The answers about blocks are read by one function of the game's, each frame, also in a load. All of this runs in there.
Blocks g_blocks;
uint64_t owner_of(uintptr_t man, uint32_t block) {
    uint64_t id = 0;
    coop::at<uint64_t* __fastcall(uintptr_t, uint64_t*, const uint32_t*)>(addr::kGetBlockOwner)(man, &id, &block);
    return id;
}
void ask_again(uintptr_t man) {
    const auto send = [&](uint64_t owner, uint32_t block) {
        LOG_INFO("[coop] Rests: %s is asked again about %s: their world is as new as ours now", coop::steam::tag(owner).c_str(),
                 coop::game::map_name(block).c_str());
        coop::at<void __fastcall(uintptr_t, const uint64_t*, const uint32_t*)>(addr::kAskBlockAgain)(man, &owner, &block);
    };
    const auto both_load = [](uint64_t owner) {
        std::lock_guard<std::mutex> lock(g_reading);
        return g_worlds.both_load(owner);
    };
    g_blocks.ask(coop::steam::self(), coop::game::now(), [&](uint32_t block) { return owner_of(man, block); }, &stale, both_load, send);
}
int our_flags(uint32_t block, uint8_t* to, int room) {
    alignas(16) static uint8_t flags[0x6400];  // the size of the game's own buffer for such a packet
    coop::at<int64_t __fastcall(void*, const uint32_t*, void*)>(addr::kWriteUntilRest)(nullptr, &block, flags);
    uint32_t size = 0;
    std::memcpy(&size, flags, 4);
    if (static_cast<int>(size) > room) return 0;
    std::memcpy(to, flags + 4, size);
    return static_cast<int>(size);
}
// Our load and a block's owner's have waited for each other: the answer that ends it, its size, or 0 (blockanswer.h). The game
// does not ask who an answer is from.
int begin_anew(void* buffer, uint32_t room) {
    const Blocks::Anew a = g_blocks.anew(static_cast<uint8_t*>(buffer), static_cast<int>(room), coop::game::now(), &our_flags);
    if (a.owner) {
        LOG_INFO("[coop] Rests: our load waits for %s about %s, and they have loaded as well for %.0f s, in an older world: %s",
                 coop::steam::tag(a.owner).c_str(), coop::game::map_name(a.block).c_str(), a.waited,
                 a.size ? "the block begins anew" : "our game has NOTHING for it, it goes on waiting");
    }
    return a.size;
}
// A blow another player's game has worked out: is it on our own character? (The second half of the handles in the packets,
// ChrIns+74h: the set and the place in it, the same in every game.)
bool at_us(const void* packet, int size) {
    const uintptr_t me = size >= 0x130 ? peek::player() : 0;
    return me && peek::value<uint32_t>(reinterpret_cast<uintptr_t>(packet) + 0x12C, 0) == peek::value<uint32_t>(me + 0x74, ~0u);
}
// An answer of a player whose world is older than ours: what is left of it, 0 when it is none.
int newer_part(uintptr_t man, uint64_t from, void* buffer, int size, int room) {
    const uint32_t block = size < 4 ? 0xFFFFFFFF : *static_cast<const uint32_t*>(buffer);
    const Told told = g_blocks.hear(static_cast<uint8_t*>(buffer), &size, room, coop::steam::self(),
                                    [&](uint32_t b) { return owner_of(man, b); }, &our_flags);
    if (told != Told::AsItIs) {
        LOG_INFO("[coop] Rests: %s tells us about %s as it was before the rest: %s", coop::steam::tag(from).c_str(),
                 coop::game::map_name(block).c_str(),
                 told == Told::Whole ? "not taken; the block is ours and begins anew"
                 : told == Told::Broken ? "not understood, and dropped"
                 : g_blocks.waits_for_owner(block) ? "not taken; its owner is asked again later" : "not taken");
    }
    return told == Told::Broken ? 0 : size;
}

int __fastcall receive_each(uintptr_t man, uintptr_t member, uint32_t id, void* buffer, uint32_t room, uint8_t early) {
    if (id == kBlockAnswer) {  // (once a frame for each member, whatever our game is at)
        ask_again(man);
        unread::look_after(man, member);
    }
    const uint64_t from = peek::value<uint64_t>(member + 0x10, 0);
    if (session::on_the_way_out(from)) return 0;  // unread: it goes with them
    if (const int size = id == kBlockAnswer ? begin_anew(buffer, room) : 0) return size;
    if (std::find(std::begin(kOrdered), std::end(kOrdered), id) == std::end(kOrdered)) {
        int size = 0;
        do size = receive_fn()(man, member, id, buffer, room, early);
        while (size > 0 && (unread::skip(id, buffer, static_cast<uint32_t>(size)) || (of_the_moment(id) && elsewhere(from))));
        if (id == kPlaces && size > 0) coop::netrate::places_from(from);
        return size;
    }
    const auto read = [&](void* to, Place* place) {
        for (;;) {
            int size = 0;
            {
                const Way way(member);
                WayLock lock(way);  // (no marker may come in between)
                *place = g_order.next(way.at, id);
                const uintptr_t next = way.first(id);
                const uint32_t ours = unread::count(way.at, id);
                size = receive_fn()(man, member, id, to, room, early);
                if (unread::count(way.at, id) != ours || (next && way.first(id) != next)) g_order.read(way.at, id);
            }
            if (size > 0 && unread::skip(id, to, static_cast<uint32_t>(size))) continue;
            if (size > 0 && read_out) read_out(man, member, id, to, static_cast<uint32_t>(size));
            if (id == kHit && at_us(to, size)) {
                if (coop::invaderside::too_late(to)) continue;
                coop::invaderside::hit_by(from);
            }
            // (the blow itself, and its numbers for the game that runs the victim: the victim's handle)
            if ((id == kHit && size >= 0x130 && coop::invaderside::on_the_peaceful(from, static_cast<const uint8_t*>(to) + 0x128)) ||
                (id == kHitNumbers && size >= 8 && coop::invaderside::on_the_peaceful(from, to))) {
                continue;
            }
            return size;
        }
    };
    const auto about = [&](const void* packet, int size) { return id == kBlockAnswer || about_the_world(id, packet, size); };
    const auto old = [&](int size) {
        if (id == kBlockAnswer) size = newer_part(man, from, buffer, size, static_cast<int>(room));
        if (id == kBlockAnswer && size) return size;
        if (id == kDeadEnemies && death_told) death_told(buffer, static_cast<uint32_t>(size), true);
        g_dropped.fetch_add(1, std::memory_order_relaxed);
        return 0;
    };
    bool following = false;
    {
        std::lock_guard<std::mutex> lock(g_reading);
        following = g_following;
    }
    if (!following) {
        const int size = g_kept.next(g_reading, g_worlds, from, id, buffer, static_cast<int>(room), read, about, old);
        if (size > 0 && id == kDeadEnemies && death_told) death_told(buffer, static_cast<uint32_t>(size), false);
        return size;
    }
    for (;;) {
        Place place;
        int size = read(buffer, &place);
        if (size > 0 && id != kOneFlag && id != kBlockAnswer && elsewhere(from) && about(buffer, size)) continue;
        if (size <= 0 || !stale(from) || !about(buffer, size)) return size;
        size = old(size);
        if (size > 0) return size;
    }
}

// ---------------------------------------------------------------- the marker
// Our messages have a way of their own and can overtake the game's packets. So the end of the old world is marked on the
// game's way: one packet under a number the game neither sends nor reads (6Eh), reliable and in order as all of them are.
// What stands before it and behind it is noted when it comes in (on_arrival). An invader's game goes by the time it is read.
// The flags have one of their own, some frames earlier (flags_begin_anew). A build that does not know it reads over it.
struct Arrived {
    uint64_t from;
    uint32_t number;
    int ticks;  // the game empties its queues once a frame: two ticks on, nothing older is left in them
};
std::vector<Arrived> g_markers;

bool send_mark(uint32_t magic, uint32_t n) {
    const uintptr_t man = peek::global(addr::kCSSessionManager);
    if (!man || peek::value<int>(man + 0x10, 0) != 6) return false;
    const Marker p{magic, n};
    for (const Member& m : session_members()) {
        if (!m.id || m.id == coop::steam::self()) continue;
        coop::at<void __fastcall(uintptr_t, uintptr_t, uint32_t, const void*, uint32_t)>(addr::kSessionSend)(
            man, m.at, kMarkerPacket, &p, sizeof(p));
    }
    return true;
}

void read_markers() {
    const uintptr_t man = peek::global(addr::kCSSessionManager);
    if (!man || peek::value<int>(man + 0x10, 0) != 6) return;
    for (const Member& m : session_members()) {
        if (!m.id || m.id == coop::steam::self()) continue;
        Marker p{};
        while (receive_fn()(man, m.at, kMarkerPacket, &p, sizeof(p), 0) == static_cast<int>(sizeof(p))) {
            if (p.magic == kMarkerMagic && coop::invaderside::here()) g_markers.push_back({m.id, p.number, 2});
        }
    }
}

// ---------------------------------------------------------------- the grace
// A grace's menu is a talk script, the same one for all graces. In a session it asks two questions and shows the menu to
// nobody: "is multiplayer in progress", "am I a client" (guesttalks.cpp's). It gets the answers of a lone player; while a teammate fights a
// boss, or an invader is near us, the first one stays yes, and the grace refuses as the game has it refuse. (Whoever sits at
// one already keeps its menu.)
bool may_rest() {
    const teamlogic::Team& team = team::logic();
    return team.may_rest() && (team.own().seated || !session::no_rest());
}
constexpr int kGraceTalk = 1000;
int g_talks[24];
int g_talks_said = 0;
void note_talk(int talk) {  // which scripts ask at all, once each: for the log
    for (int i = 0; i < g_talks_said; ++i) {
        if (g_talks[i] == talk) return;
    }
    if (g_talks_said == static_cast<int>(std::size(g_talks))) return;
    g_talks[g_talks_said++] = talk;
    LOG_INFO("[coop] Rests: the talk script %d asks whether multiplayer is in progress", talk);
}
void on_talk_multiplay(coop::Regs& r) {
    if (!together()) return;
    const int talk = peek::value<int>(r.rdi + 0x10, -1);
    note_talk(talk);
    if (talk != kGraceTalk) return;
    r.rax = (r.rax & ~static_cast<uintptr_t>(0xFF)) | (may_rest() ? 0 : 1);
}

bool g_seated = false;
void on_sit(coop::Regs&) { g_seated = true; }
void on_stand(coop::Regs&) { g_seated = false; }

}  // namespace

void (*read_out)(uintptr_t man, uintptr_t member, uint32_t id, const void* data, uint32_t size) = nullptr;
bool reading() { return packetrows::t_reading != 0; }
void (*death_told)(const void* packet, uint32_t size, bool before) = nullptr;
void (*world_put_back)() = nullptr;
static bool g_flags_wait = false;  // our reset has still to come to the flags of the moment

void start_reset() {
    publish();
    if (world_put_back) world_put_back();
    coop::aimemory::world_put_back();
    coop::ringway::world_put_back();
    coop::team::world_put_back();
    coop::blossoms::world_put_back();
    coop::helpsigns::world_put_back();
    coop::summoned::world_put_back();
    coop::deadbook::world_put_back();
    g_flags_wait = true;
    g_reset();
    coop::bossmusic::scripts_begin_again();
    // Nor does the reset take the bosses' bars down: in the game nobody rests with one up. A script whose fight begins again
    // raises its own.
    if (const uintptr_t fe = peek::global(addr::kCSFeMan)) coop::at<void __fastcall(uintptr_t)>(addr::kClearBossBars)(fe);
}
// 0: none runs. 1 the characters go, 2 they are made again, 3 the flags of the moment go and the scripts begin anew, 4, 5.
int reset_step() {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? peek::value<int>(man + 0x1E524, 0) : 0;
}
bool resetting() { return reset_step() != 0; }
bool seated() { return g_seated && peek::health(peek::player(), 0) > 0; }
void load_ended() { g_seated = false; }

bool send_marker(uint32_t n) { return send_mark(kMarkerMagic, n); }

bool flags_go_yet() {
    const int step = reset_step();
    return step >= 1 && step <= 3;
}
void flags_begin_anew() {
    g_flags_wait = false;
    const teamlogic::Team& team = team::logic();
    if (team.active() && team.begun() > team.own().reset) send_mark(kFlagsMagic, team.begun());
}

// A load is asked for in the middle of a reset: the game leaves the flags out then. A host's load clears them itself, a visitor's
// does not (deaths.cpp). So a guest's go as the load begins, before the owners tell of the maps that we come to.
void flags_of_a_load() {
    if (!g_flags_wait || (team::logic().active() && team::logic().own().phase != teamlogic::Phase::Loading)) return;
    g_flags_wait = false;
    if (!team::logic().active()) return;
    if (const int n = flagstore::forget_the_moment()) LOG_INFO("[flags] A load in the middle of a rest: %d flag(s) of the moment put off", n);
}

void tick() {
    flags_of_a_load();
    const bool invading = coop::invaderside::here();
    if (team::logic().active() || invading) {
        read_markers();
        for (size_t i = 0; i < g_markers.size();) {
            if (--g_markers[i].ticks > 0) {
                ++i;
                continue;
            }
            if (invading) g_follow.marker(g_markers[i].from, g_markers[i].number);
            g_markers.erase(g_markers.begin() + static_cast<ptrdiff_t>(i));
        }
    } else {
        g_markers.clear();
        g_follow = {};
    }
    if (invading) {
        const bool stands = coop::game::standing() && !coop::game::on_trip();
        if (g_follow.begins(stands && !resetting(), coop::game::now())) {
            LOG_INFO("[coop] Rests: the others have put the world back: so do we, as an invader");
            start_reset();
        }
    }
    publish();
    size_t kept = 0;
    {
        std::lock_guard<std::mutex> lock(g_reading);
        kept = g_kept.size();
    }
    g_kept_most = std::max(g_kept_most, kept);
    if (!kept && g_kept_most) {
        LOG_INFO("[coop] Rests: %u packet(s) about the world to come have waited for it, and are in it now", static_cast<unsigned>(g_kept_most));
        g_kept_most = 0;
    }
    const uint32_t dropped = g_dropped.load(std::memory_order_relaxed);
    bool waiting = false;
    for (const auto& s : g_stale) waiting = waiting || s.load(std::memory_order_relaxed);
    if (dropped != g_dropped_said && !waiting) {
        LOG_INFO("[coop] Rests: %u packet(s) about the world before the reset were dropped", dropped - g_dropped_said);
        g_dropped_said = dropped;
    }
}

std::string report() {
    char s[160];
    int older = 0;
    for (const auto& m : g_stale) older += m.load(std::memory_order_relaxed) != 0;
    std::snprintf(s, sizeof(s), "reset %s, %s, may rest: %s, players with an older world %d, packets dropped %u, kept for later %u",
                  resetting() ? "under way" : "-", seated() ? "seated" : "not seated",
                  may_rest() ? "yes" : "no", older, g_dropped.load(std::memory_order_relaxed), static_cast<unsigned>(g_kept_most));
    return s;
}

int install() {
    using namespace coop::rules;
    int failed = 0;
    failed += !detour(addr::kWorldReset, reinterpret_cast<void*>(&hk_reset), reinterpret_cast<void**>(&g_reset));
    failed += coop::ringway::install();
    failed += !coop::rules::mid_hook(addr::kPacketArrives, &on_arrival);
    unread::gone = [](uintptr_t way, uint32_t id) { g_order.read(way, id); };
    failed += !redirect(addr::kReceiveEach, addr::kSessionReceive, reinterpret_cast<const void*>(&receive_each));
    failed += !coop::rules::mid_hook(addr::kTalkMultiplay, &on_talk_multiplay);
    failed += !coop::rules::mid_hook(addr::kSitBegin, &on_sit);
    failed += !coop::rules::mid_hook(addr::kSitEnd, &on_stand);
    return failed;
}

}  // namespace coop::rests
