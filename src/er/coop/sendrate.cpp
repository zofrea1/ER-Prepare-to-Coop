// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "sendrate.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "rules.h"

namespace coop::sendrate {
namespace {

constexpr uintptr_t kClock = 0x1CC;                      // CSSessionManager+: float, s
constexpr float kReady = 0.1f;                           // (the game asks for 0.067)
constexpr uintptr_t kNetHandle = 0x70;                   // ChrIns+: u32[2]
constexpr uintptr_t kModules = 0x190, kPhysics = 0x68;   // ChrIns+, its modules+
constexpr uintptr_t kFacing = 0x50, kPlace = 0x70;       // the physics+: float[4], float[3]

using ClockFn = void(__fastcall*)(uintptr_t, float);
ClockFn g_clock = nullptr;
bool g_places = false;

std::atomic<int> g_rate{0};      // in use, 0: the game's own
std::atomic<int> g_test{0};
std::atomic<bool> g_all{false};
std::atomic<uint32_t> g_frames{0}, g_sent{0}, g_told{0}, g_left_out{0};  // since the log's last line

void __fastcall hk_clock(uintptr_t session, float dt) {
    static Due due;
    g_clock(session, dt);
    const int rate = g_rate.load(std::memory_order_relaxed);
    if (!rate || !(dt > 0)) return;
    // What the game has just done with it stands on our word of the frame before: at kReady it has put it and the slower
    // clocks that were ready back to 0.
    const bool now = due.frame(dt, rate);
    *reinterpret_cast<float*>(session + kClock) = now ? kReady : 0.0f;  // (the game has just written there)
    g_frames.fetch_add(1, std::memory_order_relaxed);
    if (now) g_sent.fetch_add(1, std::memory_order_relaxed);
}

std::mutex g_lock;  // g_moved: the game's round, and our tick
Moved g_moved;

bool told_now(uint64_t who, const Moved::Pose& pose) {
    const std::lock_guard<std::mutex> lock(g_lock);
    return g_moved.tell(who, pose, game::now());
}
size_t known(bool forget) {
    const std::lock_guard<std::mutex> lock(g_lock);
    const size_t n = g_moved.known();
    if (forget || n > 4000) g_moved.clear();  // (a long evening's travels)
    return n;
}

bool __fastcall place_sent_if(uintptr_t chr) {
    if (!coop::at<bool __fastcall(uintptr_t)>(addr::kRunsChr)(chr)) return false;
    if (!g_rate.load(std::memory_order_relaxed)) return true;
    const uintptr_t body = peek::ptr_at(peek::ptr_at(chr + kModules) + kPhysics);
    Moved::Pose pose;
    const bool tell = g_all || !body || !coop::read(body + kPlace, pose.at, 12) || !coop::read(body + kFacing, pose.at + 3, 16) ||
                      told_now(peek::value<uint64_t>(chr + kNetHandle, 0), pose);
    (tell ? g_told : g_left_out).fetch_add(1, std::memory_order_relaxed);
    return tell;
}

}  // namespace

bool install() {
    g_clock = reinterpret_cast<ClockFn>(addr::detour(addr::kSendClock, reinterpret_cast<void*>(&hk_clock)));
    if (!g_clock) LOG_ERROR("[coop] Network updates: the sending clock was not hooked: %s; the game's own rate holds", last_error());
    g_places = addr::matches(addr::kPlaceSentIf) &&
               coop::redirect_call(addr::kPlaceSentIf, addr::kRunsChr, reinterpret_cast<const void*>(&place_sent_if));
    if (!g_places) LOG_ERROR("[coop] Network updates: eldenring.exe+%X is not the expected game code; enemies that stand are sent too",
                             static_cast<unsigned>(addr::kPlaceSentIf.rva));
    return g_clock && g_places;
}

void tick(int rate) {
    if (peek::half_moved()) {
        const std::lock_guard<std::mutex> lock(g_lock);
        g_moved.world_moves(game::now());
    }
    static double said = 0;
    const int test = g_test;
    if (test) rate = test;
    rate = !g_clock || rate <= kGames ? 0 : std::min(rate, kMost);
    if (rate != g_rate) {
        g_rate = rate;
        known(true);
        if (rate) {
            LOG_INFO("[coop] Network updates: %d a second from here", rate);
        } else {
            LOG_INFO("[coop] Network updates: the game's own rate from here");
        }
        g_frames = g_sent = g_told = g_left_out = 0;
        said = game::now();
    }
    if (!rate || game::now() - said < 60) return;
    const double s = game::now() - said;
    said = game::now();
    LOG_INFO("[coop] Network updates, last minute: %.1f a second at %.0f frames, %.0f places of enemies a second, %.0f left out because they stood; %zu known",
             g_sent.exchange(0) / s, g_frames.exchange(0) / s, g_told.exchange(0) / s, g_left_out.exchange(0) / s, known(false));
}

bool speed_of(uint64_t who, float to[3]) {
    const std::lock_guard<std::mutex> lock(g_lock);
    return g_moved.speed(who, game::now(), to);
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "sendrate", 8) != 0 || (line[8] && line[8] != ' ')) return false;
    int n = 0;
    if (std::sscanf(line + 8, " all %d", &n) == 1) {
        g_all = n != 0;
    } else if (std::sscanf(line + 8, " %d", &n) == 1) {
        g_test = n;
    }
    std::snprintf(reply, size, "sendrate: %d in use (0: the game's), test %d, who stands %s", g_rate.load(), g_test.load(), g_all ? "too" : "left out");
    return true;
}

}  // namespace coop::sendrate
