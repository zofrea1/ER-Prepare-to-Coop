// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The host's Finger Severer (severer.h). Read in the game's code of 2.7.2.0 (er-port/map-ui.md 9.3): the item's menu
// (7C3DE0 opens it, 7C3820 waits for it), its effect in the player's update (65BC30), the menu's list (865540, 865A30)
// and what a choice in it does (9FB6D0).
#include "severer.h"

#include "../addr.h"
#include "hook.h"
#include "partylist.h"
#include "peek.h"
#include "rules.h"
#include "text.h"

#include "lang.h"
#include "log.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace coop::severer {

namespace {

// The party record's entries (map-ui.md 9.1): 30h each, from +28h (six; more: partylist.h), a character's handle first, then what
// it is.
constexpr int kEntries = partylist::kWide;
constexpr uintptr_t kEntry = 0x28, kEntrySize = 0x30, kEntryKind = 0x8;
constexpr int kKindPlayer = 1, kKindSummoned = 2;
constexpr uint64_t kNobody = ~0ull;
constexpr uintptr_t kPartyOfGameMan = 0xD90;
constexpr uintptr_t kEffects = 0x178;  // ChrIns: its effects

using AwayFn = bool __fastcall(uintptr_t record);
using ListFn = bool(__fastcall*)(uint64_t* handles, int count);
using SendFn = void(__fastcall*)(uintptr_t record, uint64_t handle, int by_menu);
using ScriptFn = void(__fastcall*)(uintptr_t script, uintptr_t proxy, const uint8_t* data);

ListFn g_list = nullptr;
SendFn g_send = nullptr;
ScriptFn g_kicked = nullptr;
std::atomic<bool> g_all{false};  // the item's three calls are in, all of them

// The game's main thread only, as everything below.
bool g_closing_question = false;  // the item was chosen and asks the host's question, until it is chosen again
bool g_test_npc = false;
int g_asked = 0, g_used = 0, g_menus = 0, g_left_out = 0, g_not_sent = 0, g_not_taken = 0;

// A session of ours, up to its last moment: also while it is being left.
bool ours() { return rules::state().active && !rules::state().invader; }
bool ours_as_host() { return rules::together() && rules::state().host; }

uintptr_t party() {
    const uintptr_t man = peek::global(addr::kGameMan);
    return man ? peek::ptr_at(man + kPartyOfGameMan) : 0;
}
int kind_of(uint64_t handle) {
    const uintptr_t record = party();
    for (int i = 0; record && i < partylist::entries(); ++i) {
        const uintptr_t entry = record + kEntry + i * kEntrySize;
        if (peek::value<uint64_t>(entry, kNobody) == handle) return peek::value<int>(entry + kEntryKind, 0);
    }
    return 0;
}

// The co-operators the game would list, without the players among them: the characters of the game's own that are summoned.
// All of them are asked for: the game stops at the third, which may be before the one that matters.
int summoned(uint64_t (&out)[kEntries], int* players) {
    uint64_t all[kEntries];
    for (uint64_t& h : all) h = kNobody;
    g_list(all, partylist::entries());
    int n = 0;
    *players = 0;
    for (const uint64_t h : all) {
        if (h == kNobody) continue;
        if (kind_of(h) == kKindSummoned) {
            out[n++] = h;
        } else {
            ++*players;
        }
    }
    return n;
}
bool someone_summoned() {
    uint64_t who[kEntries];
    int players = 0;
    return g_test_npc || summoned(who, &players) > 0;
}

// ---------------------------------------------------------------- the guards
bool __fastcall hk_list(uint64_t* handles, int count) {
    if (!ours() || !handles || count <= 0) return g_list(handles, count);
    uint64_t who[kEntries];
    int players = 0;
    const int n = summoned(who, &players);
    for (int i = 0; i < count; ++i) handles[i] = i < n ? who[i] : kNobody;
    g_left_out += players;
    LOG_INFO("[coop] Finger Severer: the game's menu lists %d summoned character%s; %d player%s left out", n, n == 1 ? "" : "s",
             players, players == 1 ? "" : "s");
    return n > 0;
}
void __fastcall hk_send(uintptr_t record, uint64_t handle, int by_menu) {
    if (by_menu && ours() && kind_of(handle) != kKindSummoned) {
        ++g_not_sent;
        LOG_INFO("[coop] Finger Severer: a player was chosen to be sent home: not done, nobody is sent out of our session");
        return;
    }
    g_send(record, handle, by_menu);
}
void __fastcall hk_kicked(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    if (ours()) {
        ++g_not_taken;
        LOG_INFO("[coop] Finger Severer: event 4044, player %d is to be sent home: not taken in our session",
                 peek::value<int>(reinterpret_cast<uintptr_t>(data) + 0x14, -1));
        return;
    }
    g_kicked(script, proxy, data);
}

// ---------------------------------------------------------------- the item's own way
bool away(uintptr_t record) { return coop::at<AwayFn>(addr::kPartyAway)(record); }

// The item was chosen: the menu, or the question?
bool __fastcall on_open(uintptr_t record) {
    const bool game = away(record);
    g_closing_question = false;
    if (!game && g_all.load(std::memory_order_acquire) && ours_as_host()) {
        g_closing_question = !someone_summoned();
        ++(g_closing_question ? g_asked : g_menus);
        LOG_INFO(g_closing_question ? "[coop] Finger Severer: the host is asked whether the world is to be closed"
                                    : "[coop] Finger Severer: the game's own menu (a character of the game's is summoned)");
    }
    text::set_leave_question(g_closing_question ? tr(L"Close your world for everybody?\nAll other players return to their own worlds.")
                                                : nullptr);
    return game || g_closing_question;
}
// It waits for the answer: of the one that was opened, whatever has changed since.
bool __fastcall on_wait(uintptr_t record) { return away(record) || g_closing_question; }
// The answer was yes, and the item has been used. Only the question leads here: the menu does not use the item. The game
// asks for every player's character it updates, and an effect may show on the copy of a teammate too: in our session the
// item is each player's own, so only our own character's effect counts, for a guest as well.
bool own_effect() {
    const uintptr_t me = peek::player();
    const uintptr_t effects = me ? peek::ptr_at(me + kEffects) : 0;
    return effects && coop::at<bool __fastcall(uintptr_t)>(addr::kHasLeaveEffect)(effects);
}
bool __fastcall on_used(uintptr_t record) {
    if (ours() && !own_effect()) return false;
    if (away(record)) return true;
    if (!g_all.load(std::memory_order_acquire) || !ours_as_host()) return false;
    ++g_used;
    return true;  // OnLeaveMagic, and with it rules.cpp's hk_leave_item
}

bool guard(const addr::Site& site, void* hook, void** original) { return rules::detour(site, hook, original); }
bool call(const addr::Site& site, AwayFn* fn) {
    if (coop::redirect_call(site, addr::kPartyAway, reinterpret_cast<const void*>(fn))) return true;
    LOG_ERROR("[coop] Finger Severer: %s was not changed: %s; in the host's hand the item opens the game's menu, without our "
              "players",
              site.name, coop::last_error());
    return false;
}

}  // namespace

int install() {
    int failed = 0;
    failed += !guard(addr::kSendHomeList, reinterpret_cast<void*>(&hk_list), reinterpret_cast<void**>(&g_list));
    failed += !guard(addr::kSendHome, reinterpret_cast<void*>(&hk_send), reinterpret_cast<void**>(&g_send));
    failed += !guard(addr::kOnKickOut, reinterpret_cast<void*>(&hk_kicked), reinterpret_cast<void**>(&g_kicked));
    if (failed) return failed;

    for (const addr::Site* site : {&addr::kSeverOpen, &addr::kSeverWait, &addr::kSeverUsed}) {
        if (addr::matches(*site)) continue;
        LOG_ERROR("[coop] Finger Severer: the code at %s is not the expected one; in the host's hand the item opens the game's "
                  "menu, without our players",
                  site->name);
        return 0;
    }
    // Each of the three gives the game's own answer until all are in.
    if (call(addr::kSeverUsed, &on_used) && call(addr::kSeverWait, &on_wait) && call(addr::kSeverOpen, &on_open)) {
        g_all.store(true, std::memory_order_release);
        LOG_INFO("[coop] Finger Severer: in the host's hand it closes the world");
    }
    return 0;
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "severer", 7) != 0 || (line[7] && line[7] != ' ')) return false;
    if (std::strncmp(line + 7, " npc ", 5) == 0) g_test_npc = std::atoi(line + 12) != 0;
    std::snprintf(reply, size,
                  "severer: %s; the host was asked %d times, used it %d times, got the game's menu %d times%s; players left out "
                  "of the menu %d, not sent home %d, events not taken %d",
                  g_all.load() ? "ours" : "THE GAME'S", g_asked, g_used, g_menus, g_test_npc ? " (npc: test)" : "", g_left_out,
                  g_not_sent, g_not_taken);
    return true;
}

}  // namespace coop::severer
