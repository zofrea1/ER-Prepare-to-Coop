// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the numbers of the enemy scaling (scaling.h), without the game. tests\er_team_test.cpp tests them.

#include "roomlogic.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace coop::scalelogic {

constexpr int kLevels = players::kMaxPlayers;  // co-op players besides one: 0 to 63

// In percent for each further co-op player (EnemyHealthScaling ... BossPostureScaling, 0 to 1000).
struct Keys {
    int health = 0, damage = 0, posture = 0;
    bool operator==(const Keys& o) const { return health == o.health && damage == o.damage && posture == o.posture; }
};
struct Settings {
    Keys enemy{80, 0, 40}, boss{140, 0, 40};
    bool operator==(const Settings& o) const { return enemy == o.enemy && boss == o.boss; }
};

// What an enemy's own numbers are multiplied by.
struct Rates {
    float health = 1;  // its most health, and what it takes to fill a status gauge
    float damage = 1;  // its attacks
    float poise = 1;   // the poise damage it takes: 1 / (1 + ...), so that it breaks after that many times as much
    float taken = 1;   // the damage it takes: 1 but for a boss whose health is held (held())
};

// Linear in the players, as in Prepare to Co-op's other editions.
inline float rate_at(int level, int percent) {
    return 1.0f + static_cast<float>(level) * static_cast<float>(percent) / 100.0f;
}
inline Rates rates(const Keys& k, int level) {
    Rates r;
    r.health = rate_at(level, k.health);
    r.damage = rate_at(level, k.damage);
    r.poise = 1.0f / rate_at(level, k.posture);
    return r;
}

// Whose strength it is. The people who fight the players in the story's own invasions and duels (storyfoes.h) stand between the
// enemies and the bosses: for each further player the half of what both settings together give.
enum Kind { Enemy, Boss, Person, kKinds };
inline Rates rates(const Settings& s, int kind, int level) {
    const Rates e = rates(s.enemy, level), b = rates(s.boss, level);
    if (kind != Person) return kind == Boss ? b : e;
    Rates r;
    r.health = (e.health + b.health) / 2;
    r.damage = (e.damage + b.damage) / 2;
    r.poise = 2.0f / (rate_at(level, s.enemy.posture) + rate_at(level, s.boss.posture));
    return r;
}

// The game knows no health above 524,287 (438900 cuts it, and nineteen bits carry it to the others): a boss that should
// have more would silently have less than the settings say. So it is held a little below that, and takes less damage in the
// same measure: the fight lasts as long as it should, and all games agree on every number of it.
constexpr int kMostHealth = 524000;
// The enemy's own health is a whole number by the time we see it, and the game multiplies again from the start: what is held
// may come out so much higher (51 is the most with six players and every setting at its highest).
constexpr int kRounding = 64;
// With many players and high settings it could be more, up to the rate: then it is held that much lower, below the game's number
// in every case. The least that a held enemy has at its most, by its own health:
constexpr int held_least(int own) { return kMostHealth / own <= kRounding ? kMostHealth - 1 : kMostHealth - kMostHealth / own - 1; }
// `own`: the enemy's most health without our scaling. True when `r` had to be changed.
inline bool held(Rates* r, int own) {
    const double wanted = static_cast<double>(own) * r->health;
    if (own <= 0 || wanted <= kMostHealth) return false;
    r->health = static_cast<float>(static_cast<double>(kMostHealth) / (kMostHealth / own <= kRounding ? own : own + 1));
    r->taken = static_cast<float>(own * static_cast<double>(r->health) / wanted);
    return true;
}

// An enemy whose most health changes keeps its share of it: `health` of `most` becomes so much of `now`. The living stay
// alive.
inline int share(int health, int most, int now) {
    if (health <= 0) return health;
    if (most <= 0 || health >= most) return now;
    return std::max(1, std::min(now, static_cast<int>(std::lround(static_cast<double>(health) / most * now))));
}

}  // namespace coop::scalelogic
