// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a boss's music, only for the players who have come into its room.
//
// The game goes by the boss's music when it says "in combat": the map stays shut, and nothing of ours travels. Its script
// (common event 9005822) starts the music for a visitor once that visitor has walked through the fog door, and stops it when
// the boss is dead; everybody else hears it no more after the load that ends a lost fight. Our guests count as the owner of
// the world in that script, and for the owner it asks for the fight alone. So a teammate's fight would start the music also
// for one who stands outside, and when the fight is lost and only the others load, it would never end there.
// Here the script's order to start waits until our player stands in the room (bossrooms.h).
#include <cstdint>
#include <map>

namespace coop::bossmusic {

// What the script has ordered and the game has not been told yet. By the fight's flag (31032805), which names the room.
class Held {
public:
    // The script's order: `state` 0 starts it, 1 and 2 are its later parts, below 0 it ends. True: the game does it now.
    bool order(uint32_t fight, uint32_t music, int32_t state, bool came_in) {
        const auto h = held_.find(fight);
        if (came_in || (state < 0 && h == held_.end())) {
            if (h != held_.end()) held_.erase(h);
            return true;
        }
        if (state < 0) {
            held_.erase(h);  // it was never heard here
        } else {
            held_[fight] = {music, state};
        }
        return false;
    }
    // Each frame: `came_in(fight)`, and `play(fight, music, state)` for what has waited for it.
    template <class CameIn, class Play>
    void tick(CameIn came_in, Play play) {
        for (auto h = held_.begin(); h != held_.end();) {
            if (came_in(h->first)) {
                play(h->first, h->second.music, h->second.state);
                h = held_.erase(h);
            } else {
                ++h;
            }
        }
    }
    void clear() { held_.clear(); }  // the scripts begin again
    bool empty() const { return held_.empty(); }

private:
    struct Order {
        uint32_t music;
        int32_t state;
    };
    std::map<uint32_t, Order> held_;
};

// After dearxan. When it does not go in, the log says so, a teammate's fight is heard by all as before, and the co-op goes on.
void install();
void tick();
void scripts_begin_again();  // the world is put back (a rest)

}  // namespace coop::bossmusic
