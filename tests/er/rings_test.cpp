// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the way into the Evergaols (rings.h): whatever comes from other games, from old saves and from blocks that
// come and go, the flags of the way in are what this player's own game made of them.
// Built by build_flag_test.bat.
#include "../../src/er/coop/flagtable.h"
#include "../../src/er/coop/rings.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <set>

using namespace coop;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed < 20) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

struct Store : rings::Flags {
    std::map<uint32_t, bool> on;
    std::set<uint32_t> away;  // blocks
    int puts = 0;
    int get(uint32_t flag) override { return away.count(flag / 1000) ? -1 : on[flag] ? 1 : 0; }
    void put(uint32_t flag, bool value, const char*) override {
        CHECK(!away.count(flag / 1000) && on[flag] != value);
        on[flag] = value;
        ++puts;
    }
};

void table() {
    std::set<uint32_t> seen;
    for (size_t i = 0; i < rings::kRings; ++i) {
        const rings::Ring& r = rings::rings()[i];
        CHECK(rings::of_boss(r.boss) == &r && r.bar > 0 && r.chr && r.kneels == (r.boss != 2049440800));
        for (const uint32_t f : {r.going_in, r.inside, r.boss_out}) {
            CHECK(seen.insert(f).second && flagtable::of(f).group == flagtable::kMachine && !flagtable::lasting_world(f));
        }
        CHECK((r.answered != 0) == (r.boss == 2049440800));
        if (r.answered) {
            CHECK(seen.insert(r.answered).second && flagtable::of(r.answered).group == flagtable::kMachine && !flagtable::saved(r.answered));
        }
        CHECK(flagtable::saved(r.going_in) && !flagtable::saved(r.inside) && !flagtable::saved(r.boss_out));
        CHECK(flagtable::of(r.boss).group == flagtable::kWorldWitnessed);  // everybody hears that it is dead
    }
    const uint32_t boss = 1033420800;
    const uint8_t* const args = reinterpret_cast<const uint8_t*>(&boss);
    for (const uint32_t e : {90005881u, 90005883u, 1039502575u, 1039502576u, 1042332575u, 1042332576u}) {
        CHECK(rings::boss_behind(e, args, 4) == boss && rings::boss_behind(e, args, 3) == 0 && rings::boss_behind(e, nullptr, 4) == 0);
    }
    CHECK(rings::boss_behind(2049442801, nullptr, 0) == 2049440800);
    for (const uint32_t e : {0u, 90005880u, 90005882u, 90005884u, 90005885u}) CHECK(rings::boss_behind(e, args, 4) == 0);
    CHECK(!rings::of_boss(0) && !rings::of_boss(boss + 5));
}

// Which scripts begin anew for a ring: those that have its flag among their parameters, in the maps' data.
void which_scripts() {
    const rings::Ring& ours = *rings::of_boss(1044350800);
    const rings::Ring& gaol = *rings::of_boss(2049440800);
    const uint32_t appears[] = {1044350800, 1044350805, 1044352800, 1044350800, 1044352806, 1044355810, 1044351800};
    const uint32_t music[] = {1044350800, 0, 1044352806, 1044352807};
    const uint32_t weather[] = {1044350800, 1044350805};
    const auto asks = [](uint32_t event, const auto& own, const rings::Ring& r, size_t cut = 0) {
        return rings::asks_way_in(event, reinterpret_cast<const uint8_t*>(own), sizeof(own) - cut, r);
    };
    CHECK(asks(90005882, appears, ours) && asks(1053562820, weather, ours) && !asks(90005885, music, ours));
    CHECK(!asks(1053562820, weather, ours, 1) && !rings::asks_way_in(90005882, nullptr, 40, ours));
    for (size_t i = 0; i < rings::kRings; ++i) {
        const rings::Ring& r = rings::rings()[i];
        CHECK(asks(90005882, appears, r) == (r.boss == ours.boss));
        CHECK(rings::asks_way_in(2049442802, nullptr, 0, r) == (&r == &gaol) && rings::asks_way_in(2049442801, nullptr, 0, r) == (&r == &gaol));
        CHECK(!rings::asks_way_in(2049442800, nullptr, 0, r));
    }
}

void one_way_in() {
    Store s;
    rings::OwnWay way(&s);
    const rings::Ring r = rings::rings()[3];
    const auto ours = [&](uint32_t flag, bool on) { s.on[flag] = on, way.set_here(flag, on, true); };
    // An old save, and nobody has pressed.
    s.on[r.going_in] = true;
    way.tick();
    CHECK(!s.on[r.going_in] && s.puts == 1);
    // We press; the load brings the host's block, where it is off; the ring's script finds it on.
    ours(r.going_in, true);
    way.tick();
    CHECK(s.on[r.going_in]);
    way.copy_comes();
    s.on[r.going_in] = false;
    way.copy_came();
    CHECK(s.on[r.going_in]);
    // The same with a block that is away in the load.
    s.away.insert(r.going_in / 1000);
    way.tick();
    way.copy_comes();
    s.away.clear();
    s.on[r.going_in] = false;
    way.copy_came();
    CHECK(s.on[r.going_in]);
    ours(r.going_in, false);
    ours(r.inside, true);
    // The next copy: a friend goes in, or the host's flag was left on. And the host is not in there.
    way.copy_comes();
    s.on[r.going_in] = true, s.on[r.inside] = false, s.on[r.boss_out] = true;
    way.copy_came();
    CHECK(!s.on[r.going_in] && s.on[r.inside] && !s.on[r.boss_out]);
    // Pressed, and then another save is loaded, in which it is on too.
    ours(r.going_in, true);
    s.on[r.going_in] = false;
    way.tick();
    s.on[r.going_in] = true;
    way.tick();
    CHECK(!s.on[r.going_in]);
    // Pressed, and the session is over before the load.
    ours(r.going_in, true);
    way.other_flags();
    CHECK(!s.on[r.going_in] && !s.on[r.inside]);
    way.copy_comes();
    way.copy_came();
    CHECK(!s.on[r.going_in]);

    // A friend is in there, and the game tells the host's game so (packet 22), which has not loaded the map: nobody here is.
    CHECK(way.inside() == -1 && way.on_the_way() == -1);
    s.on[r.inside] = s.on[r.boss_out] = true;
    way.set_here(r.inside, true, false);
    way.set_here(r.boss_out, true, false);
    CHECK(way.inside() == -1);
    way.copy_comes();  // the host comes there, and the map's owner is the friend
    s.on[r.inside] = s.on[r.boss_out] = true;
    way.copy_came();
    CHECK(!s.on[r.inside] && !s.on[r.boss_out]);
    // We go in ourselves, and travel away: the sky, the bar and the music stay there.
    ours(r.going_in, true);
    CHECK(way.on_the_way() == 3 && way.asked_for() == 3 && way.inside() == -1);
    ours(r.inside, true);
    ours(r.boss_out, true);
    ours(r.going_in, false);
    CHECK(way.on_the_way() == -1 && way.asked_for() == -1 && way.inside() == 3 && !way.beaten(3));
    way.load_begins();
    CHECK(!s.on[r.inside] && !s.on[r.boss_out] && way.inside() == -1);
    way.copy_comes();
    s.on[r.inside] = true;
    way.copy_came();
    CHECK(!s.on[r.inside]);
    // Kneeling, and a load takes us away.
    ours(r.going_in, true);
    way.load_begins();
    CHECK(!s.on[r.going_in] && way.on_the_way() == -1);
    way.tick();
    CHECK(!s.on[r.going_in]);
    // Its scripts begin anew with us in there; and nobody takes us in.
    way.takes_in(3);
    CHECK(s.on[r.going_in] && way.on_the_way() == 3);
    way.tick();
    CHECK(s.on[r.going_in]);
    way.lets_go(3);
    CHECK(!s.on[r.going_in] && way.on_the_way() == -1);
    way.takes_in(-1), way.lets_go(-1), way.takes_in(99);
    CHECK(!way.beaten(-1) && !way.beaten(99));
    // A rest takes back by itself what is of the moment: a friend's word later is a friend's.
    ours(r.inside, true);
    s.on[r.inside] = false;
    way.tick();
    s.on[r.inside] = true;
    CHECK(way.inside() == -1);
    ours(r.inside, true);
    way.load_seen();
    CHECK(way.inside() == -1);
    s.on[r.boss] = true;
    CHECK(way.beaten(3));
}

// Who is before the gaol, by the answer they gave: nobody else's answer takes our player in, and ours does so once.
void the_answer() {
    Store s;
    rings::OwnWay way(&s);
    const int gaol = static_cast<int>(rings::of_boss(2049440800) - rings::rings());
    const rings::Ring& r = rings::rings()[gaol];
    const auto ours = [&](uint32_t flag, bool on, bool by_script) { s.on[flag] = on, way.set_here(flag, on, by_script); };
    // The host has answered, and we come to his world, or a lost link has left it on.
    way.copy_comes();
    s.on[r.answered] = true;
    way.copy_came();
    CHECK(!s.on[r.answered]);
    s.on[r.answered] = true;
    way.tick();
    CHECK(!s.on[r.answered]);
    // We answer (a talk does it, no script), and are in there. It stays on, for a rest does not reach a visitor's flags.
    ours(r.answered, true, false);
    way.tick();
    way.copy_comes();
    s.on[r.answered] = false;
    way.copy_came();
    CHECK(s.on[r.answered] && way.on_the_way() == -1);
    ours(r.going_in, true, true);
    CHECK(way.on_the_way() == gaol);
    ours(r.inside, true, true);
    ours(r.going_in, false, true);
    way.tick();
    CHECK(s.on[r.answered] && way.inside() == gaol);
    // We fall in there: the load finds nothing that would take us in again, whatever the host's game says.
    way.load_begins();
    CHECK(!s.on[r.answered] && !s.on[r.inside] && way.inside() == -1);
    way.copy_comes();
    s.on[r.answered] = true;
    way.copy_came();
    way.tick();
    CHECK(!s.on[r.answered]);
    // Nobody takes us in: before the scripts begin anew it is off, or they would carry us in at once.
    ours(r.answered, true, false);
    ours(r.going_in, true, true);
    way.lets_go(gaol);
    CHECK(!s.on[r.answered] && !s.on[r.going_in]);
    // Another's flags are in use from now on.
    ours(r.answered, true, false);
    way.other_flags();
    CHECK(!s.on[r.answered]);
}

// A player at a stone, with the ring's script as the game runs it (90005880 to 90005882): it reads "goes in" when it begins, and
// takes them in one frame later. A reset takes some frames, and has all scripts begin anew before it is done.
struct Ring : rings::WayIn::Game {
    static constexpr int kIt = 7;
    const rings::Ring& r = rings::rings()[kIt];
    Store s;
    rings::OwnWay own{&s};
    rings::WayIn way{*this};
    double t = 10;
    bool kneeling = false, wall = false;
    bool stone = true;    // it glows, and its script (90005881) waits for the button
    int next = 0;         // the script's: frames until it takes them in, 0: it has ended
    int reset = 0;        // frames until it is done
    int anew = 0, freed = 0, taken = 0;
    bool script_lost = false;
    bool visitor = false; // a rest does not reach their flags of the moment
    int warp = 0;         // the stone's script: frames until its warp, which nothing calls back once it is noted
    int fade = 0;         // ... and from there until the game wants the world put back for it
    int asked = 0;
    double last_reset = 0;

    int inside() override { return own.inside(); }
    int asked_for() override { return own.asked_for(); }
    bool beaten(int ring) override { return own.beaten(ring); }
    void takes_in(int ring) override { own.takes_in(ring); }
    void begin_anew(int ring) override {
        CHECK(ring == kIt && reset == 0);
        ++anew;
        begins();
    }
    void lets_go(int ring) override {
        CHECK(ring == kIt);
        if (own.inside() != ring) kneeling = false;
        own.lets_go(ring);
        ++freed;
    }
    int deaf = 0;         // that many asks for the rise go by
    int rises = 0;        // asked for by us
    void rise() { kneeling = deaf > 0 && deaf--; }
    bool kneels() override { return kneeling; }
    void stand_up() override {
        CHECK(kneeling && own.inside() == kIt);
        ++rises;
        rise();
    }
    int errors = 0;
    void log(int ring, const char*) override { errors += ring < 0; }

    void flag(uint32_t f, bool on) { s.on[f] = on, own.set_here(f, on, true); }
    void begins() {  // the script, from its first line on
        next = 0;
        warp = 0;
        wall = false;
        stone = !s.on[r.boss] && !s.on[r.going_in];
        if (s.on[r.boss] || !s.on[r.going_in] || script_lost) return;
        next = 2;
    }
    void press() {
        CHECK(stone);
        stone = false;
        kneeling = true;
        flag(r.going_in, true);
        way.pressed();
    }
    void press_the_stone() {  // as the game has it: the wish for the reset comes 2.3 seconds later
        CHECK(stone);
        stone = false;
        kneeling = true;
        flag(r.going_in, true);
        warp = 91;
    }
    void put_back() {
        CHECK(reset == 0);
        way.world_put_back(t);
        reset = 9;
        last_reset = t;
    }
    void frame() {
        t += 1.0 / 60;
        if (reset > 0 && --reset == 3) {
            if (!visitor) s.on[r.inside] = s.on[r.boss_out] = false;  // what is of the moment goes, without a word
            begins();
        }
        if (next > 0 && --next == 0) {
            flag(r.inside, true);
            flag(r.going_in, false);
            rise();
            wall = true;
            ++taken;
        }
        if (warp > 0 && --warp == 0) fade = 46;
        if (fade > 0 && --fade == 0) {
            way.pressed();
            ++asked;
        }
        own.tick();
        way.tick(reset > 0, t);
    }
    void run(double seconds) {
        for (int i = 0; i < seconds * 60; ++i) frame();
    }
    bool in() { return own.inside() == kIt && wall && !kneeling && !s.on[r.going_in]; }
    bool out() { return own.inside() == -1 && !wall && !kneeling && !s.on[r.going_in]; }
};

void the_way_in() {
    {   // the world is put back for it
        Ring g;
        g.press();
        g.run(0.3);
        CHECK(g.kneeling);
        g.put_back();
        g.run(3);
        CHECK(g.in() && g.taken == 1 && g.anew == 0 && g.freed == 0 && g.way.waits_for() == -1);
    }
    for (int deaf = 0; deaf < 3; ++deaf) {  // two pressed a second apart: the friend's reset, and the rise goes by
        Ring g;
        g.press_the_stone();
        g.run(1.2);
        g.deaf = deaf;
        g.put_back();
        g.run(0.9);
        CHECK(g.own.inside() == Ring::kIt && g.kneeling == (deaf > 0) && g.rises == 0);
        g.run(2.5);
        CHECK(g.in() && g.taken == 1 && g.rises == deaf && g.anew == 0 && g.freed == 0);
        g.kneeling = true;  // whatever it is later: not ours
        g.run(5);
        CHECK(g.rises == deaf);
    }
    {   // it is refused: the ring's scripts alone
        Ring g;
        g.press();
        g.run(0.1);
        g.way.goes_on();
        g.run(0.2);
        CHECK(g.in() && g.anew == 1 && g.taken == 1);
        g.run(30);
        CHECK(g.in() && g.anew == 1 && g.freed == 0);
        // The answer comes after all, or a friend's rest: the scripts begin anew, and take them in once more.
        g.put_back();
        CHECK(g.s.on[g.r.going_in]);
        g.run(3);
        CHECK(g.in() && g.taken == 2 && g.anew == 1);
        // They travel away. Nothing of the ring comes along, and nothing holds them.
        g.own.load_begins();
        g.way.load_begins();
        g.begins();
        g.run(3);
        CHECK(g.out() && g.taken == 2 && g.freed == 0);
        g.put_back();
        g.run(3);
        CHECK(g.out() && g.taken == 2);
    }
    for (int gap = 0; gap < 20; ++gap) {  // refused, and a friend's rest a few frames later, at any moment of the way in
        Ring g;
        g.press();
        g.way.goes_on();
        for (int i = 0; i < gap; ++i) g.frame();
        g.put_back();
        g.run(5);
        CHECK(g.in() && g.freed == 0);
    }
    {   // a word that nobody waits for
        Ring g;
        g.way.goes_on();
        g.way.pressed();
        g.way.goes_on();
        g.run(3);
        CHECK(g.out() && g.anew == 0 && g.freed == 0);
    }
    for (const bool granted : {false, true}) {  // the boss falls while they kneel
        Ring g;
        g.press();
        g.s.on[g.r.boss] = true;
        if (granted) g.put_back();
        else g.way.goes_on();
        g.run(0.5);
        CHECK(g.kneeling);
        g.run(1.5);
        CHECK(g.out() && g.freed == 1 && g.taken == 0);
        g.run(30);
        CHECK(g.freed == 1);
    }
    for (const bool granted : {false, true}) {  // the script does not come: once more, and then they are free
        Ring g;
        g.script_lost = true;
        g.press();
        if (granted) g.put_back();
        else g.way.goes_on();
        g.run(1.5);
        CHECK(g.kneeling && g.anew == (granted ? 1 : 2));
        g.run(1.5);
        CHECK(g.out() && g.freed == 1 && g.anew == (granted ? 2 : 3) && g.stone);
        g.press();  // and can press again
        g.script_lost = false;
        g.way.goes_on();
        g.run(2);
        CHECK(g.in());
    }
    // A friend's reset comes at any moment of the way in, also before our own game asks for one, and the answer to that takes its
    // time: they are taken in once by each reset, nothing begins anew for no reason, and nobody is left kneeling.
    for (const bool visitor : {false, true}) {
        for (const bool granted : {false, true}) {
            for (int gap = 0; gap < 190; ++gap) {
                Ring g;
                g.visitor = visitor;
                g.press_the_stone();
                for (int i = 0; i < gap; ++i) g.frame();
                const bool before = g.asked == 0;
                g.put_back();
                int wait = 20;
                for (int i = 0; i < 300; ++i) {
                    if (g.asked && wait > 0 && --wait == 0) granted && g.reset == 0 ? g.put_back() : g.way.goes_on();
                    g.frame();
                }
                CHECK(g.in() && g.freed == 0 && g.anew == 0 && g.way.waits_for() == -1);
                CHECK(!before || g.asked == (gap >= 86));  // (else that reset has ended the script before its warp)
                CHECK(g.taken == 1 + (granted && g.asked) && g.errors == 0);
                g.run(30);
                CHECK(g.in() && g.anew == 0);
            }
        }
        // That reset's script does not take them in: once more, and then they are free, though our own game never asks.
        for (const int gap : {10, 100, 150}) {
            Ring g;
            g.visitor = visitor;
            g.script_lost = true;
            g.press_the_stone();
            for (int i = 0; i < gap; ++i) g.frame();
            g.put_back();
            g.run(5);
            CHECK(g.out() && g.freed == 1 && g.stone);
            // Free is free: the next rest carries them nowhere.
            g.script_lost = false;
            g.put_back();
            g.run(3);
            CHECK(g.out() && g.taken == 0 && g.stone);
        }
        // Two of a friend's resets, one right after the other, and our own wish at any moment of the second.
        for (int gap = 116; gap < 137; ++gap) {
            Ring g;
            g.visitor = visitor;
            g.press_the_stone();
            for (int i = 0; i < 100; ++i) g.frame();
            g.put_back();
            for (int i = 100; i < gap; ++i) g.frame();
            CHECK(g.in());
            g.flag(g.r.boss_out, true);
            g.put_back();
            CHECK(!g.s.on[g.r.inside] && !g.s.on[g.r.boss_out]);
            g.run(5);
            g.way.goes_on();
            g.run(5);
            CHECK(g.in() && g.asked == 1 && g.taken == 2 && g.anew == 0 && g.errors == 0);
        }
        // Their second visit to the ring: what is left of the first one is not taken for its word.
        Ring g;
        g.visitor = visitor;
        g.press();
        g.way.goes_on();
        g.run(3);
        CHECK(g.in());
        g.script_lost = true;
        g.put_back();
        g.run(1);
        CHECK(g.own.inside() == -1 && g.freed == 0);
        g.run(3);
        CHECK(g.out() && g.freed == 1);
    }
    {   // the flag is gone, whoever took it: which stone they knelt at is still known
        for (const bool granted : {false, true}) {
            Ring g;
            g.press_the_stone();
            g.run(1);
            g.s.on[g.r.going_in] = false;
            g.run(1.5);
            CHECK(g.asked == 1 && g.kneeling);
            granted ? g.put_back() : g.way.goes_on();
            g.run(2);
            CHECK(g.in());
        }
    }
    {   // the boss is beaten with them in there: the script carries them out, with a load
        Ring g;
        g.press();
        g.way.goes_on();
        g.run(5);
        g.s.on[g.r.boss] = true;
        g.run(8);
        CHECK(g.in() && g.freed == 0);
        g.own.load_begins();
        g.way.load_begins();
        g.begins();
        g.run(40);
        CHECK(g.out() && g.freed == 0 && g.anew == 1);
    }
    {   // ... and it does not: the wall goes
        Ring g;
        g.press();
        g.way.goes_on();
        g.run(5);
        g.s.on[g.r.boss] = true;
        g.run(rings::WayIn::kLeaves - 1);
        CHECK(g.in());
        g.run(2);
        CHECK(g.out() && g.freed == 1);
    }
    {   // ... or somebody rests in those seconds
        Ring g;
        g.press();
        g.way.goes_on();
        g.run(5);
        g.s.on[g.r.boss] = true;
        g.run(2);
        g.put_back();
        g.run(5);
        CHECK(g.out() && g.taken == 1 && g.freed == 0);  // (they stand already)
    }
    for (int gap = 0; gap < 3; ++gap) {  // a load in the middle of the way in: nothing goes on in the new place
        Ring g;
        g.press();
        g.way.goes_on();
        for (int i = 0; i < gap; ++i) g.frame();
        g.own.load_begins();
        g.way.load_begins();
        g.kneeling = false;
        g.begins();
        g.run(5);
        CHECK(g.out() && g.taken == 0 && g.anew == (gap > 0) && g.freed == 0);
    }
    // At random: whatever comes, nobody kneeling for longer than some seconds, and nobody is in a ring without its script's word.
    std::mt19937 rng(11);
    const auto roll = [&](int n) { return static_cast<int>(rng() % n); };
    for (int run = 0; run < 400; ++run) {
        Ring g;
        g.visitor = run % 2 != 0;
        double kneels_since = -1;
        int word = 0;  // frames until the team's logic says how it goes on
        for (int i = 0; i < 2000; ++i) {
            if (g.stone && !g.kneeling && g.own.inside() < 0 && !g.s.on[g.r.boss] && g.reset == 0 && g.next == 0 && g.way.waits_for() < 0 && roll(100) == 0) {
                roll(2) ? g.press_the_stone() : g.press();
            }
            if (word == 0 && g.way.waits_for() >= 0 && g.warp == 0 && g.fade == 0) word = 1 + roll(180);
            if (word > 0 && --word == 0 && g.way.waits_for() >= 0) roll(2) && g.reset == 0 ? g.put_back() : g.way.goes_on();
            if (g.reset == 0 && roll(200) == 0) g.put_back();
            if (roll(1500) == 0) g.s.on[g.r.boss] = true;
            if (roll(400) == 0) g.script_lost = !g.script_lost;
            if (roll(600) == 0) {
                g.own.load_begins(), g.way.load_begins();
                g.kneeling = false, g.reset = 0, g.fade = 0, word = 0;
                g.begins();
            }
            g.frame();
            if (!g.kneeling) kneels_since = -1;
            else if (kneels_since < 0) kneels_since = g.t;
            CHECK(kneels_since < 0 || g.t - std::max(kneels_since, g.last_reset) < 8);
        }
        while (g.reset > 0) g.frame();
        g.run(3);
        g.way.goes_on();
        g.run(25);
        CHECK(g.in() || g.out());
        CHECK(!g.s.on[g.r.boss] || g.out());
        CHECK(!g.out() || g.stone || g.s.on[g.r.boss]);
    }
}

void at_random() {
    std::mt19937 rng(7);
    const auto roll = [&](int n) { return static_cast<int>(rng() % n); };
    for (int run = 0; run < 300; ++run) {
        Store s;
        rings::OwnWay way(&s);
        std::map<uint32_t, bool> truth;
        const auto world = [&] {  // the flags of another world, a host's or our own
            truth.clear();
            for (size_t i = 0; i < rings::kRings; ++i) {
                const rings::Ring& r = rings::rings()[i];
                for (const uint32_t f : {r.going_in, r.answered, r.inside, r.boss_out}) {
                    if (f) s.on[f] = roll(3) == 0, truth[f] = false;
                }
            }
            way.other_flags();
        };
        s.away.clear();
        world();
        for (int step = 0; step < 200; ++step) {
            const rings::Ring& r = rings::rings()[roll(rings::kRings)];
            const uint32_t flags[] = {r.going_in, r.inside, r.boss_out, r.answered ? r.answered : r.going_in};
            const uint32_t f = flags[roll(4)];
            switch (roll(8)) {
                case 0: case 1: case 2:
                    if (s.away.count(f / 1000)) break;
                    truth[f] = s.on[f] = roll(2) != 0;
                    way.set_here(f, s.on[f], true);
                    break;
                case 3: case 4: {
                    way.copy_comes();
                    if (s.away.erase(r.inside / 1000)) truth[r.inside] = truth[r.boss_out] = false;  // of the moment: gone with its block
                    s.away.erase(r.going_in / 1000);
                    for (const uint32_t g : flags) s.on[g] = roll(2) != 0;
                    way.copy_came();
                    break;
                }
                case 5: s.away.insert(f / 1000); break;
                case 6: way.tick(); break;
                case 7:
                    if (roll(10)) break;
                    s.away.clear();
                    world();
                    break;
            }
            for (const auto& [flag, on] : truth) {
                if (!s.away.count(flag / 1000)) CHECK(s.on[flag] == on);
            }
        }
    }
}

void the_black_over_it() {
    CHECK(rings::BlackWait::over(false, 0) && rings::BlackWait::over(false, 90));  // refused: there is nothing to wait for
    CHECK(!rings::BlackWait::over(true, 0) && !rings::BlackWait::over(true, 9.9f));
    CHECK(rings::BlackWait::over(true, 10) && rings::BlackWait::over(true, 90));
}
}  // namespace

int main() {
    table();
    which_scripts();
    one_way_in();
    the_answer();
    the_way_in();
    at_random();
    the_black_over_it();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "rings: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
