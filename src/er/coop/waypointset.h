// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the beacons on the map are one set for all co-op players of a world, five at most as in the game. Anybody sets and
// takes away; with five there the next one takes the place of the oldest, as in the game.
//
// The host's set is the one that counts. A guest's change is shown to them at once and asked of the host with a number; the host
// tells everybody its whole set, and with it to each guest the number of their last change that is in it. What a guest has
// asked for since goes on top. So all have the same set as soon as nothing is under way, whatever crossed on the way.
//
// Each beacon keeps its place among the five, because the map shows it as a number: number 3 is number 3 for everybody.
//
// The game takes a beacon away when the player has come to it (8880E0, with the map shut). Here it goes for the one who has been
// there, and stays for those who are still on the way: it leaves the set when every co-op player has been there, or when somebody
// takes it away on the map.
//
// Plain logic, without the game: tests/er_waypoint_test.h.

#include <algorithm>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace coop::waypoints {

constexpr int kPlaces = 5;

struct Point {
    float x = 0, z = 0;  // on the map
    uint8_t layer = 0;   // above the ground, underground, the shadow realm
    bool operator==(const Point& o) const { return x == o.x && z == o.z && layer == o.layer; }
};
struct Spot {
    uint8_t place = 0;  // 0 to 4
    Point at;
    bool operator==(const Spot& o) const { return place == o.place && at == o.at; }
};
using Set = std::vector<Spot>;  // the oldest first

enum class What : uint8_t {
    Taken,    // on the map
    Set,
    Reached,  // the one who tells it has been there
};
struct Change {
    What what = What::Taken;
    Spot spot;
};

inline bool has(const Set& s, const Spot& spot) { return std::find(s.begin(), s.end(), spot) != s.end(); }
inline int first_free(const Set& s) {
    for (int place = 0; place < kPlaces; ++place) {
        if (std::none_of(s.begin(), s.end(), [place](const Spot& o) { return o.place == place; })) return place;
    }
    return -1;
}

// In the place it asks for when that is free, or else in the first free one. A beacon that is there already stays as it is, and
// one is taken away by where it stands: its place may be another by now.
inline void apply(Set* s, const Change& c) {
    if (c.what == What::Reached) return;  // (it is still there for the others)
    const auto there = std::find_if(s->begin(), s->end(), [&c](const Spot& o) { return o.at == c.spot.at; });
    if (c.what == What::Taken) {
        if (there != s->end()) s->erase(there);
        return;
    }
    if (there != s->end()) return;
    Spot in = c.spot;
    if (static_cast<int>(s->size()) >= kPlaces) s->erase(s->begin());
    if (in.place >= kPlaces || std::any_of(s->begin(), s->end(), [&in](const Spot& o) { return o.place == in.place; })) {
        in.place = static_cast<uint8_t>(first_free(*s));
    }
    s->push_back(in);
}

// What leads from the one set to the other: first what goes, then what comes, in its order.
inline std::vector<Change> between(const Set& from, const Set& to) {
    std::vector<Change> all;
    for (const Spot& o : from) {
        if (!has(to, o)) all.push_back({What::Taken, o});
    }
    for (const Spot& o : to) {
        if (!has(from, o)) all.push_back({What::Set, o});
    }
    return all;
}

class Shared {
public:
    struct Asked {
        uint32_t number;
        Change change;
    };

    void begin(bool host) {
        *this = Shared();
        on_ = true;
        host_ = host;
    }
    void end() { *this = Shared(); }
    bool on() const { return on_; }

    // What the game's map has now: what differs from the last look is the player's own doing. The answer: what it is to show.
    Set look(const Set& is) {
        if (!on_) return is;
        if (!looked_) {
            looked_ = true;
            if (host_) set_ = is, changed_ = true;
        } else if (shares()) {
            for (const Change& c : between(seen_, is)) {
                if (c.what == What::Taken && been(c.spot.at)) continue;  // (the game did it)
                if (c.what == What::Set) forget(c.spot.at);
                own(c);
            }
        }
        seen_ = is;
        if (!host_ && !known_) return is;
        Set want = set_;
        for (const Asked& a : asked_) apply(&want, a.change);
        want.erase(std::remove_if(want.begin(), want.end(), [this](const Spot& o) { return been(o.at); }), want.end());
        return want;
    }
    // The game takes this one away because our player has come to it.
    void reached(const Spot& spot) {
        if (!on_ || !shares() || been(spot.at)) return;
        been_.push_back(spot.at);
        own({What::Reached, spot});
    }
    // After the game's map was brought to what look() said.
    void shown(const Set& is) { seen_ = is; }

    // The host: a guest's change (0: our own). The answer is the set for everybody.
    void asked(const Change& c, uint64_t from) {
        changed_ = true;  // (also when nothing is new: the guest waits for its number)
        if (c.what == What::Reached) {
            arrivals_.push_back({c.spot.at, from});
        } else {
            if (c.what == What::Set && std::none_of(set_.begin(), set_.end(), [&c](const Spot& o) { return o.at == c.spot.at; })) {
                arrivals_.erase(std::remove_if(arrivals_.begin(), arrivals_.end(), [&c](const Arrival& a) { return a.at == c.spot.at; }),
                                arrivals_.end());  // (a new one, where one was before)
            }
            apply(&set_, c);
            tidy();
        }
    }
    // The host: what all of these have been to is done with (0: we).
    void settle(const std::vector<uint64_t>& present) {
        const size_t before = set_.size();
        set_.erase(std::remove_if(set_.begin(), set_.end(), [&](const Spot& o) {
            return std::all_of(present.begin(), present.end(), [&](uint64_t who) {
                return std::any_of(arrivals_.begin(), arrivals_.end(), [&](const Arrival& a) { return a.who == who && a.at == o.at; });
            });
        }), set_.end());
        if (set_.size() == before) return;
        changed_ = true;
        tidy();
    }
    bool take_changed() { return std::exchange(changed_, false); }
    const Set& set() const { return set_; }

    // A guest: the host's set, with all of our changes up to `number` in it.
    void told(const Set& set, uint32_t number) {
        set_ = set;
        known_ = true;
        while (!asked_.empty() && static_cast<int32_t>(asked_.front().number - number) <= 0) asked_.pop_front();
        tidy();
    }
    bool known() const { return known_; }
    // ... and our changes that have not been sent.
    std::vector<Asked> take_unsent() {
        std::vector<Asked> all;
        for (const Asked& a : asked_) {
            if (static_cast<int32_t>(a.number - sent_) > 0) all.push_back(a), sent_ = a.number;
        }
        return all;
    }

private:
    struct Arrival {
        Point at;
        uint64_t who;
    };
    bool shares() const { return host_ || known_; }
    bool been(const Point& at) const { return std::find(been_.begin(), been_.end(), at) != been_.end(); }
    void forget(const Point& at) { been_.erase(std::remove(been_.begin(), been_.end(), at), been_.end()); }
    void own(const Change& c) {
        if (host_) asked(c, 0);
        else asked_.push_back({++number_, c});
    }
    // Who has been where is of interest while it is in the set, or on its way there.
    void tidy() {
        const auto gone = [this](const Point& at) {
            return std::none_of(set_.begin(), set_.end(), [&at](const Spot& o) { return o.at == at; }) &&
                   std::none_of(asked_.begin(), asked_.end(), [&at](const Asked& a) { return a.change.spot.at == at; });
        };
        been_.erase(std::remove_if(been_.begin(), been_.end(), gone), been_.end());
        arrivals_.erase(std::remove_if(arrivals_.begin(), arrivals_.end(), [&gone](const Arrival& a) { return gone(a.at); }), arrivals_.end());
    }

    bool on_ = false, host_ = false;
    bool looked_ = false;   // seen_ is something
    bool known_ = false;    // a guest: the host has told its set
    bool changed_ = false;  // the host: everybody has to be told
    Set set_, seen_;
    std::vector<Point> been_;        // our player has been there: not on our map, whoever still has it
    std::vector<Arrival> arrivals_;  // the host: who has been where
    std::deque<Asked> asked_;
    uint32_t number_ = 0, sent_ = 0;
};

}  // namespace coop::waypoints
