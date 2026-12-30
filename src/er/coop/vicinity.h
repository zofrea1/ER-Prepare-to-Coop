// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: VicinityScaling as plain logic, for how many players an enemy is scaled (scaling.cpp puts it to work,
// tests\er_team_test.cpp plays it with several games).
//
// Who counts. A co-op player counts for the enemies near them: those within kNear of a place where they have stood in the
// last ten seconds. An enemy so lets go of a player only after ten seconds in a row without them, and dying or loading is
// no time away: the seconds count only while the player stands in the world. (The rule of the other editions. There "near"
// is what the player's game runs; Elden Ring runs everything it has loaded, only less often, so a distance takes its
// place.) Who fights a boss counts for that boss from any distance. The world of one of the story's people (signfight.h) is
// one fight: whoever is in there counts for everybody in it, and nobody else does; nor do they for the host's world meanwhile.
//
// Who decides. One game does for each enemy: the one that decides its health too, the owner of its map block. It says the
// level in every report of the enemy's health, in seven bits that the game never uses, so a number and the level it was
// counted with cannot part, whatever else is late or lost: the others follow the level first and take the number then. When
// the block gets another owner, that game goes on from the level it has. Every game knows every player's last places, so it
// comes to the same answer. Who arrives gets all levels with the reports, which the owner repeats every second.

#include <algorithm>
#include <cstdint>
#include <vector>

namespace coop::vicinity {

// In metres, for enemies and for bosses. Ours. Enemies: as far as they see (NpcThinkParam eye_dist: 100 at most for all but
// 69 of 2,215), and beyond where most turn back (maxBackhomeDist: 85 for more than half; those without an end stay with
// the player they follow). Bosses: where the game itself lets go of a field boss (event 2052400202). The people of the story's
// invasions and duels (storyfoes.h): as for a boss.
constexpr float kNear[3] = {100, 120, 120};
constexpr double kKeep = 10;  // seconds

struct Spot {
    uint32_t map = 0xFFFFFFFF;  // the map block, and where in it
    float pos[3] = {};
};

// The places where one player has stood in the last ten seconds of standing.
class Trail {
public:
    struct Step {
        double at = 0;  // on the trail's own clock
        Spot spot;
    };
    void stands(double now, const Spot& spot) {
        if (standing_) clock_ += std::max(0.0, now - last_);
        standing_ = true;
        last_ = now;
        steps_.erase(std::remove_if(steps_.begin(), steps_.end(), [this](const Step& s) { return clock_ - s.at > kKeep; }),
                     steps_.end());
        if (!steps_.empty() && same_place(steps_.back().spot, spot)) {
            steps_.back() = {clock_, spot};
        } else {
            steps_.push_back({clock_, spot});
        }
    }
    void away() { standing_ = false; }  // dead, or in a load
    const std::vector<Step>& steps() const { return steps_; }

private:
    static bool same_place(const Spot& a, const Spot& b) {
        const float x = a.pos[0] - b.pos[0], y = a.pos[1] - b.pos[1], z = a.pos[2] - b.pos[2];
        return a.map == b.map && x * x + y * y + z * z < 1;
    }
    double clock_ = 0, last_ = 0;
    bool standing_ = false;
    std::vector<Step> steps_;
};

struct Point {
    float x = 0, y = 0, z = 0;
};
inline bool near_any(const std::vector<Point>& places, const Point& p, float metres) {
    return std::any_of(places.begin(), places.end(), [&](const Point& o) {
        const float x = o.x - p.x, y = o.y - p.y, z = o.z - p.z;
        return x * x + y * y + z * z <= metres * metres;
    });
}

// `players` count for the enemy: how many besides one, and never more than the session has.
inline int level_of_count(int players, int session_level) { return std::max(0, std::min(session_level, players - 1)); }

// `apart` of the session's players are in another world than we: no enemy of ours is for them.
inline int level_without(int session_level, int apart) { return std::max(0, session_level - apart); }

// A character that stands by us in a person's world, by the game's table of the teams. `ours`: what our own team is to itself, `it`:
// what the character's is to ours, `friends`: what the players' team is to itself elsewhere. A team of intruders is its own foe, so
// there "the same as we are" is what every opponent is: nobody in there is a helper of theirs.
constexpr bool stands_by_us(uintptr_t ours, uintptr_t it, uintptr_t friends) { return friends && ours == friends && it == friends; }

// The level of an enemy in this game. `said`: what the last report of its health said, -1 nothing yet.
inline int level_for(bool mine, int said, bool helper, int by_rule) {
    if (!mine && said >= 0) return said;
    return helper ? 0 : by_rule;
}

// The upper half of a health slot (packet 70) is the damage number that stands at the health bar, 0 for none: far below
// 2^25 = 33 million. The seven bits above it are 0 in the game's own reports: no level is said. The level + 1 stands there, its low
// four bits in the highest four (alone they did for sessions of six, and do for a game that knows no more), the rest below them.
constexpr uint32_t kLevelBits = 0xFE000000u;
inline int level_in(uint32_t word) { return static_cast<int>(word >> 28 | (word >> 25 & 7) << 4) - 1; }
inline uint32_t without_level(uint32_t word) { return word & ~kLevelBits; }
inline uint32_t with_level(uint32_t word, int level) {
    const uint32_t said = static_cast<uint32_t>(level + 1);
    return without_level(word) | (said & 15) << 28 | (said >> 4 & 7) << 25;
}

}  // namespace coop::vicinity
