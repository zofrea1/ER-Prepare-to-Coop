// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the gifts for everybody (src/er/coop/gifts.cpp): the table, and random evenings of up to six players who
// join, load, die, watch scenes, go home and are given things. At the end everybody has everything that was given while they were
// there, once, and nothing else. Built by build_flag_test.bat; the game's calls and the messages are handout_test.cpp's.
#include "../../src/er/coop/flagtable.h"
#include "../../src/er/coop/gifts.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <vector>

using namespace coop::gifts;
namespace flagtable = coop::flagtable;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed <= 20) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

void table() {
    for (const uint32_t e : {1410u, 1420u, 4930u, 13003711u, 31003714u, 90005774u, 900005571u, 1051563701u}) CHECK(told(e));
    // What everybody's game pays, what each picks up alone, what somebody pays for, an enemy's reward (drops.cpp), the
    // journey's start, and no script at all.
    for (const uint32_t e : {0u, 1100u, 1200u, 3050u, 4857u, 90005750u, 90005110u, 15000713u, 2045472690u, 90005300u, 90005860u, 701u,
                             4932u, 0xFFFFFFFFu}) {
        CHECK(!told(e));
    }
    CHECK(gesture_mark(1) == 60801 && gesture_mark(41) == 60819 && gesture_mark(105) == 60847 && gesture_mark(116) == 60865);
    CHECK(!gesture_mark(0) && !gesture_mark(6) && !gesture_mark(117) && !gesture_mark(0xFFFFFFFF));
}

// Rewards that exclude each other: any order of what a player gets, by gift or by hand.
std::set<uint32_t> g_on;
bool is_on(uint32_t mark) { return g_on.count(mark) != 0; }
void sides() {
    struct Pair {
        std::vector<uint32_t> one, other;
    };
    const Pair pairs[] = {{{400323}, {400480}}, {{400101}, {400400}}, {{400174}, {400175}}, {{400590}, {400594}},
                          {{400592, 400622, 400623}, {400595, 400624, 400625}}, {{400690}, {400692}}, {{400670}, {400671}},
                          {{400700}, {400704}}, {{400634}, {400636}}, {{9504}, {130100}}};
    for (const Pair& p : pairs) {
        for (const bool turned : {false, true}) {
            const auto& mine = turned ? p.other : p.one;
            const auto& theirs = turned ? p.one : p.other;
            for (const uint32_t m : mine) {
                g_on.clear();
                CHECK(!other_side({m}, &is_on));
                for (const uint32_t t : theirs) {
                    g_on = {t, 400020, 400021, 0};
                    CHECK(other_side({m}, &is_on) && other_side({400020, m}, &is_on));
                    CHECK(!other_side({t}, &is_on) && !other_side({400021}, &is_on) && !other_side({}, &is_on));
                    // The other side's were switched on because this player has something of this one: the rest of it is theirs.
                    g_on.insert(mine.back());
                    CHECK(other_side({m}, &is_on) == (m == 400175));  // (Alexander's: with both on, it was the game)
                }
            }
        }
    }
    g_on = {400323, 400101};  // one story's says nothing of another's
    CHECK(!other_side({400174}, &is_on) && !other_side({400595}, &is_on));
    // The bell bearing that everybody finds who has followed Ranni is not Nepheli's puppet.
    g_on = {400149};
    CHECK(!other_side({400422}, &is_on) && to_shut(&is_on).empty());
}

// The end of a visit: the other side's marks go on, but for some, and a flag of ours beside them.
void shutting() {
    const std::vector<std::vector<uint32_t>> pairs[] = {
        {{400323}, {400480}}, {{400101}, {400400}}, {{400590}, {400594}}, {{400592, 400622, 400623}, {400595, 400624, 400625}},
        {{400690}, {400692}}, {{400670}, {400671}}, {{400700}, {400704}}, {{400634}, {400636}}, {{9504}, {130100}},
        {{400174}, {400175}}};
    const std::set<uint32_t> left_alone{400594, 9504};
    std::set<uint32_t> flags;  // ours
    const auto shut_now = [&flags] {
        const std::vector<Shut> all = to_shut(&is_on);
        for (const Shut& s : all) {
            CHECK(is_on(s.flag) != s.on);
            if (s.flag >= 400900) flags.insert(s.flag);
            if (s.on) g_on.insert(s.flag); else g_on.erase(s.flag);
        }
        return all.size();
    };
    g_on.clear();
    CHECK(to_shut(&is_on).empty());
    for (const auto& pair : pairs) {
        for (const int side : {0, 1}) {
            const std::vector<uint32_t>&mine = pair[side], &theirs = pair[1 - side];
            for (const uint32_t m : mine) {
                g_on = {m, 400020};
                CHECK(!shut(theirs, &is_on) || m == 400174);
                const size_t n = shut_now();
                CHECK(n == 1 + static_cast<size_t>(std::count_if(theirs.begin(), theirs.end(), [&](uint32_t t) { return !left_alone.count(t); })) ||
                      m == 400174);
                for (const uint32_t t : theirs) {
                    CHECK(shut({400021, t}, &is_on) && other_side({t}, &is_on));
                    CHECK(is_on(t) == !left_alone.count(t) || m == 400174);
                }
                for (const uint32_t t : mine) CHECK(!shut({t}, &is_on) && !other_side({t}, &is_on));
                CHECK(shut_now() == 0);  // the next visit's end finds nothing to do
                // Those that are left alone can still be had by hand: they are no reward then either.
                for (const uint32_t t : theirs) g_on.insert(t);
                CHECK(shut(theirs, &is_on) && !shut(mine, &is_on) && shut_now() == 0);
                // The next journey takes the marks away, and ours with them. If it did not, they would say nothing.
                std::set<uint32_t> after = g_on;
                g_on.clear();
                CHECK(!shut(theirs, &is_on) && !shut(mine, &is_on) && to_shut(&is_on).empty());
                for (uint32_t f : flags) if (after.count(f)) g_on.insert(f);
                CHECK(!shut(theirs, &is_on) && !shut(mine, &is_on) && !other_side(theirs, &is_on) && to_shut(&is_on).empty());
                g_on.insert(theirs[0]);  // and now the other side is ours
                CHECK(!shut(theirs, &is_on));
                shut_now();
                CHECK(shut(mine, &is_on) && !shut(theirs, &is_on) && shut_now() == 0);
            }
        }
        // Who has something of both, by whatever way, keeps both.
        if (pair[0][0] == 400174) continue;  // (there the game has put it on)
        g_on = {pair[0][0], pair[1][0]};
        CHECK(to_shut(&is_on).empty() && !shut(pair[0], &is_on) && !shut(pair[1], &is_on));
    }
    // Igon's things lie in three places: alive to the end, killed earlier in the one or in the other. One set is all there is.
    // The first one's mark stays off: the smith's copy of the ash asks for it.
    const uint32_t igons[] = {400712, 400714, 400711};
    for (const uint32_t mine : igons) {
        g_on = {mine};
        for (const bool at_the_end : {false, true}) {
            if (at_the_end) CHECK(shut_now() > 0 && shut_now() == 0);
            for (const uint32_t m : igons) CHECK(other_side({m}, &is_on) == (m != mine) && shut({m}, &is_on) == (at_the_end && m != mine));
        }
        for (const uint32_t m : igons) CHECK(is_on(m) == (m == mine || m != 400712));
        for (const uint32_t m : igons) g_on.erase(m);  // the next journey
        CHECK(to_shut(&is_on).empty());
        for (const uint32_t m : igons) CHECK(!other_side({m}, &is_on));
    }
    // Two flags for each pair, all in one block with the item marks, and none that the game's data knows. They stand in players'
    // saves: a pair keeps its two, and those of a pair that is gone (400960, 400961) are used no more.
    std::set<uint32_t> numbers;
    for (uint32_t f = 400940; f < 400966; ++f) {
        if (f != 400960 && f != 400961) numbers.insert(f);
    }
    CHECK(flags == numbers);
    const uint32_t kept[][3] = {{400323, 400480, 400941}, {400400, 400101, 400942}, {400592, 400595, 400949}, {400712, 400714, 400957},
                                {400634, 400636, 400959}, {9504, 130100, 400963}, {400714, 400711, 400965}};
    for (const auto& [mine, theirs, number] : kept) {
        g_on = {mine};
        shut_now();
        CHECK(is_on(number) && other_side({theirs}, &is_on));
    }
    for (uint32_t f : flags) CHECK(flagtable::of(f).group == flagtable::kUnknown && flagtable::saved(f));
    uint32_t other = 0;
    CHECK(fought(7610, &other) && other == 7611 && fought(7611, &other) && other == 7610 && !fought(7612, &other) && !fought(0, &other));
}

// ---------------------------------------------------------------- an evening
struct Player final : Game {
    std::map<uint32_t, bool> marks;  // the player's own, two for each thing (a lot has two rows)
    std::map<uint32_t, int> times;   // how often each came
    std::set<uint32_t> before;       // what they had when the evening began
    std::set<uint32_t> due;          // what was given while they were there, or to themselves
    Owed owed;
    bool here = false;               // in the session
    int busy = 0;                    // frames until they stand

    bool stands() override { return !busy; }
    bool has(const Gift& g) override { return marks[g.id * 2] && marks[g.id * 2 + 1]; }
    bool excluded(const Gift&) override { return false; }
    void give(const Gift& g) override {  // as the game's award: each row by its own mark
        CHECK(!busy);
        for (const uint32_t row : {g.id * 2, g.id * 2 + 1}) {
            if (marks[row]) continue;
            marks[row] = true;
            ++times[row];
        }
    }
};

void evening(uint32_t seed, long* given, long* waited) {
    std::mt19937 rng(seed);
    const auto dice = [&rng](int n) { return static_cast<int>(rng() % static_cast<uint32_t>(n)); };
    std::vector<Player> all(static_cast<size_t>(2 + dice(5)));
    all[0].here = true;
    constexpr int kThings = 14;
    for (Player& p : all) {  // each has their own story behind them
        for (uint32_t row = 2; row < 2 * kThings; ++row) {
            if (dice(4) == 0) {
                p.marks[row] = true;
                p.before.insert(row);
            }
        }
    }
    const auto step = [&](Player& p) {
        for (;;) {
            const size_t before = p.owed.size();
            const Owed::Step s = p.owed.step(p);
            CHECK(p.owed.size() == before - (s.done != Owed::Done::Nothing));
            CHECK(s.done != Owed::Done::Failed);
            *given += s.done == Owed::Done::Given;
            if (s.done == Owed::Done::Nothing || s.done == Owed::Done::Given) return;
        }
    };
    for (int frame = 0; frame < 700; ++frame) {
        for (size_t i = 0; i < all.size(); ++i) {
            Player& p = all[i];
            if (p.busy) --p.busy;
            if (!p.busy && dice(60) == 0) p.busy = 1 + dice(40);  // a load, a death, a scene
            if (i && dice(90) == 0) {                             // they come, or they go home
                p.here = !p.here;
                p.busy = 1 + dice(30);
            }
        }
        if (dice(12) == 0) {  // somebody's game gives something
            Player& giver = all[static_cast<size_t>(dice(static_cast<int>(all.size())))];
            if (giver.here && !giver.busy) {
                Gift g;
                g.kind = Kind::Lot;
                g.id = static_cast<uint32_t>(1 + dice(kThings - 1));
                giver.give(g);
                giver.due.insert(g.id);
                for (Player& p : all) {
                    if (&p == &giver || !p.here) continue;
                    *waited += p.busy != 0;
                    p.due.insert(g.id);
                    p.owed.add(g);
                    CHECK(!p.owed.add(g));  // told again: once in the list
                }
            }
        }
        for (Player& p : all) step(p);
    }
    for (int i = 0; i < 30; ++i) {  // everybody has stood up again, wherever they are
        for (Player& p : all) {
            p.busy = 0;
            step(p);
        }
    }
    for (Player& p : all) {
        CHECK(!p.owed.size());
        for (uint32_t row = 2; row < 2 * kThings; ++row) {
            const bool had = p.before.count(row) != 0, due = p.due.count(row / 2) != 0;
            CHECK(p.marks[row] == (had || due));
            CHECK(p.times[row] == (due && !had ? 1 : 0));
        }
    }
}

struct One final : Game {
    bool standing = true, works = true;
    std::set<uint32_t> own, never;
    std::vector<uint32_t> got;
    bool stands() override { return standing; }
    bool has(const Gift& g) override { return own.count(g.id) != 0; }
    bool excluded(const Gift& g) override { return never.count(g.id) != 0; }
    void give(const Gift& g) override {
        got.push_back(g.id);
        if (works) own.insert(g.id);
    }
};
void one_by_one() {
    One game;
    Owed owed;
    CHECK(owed.step(game).done == Owed::Done::Nothing);
    CHECK(!owed.add({Kind::Lot, 0}) && owed.add({Kind::Lot, 5}) && !owed.add({Kind::Lot, 5}));
    // A lot and a gesture of one number are two things.
    CHECK(owed.add({Kind::Gesture, 5}) && owed.add({Kind::Lot, 7}) && owed.size() == 3);
    owed.clear();
    game.own = {6};
    for (const uint32_t id : {5u, 6u, 7u}) owed.add({Kind::Lot, id});
    game.standing = false;
    CHECK(owed.step(game).done == Owed::Done::Nothing && owed.size() == 3);
    game.standing = true;
    CHECK(owed.step(game).done == Owed::Done::Given && owed.size() == 2 && owed.all()[0].id == 6);
    CHECK(owed.step(game).done == Owed::Done::Had && owed.step(game).gift.id == 7 && !owed.size());
    CHECK(game.got == (std::vector<uint32_t>{5, 7}));
    game.never = {5, 9};
    for (const uint32_t id : {9u, 5u}) owed.add({Kind::Lot, id});
    CHECK(owed.step(game).done == Owed::Done::Excluded && owed.step(game).done == Owed::Done::Had && !owed.size());
    CHECK(game.got.size() == 2);
    // A game that does nothing when it is asked: said, and not asked again in every frame.
    game.works = false;
    owed.add({Kind::Lot, 8});
    CHECK(owed.step(game).done == Owed::Done::Failed && !owed.size());
}
}  // namespace

int main() {
    table();
    sides();
    shutting();
    one_by_one();
    long given = 0, waited = 0;
    for (uint32_t seed = 1; seed <= 3000; ++seed) evening(seed, &given, &waited);
    CHECK(given > 20000 && waited > 20000);
    if (g_failed) {
        std::printf("%d check(s) FAILED\n", g_failed);
    } else {
        std::printf("gifts: all pass (%ld given to the others, %ld told in a load)\n", given, waited);
    }
    return g_failed ? 1 : 0;
}
