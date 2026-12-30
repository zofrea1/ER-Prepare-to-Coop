// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "aiguard.h"

#include <atomic>

#include <windows.h>

#include "../addr.h"
#include "aiwatch.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"

namespace coop::aiguard {
namespace {

constexpr uintptr_t kList = 0x8, kHead = 0x10, kCount = 0x18;  // CSTeamAi
// The code that goes through the list, by its length.
constexpr uintptr_t kUpdateSize = 0x5E, kAlertSize = 0x75F, kWalkSize = 0x19D;

void(__fastcall* g_update)(uintptr_t, float) = nullptr;
std::atomic<bool> g_break{false};
std::atomic<uintptr_t> g_broken_by_us{0};
std::atomic<int> g_mended{0};

struct Found {
    uintptr_t at = 0;  // the code, from the image's start
    size_t good = 0;
    uintptr_t bad = 0;
    uint64_t count = 0;
};

int is_it(const EXCEPTION_POINTERS* info, uintptr_t team, Found* f) {
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t at = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    const auto in = [at](const auto& site, uintptr_t size) { return at >= coop::va(site) && at < coop::va(site) + size; };
    if (!in(addr::kTeamUpdate, kUpdateSize) && !in(addr::kTeamAlert, kAlertSize) && !in(addr::kTeamWalk, kWalkSize)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (whole(team, &f->good, &f->bad, &f->count)) return EXCEPTION_CONTINUE_SEARCH;
    // (Our tests want the crash, for its dump. Not where they have broken the list themselves.)
    if (aiwatch::kOn && g_broken_by_us != team) return EXCEPTION_CONTINUE_SEARCH;
    f->at = at - image();
    return EXCEPTION_EXECUTE_HANDLER;
}

bool update(uintptr_t team, float seconds, Found* f) {
    __try {
        g_update(team, seconds);
        return true;
    } __except (is_it(GetExceptionInformation(), team, f)) {
        return false;
    }
}

void __fastcall hk_update(uintptr_t team, float seconds) {
    if (g_break && peek::value<uint64_t>(team + kCount, 0) && g_break.exchange(false)) {
        const uint64_t three = 3;  // (what stood there)
        g_broken_by_us = team;
        coop::write(peek::ptr_at(team + kHead), &three, sizeof(three));
        LOG_INFO("[cmd] aibreak: the list %llX is broken now", static_cast<unsigned long long>(team));
    }
    Found f;
    if (update(team, seconds, &f)) return;
    g_broken_by_us = 0;
    // What is left of it stays where it is: nobody knows whose memory that is now. (Nobody else is at the list while this job runs.)
    const uintptr_t head = coop::at<uintptr_t __fastcall(uintptr_t, uintptr_t, uintptr_t)>(addr::kTeamListMake)(team + kList, 0, 0);
    const uint64_t none = 0;
    const bool mended = head && coop::write(team + kHead, &head, sizeof(head)) && coop::write(team + kCount, &none, sizeof(none));
    if (++g_mended > 20) return;
    LOG_ERROR("[ai] An area's list of characters was broken (list %llX: %zu of %llu whole, then %llX; at eldenring.exe+%llX): %s",
              static_cast<unsigned long long>(team), f.good, static_cast<unsigned long long>(f.count),
              static_cast<unsigned long long>(f.bad), static_cast<unsigned long long>(f.at),
              mended ? "it begins anew. The enemies there act each for themselves until the area is loaded again"
                     : "it could NOT begin anew; the area's AI is left out");
}

}  // namespace

bool whole(uintptr_t team, size_t* good, uintptr_t* bad, uint64_t* count) {
    const uintptr_t head = peek::ptr_at(team + kHead);
    *count = peek::value<uint64_t>(team + kCount, 0);
    *good = 0;
    *bad = head;
    if (!head || *count > 100000) return false;
    uintptr_t before = head;
    for (;;) {
        const uintptr_t node = peek::ptr_at(before);
        *bad = node;
        if (node == head) return *good == *count;
        if (!node || peek::ptr_at(node + 8) != before || ++*good > *count) return false;
        before = node;
    }
}

void break_one() { g_break = true; }

bool install() {
    if (!addr::matches(addr::kTeamUpdate) || !addr::matches(addr::kTeamAlert) || !addr::matches(addr::kTeamWalk) ||
        !addr::matches(addr::kTeamListMake)) {
        LOG_ERROR("[ai] HOOK NOT IN: a broken list of an area's AI ends the game, as without the co-op");
        return false;
    }
    g_update = reinterpret_cast<decltype(g_update)>(addr::detour(addr::kTeamUpdate, reinterpret_cast<void*>(&hk_update)));
    return g_update != nullptr;
}

}  // namespace coop::aiguard
