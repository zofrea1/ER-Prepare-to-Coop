// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the summon signs of the Vigil Soapstone: who has left one, when one may be left, and which are drawn. No game
// code: signs.cpp gives it the game and the session, tests/er_signs_test.h two sessions' worth of made-up ones.
//
// A sign is ours alone: a place that the players of the session tell each other, and the game's own picture of a sign on the
// ground there. The game has no sign object behind it, so there is nothing to touch and nothing that its online part could send.

#include "bossrooms.h"
#include "game.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace coop::signs {

using coop::game::Place;

struct Sign {
    uint64_t owner = 0;
    uint32_t serial = 0;  // each new one of the same player has the next
    Place at;
    uint32_t region = 0;  // the game's play region it lies in (game.h, own_region), 0: not known
    uint32_t grace = 0;   // the last grace of whoever left it: what a far place is called
    bool invaded = false; // the game knew invasions there when it was left
};

// In the Knell's view a sign stands beside the players, who go by their Steam ids. A sign's id has the highest bit, which no
// player's has, and the last bits of its number: the sign that takes its place is another one. Whoever has chosen a sign goes
// to that one, or is told that it is gone.
constexpr uint64_t kSignBit = 1ull << 63, kOwnerBits = (1ull << 57) - 1;
constexpr uint64_t id_of(uint64_t owner, uint32_t serial) {
    return kSignBit | static_cast<uint64_t>(serial & 63) << 57 | (owner & kOwnerBits);
}
constexpr uint64_t id_of(const Sign& s) { return id_of(s.owner, s.serial); }
constexpr bool is_sign(uint64_t id) { return (id & kSignBit) != 0; }

class Book {
public:
    // A player has one: a new one replaces it.
    void put(const Sign& s) {
        take(s.owner);
        all_.insert(std::upper_bound(all_.begin(), all_.end(), s, [](const Sign& a, const Sign& b) { return a.owner < b.owner; }), s);
    }
    bool take(uint64_t owner) {
        const auto s = std::find_if(all_.begin(), all_.end(), [owner](const Sign& x) { return x.owner == owner; });
        if (s == all_.end()) return false;
        all_.erase(s);
        return true;
    }
    void clear() { all_.clear(); }
    const Sign* of(uint64_t owner) const {
        const auto s = std::find_if(all_.begin(), all_.end(), [owner](const Sign& x) { return x.owner == owner; });
        return s == all_.end() ? nullptr : &*s;
    }
    const Sign* find(uint64_t id) const {
        const auto s = std::find_if(all_.begin(), all_.end(), [id](const Sign& x) { return id_of(x) == id; });
        return s == all_.end() ? nullptr : &*s;
    }
    const std::vector<Sign>& all() const { return all_; }  // by their owners' ids: the same order in every game

private:
    std::vector<Sign> all_;
};

// ---------------------------------------------------------------- what the games tell each other
// The channel loses nothing and keeps the order of what one player sends. So a sign is told once to all, when it is left, and
// once to each player who comes later; and everybody forgets it by themselves when they hear that its owner has left. What one
// says holds for its own sign alone. Who comes later is told when they stand in the world, not when they are let in: on a slow
// link our message may be there before the host's word about us, and a game does not listen to somebody it has not heard of.
//
// Net: uint64_t self(); void send(uint64_t to, uint32_t world, const Sign&): to 0 everybody; serial 0: I have none any more.
template <class Net>
class Shared {
public:
    explicit Shared(Net& net) : net_(net) {}

    // `world`: the session's number. What is still under way from another session says another one.
    void begin(uint32_t world) {
        book_.clear();
        world_ = world;
    }
    void end() {
        book_.clear();
        world_ = 0;
    }
    void arrived(uint64_t id) {
        if (const Sign* s = book_.of(net_.self())) tell(id, *s);
    }
    bool left(uint64_t id) { return book_.take(id); }
    // Ours is left: its number in `s` is given here.
    const Sign& leave(Sign s) {
        s.owner = net_.self();
        s.serial = ++serial_;
        book_.put(s);
        tell(0, s);
        return *book_.of(s.owner);
    }
    bool take_away() {
        const bool had = book_.take(net_.self());
        if (had) tell(0, Sign{});
        return had;
    }
    // False: nothing of it is for us.
    bool heard(uint64_t from, uint32_t world, Sign s) {
        if (!world_ || world != world_ || from == net_.self()) return false;
        s.owner = from;
        if (s.serial) book_.put(s);
        else book_.take(from);
        return true;
    }
    const Book& book() const { return book_; }

private:
    void tell(uint64_t to, const Sign& s) {
        if (world_) net_.send(to, world_, s);
    }
    Net& net_;
    Book book_;
    uint32_t world_ = 0;   // 0: no session
    uint32_t serial_ = 0;  // our last sign's; it goes on from session to session
};

// ---------------------------------------------------------------- whom it is for, and when nobody goes there
// An invader neither sees nor reaches a sign where the game knows no invasions: in the Roundtable Hold nobody can fight, and
// still everybody near would be in the fight. `now`: the region's answer of this moment, in the game that asks.
constexpr bool offered(const Sign& s, bool invading, bool now) { return !invading || (s.invaded && now); }

// Somebody who fights a boss in its hall (bossrooms.h, in_a_hall). Whoever came to a sign in that hall would be past the fog and
// not counted in the fight. The halls have play regions of their own, where the game never knows invasions: who stands in the
// same one is in the same hall, whatever the distance. Where a hall has only the region of the land around it (Gilika, Elemer), and
// where a region is not known, it goes by the distance at which a boss of the fields counts.
struct Fighter {
    uint32_t region = 0;  // 0: not known
    bool same_map = false;
    float metres = -1;    // from the sign; below 0: not known
};
constexpr bool fought_at(const Sign& s, const Fighter& f) {
    if (s.region && f.region) {
        if (s.region != f.region) return false;
        if (!s.invaded) return true;
    }
    return f.metres < 0 ? f.same_map || (s.region && f.region) : f.metres <= bossrooms::kFieldNear;
}

// The place is no part of this world any more: the open tile it lies in has another edition now (the meteor, the burning: other
// ground, and another number), or the Erdtree has burned and it lies in the capital of before. `tile`: the number the tile has now.
constexpr uint32_t kOldCapital = 0x0B00;
constexpr bool place_is_gone(const Place& at, uint32_t tile, bool burned) {
    return tile != at.map || (burned && at.map >> 16 == kOldCapital);
}

// ---------------------------------------------------------------- the name of a sign beside us, on the screen's line
// The Knell's view and "Spectating ..." have the same line. The view takes it over as it is. A player who has fallen reads whom
// they watch: ours is taken off once, and then left alone. The game's notice has the same place on the screen, a little higher:
// what it says passes, so the name waits for it.
class NameLine {
public:
    enum class Do : uint8_t { Nothing, Show, Empty };
    // `beside`: there is a sign beside us; `notice`: the game's notice says something.
    Do tick(bool view, bool fallen, bool beside, bool notice) {
        if (view) {
            on_ = false;
            return Do::Nothing;
        }
        const bool show = beside && !fallen && !notice, was = on_;
        on_ = show;
        return show ? Do::Show : was ? Do::Empty : Do::Nothing;
    }
    bool on() const { return on_; }

private:
    bool on_ = false;
};

// ---------------------------------------------------------------- leaving one
struct Placing {
    bool together = false;  // in a session of ours that nobody is leaving
    bool invading = false;
    bool standing = false;  // our character is in a loaded world, and no trip runs
    bool down = false, boss_fight = false;
    bool elsewhere = false;   // in the world of one of the story's people: it ends with the fight
    bool off_ground = false;  // on a ladder, in a jump or a fall, on the way into the saddle
    bool floor = true;        // the floor takes a sign: no lift, no wagon, nothing else that carries us
};
enum class No : uint8_t { None, NoSession, Invader, NotHere, Down, BossFight, Elsewhere, OffGround, Floor };
constexpr const char* no_name(No n) {
    constexpr const char* kNames[] = {"nothing is in the way", "no session", "an invader leaves none", "we do not stand in the world",
                                      "we have fallen", "a boss fight", "the world of one of the story's people",
                                      "a ladder, a jump, a fall or the way into the saddle", "the floor can move, or takes no sign"};
    return kNames[static_cast<int>(n)];
}
constexpr No refusal(const Placing& p) {
    return !p.together    ? No::NoSession
           : p.invading   ? No::Invader
           : !p.standing  ? No::NotHere
           : p.down       ? No::Down
           : p.boss_fight ? No::BossFight
           : p.elsewhere  ? No::Elsewhere
           : p.off_ground ? No::OffGround
           : !p.floor     ? No::Floor
                          : No::None;
}
// Whether somebody stands on the floor, and what brings a sign at their place down to it. The game's word for a fall is no for
// the first part of a jump, so the height decides: between a slope or a step and the middle of the feet there is less than
// kStands. `place`: the height of our own place, in the saddle the rider's; `feet`: ours, or the horse's. Heights of the world.
constexpr float kStands = 0.4f;
struct Footing {
    bool stands = false;
    float down = 0;  // to add to the height of the place; never above 0
};
constexpr Footing footing(float place, float feet, float floor) {
    if (!(feet - floor <= kStands)) return {};
    return {true, floor < place ? floor - place : 0.0f};
}
// The Soapstone is grey for the player. What only the spot is to blame for is said when it is used there: a grey item on a lift
// would not say why.
constexpr bool greys(No n) { return n != No::None && n != No::OffGround && n != No::Floor; }

// ---------------------------------------------------------------- the pictures on the ground
// The game: bool where(const Place&, float at[3]): in this world now, and its block is loaded; Handle make(bool own, const float
// at[3], float angle), a false one when it could not; bool alive(Handle&); void move(Handle&, at, angle); void end(Handle&).
template <class G, class Handle>
class Pictures {
public:
    static constexpr double kAgain = 1;  // the game has made none: seconds until the next try

    explicit Pictures(G& game) : g_(game) {}

    // Each frame. `here`: we stand in the world of the session. `as_others`: our own is drawn as another's (a test).
    void tick(const std::vector<Sign>& signs, uint64_t self, bool as_others, bool here, double now) {
        for (size_t i = 0; i < shown_.size();) {
            Shown& p = shown_[i];
            const auto s = std::find_if(signs.begin(), signs.end(), [&p](const Sign& x) { return id_of(x) == p.id; });
            float at[3];
            const bool stays = here && s != signs.end() && p.own == (s->owner == self && !as_others) && g_.where(s->at, at);
            // (gone by the game's own hand: a load ends every effect)
            if (stays && g_.alive(p.handle)) {
                // The world's middle has moved, and the world with it.
                if (apart(at[0], p.at[0]) || apart(at[1], p.at[1]) || apart(at[2], p.at[2])) {
                    std::copy(at, at + 3, p.at);
                    g_.move(p.handle, at, s->at.angle);
                }
                ++i;
                continue;
            }
            g_.end(p.handle);
            shown_.erase(shown_.begin() + static_cast<std::ptrdiff_t>(i));
        }
        if (!here || now < next_) return;
        for (const Sign& s : signs) {
            if (std::any_of(shown_.begin(), shown_.end(), [&s](const Shown& p) { return p.id == id_of(s); })) continue;
            Shown p;
            if (!g_.where(s.at, p.at)) continue;
            p.id = id_of(s);
            p.own = s.owner == self && !as_others;
            p.handle = g_.make(p.own, p.at, s.at.angle);
            if (!p.handle) {
                next_ = now + kAgain;
                return;
            }
            shown_.push_back(p);
        }
    }
    size_t many() const { return shown_.size(); }
    bool shows(uint64_t id) const {
        return std::any_of(shown_.begin(), shown_.end(), [id](const Shown& p) { return p.id == id; });
    }

private:
    static bool apart(float a, float b) { return a - b > 0.001f || b - a > 0.001f; }
    struct Shown {
        uint64_t id = 0;
        bool own = false;
        Handle handle{};
        float at[3] = {};
    };
    G& g_;
    std::vector<Shown> shown_;
    double next_ = 0;
};

}  // namespace coop::signs
