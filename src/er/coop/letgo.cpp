// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "letgo.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

#include <windows.h>

#include "../addr.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"

namespace coop::letgo {
namespace {

constexpr uintptr_t kMemberState = 0x68, kMemberIsHost = 0x150;  // SessionMember
constexpr uintptr_t kSessionState = 0x3CC, kSessionEnds = 0x560;  // SessionSteam; the second: it is on its way out already
constexpr int kLinesAtMost = 20;  // in one minute

void (*g_session_ends)(uintptr_t, uint64_t) = nullptr;
void (*g_member_ends)(uintptr_t, uint64_t) = nullptr;
uint64_t (*g_send_away)(uintptr_t, int, const uint64_t*, int) = nullptr;
std::atomic<int> g_lines{0};
std::atomic<uint64_t> g_minute{0};

const char* meaning(uint64_t reason) {
    switch (reason) {
        case 0x8104000600000000: return "the host's end of it is gone";
        case 0x8104000700000000: return "the host has sent us away";
        case 0x8102000400000000: return "Steam is signed out";
        case 0x8104060300000000: return "another one is the host now";
        case 0x8101000100000000: return "a packet that must arrive found no room among those that wait to be sent";
        case 0x8000200500000000: return "the other end has let go";
        case 0x8000000800000000: return "more came from them than our store can hold";
        default: return (reason >> 32) == 0x81140001 ? "Steam's connection to them has failed" : "a reason this build does not know";
    }
}

// The way here through the game's code, the last call first.
std::string way() {
    void* frames[24];
    const int n = CaptureStackBackTrace(1, 24, frames, nullptr);
    std::string out;
    for (int i = 0; i < n && out.size() < 150; ++i) {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<LPCWSTR>(frames[i]), &module) ||
            reinterpret_cast<uintptr_t>(module) != image()) {
            continue;
        }
        char one[24];
        std::snprintf(one, sizeof one, " %llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(frames[i]) - image()));
        out += one;
    }
    return out;
}
bool may_tell() {
    const uint64_t minute = GetTickCount64() / 60000 + 1;
    if (g_minute.exchange(minute) != minute) g_lines = 0;
    return ++g_lines <= kLinesAtMost;
}

void hk_session_ends(uintptr_t session, uint64_t reason) {
    if (may_tell()) {
        LOG_INFO("[coop] Library: the session is let go here: %016llX, %s (its state %d%s; the game's %d, protocol %d); by%s",
                 static_cast<unsigned long long>(reason), meaning(reason), peek::value<int>(session + kSessionState, -1),
                 peek::value<uint8_t>(session + kSessionEnds, 0) ? ", on its way out already" : "", game::session_state(),
                 game::protocol_state(), way().c_str());
    }
    g_session_ends(session, reason);
}
void hk_member_ends(uintptr_t member, uint64_t reason) {
    if (may_tell()) {
        LOG_INFO("[coop] Library: %s is let go here: %016llX, %s (their state %d; the game's %d, protocol %d); by%s",
                 peek::value<uint8_t>(member + kMemberIsHost, 0) ? "the host" : "a member", static_cast<unsigned long long>(reason),
                 meaning(reason), peek::value<int>(member + kMemberState, -1), game::session_state(), game::protocol_state(),
                 way().c_str());
    }
    g_member_ends(member, reason);
}
uint64_t hk_send_away(uintptr_t manager, int number, const uint64_t* id, int how) {
    if (may_tell()) {
        LOG_INFO("[coop] Library: a member is sent away (the game's state %d, protocol %d); by%s", game::session_state(),
                 game::protocol_state(), way().c_str());
    }
    return g_send_away(manager, number, id, how);
}

template <typename Fn>
bool hook(const addr::Site& site, Fn* detour, Fn** original) {
    if (!addr::matches(site)) return false;
    *original = reinterpret_cast<Fn*>(addr::detour(site, reinterpret_cast<void*>(detour)));
    return *original != nullptr;
}

}  // namespace

bool install() {
    const bool all = hook(addr::kLibSessionEnds, &hk_session_ends, &g_session_ends) &
                     hook(addr::kLibMemberEnds, &hk_member_ends, &g_member_ends) &
                     hook(addr::kLibSendAway, &hk_send_away, &g_send_away);
    if (all) LOG_INFO("[coop] Library: the log says why somebody is let go");
    else LOG_ERROR("[coop] Library: the log does not say why somebody is let go: a hook did not go in");
    return all;
}

}  // namespace coop::letgo
