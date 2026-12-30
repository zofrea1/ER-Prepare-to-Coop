// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of what is to come of Queelign once he is beaten at both of his places (counts.h). First the keeper alone, by
// the clock. Then his scripts as a model, with one, two and three players: every order of the two places, of who hosts, who has
// the place loaded, who joins late, leaves or drops out in the middle of it, and of when the keeper runs. Built by
// build_flag_test.bat.
#include "../../src/er/coop/counts.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <random>
#include <set>
#include <unordered_set>
#include <vector>

using namespace coop;
using counts::Flags;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed < 20) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

constexpr uint32_t kBelurat = 4875, kChurch = 4876, kBoth = 4860, kInsignia = 106920, kKey = 106930;

// ---------------------------------------------------------------- the keeper by the clock
struct Game : counts::Game {
    std::map<uint32_t, bool> on;
    bool away = false, refuses = false;
    int puts = 0;
    std::vector<uint32_t> bag, asked;
    bool waits[2] = {};  // the script of a place: it is loaded, and he had not been beaten there when it was
    counts::Keeper keeper{this};
    double at = 0;

    int get(uint32_t flag) override { return away ? -1 : on[flag] ? 1 : 0; }
    bool put(uint32_t flag, bool value) override {
        CHECK(!away && counts::of_a_count(flag));
        ++puts;
        if (!refuses) on[flag] = value;
        return !refuses;
    }
    bool had(uint32_t lot) override { return std::count(bag.begin(), bag.end(), lot) != 0; }
    void give(uint32_t lot) override {
        CHECK(!had(lot));
        asked.push_back(lot);
        if (!refuses) bag.push_back(lot);
    }
    int number() {
        int n = 0;
        for (int i = 0; i < 4; ++i) n |= on[4861 + i] << i;
        return n;
    }
    void loads(int place) { waits[place] = !on[place ? kChurch : kBelurat] && !on[kBoth]; }
    void leaves(int place) { waits[place] = false; }
    void script() {  // 90005755
        for (int place : {0, 1}) {
            if (!waits[place] || !on[place ? kChurch : kBelurat]) continue;
            waits[place] = false;
            const int n = number() < 2 ? number() + 1 : 2;
            for (int i = 0; i < 4; ++i) on[4861 + i] = (n >> i & 1) != 0;
            if (n == 2) on[kBoth] = true;
        }
    }
    bool second(Flags whose = Flags::Own) {
        at += 1;
        return keeper.tick(at, whose);
    }
};
using Lots = std::vector<uint32_t>;

void both_elsewhere() {  // two friends, one place each; or both came home with a guest
    for (int number : {0, 1, 2}) {
        for (int had = 0; had < 4; ++had) {
            for (const Flags whose : {Flags::Own, Flags::Hosts}) {
                Game g;
                g.on[kBelurat] = g.on[kChurch] = true;
                g.on[4861] = number == 1;
                g.on[4862] = number == 2;
                Lots missing;
                had & 1 ? g.bag.push_back(kInsignia) : missing.push_back(kInsignia);
                had & 2 ? g.bag.push_back(kKey) : missing.push_back(kKey);
                for (int i = 0; i < 5; ++i) CHECK(!g.second(whose));
                CHECK(g.puts == 0 && g.asked.empty());
                CHECK(g.second(whose));
                CHECK(g.number() == 2 && g.on[kBoth] && g.asked == (whose == Flags::Own ? missing : Lots{}));
                const int puts = g.puts;
                for (int i = 0; i < 20; ++i) CHECK(!g.second(whose));
                CHECK(g.puts == puts && g.asked.size() <= missing.size());
            }
        }
    }
}

void left_alone() {
    Game g;
    for (int i = 0; i < 20; ++i) CHECK(!g.second());
    g.on[kBelurat] = true;  // once: the script's business
    for (int i = 0; i < 20; ++i) CHECK(!g.second());
    CHECK(g.puts == 0 && g.asked.empty());
    g.on[kChurch] = true;
    // Somebody else's flags, or a world that is not there yet: nothing, and the time begins anew.
    for (int i = 0; i < 4; ++i) CHECK(!g.second());
    CHECK(!g.second(Flags::Others));
    for (int i = 0; i < 5; ++i) CHECK(!g.second());
    g.away = true;
    CHECK(!g.second());
    g.away = false;
    for (int i = 0; i < 5; ++i) CHECK(!g.second());
    CHECK(g.puts == 0 && g.asked.empty() && g.second() && g.asked == (Lots{kInsignia, kKey}));
    // From a visit straight home, and nobody looked in between: the time begins anew there too, and so does what is given.
    Game x;
    x.on[kBelurat] = x.on[kChurch] = true;
    for (int i = 0; i < 4; ++i) CHECK(!x.second(Flags::Hosts));
    for (int i = 0; i < 5; ++i) CHECK(!x.second());
    CHECK(x.puts == 0 && x.asked.empty() && x.second() && x.asked == (Lots{kInsignia, kKey}));
    for (int i = 0; i < 3; ++i) CHECK(!x.second(Flags::Hosts));
    x.bag = {kInsignia};
    for (int i = 0; i < 5; ++i) CHECK(!x.second());
    CHECK(x.asked.size() == 2);
    x.second();
    CHECK(x.asked == (Lots{kInsignia, kKey, kKey}));
    // The next journey clears the two places and the marks: looked at anew.
    x.on[kBelurat] = x.on[kChurch] = false;
    x.bag.clear();
    CHECK(!x.second());
    x.on[kBelurat] = x.on[kChurch] = true;
    for (int i = 0; i < 6; ++i) x.second();
    CHECK(x.asked.size() == 5);
    // All as it should be: not a word.
    Game right;
    for (const uint32_t f : {kBelurat, kChurch, kBoth, 4862u}) right.on[f] = true;
    right.bag = {kInsignia, kKey};
    for (int i = 0; i < 20; ++i) CHECK(!right.second());
    CHECK(right.puts == 0 && right.asked.empty());
    // Refused: once; and what is missing is asked for once in a stay (the giver has its own waiting list).
    Game no;
    no.refuses = no.on[kChurch] = no.on[kBelurat] = true;
    for (int i = 0; i < 50; ++i) CHECK(!no.second());
    CHECK(no.puts == 5 && no.asked == (Lots{kInsignia, kKey}));
    no.second(Flags::Others);
    for (int i = 0; i < 50; ++i) CHECK(!no.second());
    CHECK(no.puts == 5 && no.asked.size() == 4);
}

// Three games in one session, each with its own scripts, while the flags of the two places go between them.
void at_random() {
    std::mt19937 random(20261225);
    int mended = 0, both = 0;
    for (int round = 0; round < 4000; ++round) {
        Game g[3];
        bool there[3][2] = {};
        double told[2] = {-1, -1};  // when he was beaten there
        int by[2] = {};
        double now = 0;
        for (int frame = 0; frame < 900; ++frame) {
            now += 0.1;
            if (random() % 40 == 0) {  // somebody comes to a place or leaves it
                const int p = static_cast<int>(random() % 3), place = static_cast<int>(random() % 2);
                there[p][place] = !there[p][place];
                there[p][place] ? g[p].loads(place) : g[p].leaves(place);
            }
            const int place = static_cast<int>(random() % 2), p = static_cast<int>(random() % 3);
            if (random() % 100 == 0 && there[p][place] && told[place] < 0 && frame < 750) {
                told[place] = now;
                by[place] = p;
            }
            for (int i = 0; i < 3; ++i) {
                for (int w : {0, 1}) {  // told to the others a little later
                    if (told[w] >= 0 && now >= told[w] + (i == by[w] ? 0 : 0.3)) g[i].on[w ? kChurch : kBelurat] = true;
                }
                g[i].script();
                if (frame % 10 == 0) mended += g[i].keeper.tick(now, i ? Flags::Hosts : Flags::Own);
                CHECK(g[i].number() <= (told[0] >= 0) + (told[1] >= 0));
            }
        }
        const int done = (told[0] >= 0) + (told[1] >= 0);
        both += done == 2;
        for (Game& x : g) CHECK(x.on[kBoth] == (done == 2) && (done == 2 ? x.number() == 2 : x.puts == 0));
        CHECK(g[0].asked == (done == 2 ? Lots{kInsignia, kKey} : Lots{}) && g[1].asked.empty() && g[2].asked.empty());
    }
    CHECK(mended > 1000 && both > 1000);
}

// ---------------------------------------------------------------- his scripts, and every order
struct Store {  // one world's flags, as one game has them
    uint8_t beaten = 0;  // bit 0 Belurat, bit 1 the Church
    uint8_t number = 0;
    bool all = false;
    auto key() const { return beaten | number << 2 | all << 4; }
};
struct Player {
    Store home, visited;
    uint8_t had = 0;     // marks: bit 0 the insignia, bit 1 the key with the ash
    bool here = false;   // in the session; the first player is its host
    uint64_t key() const { return uint64_t(home.key() | had << 5 | here << 7) | uint64_t(here ? visited.key() : 0) << 8; }
};
struct State {
    std::vector<Player> p;  // the session's host first
    uint64_t key() const {
        std::vector<uint64_t> k;
        for (const Player& x : p) k.push_back(x.key());
        std::sort(k.begin() + 1, k.end());  // the others are alike
        uint64_t all = 0;
        for (const uint64_t x : k) all = all << 13 | x;
        return all;
    }
};
struct Model {
    bool all_travels = false;    // 4860, put on by a script, reaches the other games of the session
    bool all_goes_home = false;  // ... and a guest's own world, when that tells the same of him
    int puts = 0, gives = 0;

    // The keeper of one player, called until it has done what it does.
    void keep(Player& x, bool guest) {
        struct Ours : counts::Game {
            Model* model;
            Player* x;
            Store* s;
            int get(uint32_t f) override {
                if (f == kBoth) return s->all;
                return f == kBelurat || f == kChurch ? s->beaten >> (f - kBelurat) & 1 : s->number >> (f - 4861) & 1;
            }
            bool put(uint32_t f, bool on) override {
                ++model->puts;
                if (f == kBoth) s->all = on;
                else s->number = static_cast<uint8_t>((s->number & ~(1 << (f - 4861))) | on << (f - 4861));
                return true;
            }
            bool had(uint32_t lot) override { return x->had & (lot == kKey ? 2 : 1); }
            void give(uint32_t lot) override {
                CHECK(!had(lot));
                ++model->gives;
                x->had |= lot == kKey ? 2 : 1;
            }
        } ours;
        ours.model = this;
        ours.x = &x;
        ours.s = guest ? &x.visited : &x.home;
        counts::Keeper keeper(&ours);
        for (double t = 0; t < 8; ++t) keeper.tick(t, guest ? Flags::Hosts : Flags::Own);
    }
    static Store& used(State& s, size_t i) { return i ? s.p[i].visited : s.p[i].home; }

    // He comes to a place where he has not been beaten and goes down. `near`: who has the place loaded; `drops`: whose game
    // is gone from the session between what he leaves and the flag of the place. False: he does not come.
    bool beat(State& s, int place, unsigned near, unsigned drops) {
        std::vector<size_t> scripts;
        for (size_t i = 0; i < s.p.size(); ++i) {
            if ((near >> i & 1) && s.p[i].here && !(used(s, i).beaten >> place & 1) && !used(s, i).all) scripts.push_back(i);
        }
        if (scripts.empty()) return false;
        uint8_t left = 0;  // 90005768, in each game by its own number; and gifts.h: what one script gives, all are given
        for (const size_t i : scripts) {
            if (s.p[i].had != 3) left |= used(s, i).number == 0 ? 1 : 2;
        }
        for (Player& x : s.p) x.had |= x.here ? left : 0;
        for (size_t i = 1; i < s.p.size(); ++i) {
            if (drops >> i & 1) s.p[i].here = false;
        }
        const State before = s;
        bool all = false;
        for (size_t i = 0; i < s.p.size(); ++i) {  // 90005754: the place's flag, everybody's and with each guest home
            if (!s.p[i].here) continue;
            used(s, i).beaten |= 1 << place;
            s.p[i].home.beaten |= 1 << place;
        }
        for (const size_t i : scripts) {  // 90005755
            if (!s.p[i].here) continue;
            Store& f = used(s, i);
            f.number = static_cast<uint8_t>(std::min(2, f.number + 1));
            if (f.number == 2) all = f.all = true;
        }
        for (size_t i = 0; all && i < s.p.size(); ++i) {
            if (!s.p[i].here) continue;
            if (all_travels) used(s, i).all = true;
            const Player& was = before.p[i];
            if (i && all_goes_home && used(s, i).all && was.home.key() == was.visited.key()) s.p[i].home.all = true;
        }
        return true;
    }

    // Alone from here on: whatever is left to be beaten is beaten, and nothing may be missing at the end.
    void finish(Player x) {
        CHECK(!x.home.all || x.home.beaten == 3);  // else he never comes again
        for (const int first : {0, 1}) {
            State s{{x}};
            s.p[0].here = true;
            for (const int place : {first, 1 - first}) {
                if (s.p[0].home.beaten >> place & 1) continue;
                CHECK(beat(s, place, 1, 0));
                keep(s.p[0], false);
            }
            keep(s.p[0], false);
            CHECK(s.p[0].had == 3 && s.p[0].home.number == 2 && s.p[0].home.all && s.p[0].home.beaten == 3);
        }
    }

    size_t walk(int players) {
        std::deque<State> todo;
        std::unordered_set<uint64_t> seen;
        std::set<uint64_t> alone;
        const auto add = [&](const State& s) {
            if (seen.insert(s.key()).second) todo.push_back(s);
        };
        State first;
        first.p.resize(players);
        first.p[0].here = true;
        add(first);
        while (!todo.empty() && g_failed < 20) {
            const State s = todo.front();
            todo.pop_front();
            for (const Player& x : s.p) {
                if (alone.insert(x.home.key() | x.had << 5).second) {
                    const int put = puts, given = gives;
                    finish(x);
                    if (players > 1) continue;
                    CHECK(puts == put && gives == given);  // who never visits: not a flag, not a thing from us
                }
            }
            const unsigned everybody = 1u << players;
            for (int place : {0, 1}) {
                for (unsigned near = 1; near < everybody; ++near) {
                    for (unsigned drops = 0; drops < everybody; drops += 2) {
                        State t = s;
                        if (beat(t, place, near, drops)) add(t);
                    }
                }
            }
            for (int i = 0; i < players; ++i) {
                State t = s;
                if (t.p[i].here) {
                    keep(t.p[i], i != 0);
                    add(t);
                }
                if (!i) continue;
                t = s;  // comes, with the host's flags of now, or goes
                t.p[i].here = !t.p[i].here;
                if (t.p[i].here) t.p[i].visited = t.p[0].home;
                add(t);
                t = s;  // the session is over, and the next is this one's
                for (Player& x : t.p) x.here = false;
                std::swap(t.p[0], t.p[i]);
                t.p[0].here = true;
                add(t);
            }
        }
        return seen.size();
    }
};

void every_order() {
    size_t states = 0;
    for (int variant = 0; variant < 4; ++variant) {
        for (int players = 1; players <= 3; ++players) {
            Model m;
            m.all_travels = variant & 1;
            m.all_goes_home = variant & 2;
            const size_t n = m.walk(players);
            CHECK(n > (players == 1 ? 3u : players == 2 ? 100u : 5000u));
            CHECK((m.gives > 0) == (players > 1));
            states += n;
        }
    }
    std::printf("counts: %zu states of Queelign's two places\n", states);
}

// The two that were found by reading, by name.
void as_reported() {
    for (const bool other_way : {false, true}) {
        Model m;
        State s;
        s.p.resize(2);
        Player& host = s.p[0];
        Player& guest = s.p[1];
        // One of the two has beaten him in Belurat already, and has the insignia.
        Player& knows_him = other_way ? guest : host;
        knows_him.home = {1, 1, false};
        knows_him.had = 1;
        host.here = guest.here = true;
        guest.visited = host.home;
        CHECK(m.beat(s, 1, 3, 0));
        CHECK(guest.had == (other_way ? 1 : 2));  // the insignia once more is nothing; the key first
        guest.here = false;
        m.keep(guest, false);
        CHECK(m.gives == (other_way ? 1 : 0) && guest.had == (other_way ? 3 : 2) && guest.home.number == (other_way ? 2 : 0));
        if (other_way) continue;
        State home{{guest}};
        home.p[0].here = true;
        CHECK(m.beat(home, 0, 1, 0) && home.p[0].had == 3);  // the insignia, by the script itself
        m.keep(home.p[0], false);
        CHECK(m.gives == 0 && home.p[0].home.number == 2 && home.p[0].home.all);
    }
}
}  // namespace

int main() {
    both_elsewhere();
    left_alone();
    at_random();
    as_reported();
    every_order();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "counts: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
