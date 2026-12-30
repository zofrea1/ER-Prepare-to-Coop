// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: crowd.h. The stand-ins fill the party record, its update, the tags and the screen. They are no members of a session: the
// others' records, the player numbers and the two sets of WorldChrMan never see them; `players check` is for those. What neither shows
// is other people's games: map-players.md of the port's workspace has the list.
#include "crowd.h"

#include "fpsu_buildcfg.h"

#if FPSU_DIAGNOSTICS
#include "game.h"
#include "log.h"
#include "partylist.h"
#include "peek.h"
#include "players.h"
#include "testcmd.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace coop::crowd {
namespace {

using game::now;

std::mutex g_lock;  // the wishes
struct Wish {
    bool check = false, list = false, npcs = false;
    int number = 0, kind = 0;  // 1 humans alone, 2 enemies alone
    float radius = 3;
    double perf = 0;
} g_wish;

// ---------------------------------------------------------------- the tables
struct Count {
    int right = 0, wrong = 0;
    void is(bool ok, const char* what, int n) {
        ok ? ++right : ++wrong;
        if (!ok && wrong <= 10) LOG_ERROR("[coop] players check: %s, place %d: WRONG", what, n);
    }
};

int entries_free() {
    const uintptr_t record = peek::ptr_at(peek::global(addr::kGameMan) + 0xD90);
    int n = 0;
    for (int i = 0; record && i < partylist::entries(); ++i) {
        n += peek::value<uint32_t>(record + partylist::kEntries + static_cast<uintptr_t>(i) * partylist::kEntry, 0) == ~0u;
    }
    return n;
}

void check() {
    if (!game::standing() || !game::own_world() || game::session_state() != game::kNoSession) {
        LOG_INFO("[coop] players check: only alone in our own world, with no session");
        return;
    }
    constexpr uintptr_t kNumber = 8;
    constexpr int kFirstNumber = 9000;  // (the game gives them out from 1 on)
    const int slots = players::wide() ? players::kSlots : players::kGamePlayers - 1;
    const auto count = coop::at<int __fastcall()>(addr::kSlotCount);
    const auto find_free = coop::at<int __fastcall()>(addr::kSlotFindFreeIn);
    const auto take = coop::at<void __fastcall(int)>(addr::kSlotTake);
    const auto other = coop::at<uintptr_t __fastcall(int)>(addr::kSlotOther);
    const auto of_number = coop::at<uintptr_t __fastcall(int)>(addr::kRecordOfNumber);
    const auto byte_of = coop::at<bool __fastcall(int)>(addr::kSlotByteAskSlotIn);
    const auto set_byte = coop::at<void __fastcall(int)>(addr::kSlotByteSetSlotIn);
    // (kSlotFree is the test in it, 4 bytes behind its beginning)
    const auto give_back = reinterpret_cast<void(__fastcall*)(int)>(va(addr::kSlotFree) - 4);
    Count c;
    c.is(count() == slots, "the game's count of them", count());
    if (find_free() != 0) {
        LOG_INFO("[coop] players check: somebody has a record already; nothing is tried");
        return;
    }
    uintptr_t before = 0;
    for (int i = 0; i < slots; ++i) {
        c.is(find_free() == i, "the next free record", i);
        take(i);
        const uintptr_t record = other(i);
        c.is(record && (!before || record == before + players::kSlotBytes), "its record", i);
        if (!record) break;
        before = record;
        const int number = kFirstNumber + i;
        write(record + kNumber, &number, sizeof(number));
        c.is(of_number(number) == record, "the record by its number", i);
        c.is(!byte_of(number), "its byte, not set yet", i);
        if (i % 3 == 0) set_byte(number);
    }
    c.is(find_free() == -1, "no free record when all are taken", slots);
    c.is(!other(slots), "none behind the last", slots);
    for (int i = 0; i < slots; ++i) c.is(byte_of(kFirstNumber + i) == (i % 3 == 0), "its byte", i);
    for (int i = 0; i < slots; ++i) give_back(i);
    for (int i = 0; i < slots; ++i) c.is(!of_number(kFirstNumber + i), "gone again", i);
    c.is(find_free() == 0, "the first record, free again", 0);

    // The two sets of characters: as long as they should be, and with nobody in them but us, our horse and our spirits.
    const uintptr_t sets = peek::ptr_at(peek::global(addr::kWorldChrMan) + 0x10D90);
    const int blocks = sets ? peek::value<int>(sets + 0x140, -1) : -1;
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const auto look = [&](uintptr_t set, int room, const char* what) {
        const uintptr_t entries = man ? peek::ptr_at(man + set + 0x18) : 0;
        c.is(entries && peek::value<int>(man + set + 0x10, 0) == room, what, room);
        for (int i = players::kGamePlayers; entries && i < room; ++i) {
            const uintptr_t chr = peek::ptr_at(entries + static_cast<uintptr_t>(i) * 0x10);
            if (chr) c.is(set == 0x10F90 && peek::ptr_at(chr) != 0, what, i);
        }
    };
    look(0x10EE0, players::wide() ? players::kMaxPlayers : players::kGamePlayers, "the set of players");
    look(0x10F90, players::wide() ? players::kHelpers : 80, "the set of horses and spirits");
    const auto spirit = coop::at<bool __fastcall(const uint32_t*)>(addr::kSpiritSlot);
    for (int i = 0; blocks >= 0 && i < (players::wide() ? players::kHelpers : 80); ++i) {
        const uint32_t handle[2] = {0, static_cast<uint32_t>(blocks + 2) << 11 | static_cast<uint32_t>(i)};
        c.is(spirit(handle) == (i >= 20 && players::horse_of(i) < 0), "whose place it is", i);
    }
    LOG_INFO("[coop] players check: %d right, %d WRONG; %d records of others, %d of %d entries of the party free; %s", c.right, c.wrong, slots,
             entries_free(), partylist::entries(), players::describe().c_str());
}

// ---------------------------------------------------------------- the stand-ins
constexpr int kKindSummoned = 2, kFriend = 1;  // (the type of a white phantom)
constexpr int kBossHealth = 4000;              // who has more is left where it is
constexpr float kFar = 150;
struct One {
    uint64_t name = 0;
    double since = 0;
};
std::vector<One> g_moved;       // moved beside us, not in the party yet
std::vector<uint64_t> g_in;     // stand-ins
std::set<uint64_t> g_no_use;    // could not be taken

uintptr_t party() { return peek::ptr_at(peek::global(addr::kGameMan) + 0xD90); }
uintptr_t chr_of(uint64_t name) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &name) : 0;
}
int entry_of(uint64_t name) {
    const uintptr_t record = party();
    for (int i = 0; record && i < partylist::entries(); ++i) {
        if (peek::value<uint64_t>(record + partylist::kEntries + static_cast<uintptr_t>(i) * partylist::kEntry, ~0ull) == name) return i;
    }
    return -1;
}
// Built like a player.
bool human(uintptr_t chr) {
    const uintptr_t ask = peek::ptr_at(peek::ptr_at(chr) + 0x118);
    return ask && reinterpret_cast<bool(__fastcall*)(uintptr_t)>(ask)(chr);
}
// Rings around us, 12 to a ring and 1.5 m apart.
void put_beside_us(uintptr_t chr, size_t n, float radius) {
    alignas(16) float at[4] = {};
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(peek::player(), at);
    const int ring = static_cast<int>(n / 12);
    const float r = radius + 1.5f * static_cast<float>(ring);
    const float a = (static_cast<float>(n % 12) + 0.5f * static_cast<float>(ring)) * 6.2831853f / 12.0f;
    at[0] += r * std::cos(a);
    at[1] += 0.3f;
    at[2] += r * std::sin(a);
    coop::at<void __fastcall(uintptr_t, const float*)>(addr::kChrPut)(chr, at);
}
bool ready() { return party() && peek::player() && game::standing(); }

void dismiss() {
    int gone = 0;
    for (const uint64_t name : g_in) {
        if (entry_of(name) < 0) continue;
        coop::at<uint64_t __fastcall(uintptr_t, uint64_t, int)>(addr::kPartyDrop)(party(), name, 0);
        ++gone;
    }
    g_in.clear();
    g_moved.clear();
    g_no_use.clear();
    partylist::set_npc_test(false);
    LOG_INFO("[coop] npcs: %d out of the party", gone);
}

int g_wanted = 0, g_kind = 0;
float g_radius = 3;
void gather() {
    if (!ready()) {
        LOG_INFO("[coop] npcs: no character of ours stands in a world");
        return;
    }
    g_in.erase(std::remove_if(g_in.begin(), g_in.end(), [](uint64_t name) { return entry_of(name) < 0; }), g_in.end());
    const int more = std::min(g_wanted, partylist::entries() - 1) - static_cast<int>(g_in.size());
    if (more <= 0) return;
    partylist::set_npc_test(true);
    size_t place = g_in.size();
    int seen = 0;
    for (const testcmd::Found& f : testcmd::found()) {
        if (static_cast<int>(g_moved.size()) == more) break;
        if (!f.ins || f.ins == peek::player() || f.hp <= 0 || f.metres < 0 || f.metres > kFar || !f.name) continue;
        if (g_no_use.count(f.name) || entry_of(f.name) >= 0 || peek::max_health(f.ins, 0) > kBossHealth) continue;
        const bool man = human(f.ins);
        if ((g_kind == 1 && !man) || (g_kind == 2 && man)) continue;
        ++seen;
        put_beside_us(f.ins, place++, g_radius);
        g_moved.push_back({f.name, now()});
    }
    LOG_INFO("[coop] npcs: %d wanted, %zu there, %d characters moved beside us", g_wanted, g_in.size(), seen);
}
// A moment after the move they become friends and members.
void take_in() {
    if (g_moved.empty()) return;
    if (!ready()) return g_moved.clear();
    int refused = 0;
    for (auto it = g_moved.begin(); it != g_moved.end();) {
        if (now() - it->since < 0.5) {
            ++it;
            continue;
        }
        const uintptr_t chr = chr_of(it->name);
        if (chr) coop::at<void __fastcall(uintptr_t, int)>(addr::kSetChrType)(chr, kFriend);  // (as for a player who has come: B091A0)
        const int no_flag = 0;
        const bool in = chr && coop::at<bool __fastcall(uintptr_t, uint64_t, int, int, const int*, const int*, int, int, uint8_t, uint8_t)>(
                                   addr::kPartyAdd)(party(), it->name, kFriend, kKindSummoned, &no_flag, &no_flag, 0, 0, 0, 1);
        if (in) {
            g_in.push_back(it->name);
        } else {
            g_no_use.insert(it->name);
            ++refused;
        }
        it = g_moved.erase(it);
    }
    if (!g_moved.empty()) return;
    LOG_INFO("[coop] npcs: %zu of %d in the party, %d of its %d entries free%s", g_in.size(), g_wanted, entries_free(), partylist::entries(),
             refused ? "; some could not be taken, the next ones are tried" : "");
    if (refused && static_cast<int>(g_in.size()) < g_wanted) gather();
}
void list() {
    LOG_INFO("[coop] npclist: %zu stand-ins; %s", g_in.size(), players::describe().c_str());
    for (const uint64_t name : g_in) {
        const uintptr_t chr = chr_of(name);
        LOG_INFO("[coop] npclist: entry %d: %s, health %d of %d, %.1f m away%s", entry_of(name), !chr ? "not here" : human(chr) ? "human" : "enemy",
                 peek::health(chr, -1), peek::max_health(chr, -1), peek::metres_between(chr, peek::player()), players::has_tag(name) ? ", has a tag" : "");
    }
}

// ---------------------------------------------------------------- the frames
double g_perf_until = 0, g_last_frame = 0;
std::vector<double> g_frames;
void perf_tick() {
    if (!g_perf_until) return;
    const double t = now();
    if (g_last_frame) g_frames.push_back((t - g_last_frame) * 1000);
    g_last_frame = t;
    if (t < g_perf_until || g_frames.empty()) return;
    g_perf_until = 0;
    std::sort(g_frames.begin(), g_frames.end());
    double sum = 0;
    for (const double f : g_frames) sum += f;
    const double n = static_cast<double>(g_frames.size());
    LOG_INFO("[coop] perf: %zu stand-ins, %zu frames, mean %.2f ms (%.1f a second), 99 %% under %.2f ms, worst %.2f ms", g_in.size(), g_frames.size(),
             sum / n, 1000 * n / sum, g_frames[g_frames.size() * 99 / 100], g_frames.back());
}

}  // namespace

bool remote(const char* line, char* reply, size_t size) {
    if (!FPSU_DIAGNOSTICS) return false;
    const std::lock_guard<std::mutex> lock(g_lock);
    if (!std::strcmp(line, "players")) {
        std::snprintf(reply, size, "players: %s", players::describe().c_str());
        return true;
    }
    if (!std::strcmp(line, "players check")) {
        g_wish.check = true;
    } else if (!std::strcmp(line, "npclist")) {
        g_wish.list = true;
    } else if (!std::strncmp(line, "npcs", 4) && (!line[4] || line[4] == ' ')) {
        int n = -1;
        float r = 3;
        char kind[8] = {};
        const int got = std::sscanf(line + 4, "%d %f %7s", &n, &r, kind);
        if (got < 1 || n < 0 || r < 0.5f || r > 50) {
            std::snprintf(reply, size, "npcs N [METRES [human|enemy]]");
            return true;
        }
        g_wish.npcs = true;
        g_wish.number = n;
        g_wish.radius = r;
        g_wish.kind = !std::strcmp(kind, "human") ? 1 : !std::strcmp(kind, "enemy") ? 2 : 0;
    } else if (!std::strncmp(line, "perf", 4) && (!line[4] || line[4] == ' ')) {
        g_wish.perf = std::max(1, std::min(120, line[4] ? std::atoi(line + 5) : 10));
    } else {
        return false;
    }
    std::snprintf(reply, size, "%s: in the log", line);
    return true;
}

void tick() {
    Wish wish;
    {
        const std::lock_guard<std::mutex> lock(g_lock);
        std::swap(wish, g_wish);
    }
    perf_tick();
    if (wish.perf > 0) {
        g_frames.clear();
        g_last_frame = 0;
        g_perf_until = now() + wish.perf;
    }
    if (wish.check) check();
    if (wish.npcs) {
        g_wanted = wish.number;
        g_radius = wish.radius;
        g_kind = wish.kind;
        g_wanted ? gather() : dismiss();
    }
    take_in();
    if (wish.list) list();
}

}  // namespace coop::crowd

#else  // a release build has no test commands

namespace coop::crowd {
bool remote(const char*, char*, size_t) { return false; }
void tick() {}
}  // namespace coop::crowd

#endif
