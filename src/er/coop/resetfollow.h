// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the resets of the world in an invader's game. It has no part in the rests (teamlogic.h) and is asked nothing, but
// the players around it put their worlds back, and each of their games says so behind the last thing it has sent about the old
// one: the marker, with the reset's number (rests.cpp). At the first of a number the invader's game puts its world back too,
// or enemies that have risen for everybody would lie dead in it, and be told to others as dead for the blocks it owns. What a
// player's game sends about the enemies counts again from their own marker on. No game code: tests/er_resetfollow_test.h.

#include <algorithm>
#include <cstdint>
#include <map>

namespace coop::rests {

class ResetFollow {
public:
    static constexpr double kMarkerWait = 3;  // (as in teamlogic.h)

    // This player's marker has come: their world is as new as reset `n`.
    void marker(uint64_t from, uint32_t n) {
        uint32_t& m = marked_[from];
        m = std::max(m, n);
        wanted_ = std::max(wanted_, n);
    }
    // Each frame; `can`: we stand in the world, and nothing is under way. True: our world is put back now. (Also after a load
    // that came between: the world is new then, but not everybody's marker is here yet.)
    bool begins(bool can, double now) {
        if (!can || wanted_ <= done_) return false;
        done_ = wanted_;
        at_ = now;
        return true;
    }
    // What this player's game sends about the enemies comes from before the reset that we have done.
    bool stale(uint64_t from, double now) const {
        if (!done_ || now - at_ >= kMarkerWait) return false;
        const auto m = marked_.find(from);
        return m == marked_.end() || m->second < done_;
    }

private:
    std::map<uint64_t, uint32_t> marked_;
    uint32_t wanted_ = 0, done_ = 0;
    double at_ = -1e9;
};

}  // namespace coop::rests
