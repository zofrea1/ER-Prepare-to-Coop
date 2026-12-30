// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Elden Ring: the two objects that encrypt and decrypt a session's packets outlive the session. The session manager makes them
// (+240h, +248h) and hands them to the network library, whose connections use them on a thread of their own (CB4F00). The game's
// abort (CB69B0) deletes both first and only then has the library close the connections: a packet that comes in between is decrypted
// by an object that is gone, and the game ends (a pure call, 2646B4D; two PCs, 2026-12-27). The game itself aborts a session after
// everybody has left in good order; ours can end at any moment, with players still sending.
namespace coop::crypters {

constexpr double kOutlive = 30;  // seconds; the library has closed the connections within one of its own rounds

// What was put aside, and when.
class Aside {
public:
    void put(uintptr_t object, double now) {
        if (object) kept_.push_back({object, now});
    }
    // Hands out one whose time is over, 0: none.
    uintptr_t next(double now) {
        if (kept_.empty() || now - kept_.front().at < kOutlive) return 0;
        const uintptr_t object = kept_.front().object;
        kept_.erase(kept_.begin());
        return object;
    }
    size_t count() const { return kept_.size(); }

private:
    struct One {
        uintptr_t object;
        double at;
    };
    std::vector<One> kept_;
};

bool install();  // without it a session that ends in the middle of its packets can end the game, as before
void tick();
// Tests: the next abort deletes them at once, as the game does.
void as_the_game_once();

}  // namespace coop::crypters
