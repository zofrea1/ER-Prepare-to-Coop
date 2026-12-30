// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The shared beacons (src/er/coop/waypointset.h): what the host and the guests have after changes that cross on the way.

#include "../src/er/coop/waypointset.h"

#include <cstdio>
#include <deque>
#include <random>
#include <vector>

namespace waypoint_test {

using namespace coop::waypoints;

// The game's own map: the first free place for a new one, and with five there the oldest goes.
struct Map {
    Set set;
    void put(const Point& at) {
        if (static_cast<int>(set.size()) >= kPlaces) set.erase(set.begin());
        set.push_back({static_cast<uint8_t>(first_free(set)), at});
    }
    void take(size_t i) { set.erase(set.begin() + static_cast<ptrdiff_t>(i)); }
};
// As waypoints.cpp: the game takes one away because the player has come to it.
template <class P>
void reach(P* p, size_t i) {
    const Spot spot = p->map.set[i];
    p->shared.reached(spot);
    p->map.take(i);
}
inline Set sorted(Set s) {
    std::sort(s.begin(), s.end(), [](const Spot& a, const Spot& b) { return a.place < b.place; });
    return s;
}

struct Player {
    Shared shared;
    Map map;
    std::deque<Shared::Asked> to_host;              // on the way
    std::deque<std::pair<Set, uint32_t>> to_guest;  // on the way
    uint32_t heard = 0;
    std::vector<Point> been;
    void look() {
        const Set want = shared.look(map.set);
        // As waypoints.cpp does it: what goes, then what comes, each into its own place.
        for (const Change& c : between(map.set, want)) {
            if (c.what == What::Taken) {
                map.set.erase(std::find(map.set.begin(), map.set.end(), c.spot));
            } else {
                map.set.push_back(c.spot);
            }
        }
        shared.shown(map.set);
    }
};

inline Point point(int n) { return {n * 10.0f, n * -3.0f, static_cast<uint8_t>(n % 3)}; }

template <class Check>
void plain(Check&& check) {
    Player host, guest;
    host.map.put(point(1)), host.map.put(point(2));
    guest.map.put(point(50));
    host.shared.begin(true), guest.shared.begin(false);
    host.look(), guest.look();
    check(host.shared.take_changed() && host.shared.set().size() == 2, "the host's own are the world's");
    check(guest.map.set.size() == 1 && guest.shared.take_unsent().empty(), "a guest's own stay their own until the host has told");
    guest.shared.told(host.shared.set(), 0), guest.look();
    check(guest.map.set == host.map.set, "the guest has the host's");
    check(guest.shared.take_unsent().empty(), "what we show is no change of the player's");
    guest.map.take(0), guest.map.put(point(3)), guest.look();
    auto asked = guest.shared.take_unsent();
    check(asked.size() == 2 && asked[0].change.what == What::Taken && asked[1].change.what == What::Set && asked[1].change.spot.place == 0, "one taken away, one set into its place");
    check(guest.shared.take_unsent().empty(), "asked once");
    guest.shared.told(host.shared.set(), 0), guest.look();
    check(guest.map.set.size() == 2 && has(guest.map.set, {0, point(3)}), "the host's word from before does not undo it");
    for (const auto& a : asked) host.shared.asked(a.change, 1), host.heard = a.number;
    host.look();
    check(sorted(host.map.set) == sorted(guest.map.set), "the host has it");
    guest.shared.told(host.shared.set(), host.heard), guest.look();
    check(sorted(host.map.set) == sorted(guest.map.set) && guest.shared.take_unsent().empty(), "and the guest still");
    for (int n = 10; n < 14; ++n) host.map.put(point(n)), host.look();
    check(host.shared.set().size() == 5 && !has(host.shared.set(), {1, point(2)}), "a sixth takes the place of the oldest");
    guest.shared.end();
    guest.map.set.clear();
    check(guest.shared.look(guest.map.set).empty() && !guest.shared.on(), "over");
}

// One that somebody has come to.
template <class Check>
void coming(Check&& check) {
    Player host, guest;
    host.shared.begin(true), guest.shared.begin(false);
    host.look(), guest.look();
    const auto pass = [&] {
        guest.look();
        for (const auto& a : guest.shared.take_unsent()) host.shared.asked(a.change, 1), host.heard = a.number;
        host.look();
        host.shared.settle({0, 1});
        if (host.shared.take_changed()) guest.shared.told(host.shared.set(), host.heard);
        host.look(), guest.look();
    };
    pass(), pass();
    host.map.put(point(1)), host.map.put(point(2));
    pass(), pass();
    check(guest.map.set.size() == 2, "two for both");
    reach(&host, 0);
    pass(), pass();
    check(host.map.set.size() == 1 && guest.map.set.size() == 2, "the host has been there: the guest still has it");
    reach(&guest, 0);
    pass(), pass();
    check(guest.map.set.size() == 1 && host.shared.set().size() == 1, "both have been there: it is done with");
    guest.map.put(point(3)), guest.look(), reach(&guest, guest.map.set.size() - 1);
    pass(), pass();
    check(has(host.map.set, {0, point(3)}) && guest.map.set.size() == 1, "come to me: set where one stands, it is there for the other");
    host.map.take(host.map.set.size() - 1);
    pass(), pass();
    check(host.shared.set().size() == 1 && host.map.set == guest.map.set, "taken away on the map: gone");
    host.map.take(0);
    pass(), pass();
    check(host.map.set.empty() && guest.map.set.empty(), "and the last one too");
}

// Four players set and take away at random, and every message comes late, in its order.
template <class Check>
void crossing(Check&& check, unsigned seed) {
    std::mt19937 dice(seed);
    const auto one_in = [&dice](unsigned n) { return dice() % n == 0; };
    Player all[4];
    int next = 100;
    all[0].shared.begin(true);
    for (int i = 1; i < 4; ++i) all[i].shared.begin(false), all[i].to_guest.push_back({{}, 0});
    const auto round = [&](bool play) {
        for (int i = 0; i < 4; ++i) {
            Player& p = all[i];
            if (play && one_in(6)) p.map.put(point(++next));
            if (play && !p.map.set.empty() && one_in(9)) p.map.take(dice() % p.map.set.size());
            if (play && !p.map.set.empty() && one_in(7)) {
                const size_t k = dice() % p.map.set.size();
                p.been.push_back(p.map.set[k].at);
                reach(&p, k);
            }
            if (!play || !one_in(3)) p.look();
            check(p.map.set.size() <= 5, "never more than five");
            const Set s = sorted(p.map.set);
            for (size_t k = 1; k < s.size(); ++k) check(s[k - 1].place != s[k].place, "no place twice");
            if (i) {
                for (const auto& a : p.shared.take_unsent()) p.to_host.push_back(a);
            } else if (p.shared.settle({0, 1, 2, 3}); p.shared.take_changed()) {
                for (int k = 1; k < 4; ++k) all[k].to_guest.push_back({p.shared.set(), all[k].heard});
            }
        }
        for (int i = 1; i < 4; ++i) {
            Player& p = all[i];
            while (!p.to_host.empty() && (!play || one_in(4))) {
                all[0].shared.asked(p.to_host.front().change, static_cast<uint64_t>(i));
                p.heard = p.to_host.front().number;
                p.to_host.pop_front();
            }
            while (!p.to_guest.empty() && (!play || one_in(4))) {
                p.shared.told(p.to_guest.front().first, p.to_guest.front().second);
                p.to_guest.pop_front();
            }
        }
    };
    for (int n = 0; n < 300; ++n) round(true);
    for (int n = 0; n < 12; ++n) round(false);
    for (const Player& p : all) {
        Set want;
        for (const Spot& o : all[0].shared.set()) {
            if (std::find(p.been.begin(), p.been.end(), o.at) == p.been.end()) want.push_back(o);
        }
        check(sorted(p.map.set) == sorted(want), "all have the host's set, with the same numbers, but for where they have been");
    }
    for (const Spot& o : all[0].shared.set()) {
        check(!std::all_of(std::begin(all), std::end(all), [&o](const Player& p) { return std::find(p.been.begin(), p.been.end(), o.at) != p.been.end(); }),
              "where all have been is done with");
    }
}

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok && ++failed <= 8) std::printf("waypoints: FAILED: %s\n", what);
    };
    plain(check);
    coming(check);
    for (unsigned seed = 1; seed <= 400; ++seed) crossing(check, seed);
    return failed;
}

}  // namespace waypoint_test
