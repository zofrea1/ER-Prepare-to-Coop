// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the game's own characters that have been summoned into a world, its recusants and other invaders and the
// story's helpers. Each game keeps a list of them beside its players (the party record). The host's game tells the others who
// comes (packet 32), who goes home (33) and who has fallen (6C), and each takes them out of its list when its own copy of the
// character has gone or fallen.
//
// That is made for players who are always together. In a session of ours a friend can be far away, or the host loads:
//   - the fall: the game takes the host's word for nobody who belongs to a map. A friend whose copy never hears of the fall, or
//     who has no copy, keeps them in the list for good, and with an invader in it the game refuses every fight at a sign. Ours
//     takes the word: the copy falls as well, by the game's own way of a death that another game reports, and where there is
//     none the game's own end for that follows, with the banner and what it is worth, once;
//   - a load of the host's empties the host's list, and nobody is told: theirs go without a word in the friends' lists too;
//   - a load of a friend's empties the friend's: the host's game names them once more;
//   - a friend's scripts would send an invader home because the friend is far from him: that is the host's game's to say;
//   - the other way round, the host is far away when one falls by a friend's hand: the host's copy never hears of it either, or is
//     not loaded, and the host's list keeps them, for everybody. The friend's game says it;
//   - a rest. In the game nobody rests while one of them is out; in a session anyone may. The flags of the moment go, and the
//     script begins anew, switches the invader off and waits for "is here", but the list keeps him: he was to be seen in no game,
//     and the host's called him no more. Only a friend who loaded meanwhile was told of him, and had him alone, awake, beside the
//     grace, for as long as the host's list had him. So a rest takes every invader out of the list, in every game, before the
//     flags go: he comes again when somebody walks into his place. (The helpers stay through a rest: helpsigns.h.) Who has just
//     been beaten would come again all the same: the script notes it when he counts as dead, at the end of his fall, six seconds
//     after the blow, and the banner and the runes come then too. So his fall ends first (fell_before_rest), and the world is put
//     back some frames later (EndsFirst);
//   - a friend who loads while the others rest puts the world back after the load, and the list with it: the host's game names
//     them when that is done, not before (may_hear).
// This file holds the rules without the game (tests/er_summonlist_test.h).

#include <cstdint>
#include <map>
#include <set>

namespace coop::summonlist {

// How far an entry has come, as the game counts it (9FD460).
enum State : int {
    kWaits = 1,   // its character is not in this world
    kComes = 2,
    kShows = 3,
    kHere = 4,
    kFalls = 5,   // dying: the banner comes at its end
    kLeaves = 6,  // fades, for two seconds
};
struct Entry {
    int state = 0;
    int health = 0;  // its character's here; 0: dead, or not here
};

// The signs of the story's helpers. The game has two places for white phantoms and shuts every sign when both are taken; it
// counts the friends of a session as such, so that with two of them nobody could summon a helper. A friend takes no place of
// theirs: how many are taken is the number of helpers.
constexpr int places_taken(int whites, int friends) { return whites > friends ? whites - friends : 0; }

enum class Word : uint8_t { Fell, Left };  // what the host has said
enum class Do : uint8_t {
    Wait,   // the game is at it
    Done,   // the entry is gone
    Fall,   // our copy falls as well
    Ended,  // there is no copy: the end without one
    Leave,  // it goes without a word
};
constexpr Do next(Word word, const Entry* e) {  // null: the list does not have it
    if (!e) return Do::Done;
    const bool here = e->state == kComes || e->state == kShows || e->state == kHere;
    if (e->state == kWaits) return word == Word::Fell ? Do::Ended : Do::Leave;
    if (word == Word::Fell) return e->state == kHere && e->health > 0 ? Do::Fall : Do::Wait;
    // (one who dies in this moment dies: the game sees it out, and ours looks again if the copy goes meanwhile)
    return here && !(e->state == kHere && e->health <= 0) ? Do::Leave : Do::Wait;
}

// They come (again), and the list may still have them from the last time. The game takes nobody in twice, and one who fades would be
// gone two seconds later, for good. `open`: a word of the host's about them was not carried out yet. True: the old entry goes first.
// (A load reads all that has come meanwhile, those who come before those who go home, whatever the order was.)
constexpr bool old_one_goes(const Entry* e, bool open) { return e && (open || e->state == kLeaves); }

// A rest begins. True: this invader is beaten already, and only the end of his fall is missing. `said`: another game has told so.
// `copy`: his character is here (without it he has no health either).
constexpr bool fell_before_rest(const Entry& e, bool copy, bool said) {
    return said || e.state == kFalls || (e.state == kHere && copy && e.health <= 0);
}

// The world is to be put back, and somebody's fall was cut short for it: the game shows its end in the next frames, and the
// scripts note it. Asked in each frame until it says no.
class EndsFirst {
public:
    bool waits(bool falls) {
        if (falls) quiet_ = kScripts;
        const bool more = quiet_ > 0 && held_ < kMost;
        if (more) --quiet_, ++held_;
        else quiet_ = held_ = 0;
        return more;
    }
    bool begun() const { return held_ > 0; }

private:
    static constexpr int kScripts = 4, kMost = 40;  // frames: after the end; for all of it, should the game not end it
    int quiet_ = 0, held_ = 0;
};

// The host: this player is owed the list. They hear it in the world that ours is: `theirs`, `ours`: the last reset that is done there
// and here, `begun`: the last one that has begun here.
constexpr bool may_hear(bool stands, uint32_t theirs, uint32_t ours, uint32_t begun) { return stands && theirs == ours && ours == begun; }

// The host's words that are not carried out yet, by the character's handle.
template <typename Packet>
class Words {
public:
    struct One {
        Word word;
        Packet packet;
    };
    void fell(uint64_t handle, const Packet& p) { all_.insert_or_assign(handle, One{Word::Fell, p}); }
    void left(uint64_t handle) { all_.try_emplace(handle, One{Word::Left, {}}); }  // (who has fallen has fallen)
    // They come (again): nothing said before is about them. True: something was still to be done.
    bool comes(uint64_t handle) { return all_.erase(handle) != 0; }
    void clear() { all_.clear(); }
    bool empty() const { return all_.empty(); }
    // They are said to have fallen: the packet. Null: not so.
    const Packet* fallen(uint64_t handle) const {
        const auto it = all_.find(handle);
        return it != all_.end() && it->second.word == Word::Fell ? &it->second.packet : nullptr;
    }
    // `look(handle)`: the entry, null when there is none. `act(handle, one, what)`.
    template <typename Look, typename Act>
    void tick(Look&& look, Act&& act) {
        for (auto it = all_.begin(); it != all_.end();) {
            const Do what = next(it->second.word, look(it->first));
            if (what == Do::Done) {
                it = all_.erase(it);
                continue;
            }
            if (what != Do::Wait) act(it->first, it->second, what);
            ++it;
        }
    }

private:
    std::map<uint64_t, One> all_;
};

// A friend's game: whose fall the host is to hear of, each one's once.
class Falls {
public:
    bool begins(uint64_t handle, int state) {
        if (state != kFalls) return said_.erase(handle), false;
        return said_.insert(handle).second;
    }
    void clear() { said_.clear(); }

private:
    std::set<uint64_t> said_;
};
// The host's game: what friends have said. The game's own packets have a moment to do it first. A load of the host's empties the
// list, and what was said before it is about nobody any more.
template <typename Packet>
class Heard {
public:
    void add(uint64_t handle, const Packet& p, double now) { all_.try_emplace(handle, One{now, p}); }
    void clear() { all_.clear(); }
    const Packet* fallen(uint64_t handle) const {
        const auto it = all_.find(handle);
        return it != all_.end() ? &it->second.packet : nullptr;
    }
    void forget(uint64_t handle) { all_.erase(handle); }
    template <typename Fn>
    void tick(double now, Fn&& fn) {  // fn(handle, packet)
        for (auto it = all_.begin(); it != all_.end();) {
            if (now >= it->second.since && now - it->second.since < kTheGamesOwn) {
                ++it;
                continue;
            }
            fn(it->first, it->second.packet);
            it = all_.erase(it);
        }
    }

private:
    static constexpr double kTheGamesOwn = 1.5;
    struct One {
        double since;
        Packet packet;
    };
    std::map<uint64_t, One> all_;
};

// A load of another player's, from its beginning to its end. `loads`: as they say it.
class Loads {
public:
    enum class Edge : uint8_t { None, Begins, Ends };
    Edge tick(uint64_t id, bool loads) {
        bool& before = loads_[id];
        const bool was = before;
        before = loads;
        return was == loads ? Edge::None : loads ? Edge::Begins : Edge::Ends;
    }
    void clear() { loads_.clear(); }

private:
    std::map<uint64_t, bool> loads_;
};

}  // namespace coop::summonlist
