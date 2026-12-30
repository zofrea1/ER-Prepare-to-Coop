// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "aiwatch.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>

#include <cstring>
#include <unordered_map>

#include <windows.h>

#include "../addr.h"
#include "aiguard.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"

namespace coop::aiwatch {
namespace {

constexpr uintptr_t kHead = 0x10, kCount = 0x18, kNodeChr = 0x10;  // CSTeamAi, its list's nodes
constexpr uintptr_t kParam = 0x60;                                 // ChrIns: its NpcParam row
constexpr int kFrames = 10;

enum What : uint8_t { Add, Remove, End };
const char* name(What w) { return w == Add ? "added" : w == Remove ? "taken out" : "the list ends"; }

struct Event {
    uint64_t ms = 0;
    uintptr_t team = 0, chr = 0;
    uint32_t thread = 0;
    int param = 0;
    What what = Add;
    bool in_job = false;
    void* frames[kFrames] = {};
};
std::mutex g_lock;
Event g_ring[256];
size_t g_next = 0;
std::map<std::string, int> g_ways;  // each way a list is changed while the job runs, and how often
std::atomic<bool> g_job{false};
std::atomic<uint32_t> g_walker{0};  // the thread that goes through a list right now
std::atomic<uintptr_t> g_walked{0};
std::atomic<int> g_broken{0};
std::atomic<uint32_t> g_adds{0}, g_removes{0}, g_walks{0}, g_in_job{0}, g_most{0};  // since the last line about them
uint64_t g_told = 0;  // (main thread)

void (*g_starts)(uintptr_t, void*) = nullptr;
void (*g_awaited)(uintptr_t) = nullptr;
void (*g_walk)(uintptr_t) = nullptr;
bool (*g_add)(uintptr_t, uintptr_t) = nullptr;
void (*g_remove)(uintptr_t, uintptr_t) = nullptr;
void (*g_ends)(uintptr_t) = nullptr;

std::string way(void* const* frames) {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&name), &self);
    std::string out;
    for (int i = 0; i < kFrames && frames[i]; ++i) {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<LPCWSTR>(frames[i]), &module)) {
            continue;
        }
        const bool game = reinterpret_cast<uintptr_t>(module) == image();
        if (!game && module != self) continue;
        char one[32];
        std::snprintf(one, sizeof one, " %s%llX", game ? "" : "ours+",
                      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(frames[i]) - reinterpret_cast<uintptr_t>(module)));
        out += one;
    }
    return out;
}

void note(What what, uintptr_t team, uintptr_t chr) {
    Event e;
    e.ms = GetTickCount64();
    e.team = team;
    e.chr = chr;
    e.thread = GetCurrentThreadId();
    e.param = chr ? peek::value<int>(chr + kParam, 0) : 0;
    e.what = what;
    e.in_job = g_job;
    CaptureStackBackTrace(2, kFrames, e.frames, nullptr);
    const bool walked = g_walked == team && g_walker != e.thread;
    int times = 0;
    std::string by;
    if (e.in_job && g_walker != e.thread) by = way(e.frames);
    {
        const std::lock_guard lock(g_lock);
        g_ring[g_next++ % 256] = e;
        if (!by.empty()) times = ++g_ways[by];
    }
    ++(what == Add ? g_adds : g_removes);
    if (e.in_job) ++g_in_job;
    if (what == End) {
        LOG_INFO("[ai] A list ends%s: %llX with %llu; by%s", e.in_job ? " while the AI job runs" : "", static_cast<unsigned long long>(team),
                 static_cast<unsigned long long>(peek::value<uint64_t>(team + kCount, 0)), way(e.frames).c_str());
    }
    if (walked) {
        LOG_ERROR("[ai] A list is changed WHILE the AI goes through it: list %llX, character %d %s; by%s",
                  static_cast<unsigned long long>(team), e.param, name(what), by.c_str());
    } else if (times && (times <= 3 || times % 100 == 0)) {
        LOG_INFO("[ai] A list is changed while the AI job runs (%d times this way): list %llX, character %d %s; by%s", times,
                 static_cast<unsigned long long>(team), e.param, name(what), by.c_str());
    }
}

// The last changes of this list, the newest first.
void tell(uintptr_t team) {
    const std::lock_guard lock(g_lock);
    const uint64_t now = GetTickCount64();
    int told = 0;
    for (size_t i = 0; i < 256 && i < g_next && told < 30; ++i) {
        const Event& e = g_ring[(g_next - 1 - i) % 256];
        if (e.team != team) continue;
        ++told;
        LOG_INFO("[ai]   %.3f s ago: character %d (%llX) %s, thread %u%s; by%s", static_cast<double>(now - e.ms) / 1000.0, e.param,
                 static_cast<unsigned long long>(e.chr), name(e.what), e.thread, e.in_job ? ", while the job ran" : "",
                 way(e.frames).c_str());
    }
    if (!told) LOG_INFO("[ai]   no change of this list among the last %zu", g_next < 256 ? g_next : size_t{256});
}

// Every list that lives, as it stood when it was last whole. A change of a list holds the lock, so a look never meets half of one.
struct Good {
    uint64_t ms = 0, count = 0;
    const char* where = "";
    uintptr_t head = 0;
    uint64_t team[10] = {}, around[16] = {};  // the bytes of the team; of the head, from 40h before it
    bool broken = false;
};
std::recursive_mutex g_lists_lock;
std::unordered_map<uintptr_t, Good> g_lists;

void look(uintptr_t team, uintptr_t head, uint64_t* of_team, uint64_t* around) {
    for (int i = 0; i < 10; ++i) of_team[i] = peek::value<uint64_t>(team + i * 8, 0xBADBADBADBAD);
    for (int i = 0; i < 16; ++i) around[i] = peek::value<uint64_t>(head - 0x40 + i * 8, 0xBADBADBADBAD);
}
void tell_bytes(const char* what, const uint64_t* was, const uint64_t* is, int n, int from) {
    for (int i = 0; i < n; ++i) {
        LOG_INFO("[ai]   %s %+04Xh: %016llX, before %016llX%s", what, from + i * 8, static_cast<unsigned long long>(is[i]),
                 static_cast<unsigned long long>(was[i]), is[i] == was[i] ? "" : "  <-- changed");
    }
}
// False: it is broken, and has been told of with what stood there before.
bool look_at(uintptr_t team, Good* g, const char* where) {
    size_t good = 0;
    uintptr_t bad = 0;
    uint64_t count = 0;
    if (aiguard::whole(team, &good, &bad, &count)) {
        g->ms = GetTickCount64();
        g->where = where;
        g->count = count;
        g->head = peek::ptr_at(team + kHead);
        g->broken = false;
        look(team, g->head, g->team, g->around);
        return true;
    }
    if (g->broken) return false;
    g->broken = true;
    if (g_broken++ >= 5) return false;
    LOG_ERROR("[ai] The list %llX is broken, seen %s: %zu of %llu nodes are whole, then %llX. It was whole %.3f s ago, %s, with %llu",
              static_cast<unsigned long long>(team), where, good, static_cast<unsigned long long>(count),
              static_cast<unsigned long long>(bad), g->ms ? static_cast<double>(GetTickCount64() - g->ms) / 1000.0 : -1.0, g->where,
              static_cast<unsigned long long>(g->count));
    uint64_t of_team[10], around[16];
    look(team, g->head ? g->head : peek::ptr_at(team + kHead), of_team, around);
    tell_bytes("team", g->team, of_team, 10, 0);
    tell_bytes("head", g->around, around, 16, -0x40);
    tell(team);
    return false;
}

void hk_starts(uintptr_t area, void* time) {
    check("as the AI job begins");
    g_job = true;
    g_starts(area, time);
}
void hk_awaited(uintptr_t area) {
    g_awaited(area);
    g_job = false;
    check("as the AI job has ended");
    // That the watch itself is alive: what it has seen, every 20 s.
    const uint64_t now = GetTickCount64();
    if (now - g_told < 20000) return;
    g_told = now;
    LOG_INFO("[ai] In 20 s: %u added, %u taken out or ended, %u of them while the job ran; %u walks, the longest list %u", g_adds.exchange(0),
             g_removes.exchange(0), g_in_job.exchange(0), g_walks.exchange(0), g_most.exchange(0));
}

void hk_walk(uintptr_t team) {
    {
        const std::lock_guard lock(g_lists_lock);
        Good& g = g_lists[team];
        if (look_at(team, &g, "before the AI goes through it") && g.count > g_most) g_most = static_cast<uint32_t>(g.count);
    }
    g_walker = GetCurrentThreadId();
    g_walked = team;
    ++g_walks;
    g_walk(team);  // (also through a broken one: the crash leaves the whole memory, with TestFullDump)
    g_walked = 0;
    g_walker = 0;
}

bool hk_add(uintptr_t team, uintptr_t chr) {
    note(Add, team, chr);
    const std::lock_guard lock(g_lists_lock);
    return g_add(team, chr);
}
void hk_remove(uintptr_t team, uintptr_t chr) {
    note(Remove, team, chr);
    const std::lock_guard lock(g_lists_lock);
    g_remove(team, chr);
}
void hk_ends(uintptr_t team) {
    note(End, team, 0);
    const std::lock_guard lock(g_lists_lock);
    g_lists.erase(team);
    g_ends(team);
}

template <typename Fn>
bool hook(const addr::Site& site, Fn* detour, Fn** original) {
    if (!addr::matches(site)) return false;
    *original = reinterpret_cast<Fn*>(addr::detour(site, reinterpret_cast<void*>(detour)));
    return *original != nullptr;
}

}  // namespace

void check(const char* where) {
    const std::lock_guard lock(g_lists_lock);
    for (auto& [team, g] : g_lists) look_at(team, &g, where);
}

bool install() {
    const bool all = hook(addr::kTeamAdd, &hk_add, &g_add) & hook(addr::kTeamRemove, &hk_remove, &g_remove) &
                     hook(addr::kTeamEnds, &hk_ends, &g_ends) & hook(addr::kAiJobStarts, &hk_starts, &g_starts) &
                     hook(addr::kAiJobAwaited, &hk_awaited, &g_awaited) & hook(addr::kTeamWalk, &hk_walk, &g_walk);
    if (all) LOG_INFO("[ai] The lists of the areas' AI are watched");
    else LOG_ERROR("[ai] The lists of the areas' AI are NOT watched: a hook did not go in");
    return all;
}

}  // namespace coop::aiwatch
