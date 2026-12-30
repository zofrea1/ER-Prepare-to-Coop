// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Crimson Blossom, the price of a death in a session (DeathDebuffs, each player's own setting), as in the other
// editions. Each death of our own puts one into our bag, up to five, and each takes a tenth of our most health. A death costs
// none when the team has beaten a boss while we were down, when the world has been put back meanwhile, and in a fight at a sign.
// All of them wither when the world starts over by anybody's rest, when the whole team has fallen (while an invader is there the
// world stays as it is: they wither all the same, and that death costs none), and when the session ends; the health they took
// comes back. The Death Knell's price is one too, whatever the setting says. An invader gets none.
//
// The number in the bag is the count: it stands through every load and lies in our own save. What lowers the health is an effect
// of our own character in our game alone, made from the game's own row for a tenth less (500135, with its picture under the
// health bar): the game counts the health with it as with any other, and tells the others how much we have and can have.
//
// The rule has no game code: tests/er_blossoms_test.h plays it.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace coop::blossoms {

constexpr int kMost = 5;
constexpr float rate(int held) { return static_cast<float>(10 - (held < 0 ? 0 : held > kMost ? kMost : held)) / 10.0f; }

struct Seen {
    double now = 0;
    bool stands = false;     // alive in a loaded world, and nothing is about to take us out of it or to put it back
    bool session = false;    // in a session, as its host or a guest
    bool pays = true;        // DeathDebuffs
    uint32_t falls = 0;      // our deaths in this session (teamlogic.h, Status)
    bool kept = false;       // the last one's reload: the world stayed; ...
    bool anew = false;       // ... it started over, or the whole team has fallen
    bool at_sign = false;    // we are in a fight at a sign
    int held = 0;
};
enum class Does { Nothing, Give, Wither };

class Rule {
public:
    static constexpr double kNoSession = 3;  // seconds without one: they wither (a session that begins anew at once keeps them)

    // (Standing takes back what was no death's: so one that comes in the same frame counts, whichever is told first.)
    void boss_beaten() { free_ = true; }
    void world_put_back() { wither_ = true; }

    Does tick(const Seen& s) {
        if (!s.session) {
            falls_ = s.falls;
            down_ = free_ = false;
            if (since_ < 0) since_ = s.now;
            if (s.now - since_ < kNoSession) return Does::Nothing;
            wither_ = false;
            return s.stands && s.held > 0 ? Does::Wither : Does::Nothing;
        }
        since_ = -1;
        if (s.falls != falls_) {
            falls_ = s.falls;
            down_ = true;
            free_ = free_ || s.at_sign;
        }
        if (!s.stands) return Does::Nothing;
        const bool pays = down_ && s.kept && !free_ && s.pays, gone = wither_ || (down_ && s.anew);
        down_ = free_ = wither_ = false;
        if (gone) return s.held > 0 ? Does::Wither : Does::Nothing;  // (and a death before that costs none)
        return pays && s.held < kMost ? Does::Give : Does::Nothing;
    }

private:
    uint32_t falls_ = 0;
    bool down_ = false, free_ = false, wither_ = false;
    double since_ = -1;  // without a session since then
};

void set_pays(bool on);  // DeathDebuffs. Any thread
void tick();             // each frame, the game's main thread, as all below
void boss_beaten();     // the game's own end of a boss fight runs here
void world_put_back();  // the world is put back now
bool price();           // the Death Knell's: one more. False: we have five, or no room
// Diagnostics, by the remote control:
//   blossom              how many, and what the effect does
//   blossom give         one more, as a death gives it
//   blossom wither       all of them, as a rest does
//   blossom alone 0|1    1: they stay without a session, to look at them with one PC
bool command(const std::vector<std::string>& words);

}  // namespace coop::blossoms
