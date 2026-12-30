// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "loadwaits.h"

#include <algorithm>
#include <cstdint>

#include "game.h"
#include "log.h"
#include "peek.h"

namespace coop::loadwaits {
namespace {

using peek::ptr_at;
using peek::value;

constexpr int kHosting = 3, kJoined = 6;  // the session's states

// MoveMapStep: the step that runs, and its FieldArea; that one's world, and the map where the player will stand.
constexpr uintptr_t kStep = 0x48, kField = 0xF0, kWorld = 0x10, kPlace = 0x2C;
// The world's blocks: one part in a row, the other in a tree for each area.
constexpr uintptr_t kRowCount = 0xB788, kRow = 0xB790, kRowSize = 0xB98, kAreaCount = 0xB778, kAreas = 0xB780, kAreaSize = 0xF80,
                    kAreaTree = 0xD08;
// A block: wanted, not waited for (the trees only), its state, and its description with the map's number.
constexpr uintptr_t kWanted = 0x2D, kNotWaitedFor = 0x30, kState = 0x35, kAbout = 0x8, kMap = 0x34;
constexpr uint8_t kWaits = 7, kReady = 10;  // 7: for its own files, and in a session for the answer about it
// CSSessionManager: a guest's notices of loaded blocks that have not gone out, and what is known of each block (a tree by map).
constexpr uintptr_t kOwners = 0x30, kNotices = 0x2054, kKnown = 0x38, kKnownTree = 0x10, kKnownState = 0x28;
// A node of the game's trees (std::map).
constexpr uintptr_t kLeft = 0, kParent = 8, kRight = 0x10, kIsHead = 0x19, kKey = 0x20, kPointer = 0x28;
constexpr int kMost = 512;

template <typename Fn>
void each_node(uintptr_t head, const Fn& fn) {
    const auto is_head = [](uintptr_t n) { return value<uint8_t>(n + kIsHead, 1) != 0; };
    uintptr_t n = ptr_at(head);
    for (int i = 0; i < kMost && n && !is_head(n); ++i) {
        fn(n);
        uintptr_t next = ptr_at(n + kRight);
        if (next && !is_head(next)) {
            for (uintptr_t l = ptr_at(next + kLeft); l && !is_head(l); l = ptr_at(l + kLeft)) next = l;
        } else {
            next = ptr_at(n + kParent);
            while (next && !is_head(next) && ptr_at(next + kRight) == n) {
                n = next;
                next = ptr_at(n + kParent);
            }
        }
        n = next;
    }
}

struct Blocks {
    int held = 0;     // loaded, and only the answer is missing
    int loading = 0;  // still with our own game
    int unsent = 0;   // notices that have not gone out
};

// The blocks that the running step waits for.
Blocks look(uintptr_t step) {
    Blocks b;
    const uintptr_t field = ptr_at(step + kField);  // (not there yet in a load's first steps)
    if (!field) return b;
    const int number = value<int>(step + kStep, -1);
    const uint32_t place = value<uint32_t>(field + kPlace, 0);
    const int state = game::session_state();
    const uintptr_t session = peek::global(addr::kCSSessionManager), world = ptr_at(field + kWorld);
    if (!session || !world || (state != kHosting && state != kJoined)) return b;
    uint32_t open[kMost];
    int count = 0;
    each_node(ptr_at(ptr_at(session + kKnown) + kKnownTree), [&](uintptr_t n) {
        if (count < kMost && value<int>(n + kKnownState, 1) == 0) open[count++] = value<uint32_t>(n + kKey, 0);
    });
    const auto block = [&](uintptr_t at) {
        const uint8_t now = value<uint8_t>(at + kState, kReady);
        if (!value<uint8_t>(at + kWanted, 0) || now == kReady) return;
        const uint32_t map = value<uint32_t>(ptr_at(at + kAbout) + kMap, 0);
        if (!waits_for(number, place, map)) return;
        if (now == kWaits && std::find(open, open + count, map) != open + count) {
            ++b.held;
        } else {
            ++b.loading;
        }
    };
    const uintptr_t row = ptr_at(world + kRow), areas = ptr_at(world + kAreas);
    for (int i = 0; row && i < std::min(value<int>(world + kRowCount, 0), kMost); ++i) block(row + i * kRowSize);
    for (int i = 0; areas && i < std::min(value<int>(world + kAreaCount, 0), kMost); ++i) {
        each_node(ptr_at(areas + i * kAreaSize + kAreaTree), [&](uintptr_t n) {
            const uintptr_t at = ptr_at(n + kPointer);
            if (at && !value<uint8_t>(at + kNotWaitedFor, 1)) block(at);
        });
    }
    if (state == kJoined) b.unsent = std::max(value<int>(ptr_at(session + kOwners) + kNotices, 0), 0);
    return b;
}

Load g_load;
uintptr_t g_step = 0;  // the MoveMapStep of the load that runs
bool g_answers = false;

using StepFn = void(uintptr_t);
StepFn* g_step_ends = nullptr;
void hk_step_ends(uintptr_t step) {
    const int done = value<int>(step + kStep, -1);
    g_step_ends(step);
    g_step = step;
    if (!g_load.step_done(done, game::now())) return;
    const int state = game::session_state();
    LOG_INFO("[load] A load %s took %s", state == kJoined ? "as a guest" : state == kHosting ? "as the host" : "without a session",
             g_load.line().c_str());
}

}  // namespace

bool install() {
    g_step_ends = reinterpret_cast<StepFn*>(addr::detour(addr::kLoadStepEnds, reinterpret_cast<void*>(&hk_step_ends)));
    return g_step_ends != nullptr;
}

void tick() {
    g_answers = false;
    if (!g_load.running()) return;
    const int step = value<int>(g_step + kStep, -1);
    Wait what = session_step(step) ? Wait::Others : Wait::Own;
    const Blocks b = look(g_step);
    // Only when nothing of our own is still on its way: an answer that comes meanwhile costs nothing.
    if (b.held && !b.loading) {
        what = b.unsent ? Wait::Turn : Wait::Answer;
        g_load.blocks(b.held);
    } else if (step == kLastWaitStep && !b.loading && !game::weather_awaited().empty()) {
        what = Wait::Weather;
    }
    g_load.frame(what, game::now());
    g_answers = what == Wait::Answer;
}

uintptr_t map_step() { return g_step; }
bool for_answers() { return g_answers; }

std::string blocks_held() {
    const Blocks b = g_load.running() ? look(g_step) : Blocks();
    if (!b.held) return {};
    char s[120];
    std::snprintf(s, sizeof(s), "the answers about %d blocks (%d not reported yet, %d still loading here)", b.held, b.unsent, b.loading);
    return s;
}

}  // namespace coop::loadwaits
