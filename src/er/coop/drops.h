// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what an enemy pays once for the whole world reaches everybody in the session.
//
// A scarab, an invader, the lord of an Evergaol, a boss in the field: each dies once, a flag of the world says so, and in that
// moment the script of its map pays the item, to the player whose game runs the script. Whoever is far away, in a load or in
// another cave has no such script running, and for them the enemy is gone at their next visit without having paid. The one
// who loses is the host, whose own world it is. The boss's runes go the same way.
//
// 1. Items. Every game of the session hears of the world's flags, by whatever way they come. drops.inc says which lots belong
//    to which flag. When one has come on while we were with them, and eight seconds later our player still has not had the
//    lot, the giver is asked for it (handout.h: by the player's own mark, so never twice, whoever comes first).
// 2. Runes. No flag of ours says that a boss's runes were paid, and how many they are only the games know that stood at the fight
//    (they grow with the journey). So a game that pays its own player a boss's runes tells the others the boss and the sum, and
//    whoever has not been paid for that boss eight seconds later gets the same.
//
// Never for an invader, and never for what the host had done before we came (worldflags::before_us). What an ordinary enemy
// drops by chance is not here: it lies where it fell, for who was there.

#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace coop::drops {

// ---------------------------------------------------------------- the rules (tests\er_drops_test.h plays them)
constexpr double kWait = 8;  // seconds: our own script pays first, if it runs (the slowest waits for five)

struct Row {
    uint32_t flag, lot;
};

// 1. The items: which flags have come on.
class Watch {
public:
    void begin() {
        first_ = true;
        before_.clear();
        since_.clear();
        done_.clear();
    }
    // `on(flag)`: in the world that we are in. `before(flag)`: it was so before we came (a guest's question; a host's own first
    // look answers it). `due(lot)`: our player is to have it.
    template <typename On, typename Before, typename Due>
    void look(const Row* rows, size_t n, double now, On on, Before before, Due due) {
        for (size_t i = 0; i < n; ++i) {
            const auto [flag, lot] = rows[i];
            if (done_.count(lot)) continue;
            if (!on(flag)) {  // (put back while the world is open, by a New Game+ or a test: a new one when it falls)
                since_.erase(flag);
                before_.erase(flag);
                continue;
            }
            if (first_) {
                before_.insert(flag);
                continue;
            }
            if (before_.count(flag) || before(flag)) continue;
            const auto at = since_.emplace(flag, now).first;
            if (now - at->second < kWait) continue;
            done_.insert(lot);
            due(lot);
        }
        first_ = false;
    }
    // A guest has no first look: the host's copy says what was before.
    void begin_as_guest() {
        begin();
        first_ = false;
    }
    // The session is over: what has not waited its time yet is due now.
    template <typename Due>
    void end(const Row* rows, size_t n, Due due) {
        for (size_t i = 0; i < n; ++i) {
            if (since_.count(rows[i].flag) && done_.insert(rows[i].lot).second) due(rows[i].lot);
        }
        begin();
    }

private:
    bool first_ = true;
    std::set<uint32_t> before_, done_;  // flags; lots
    std::map<uint32_t, double> since_;  // flags
};

// 2. The runes: which boss has paid us.
class Runes {
public:
    // A session begins: every boss can pay again (what is still owed stays).
    void begin() {
        own_.clear();
        told_.clear();
    }
    // Our own game pays for this boss now. False: we have had them already, by the others' word.
    bool ours(uint32_t boss) {
        if (told_.count(boss)) return false;
        own_.insert(boss);
        owed_.erase(boss);
        return true;
    }
    // Another player's game has paid them so many.
    void told(uint32_t boss, int runes, double now) {
        if (runes > 0 && !own_.count(boss) && !told_.count(boss)) owed_.emplace(boss, Owed{runes, now});
    }
    struct Owed {
        int runes;
        double since;
    };
    // What is due now; it counts as paid.
    bool next(double now, uint32_t* boss, int* runes) {
        for (auto it = owed_.begin(); it != owed_.end(); ++it) {
            if (now - it->second.since < kWait) continue;
            *boss = it->first;
            *runes = it->second.runes;
            told_.insert(it->first);
            owed_.erase(it);
            return true;
        }
        return false;
    }
    // What the others had done before we came is not owed. (A newcomer hears of a boss whose fight ends in one friend's game some
    // seconds later than in the host's.) Gives back how many went.
    template <class Fell>
    size_t leave_out(Fell fell_before_us) {
        size_t n = 0;
        for (auto it = owed_.begin(); it != owed_.end();) {
            if (fell_before_us(it->first)) {
                it = owed_.erase(it);
                ++n;
            } else {
                ++it;
            }
        }
        return n;
    }
    size_t owed() const { return owed_.size(); }
    std::vector<uint32_t> bosses() const {
        std::vector<uint32_t> all;
        for (const auto& [boss, what] : owed_) all.push_back(boss);
        return all;
    }
    void forget() { owed_.clear(); }

private:
    std::set<uint32_t> own_, told_;
    std::map<uint32_t, Owed> owed_;
};

// ---------------------------------------------------------------- in the game
// After dearxan, and after handout::install. False: the boss's runes stay with who was there.
bool install();
void tick();  // the co-op's tick, after the session's

}  // namespace coop::drops
