// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the story's own invaders (Recusant Henricus, Bloody Finger Nerijus) for a friend who walks alone. In every player's
// game the script asks whether its own player has come to the place, and leaves the invader's sign there, which answers itself. But
// the game takes no sign from who is in another's world: until the host came to the same place, nobody invaded. So a friend's
// game passes the script's request on to the host's, and that one does what its own script would: it alone calls, and the game
// lets each invader come once, whoever is there first. From there on everything is as when the host had been there.
//
// The invader's character must be loaded in the host's game. If the host is too far away for that, nobody comes; the friend's
// script asks again as long as they are there.
// This file holds the rules without the game (tests/er_summonlist_test.h).

#include <cstdint>
#include <map>

namespace coop::intruders {

// The types of a sign that belong to an invader of the story's (3B18230). They answer themselves.
constexpr bool invades(uint8_t sign_type) { return sign_type >= 0x15 && sign_type <= 0x17; }

// What a script asks for: EMEVD 2003[25].
struct Call {
    uint8_t type = 0;
    uint32_t entity = 0, region = 0;  // who comes, and where
    uint32_t on = 0, off = 0;         // the flags for "is here" and "has gone"
    uint32_t map = 0;
    uint8_t bounds = 0;
};
// What a friend sends is looked at before the game gets it.
constexpr bool sound(const Call& c) {
    return invades(c.type) && c.entity >= 10000000 && c.region >= 10000000 && c.on >= 10000000 && c.off >= 10000000 && c.on != c.off &&
           c.bounds <= 1;
}

// A friend's script asks once a second or more often. The host hears it less often.
class Asks {
public:
    bool due(uint32_t entity, double now) {
        const auto it = last_.find(entity);
        if (it != last_.end() && now >= it->second && now - it->second < kEach) return false;
        last_[entity] = now;
        return true;
    }
    void clear() { last_.clear(); }

private:
    static constexpr double kEach = 2;
    std::map<uint32_t, double> last_;
};

// The host's game, for a friend's request.
enum class Do : uint8_t { Call, Nothing, Far };  // Nothing: the friend's script asks again
struct Asked {
    bool standing = false;  // the host stands in their own world: no load, no fight in a person's world
    bool here = false;      // the invader is called, or has come, or has been sent home until the next rest
    bool loaded = false;    // the character and the place are in the host's game
};
constexpr Do next(const Asked& a) { return !a.standing || a.here ? Do::Nothing : a.loaded ? Do::Call : Do::Far; }

int install();  // from rules::install. How many of its hooks did not go in
void tick();    // each frame, the game's main thread

}  // namespace coop::intruders
