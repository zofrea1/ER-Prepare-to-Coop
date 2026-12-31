// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the others tell while our world stands still.
//
// In a cutscene none of the world's tasks runs (MoveMapStep+4B8h = 0, 50B820), so nobody reads what comes in. The session
// goes on all the same, and the others tell where they and their enemies are, 12 to 60 times a second. It all waits in the
// library's store, and when that is full, the library closes the link (2042DF0). A friend who played on while we watched a
// scene was gone after some 25 s (seen in the game, 2026-12-24).
//
// A load has the same trouble, and there the game throws such packets away as they come (CB13E0). So do we while the world
// stands still, with those two that come all the time and say where somebody is now: the next one says it anew. All else
// is kept for later (unreadstore.h): health, deaths and the like are told once, and would be wrong for good. The same when our
// game makes no frame at all.
//
// No game code in here: tests/er_unread_test.h plays it.

#include <atomic>
#include <cstdint>

namespace coop::unread {

// The place of a player (packet 1: a whole state with a running number; 4EA080 goes through all that wait and keeps the last
// one), and the places of the enemies that a player's game runs (4: 4E2A70, each written over the one before).
constexpr bool grows_old(uint32_t id) { return id == 1 || id == 4; }

class Still {
public:
    static constexpr uint32_t kNumbers = 0x80;  // the game's packet numbers are below
    static constexpr double kEach = 10.0;       // s
    static constexpr uint64_t kNoFrame = 500;   // ms
    enum class News : uint8_t { None, Began, Lasts, Ended };  // a scene, for 1 s; every kEach, whatever the reason; after either

    // In each frame, the main thread: do the world's tasks run in it?
    void world(bool runs, uint64_t ms) {
        frame_.store(ms, std::memory_order_relaxed);
        if (still_.exchange(!runs, std::memory_order_relaxed) || runs) return;
        for (auto& n : came_) n.store(0, std::memory_order_relaxed);
        dropped_.store(0, std::memory_order_relaxed);
    }
    // A packet has come (the library's thread). True: away with it.
    bool drops(uint32_t id, uint64_t ms) {
        const bool still = still_.load(std::memory_order_relaxed);
        if (!still && ms <= frame_.load(std::memory_order_relaxed) + kNoFrame) return false;
        if (id < kNumbers) came_[id].fetch_add(1, std::memory_order_relaxed);
        if (!grows_old(id)) return false;
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    // Once a frame, for the log.
    News next(double now, bool scene) {
        if (still_.load(std::memory_order_relaxed)) {
            if (since_ < 0) since_ = last_ = now;
            took_ = now - since_;
            if (now - last_ >= kEach) {
                last_ = now;
                told_ = true;
                return News::Lasts;
            }
            if (told_ || !scene || took_ < 1) return News::None;
            told_ = true;
            return News::Began;
        }
        if (since_ < 0) return News::None;
        took_ = now - since_;
        since_ = -1;
        const bool told = told_;
        told_ = false;
        return told ? News::Ended : News::None;
    }
    bool stands() const { return still_.load(std::memory_order_relaxed); }
    double took() const { return took_; }  // so long it has stood still, or did
    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }
    uint32_t came(uint32_t id) const { return came_[id].load(std::memory_order_relaxed); }  // since it began, from all

private:
    std::atomic<bool> still_{false};
    std::atomic<uint64_t> frame_{0};
    std::atomic<uint32_t> dropped_{0};
    std::atomic<uint32_t> came_[kNumbers] = {};
    double since_ = -1, last_ = 0, took_ = 0;
    bool told_ = false;
};

int install();  // returns how many hooks could not go in
void tick();

// For rests.cpp, which knows the order of the packets about the world. In each frame, for each member of the session, on the
// thread that reads: what lies unread in the library is taken out, if our game does not read now.
void look_after(uintptr_t man, uintptr_t member);
// How many of this number we have taken out and the game has still to read; they come before all that lies in the library.
uint32_t count(uintptr_t way, uint32_t id);
// The packet that the game has just read on this thread: true if it is not to have it any more (skips in unreadstore.h).
bool skip(uint32_t id, const void* packet, uint32_t size);
extern void (*gone)(uintptr_t way, uint32_t id);  // one was dropped. Under the library's lock
void answer_late(double seconds);  // diagnostics, `late SECONDS`: who asks for our data waits so long. 0: the game's own way

}  // namespace coop::unread
