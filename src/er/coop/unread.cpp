// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "unread.h"

#include "fpsu_buildcfg.h"
#include "game.h"
#include "log.h"
#include "packetrows.h"
#include "rules.h"
#include "session.h"
#include "steam.h"
#include "unreadstore.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace coop::unread {
namespace {

using packetrows::Way;
using packetrows::WayLock;

Still g_still;
Store g_store;
// Since the world stands still, for the log.
std::atomic<uint32_t> g_dropped{0}, g_lost{0}, g_fullest{0};
std::atomic<bool> g_half{false};

// The game's frame lets the world's tasks run (0), or only those that go on while it stands still (1).
void __fastcall run_world(uintptr_t world, uint32_t still) {
    g_still.world(still == 0, GetTickCount64());
    reinterpret_cast<void (*)(uintptr_t, uint32_t)>(va(addr::kWorldTasks))(world, still);
}
// The library asks for each packet, as it comes, whether it is to be thrown away. On the library's thread.
bool __fastcall not_wanted(uintptr_t man, uint32_t id) {
    return reinterpret_cast<bool (*)(uintptr_t, uint32_t)>(va(addr::kNotWanted))(man, id) || g_still.drops(id, GetTickCount64());
}
// The game takes a packet out of the library. It has asked before whether it may read this number now.
using TakeFn = uint32_t (*)(uintptr_t member, uint32_t id, void* buffer, uint32_t room, uint8_t* how);
TakeFn library() { return reinterpret_cast<TakeFn>(va(addr::kMemberReceive)); }
// For skips(). (The second half of a handle, ChrIns+74h: the set and the place in it, the same in every game.)
bool is_me(const uint8_t* handle) {
    const uintptr_t me = peek::player();
    return me && peek::value<uint32_t>(reinterpret_cast<uintptr_t>(handle) + 4, 0) == peek::value<uint32_t>(me + 0x74, ~0u);
}
bool is_ours(const uint8_t* handle) {
    const uintptr_t characters = peek::global(addr::kWorldChrMan);
    uint32_t copy[2];  // (used up by the call)
    std::memcpy(copy, handle, sizeof(copy));
    return characters && reinterpret_cast<bool (*)(uintptr_t, uint32_t*)>(va(addr::kIsMyAuthority))(characters, copy);
}
// How long was the packet that take() gave last one of ours, in ms? -1: it came out of the library.
thread_local int64_t t_kept = -1;
uint64_t id_of(uintptr_t member) { return peek::value<uint64_t>(member + 0x10, 0); }
#if FPSU_DIAGNOSTICS
// `late SECONDS`: whoever asks us for our data (packet A, once at the end of their load) waits so long for it, as with a friend whose
// game stalls or whose line is slow: their game then makes our character in the middle of play.
std::atomic<uint64_t> g_late{0};
bool asks_too_early(uintptr_t member, uint32_t id) {
    static std::map<uintptr_t, uint64_t> asked;  // (the thread that reads)
    if (id != 0x0A || !g_late) return false;
    if (!reinterpret_cast<bool (*)(uintptr_t, uint32_t)>(va(addr::kMemberHas))(member, id)) {
        asked.erase(member);  // (who has left meanwhile)
        return false;
    }
    const uint64_t now = GetTickCount64(), since = asked.try_emplace(member, now).first->second;
    if (now - since < g_late) return true;
    asked.erase(member);
    LOG_INFO("[cmd] late: our data goes out now, %.1f s after it was asked for", (now - since) / 1000.0);
    return false;
}
#endif
uint32_t __fastcall take(uintptr_t member, uint32_t id, void* buffer, uint32_t room, uint8_t* how) {
    const Way way(member);
#if FPSU_DIAGNOSTICS
    if (asks_too_early(member, id)) return 0;
#endif
    const WayLock lock(way);  // (look_after() may be at work on another thread)
    uint32_t size = 0;
    uint64_t age = 0;
    if (way.at && g_store.next(way.at, id_of(member), id, GetTickCount64(), buffer, room, &size, &age)) {
        t_kept = static_cast<int64_t>(age);
        return size;
    }
    t_kept = -1;
    return library()(member, id, buffer, room, how);
}
// It only asks whether one is there (packet 25, C9C2A0).
bool __fastcall is_there(uintptr_t member, uint32_t id) {
    const Way way(member);
    return (way.at && g_store.count(way.at, id)) || reinterpret_cast<bool (*)(uintptr_t, uint32_t)>(va(addr::kMemberHas))(member, id);
}

// Whom the others' enemies go for (47): of all numbers that come steadily, the only one of which the game reads one packet a
// frame. After a long scene that would be the targets of long ago for many seconds: what we have kept is read at once.
using TargetsFn = bool (*)(uintptr_t order);
bool __fastcall read_targets(uintptr_t order) {
    const auto original = reinterpret_cast<TargetsFn>(va(addr::kTargetsRead));
    bool read = original(order);
    while (read && g_store.has(0x47)) read = original(order);
    return read;
}

// Does an effect stand beside itself when it is given twice (SpEffectParam +13Eh, spCategory, is 10)?
bool stacks(int effect) {
    static std::map<int, bool> known;  // (only look_after() asks, always on the thread that reads)
    if (const auto k = known.find(effect); k != known.end()) return k->second;
    struct Row {
        uintptr_t at = 0;
        int32_t id = -1;
        uint32_t found = 0;
    } row;
    reinterpret_cast<void (*)(Row*, int)>(va(addr::kEffectRow))(&row, effect);
    return known[effect] = !row.at || peek::value<uint16_t>(row.at + 0x13E, 10) == 10;
}

struct Waiting {  // what lies in the library from one player, under their lock: Store::look works on it
    uintptr_t member;
    const Way& way;
    uintptr_t first(uint32_t id) const { return way.first(id); }
    bool stacks(int effect) const { return unread::stacks(effect); }
    uint32_t pieces(uint32_t id) const {
        uint32_t n = 0;
        for (uintptr_t packet = way.first(id); packet; packet = peek::ptr_at(packet)) {
            for (uintptr_t piece = packet; piece; piece = peek::ptr_at(piece + Way::kNextPiece)) ++n;
        }
        return n;
    }
    bool take(uint32_t id, std::vector<uint8_t>* bytes) const {
        uint32_t size = 0;
        for (uintptr_t piece = way.first(id); piece; piece = peek::ptr_at(piece + Way::kNextPiece)) size += peek::value<uint32_t>(piece + Way::kSize, 0);
        if (!size || size > 0x20000) return false;  // (the game's own largest buffer has 19000h)
        bytes->resize(size);
        uint8_t how = 0;
        return library()(member, id, bytes->data(), size, &how) == size;
    }
};

// "18 x 75, 46 x 7": the ten that are there most.
std::string numbers(uint32_t (&n)[Still::kNumbers]) {
    std::string text;
    for (int k = 0; k < 10; ++k) {
        uint32_t most = 0;
        for (uint32_t id = 1; id < Still::kNumbers; ++id) {
            if (n[id] > n[most]) most = id;
        }
        if (!n[most]) break;
        char one[32];
        std::snprintf(one, sizeof(one), "%s%02X x %u", k ? ", " : "", most, n[most]);
        text += one;
        n[most] = 0;
    }
    return text.empty() ? "nothing" : text;
}
std::string what_came() {
    uint32_t n[Still::kNumbers] = {};
    for (uint32_t id = 1; id < Still::kNumbers; ++id) n[id] = g_still.came(id);
    return numbers(n);
}
// What lies unread in the library, and with us, for each player.
void log_unread() {
    for (const packetrows::Member& m : packetrows::session_members()) {
        const Way way(m.at);
        if (!m.id || m.id == steam::self() || !way.at) continue;
        uint32_t n[Still::kNumbers] = {}, pieces = 0;
        {
            const WayLock lock(way);
            for (uint32_t list = 0; list <= Way::kUnsorted; ++list) {
                for (uintptr_t packet = way.first(list); packet; packet = peek::ptr_at(packet)) {
                    const uint32_t id = peek::value<uint8_t>(packet + Way::kNumber, 0);
                    if (id < Still::kNumbers) ++n[id];
                    for (uintptr_t piece = packet; piece; piece = peek::ptr_at(piece + Way::kNextPiece)) ++pieces;
                }
            }
        }
        LOG_INFO("[coop]   from %s: %u of the library's %u pieces: %s", steam::tag(m.id).c_str(), pieces, way.pieces(), numbers(n).c_str());
        for (uint32_t id = 1; id < Still::kNumbers; ++id) n[id] = g_store.count(way.at, id);
        LOG_INFO("[coop]   from %s, kept by us for later: %u pieces: %s", steam::tag(m.id).c_str(), g_store.pieces(way.at), numbers(n).c_str());
    }
}
// Has the game read all that we have kept, once it reads again? One line, if that was much; and one if something stays.
void watch_reading(double now, bool reads) {
    static size_t most = 0;
    static double since = 0;
    static bool told = false;
    const size_t left = g_store.size();
    most = (std::max)(most, left);
    if (!reads || !most) since = now;
    if (!reads || !most) return;
    if (!left) {
        if (most >= 50) LOG_INFO("[coop] The game has read all that was kept (%zu packets at most), %.1f s after the world went on", most, now - since);
        most = 0;
        told = false;
    } else if (now - since > 5 && !told) {
        told = true;
        LOG_INFO("[coop] The world has gone on for 5 s, and %zu kept packets are still unread", left);
        log_unread();
    }
}

}  // namespace

void (*gone)(uintptr_t way, uint32_t id) = nullptr;

#if FPSU_DIAGNOSTICS
void answer_late(double seconds) { g_late = static_cast<uint64_t>(seconds * 1000); }
#endif

void look_after(uintptr_t man, uintptr_t member) {
    const Way way(member);
    const int state = peek::value<int>(man + 0x10, 0);  // 6: in play; the game reads only some numbers in all others
    if (!way.at) return;
    const uint32_t room = (std::max)(way.pieces(), 384u);
    uint32_t used = 0;
    {
        const WayLock lock(way);
        const Store::Looked done = g_store.look(way.at, id_of(member), state != 6 || g_still.stands(), state != 6, room, GetTickCount64(),
                                               Waiting{member, way});
        for (const uint8_t id : done.dropped) {
            if (gone) gone(way.at, id);
        }
        g_dropped.fetch_add(static_cast<uint32_t>(done.dropped.size()), std::memory_order_relaxed);
        g_lost.fetch_add(done.lost, std::memory_order_relaxed);
        used = done.used;
    }
    if (used > g_fullest.load(std::memory_order_relaxed)) g_fullest.store(used, std::memory_order_relaxed);
    if (used <= room / 2 || g_half.exchange(true)) return;
    LOG_INFO("[coop] The library's store for %s is more than half full: %u of %u pieces (session state %d%s)", steam::tag(id_of(member)).c_str(), used,
             room, state, g_still.stands() ? ", the world stands still" : "");
    log_unread();
}
uint32_t count(uintptr_t way, uint32_t id) { return g_store.count(way, id); }
bool skip(uint32_t id, const void* packet, uint32_t size) {
    if (t_kept < 0 || !skips(id, static_cast<const uint8_t*>(packet), size, static_cast<uint64_t>(t_kept), is_me, is_ours)) return false;
    g_dropped.fetch_add(1, std::memory_order_relaxed);
    return true;
}

int install() {
    int failed = 0;
    failed += !rules::redirect(addr::kTakePacket, addr::kMemberReceive, reinterpret_cast<const void*>(&take));
    failed += !rules::redirect(addr::kTargetsReadOne, addr::kTargetsRead, reinterpret_cast<const void*>(&read_targets));
    failed += !rules::redirect(addr::kAskMemberHas, addr::kMemberHas, reinterpret_cast<const void*>(&is_there));
    failed += !rules::redirect(addr::kRunWorldTasks, addr::kWorldTasks, reinterpret_cast<const void*>(&run_world));
    failed += !rules::redirect(addr::kArrivedNotWanted, addr::kNotWanted, reinterpret_cast<const void*>(&not_wanted));
    return failed;
}

void tick() {
    if (g_store.size()) {
        const std::vector<packetrows::Member> members = packetrows::session_members();
        g_store.only([&](uintptr_t way, uint64_t from) {
            return std::any_of(members.begin(), members.end(), [&](const packetrows::Member& m) { return m.id == from && Way(m.at).at == way; });
        });
    }
    const uintptr_t man = peek::global(addr::kCSSessionManager);
    watch_reading(game::now(), man && peek::value<int>(man + 0x10, 0) == 6 && !g_still.stands());
    const Still::News news = g_still.next(game::now(), game::scene_plays());
    if (news == Still::News::None || !session::in_session()) return;
    if (news == Still::News::Began) {
        LOG_INFO("[coop] The world stands still for a scene: where the others are is not kept for later meanwhile, and all else is kept");
        return;
    }
    LOG_INFO("[coop] The world %s still for %.1f s. Packets that came: %s; %u about places were dropped, and %u others; "
             "at most %u pieces lay in the library", news == Still::News::Lasts ? "has stood" : "stood", g_still.took(), what_came().c_str(),
             g_still.dropped(), g_dropped.load(std::memory_order_relaxed), g_fullest.load(std::memory_order_relaxed));
    if (const uint32_t lost = g_lost.exchange(0)) LOG_ERROR("[coop] The world stands still for too long: %u packets are LOST, there was no room for them", lost);
    log_unread();
    if (news != Still::News::Ended) return;
    g_dropped = g_fullest = 0;
    g_half = false;
}

}  // namespace coop::unread
