// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of a boss fight's beginning (src/er/coop/fightstart.cpp) together with the rooms (bossrooms.cpp), as team.cpp
// puts the two together: from the press at the mist to the bar, and everything that must not hold up anybody's rest.
// Built by build_flag_test.bat.
#include "../../src/er/coop/bossbars.h"
#include "../../src/er/coop/bossrooms.h"
#include "../../src/er/coop/fightplace.h"
#include "../../src/er/coop/fightstart.h"

#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace coop;
using fightstart::Starts;
using teamlogic::Boss;
using teamlogic::Fight;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

constexpr uint32_t kMargit = 10000850, kMargitBar = 902130000, kMargitRoom = 10002850, kMargitThrough = 10002855;
constexpr uint32_t kGodrick = 10000800, kGodrickBar = 904750000;
constexpr uint32_t kDoor = 9005800, kFriendsDoor = 9005801;

struct Script {
    uint32_t event;
    int next;
    std::map<uint32_t, uint32_t> own;
};

// One player's game: its scripts, its bosses, and the two parts under test as team.cpp has them.
struct Game : fightstart::Eyes, bossrooms::Eyes {
    double t = 100;
    bool plays = false;
    std::set<uint32_t> flags, regions;
    std::map<uintptr_t, Script> scripts;
    std::map<uint32_t, bool> alive;  // the bosses that are loaded
    std::map<uint32_t, float> metres;
    std::map<uint32_t, bossbars::Body> bodies;  // those that are not whole and there
    Fight bars;
    std::string said;
    bossrooms::Rooms rooms{*this};
    Starts starts{*this};
    uint32_t map = 0x0A000000;
    int looks = 0;

    double now() override { return t; }
    bool scene() override { return plays; }
    bool flag(uint32_t f) override { return flags.count(f) != 0; }
    uint32_t parameter(uintptr_t s, uint32_t at) override { return scripts.count(s) && scripts[s].own.count(at) ? scripts[s].own[at] : 0; }
    int next_line(uintptr_t s, uint32_t event) override {
        ++looks;
        return scripts.count(s) && scripts[s].event == event ? scripts[s].next : -1;
    }
    Boss body(uint32_t chr, int32_t bar) const { return {bar, chr, map}; }
    bool boss(uint32_t chr, int32_t bar, Boss* b) override {
        if (!alive.count(chr) || !alive[chr]) return false;
        *b = body(chr, bar);
        return true;
    }
    bool spent(uint32_t chr) override { return bossbars::spent(bodies[chr]); }
    float metres_to(const Boss& b) override { return metres.count(b.selector) ? metres[b.selector] : -1; }
    bool stands_in(uint32_t region) override { return regions.count(region) != 0; }
    void in_room(const Boss& b) override { rooms.in_room(b); }
    void log(const char* what, int32_t) override { said += std::string(what) + "\n", ++lines; }
    int lines = 0;
    void log(const char*, const Boss&) override {}
    uint32_t region() override { return 0; }
    bool is_hall(uint32_t) override { return false; }
    bool fought_beside(const Boss&, uint32_t) override { return false; }
    uint32_t ground() override { return 0; }
    void set_down_in(uint32_t) override {}

    Fight fight() {  // team.cpp, own_fight
        starts.tick(bars);
        Fight f = rooms.ours(starts.with_begun(bars), map, t);
        starts.on_the_way(bars, &f);
        return f;
    }
    Fight run(double seconds) {
        Fight f;
        for (const double end = t + seconds; t < end; t += 1.0 / 60) f = fight();
        return f;
    }
    bool said_(const char* what) const { return said.find(what) != std::string::npos; }
    void pass(uintptr_t s, int line, bool own = true) {
        scripts[s].next = line + 1;
        starts.passed(s, scripts[s].event, static_cast<uint32_t>(line), own);
    }
    void goes_on(uintptr_t s) { scripts[s].next += 5; }  // in its next turn
    void waits_at(uintptr_t s, int line) { scripts[s].next = line + 1; }
    void raise(uint32_t chr, int32_t bar) {
        for (Boss& b : bars.boss) {
            if (b.name == -1) {
                b = body(chr, bar);
                return;
            }
        }
    }
    // The scripts' order for a bar, as bossbars.cpp has it. False: it was left out.
    bool order(uint32_t event, uint32_t chr, int32_t bar, int slot = 0) {
        const Boss up = bars.boss[slot];
        if (fightstart::later_form(event, bar, up.name) && bossbars::left_out(true, alive[up.selector], up.selector == chr, bodies[chr])) return false;
        bars.boss[slot] = body(chr, bar);
        return true;
    }
    void load(bool fighting) {
        rooms.load_begins(fighting);
        starts.load_begins(fighting);
    }
};
bool fights(const Fight& f, uint32_t chr) {
    for (const Boss& b : f.boss) {
        if (b.name != -1 && b.selector == chr) return true;
    }
    return false;
}
int count(const Fight& f) {
    int n = 0;
    for (const Boss& b : f.boss) n += b.name != -1;
    return n;
}

enum : uintptr_t { kWall = 0x1000, kFight = 0x2000, kNext = 0x3000 };
void before(Game* g, uint32_t won, uint32_t region, uint32_t event, int line, uint32_t chr) {
    g->scripts[kWall] = {kDoor, 22, {{0, won}, {8, region}, {12, 1}}};
    g->scripts[kFight] = {event, line + 1, {}};
    g->alive[chr] = true;
}
void margit(Game* g) { before(g, kMargit, kMargitRoom, 10002860, 41, kMargit); }

// As it was filmed: 3.2 seconds through the mist, then the trigger, 0.3 seconds later the bar.
void through_the_mist() {
    Game g;
    margit(&g);
    CHECK(!g.run(5).on());  // before the mist
    g.pass(kWall, 21);
    CHECK(fights(g.fight(), kMargit));
    g.scripts[kWall].next = 27;
    CHECK(fights(g.run(3.2), kMargit));
    g.regions.insert(kMargitRoom);
    CHECK(fights(g.run(0.1), kMargit));
    g.flags.insert(kMargitThrough);
    g.waits_at(kWall, 21);
    CHECK(fights(g.run(0.05), kMargit));
    g.pass(kFight, 41);
    for (int i = 0; i < 20; ++i) {
        const Fight f = g.fight();
        CHECK(fights(f, kMargit) && count(f) == 1);
        g.t += 1.0 / 60;
    }
    g.raise(kMargit, kMargitBar);
    g.scripts.erase(kFight);
    CHECK(fights(g.run(60), kMargit) && count(g.fight()) == 1);
    CHECK(!g.said_("no fight") && !g.said_("does not begin"));
    // Beaten: the bar goes, the flag comes, and the next visit is none.
    g.bars = Fight{};
    g.alive[kMargit] = false;
    g.flags.insert(kMargit);
    CHECK(!g.run(1).on());
    g.said.clear();
    margit(&g);
    g.alive[kMargit] = false;
    g.pass(kWall, 21);  // (the script's wait ends by the flag too)
    g.pass(kFight, 41);
    CHECK(!g.fight().on() && g.said.empty());
    // Beaten by the others while we come through.
    Game b;
    margit(&b);
    b.pass(kWall, 21);
    b.scripts[kWall].next = 27;
    CHECK(b.run(1).on());
    b.flags.insert(kMargit);
    CHECK(!b.fight().on());
}

// The first meeting has no wall: his script finds the host within 25 metres. A friend who is let past is in it if they are near.
void the_first_meeting() {
    for (const bool own : {true, false}) {
        for (const float metres : {24.f, 25.9f, 40.f}) {
            Game g;
            margit(&g);
            g.waits_at(kFight, 25);
            g.metres[kMargit] = metres;
            g.pass(kFight, 25, own);
            g.goes_on(kFight);
            CHECK(fights(g.run(1), kMargit) == (metres < 26));
            g.plays = true;  // the scene
            CHECK(fights(g.run(90), kMargit) == (metres < 26));
            g.plays = false;
            if (metres > 26) g.regions.insert(kMargitRoom);
            CHECK(fights(g.fight(), kMargit));
        }
    }
    // Near one boss says nothing of the next one's fight, and near is a sign for the few alone whose script asks for it.
    Game n;
    margit(&n);
    n.waits_at(kFight, 25);
    n.metres[kMargit] = 5;
    n.pass(kFight, 25);
    CHECK(fights(n.run(0.1), kMargit));
    n.alive[kGodrick] = true;
    n.raise(kGodrick, kGodrickBar);
    CHECK(fights(n.run(0.1), kMargit) && !fights(n.fight(), kGodrick));
    Game f;
    before(&f, 11050800, 11052800, 11052810, 23, 11050800);
    f.map = 0x0B050000;
    f.metres[11050800] = 0.5f;
    f.pass(kFight, 23, false);
    f.goes_on(kFight);
    CHECK(!f.fight().on());
    // Not where he is loaded: nothing.
    Game g;
    margit(&g);
    g.metres[kMargit] = -1;
    g.pass(kFight, 25, false);
    CHECK(!g.fight().on());
    g.alive.clear();
    g.metres.clear();
    g.pass(kFight, 25);
    CHECK(!g.fight().on());
}

void whose_walk() {
    // Another player's press is not ours, and the trigger that lets us past finds us outside.
    Game g;
    margit(&g);
    g.pass(kWall, 21, false);
    CHECK(!g.fight().on() && !g.run(1).on());
    g.pass(kFight, 41, false);
    CHECK(!g.run(0.1).on());
    g.goes_on(kFight);
    CHECK(fights(g.starts.with_begun(g.bars), kMargit));  // (but he is awake here: a lost fight is put back)
    // We follow, before the bar is up and after it.
    g.scripts[kNext] = {kFriendsDoor, 7, {{0, kMargit}, {8, kMargitRoom}}};
    g.pass(kNext, 6);
    g.goes_on(kNext);
    CHECK(fights(g.fight(), kMargit));
    g.raise(kMargit, kMargitBar);
    CHECK(fights(g.run(3), kMargit));
    g.regions.insert(kMargitRoom);
    g.run(0.1);
    g.waits_at(kNext, 6);
    CHECK(fights(g.run(5), kMargit) && !g.said_("does not begin"));
    // On the friends' way to a fight that is in its second form, it is that one.
    Game r;
    before(&r, 14000800, 14002800, 14002810, 209, 14000801);
    r.alive[14000800] = true;
    r.scripts[kNext] = {kFriendsDoor, 7, {{0, 14000800}, {8, 14002800}}};
    r.pass(kNext, 6);
    CHECK(fights(r.fight(), 14000801) && !fights(r.fight(), 14000800));
    r.raise(14000800, 902030001);
    CHECK(fights(r.fight(), 14000800) && count(r.fight()) == 1);  // (the first form's body may still be there)
    r.alive[14000801] = false;
    CHECK(fights(r.fight(), 14000800) && count(r.fight()) == 1);
    // Where the walk ends is not quite in the room yet: that second is ours too.
    Game e;
    margit(&e);
    e.scripts[kWall].own[8] = 999;
    e.pass(kWall, 21);
    e.scripts[kWall].next = 27;
    e.pass(kFight, 41, false);
    e.goes_on(kFight);
    e.regions.insert(999);
    CHECK(e.run(3).on());
    e.waits_at(kWall, 21);
    CHECK(e.run(0.7).on());
    e.regions = {kMargitRoom};
    CHECK(e.run(5).on());
}

// Nobody's rest is held up by a walk that leads nowhere, or by a boss who does not wake.
void nothing_begins() {
    // Pushed back: not through, and the script waits for the button again.
    Game g;
    margit(&g);
    g.pass(kWall, 21);
    g.scripts[kWall].next = 40;
    CHECK(g.run(6).on());
    g.waits_at(kWall, 21);
    CHECK(!g.run(0.3).on() && g.said_("not come through"));
    // Through, and he sleeps: his script stays where it is.
    g.pass(kWall, 21);
    g.scripts[kWall].next = 27;
    g.regions.insert(kMargitRoom);
    CHECK(g.run(3.2).on());
    g.waits_at(kWall, 21);
    CHECK(g.run(0.9).on());
    CHECK(!g.run(0.5).on() && g.said_("he does not begin"));
    CHECK(!g.run(200).on());  // standing in the room is no sign
    // He is dead without his flag, or not loaded: no boss at all.
    g.alive[kMargit] = false;
    g.pass(kWall, 21);
    CHECK(!g.fight().on());
    // The script hangs in the walk.
    Game h;
    margit(&h);
    h.pass(kWall, 21);
    h.scripts[kWall].next = 27;
    CHECK(h.run(14.9).on() && !h.run(0.3).on());
    // Just pressed: that the script still stands at its wait says nothing yet.
    Game p;
    margit(&p);
    p.pass(kWall, 21);
    CHECK(p.run(0.4).on());
}
void deep_rooms() {
    // Godfrey stands 45 metres behind his mist.
    Game g;
    before(&g, 11050800, 11052800, 11052810, 23, 11050800);
    g.map = 0x0B050000;
    g.pass(kWall, 21);
    g.scripts[kWall].next = 27;
    g.regions.insert(11052800);
    g.run(3);
    g.waits_at(kWall, 21);
    g.regions.clear();
    CHECK(fights(g.run(100), 11050800));
    g.pass(kFight, 23);
    g.goes_on(kFight);
    g.regions.insert(11052801);
    CHECK(g.run(5).on());
    g.raise(11050800, 904720000);
    CHECK(g.run(60).on() && !g.said_("does not begin"));
    // ... and nobody waits longer than two minutes for him.
    Game l;
    before(&l, 11050800, 11052800, 11052810, 23, 11050800);
    l.pass(kWall, 21);
    l.regions.insert(11052800);
    l.waits_at(kWall, 21);
    CHECK(l.run(119).on() && !l.run(3).on());
}

void no_bar_comes() {
    // Patches is not there yet: his script ends.
    Game g;
    before(&g, 31000800, 31002800, 31002810, 21, 31000800);
    g.regions.insert(31002800);
    g.map = 0x1F000000;
    g.pass(kFight, 21);
    CHECK(g.fight().on());
    g.scripts.erase(kFight);
    CHECK(!g.run(0.8).on() && g.said_("ended without a bar"));
    // The script goes back to its trigger. (While it still stands there just after it, nothing is said.)
    Game b;
    margit(&b);
    b.regions.insert(kMargitRoom);
    b.pass(kFight, 41);
    CHECK(b.run(0.4).on());
    b.scripts[kFight].next = 45;
    CHECK(b.run(2).on());
    b.waits_at(kFight, 41);
    CHECK(!b.run(0.3).on() && b.said_("begins anew"));
    // Another script at the same place in the memory is not his.
    b.pass(kFight, 41);
    b.scripts[kFight] = {777, 90, {}};
    CHECK(!b.run(1).on());
    // It hangs. A scene does not count.
    Game h;
    margit(&h);
    h.regions.insert(kMargitRoom);
    h.pass(kFight, 41);
    h.scripts[kFight].next = 45;
    h.plays = true;
    CHECK(h.run(300).on());
    h.plays = false;
    CHECK(h.run(29).on() && !h.run(1.5).on() && h.said_("does not come"));
    // Let past twice: the second time counts.
    Game w;
    margit(&w);
    w.regions.insert(kMargitRoom);
    w.pass(kFight, 41);
    w.goes_on(kFight);
    CHECK(w.run(20).on());
    w.pass(kFight, 41);
    w.goes_on(kFight);
    CHECK(w.run(20).on() && !w.said_("does not come"));
    // His flag comes on while we wait for the bar.
    h.pass(kFight, 41);
    CHECK(h.fight().on());
    h.flags.insert(kMargit);
    CHECK(!h.fight().on());
}

void resets_and_loads() {
    Game g;
    margit(&g);
    g.regions.insert(kMargitRoom);
    g.pass(kWall, 21);
    g.pass(kFight, 41);
    CHECK(g.fight().on());
    g.starts.begins_anew();
    CHECK(!g.fight().on() && !g.starts.with_begun(g.bars).on());
    // A scene of the fight that loads keeps it, a death does not. The walk ends with either.
    g.pass(kFight, 41);
    g.scripts[kFight].next = 45;
    g.load(true);
    CHECK(g.run(1).on());
    g.pass(kWall, 21);
    g.scripts[kWall].next = 27;
    g.load(false);
    g.regions.clear();
    CHECK(!g.run(0.1).on() && !g.starts.with_begun(g.bars).on());
    g.pass(kWall, 21);
    CHECK(g.fight().on());
    g.load(true);
    CHECK(!g.fight().on());
}

// Count Ymir's door lets whoever stands in the cathedral past without the button, begins anew, and does so again: in every turn, in
// three scripts, as long as he lives.
constexpr uint32_t kYmir = 2051450800, kBody = 2051450720, kCathedral = 2051452699;
// Margit's first scene plays for the host too, who comes when the friend is at him already: 50 seconds, begun on the way through
// the mist. If the friend falls meanwhile, somebody is still on the way to him (seen on two PCs, 2026-12-27).
void a_scene_on_the_way() {
    for (const bool sets_down : {true, false}) {
        for (const double before_it : {0.5, 2.0}) {
            Game g;
            margit(&g);
            g.raise(kMargit, kMargitBar);
            CHECK(!g.run(1).on());  // his bar is up, and we are outside
            g.pass(kWall, 21);
            g.goes_on(kWall);
            CHECK(fights(g.run(before_it), kMargit));
            g.plays = true;
            bool always = true;
            for (int i = 0; i < 86; ++i) always = always && fights(g.run(1), kMargit);
            CHECK(always && g.lines == 1);
            g.plays = false;
            if (sets_down) g.regions.insert(kMargitRoom);
            CHECK(fights(g.run(0.2), kMargit));
            CHECK(fights(g.run(30), kMargit) == sets_down);
            CHECK(g.said_("we have not come through") == !sets_down);
        }
    }
}
// Messmer's scene begins with his door and puts everybody down past the region behind it (seen on two PCs, 2026-12-27).
void carried_in() {
    constexpr uint32_t kMessmer = 21010801;
    constexpr int32_t kBar = 905130000, kSecond = 905130001;
    for (const bool shown : {true, false}) {
        Game g;
        g.map = 0x15010000;
        before(&g, 21010800, 21012800, 21012810, 381, kMessmer);
        g.raise(kMessmer, kBar);
        if (shown) g.rooms.in_room(21012800);
        CHECK(fights(g.run(5), kMessmer) == shown);
        CHECK(g.rooms.came_in(21012805) == shown);
        g.bars = Fight{};
        g.alive[21010800] = true;
        g.raise(21010800, kSecond);
        CHECK(fights(g.run(5), 21010800) == shown);
        g.load(false);  // the player's death
        CHECK(!g.run(5).on());
    }
}
void again_and_again() {
    constexpr int32_t kBar = 142001;
    struct Ymir : Game {
        Ymir() {
            map = 0x3D332D00;
            alive[kBody] = true;
            metres[kBody] = 20;  // (out there his fight has no region: it goes by how near he is)
            scripts[kFight] = {2051452812, 17, {}};
            for (uint32_t i : {0u, 1u, 2u}) scripts[kNext + i] = {2051452841, 11, {{0, 2051451800 + i}, {4, 2051452800 + i}}};
        }
        Fight goes(double seconds) {
            Fight f;
            for (const double end = t + seconds; t < end; t += 1.0 / 60) {
                for (uintptr_t i : {0, 1, 2}) {
                    // (It is at its end by then: nobody ever finds it at its wait.)
                    if (regions.count(kCathedral) && !flags.count(kYmir)) pass(kNext + i, 10), scripts[kNext + i].next = 24;
                }
                f = fight();
            }
            return f;
        }
    };
    {  // Inside from the first: no walk and no line. The fight is what his own script begins.
        Ymir g;
        g.regions = {kCathedral};
        CHECK(!g.goes(60).on() && g.lines == 0);
        g.pass(kFight, 16);
        g.scripts[kFight].next = 26;
        CHECK(fights(g.goes(10), kBody) && g.lines == 1);
        g.raise(kBody, kBar);
        g.scripts.erase(kFight);
        CHECK(fights(g.goes(600), kBody) && g.lines == 1);
        // Lost: his bar goes, and the door's scripts still go round. Nobody's rest waits for whoever stands there.
        g.starts.begins_anew();
        g.bars = Fight{};
        CHECK(!g.goes(1).on() && !g.goes(200).on() && g.lines == 1);
    }
    for (const bool begun : {true, false}) {  // A friend comes in by the second door: one walk, and once inside it is over.
        Ymir g;
        CHECK(!g.goes(1).on());
        if (begun) g.pass(kFight, 16, false), g.scripts[kFight].next = 26;
        const int before = g.lines;
        g.pass(kNext + 1, 10);
        g.scripts[kNext + 1].next = 14;
        CHECK(fights(g.goes(2), kBody) && g.lines == before + 1);
        g.regions = {kCathedral, 2051452801};
        CHECK(fights(g.goes(0.9), kBody) && g.lines == before + 1);
        CHECK(g.goes(5).on() == begun && g.goes(5).on() == begun);
        CHECK(g.lines == before + 1 + !begun);  // ("he does not begin", once)
        g.raise(kBody, kBar);
        CHECK(fights(g.goes(100), kBody) && g.lines == before + 1 + !begun);
        g.flags.insert(kYmir);
        g.bars = Fight{};
        CHECK(!g.goes(1).on());
    }
    // Any other door that did so: one walk, one line, and its 15 seconds hold.
    Game d;
    margit(&d);
    d.pass(kWall, 21);
    d.scripts[kWall].next = 27;
    CHECK(d.run(3).on());
    d.regions.insert(kMargitRoom);
    double on = 0;
    for (int i = 0; i < 20 * 60; ++i) {
        if (d.lines == 1) d.pass(kWall, 21), d.scripts[kWall].next = 27;
        on += d.fight().on() ? 1.0 / 60 : 0;
        d.t += 1.0 / 60;
    }
    CHECK(d.lines == 2 && on > 12 && on < 13.5 && d.said_("he does not begin"));
    // Outside, a second press is a second walk.
    Game p;
    margit(&p);
    p.pass(kWall, 21);
    p.scripts[kWall].next = 27;
    CHECK(p.run(10).on());
    p.pass(kWall, 21);
    p.scripts[kWall].next = 27;
    CHECK(p.run(10).on() && p.lines == 2);
    // A trigger that is passed in every turn: one line, and nobody waits longer than half a minute for the bar.
    Game s;
    margit(&s);
    s.regions.insert(kMargitRoom);
    for (int i = 0; i < 29 * 60; ++i) {
        s.pass(kFight, 41);
        s.goes_on(kFight);
        CHECK(s.fight().on() && s.lines == 1);
        s.t += 1.0 / 60;
    }
    CHECK(!s.run(1.5).on() && s.lines == 2);
}

// Midra's first form has no bar: the fight is on until he falls, and then his second form's script goes on.
void midra() {
    Game g;
    before(&g, 28000800, 28002800, 28002810, 26, 28000801);
    g.map = 0x1C000000;
    g.scripts[kNext] = {28002811, 17, {}};
    g.regions.insert(28002800);
    g.pass(kFight, 26);
    g.scripts.erase(kFight);  // (it ends at once)
    CHECK(fights(g.run(400), 28000801));
    g.alive[28000801] = false;
    CHECK(!g.fight().on());
    g.alive[28000801] = true;  // (his body for the next time)
    CHECK(!g.fight().on());
    g.alive[28000801] = false;
    g.alive[28000800] = true;
    g.pass(kNext, 16);
    CHECK(fights(g.fight(), 28000800) && count(g.fight()) == 1);
    g.scripts[kNext].next = 25;
    g.run(5);
    g.plays = true;
    CHECK(g.run(60).on());
    g.plays = false;
    g.raise(28000800, 905051000);
    CHECK(g.run(5).on() && !g.said_("no fight"));
    // Away from him alive, by the Memory of Grace or over the title: the fight is over, though he stands there again.
    for (const bool fighting : {true, false}) {
        Game m;
        before(&m, 28000800, 28002800, 28002810, 26, 28000801);
        m.map = 0x1C000000;
        m.regions.insert(28002800);
        m.pass(kFight, 26);
        m.scripts.erase(kFight);
        CHECK(fights(m.run(5), 28000801));
        m.load(fighting);
        m.regions.clear();
        CHECK(!m.run(5).on() && !m.starts.with_begun(m.bars).on());
    }
    // His second form's scene takes the owner of the world elsewhere: that fight goes on.
    Game c;
    before(&c, 28000800, 28002800, 28002811, 16, 28000800);
    c.map = 0x1C000000;
    c.regions.insert(28002800);
    c.pass(kFight, 16);
    c.scripts[kFight].next = 25;
    CHECK(c.run(5).on());
    c.load(true);
    CHECK(fights(c.run(5), 28000800));
    // A rest while he fights in his first form puts him back.
    Game r;
    before(&r, 28000800, 28002800, 28002810, 26, 28000801);
    r.regions.insert(28002800);
    r.pass(kFight, 26);
    r.starts.begins_anew();
    CHECK(!r.fight().on());
}

void special_doors() {
    // The door to Fia's champions has no parameters, the one to Ymir's another place for them.
    Game f;
    f.scripts[kNext] = {12032840, 7, {}};
    f.alive[12030800] = f.alive[12030810] = true;
    f.pass(kNext, 6);
    CHECK(fights(f.fight(), 12030800) && count(f.fight()) == 1);
    f.scripts[kNext].next = 9;
    f.regions.insert(12032800);
    f.run(4);
    f.scripts[kNext].next = 20;
    CHECK(f.run(5).on());
    Game y;
    y.scripts[kNext] = {2051452841, 11, {{0, 5}, {4, 2051452801}}};
    y.alive[2051450720] = true;
    y.pass(kNext, 10);
    CHECK(fights(y.fight(), 2051450720));
    y.regions.insert(2051452801);
    y.run(1);
    y.waits_at(kNext, 10);
    CHECK(y.run(0.5).on() && !y.run(2).on() && y.said_("he does not begin"));
    // A pair is in the fight together.
    Game p;
    before(&p, 31150800, 31152804, 31152810, 33, 31150800);
    p.alive[31150801] = true;
    p.pass(kWall, 21);
    CHECK(count(p.fight()) == 2);
    p.pass(kFight, 33);
    CHECK(count(p.starts.with_begun(p.bars)) == 2);
    p.alive[31150800] = false;
    CHECK(count(p.fight()) == 1);
    // The same number stands for two scripts of two maps: the line tells them apart.
    Game m;
    m.scripts[kFight] = {31042810, 12, {}};
    m.alive[31040800] = m.alive[31070800] = m.alive[31070801] = true;
    m.pass(kFight, 11);
    CHECK(fights(m.starts.with_begun(m.bars), 31040800) && count(m.starts.with_begun(m.bars)) == 1);
}

void the_table() {
    size_t n = 0, d = 0;
    const fightstart::Start* const s = fightstart::starts(&n);
    const fightstart::Door* const doors = fightstart::doors(&d);
    CHECK(n > 140 && d > 12);
    for (size_t i = 0; i < n; ++i) {
        CHECK(s[i].event && s[i].line[0] && s[i].won && s[i].boss[0].chr && s[i].boss[0].bar > 0);
        for (const uint16_t line : s[i].line) CHECK(!line || fightstart::watched(s[i].event, line));
        CHECK(!fightstart::watched(s[i].event, 0) && !fightstart::watched(s[i].event, 5000));
    }
    for (size_t i = 0; i < d; ++i) CHECK(fightstart::watched(doors[i].event, doors[i].line));
    CHECK(!fightstart::watched(9005800, 39) && !fightstart::watched(1, 21));
    // The game is asked for its scripts four times a second, and only while something is on.
    Game g;
    margit(&g);
    g.run(10);
    CHECK(g.looks == 0);
    g.pass(kWall, 21);
    g.scripts[kWall].next = 27;
    g.run(3);
    CHECK(g.looks > 5 && g.looks < 14);
}
}  // namespace

// Who loads the world during a fight and comes through the mist when its second form is up (seen with Rykard, 2026-12-27).
void comes_late() {
    constexpr uint32_t kSerpent = 16000801, kRykard = 16000800;
    constexpr int32_t kSerpentsBar = 904710000, kRykardsBar = 904710001;
    for (const bool bar_first : {true, false}) {
        Game g;
        g.map = 0x10000000;
        g.scripts[kWall] = {16002846, 22, {{0, kRykard}, {8, 16002801}}};
        g.scripts[kFight] = {16002810, 20, {}};
        g.alive[kSerpent] = g.alive[kRykard] = true;
        g.bodies[kSerpent] = {true, true, 300, 30493};
        g.bodies[kRykard] = {true, false, 50000, 59174};
        g.metres[kSerpent] = 60;
        if (bar_first) CHECK(g.order(16002811, kRykard, kRykardsBar));
        CHECK(!g.run(2).on());
        g.pass(kWall, 21);  // on the way, before the second bar and after it: to Rykard, not to the Serpent
        CHECK(fights(g.fight(), kRykard) && count(g.fight()) == 1);
        g.scripts[kWall].next = 27;
        g.regions.insert(16002801);
        CHECK(fights(g.run(3), kRykard) && !fights(g.fight(), kSerpent));
        if (!bar_first) CHECK(g.order(16002811, kRykard, kRykardsBar));
        g.run(0.1);
        g.waits_at(kWall, 21);
        g.metres[kSerpent] = 39;
        g.said.clear();
        g.pass(kFight, 19);
        CHECK(g.said == "we come late, his fight goes on\n");
        CHECK(!g.order(16002810, kSerpent, kSerpentsBar));
        CHECK(g.bars.boss[0].name == kRykardsBar);
        g.scripts.erase(kFight);
        for (int i = 0; i < 600; ++i) {
            const Fight f = g.run(0.1);
            CHECK(fights(f, kRykard) && count(f) == 1);
        }
        CHECK(!g.said_("no fight") && !g.said_("does not begin"));
        // Lost: the scripts begin anew, the bars are down, the Serpent is whole again and has its bar.
        g.starts.begins_anew();
        g.bars = Fight{};
        g.bodies[kSerpent] = {true, false, 30493, 30493};
        g.bodies[kRykard] = {true, true, 59174, 59174};
        g.scripts[kFight] = {16002810, 20, {}};
        g.pass(kFight, 19);
        CHECK(fights(g.fight(), kSerpent) && !fights(g.fight(), kRykard));
        CHECK(g.order(16002810, kSerpent, kSerpentsBar) && g.bars.boss[0].name == kSerpentsBar);
    }
    // In time: the first bar, and the second takes its place. What had begun is over with it, and nothing is said.
    Game g;
    g.map = 0x10000000;
    g.regions.insert(16002801);
    g.alive[kSerpent] = g.alive[kRykard] = true;
    g.bodies[kSerpent] = {true, false, 30493, 30493};
    g.scripts[kFight] = {16002810, 20, {}};
    g.pass(kFight, 19);
    g.goes_on(kFight);
    g.run(1);
    g.said.clear();
    g.bodies[kSerpent] = {true, true, 300, 30493};
    CHECK(g.order(16002811, kRykard, kRykardsBar));  // (without the first bar: that order never came)
    CHECK(fights(g.run(1), kRykard) && count(g.fight()) == 1 && g.said.empty());
}
// Rennala and the Elden Beast are fought far below the hall that one comes into (seen by the tester, 2026-12-27).
struct Below : fightplace::Eyes {
    const fightplace::Goes& g;
    Fight bars, ours;
    std::set<uint32_t> flags;
    double time = 100;
    bool on_feet = true, down = false, mate = true, dead = false, refuses = false, sticks = false, stays_off = false;
    bool body = true, mind = true;  // of the second one, in our game: it is there to be fought; its mind is on
    int minds = 0;
    std::string said, went;
    fightplace::Follow follow{*this};
    explicit Below(const fightplace::Goes& goes) : g(goes) {}
    double now() override { return time; }
    bool flag(uint32_t f) override { return flags.count(f) != 0; }
    bool free() override { return on_feet; }
    bool there(const fightplace::Goes&) override { return down; }
    bool spent(const Boss& b) override { return b.name == g.first && dead; }
    bool fought_there(const fightplace::Goes& one) override { return mate && one.second == g.second; }
    fightplace::Took take(const fightplace::Goes& one, bool load) override {
        if (refuses) return fightplace::Took::No;
        went += load ? "L" : "p";
        if (!sticks || load) down = one.area == g.area;
        return load ? fightplace::Took::Load : fightplace::Took::InPlace;
    }
    void fight_is_on(uint32_t f) override {
        said += "flag ";
        if (!stays_off) flags.insert(f);
    }
    bool mindless(const fightplace::Goes& one) override { return one.won == g.won && body && !mind; }
    void mind_on(const fightplace::Goes& one) override {
        CHECK(one.won == g.won && down);
        mind = true;
        ++minds;
    }
    void log(const char*, int32_t) override {}
    Boss boss(int32_t name) const { return {name, name == g.first ? 1u : 2u, g.map}; }
    // `up`: the bar that stands there. The room says that we are in this fight.
    Fight run(double seconds, int32_t up) {
        for (const double end = time + seconds; time < end - 1e-6;) {
            time += 0.05;
            bars = ours = Fight{};
            if (up != -1) bars.boss[0] = ours.boss[0] = boss(up);
            follow.tick(bars, &ours);
        }
        return ours;
    }
};
void goes_on_below() {
    using fightplace::Follow;
    for (const fightplace::Goes& g : fightplace::kGoes) {
        {   // she comes in, and the first script's wait is behind it: down after a second, once
            Below b(g);
            b.flags.insert(g.fight);
            CHECK(b.run(0.5, g.second).with_boss());  // (about to be there: the last one below may fall, and is not alone)
            b.follow.passed(g.script);
            b.run(0.3, g.second);
            CHECK(b.went.empty());
            b.run(1, g.second);
            CHECK(b.went == "p" && b.down);
            CHECK(b.run(60, g.second).with_boss() && b.went == "p" && b.said.empty());
            b.down = false;  // (nothing brings her up there again but the scripts' new beginning)
            CHECK(!b.run(60, g.second).with_boss() && b.went == "p");
            b.follow.begins_anew();
            b.follow.passed(g.script);
            b.run(2, g.second);
            CHECK(b.went == "pp");
        }
        {   // the script waits for a place that she has walked past
            Below b(g);
            b.run(Follow::kNotPassed - 0.5, g.second);
            CHECK(b.went.empty());
            b.follow.passed(g.script + 1);
            b.run(1, g.second);
            CHECK(b.went == "p");
        }
        {   // in place it does not hold: once through a load, and then no more
            Below b(g);
            b.sticks = true;
            b.follow.passed(g.script);
            b.run(Follow::kArrives + 0.5, g.second);
            CHECK(b.went == "p" && !b.follow.loads());
            b.run(1, g.second);
            CHECK(b.went == "pL" && b.down && b.follow.loads());
            b.down = false;
            b.follow.load_begins();
            CHECK(!b.follow.loads());
            CHECK(!b.run(60, g.second).with_boss() && b.went == "pL");
            b.follow.load_begins();  // another load, by her: she may come late again
            b.run(10, g.second);
            CHECK(b.went == "pLp");
        }
        {   // not while a scene plays or she has fallen, and not when it is refused; then as soon as it can be
            Below b(g);
            b.follow.passed(g.script);
            b.on_feet = false;
            b.run(20, g.second);
            CHECK(b.went.empty());
            b.on_feet = true;
            b.refuses = true;
            b.run(3, g.second);
            b.refuses = false;
            b.run(0.6, g.second);
            CHECK(b.went == "p");
        }
        {   // nobody fights below any more, or he is beaten: she stays, and is not in his fight
            Below b(g);
            b.follow.passed(g.script);
            b.mate = false;
            CHECK(!b.run(60, g.second).with_boss() && b.went.empty());
            b.mate = true;
            b.flags.insert(g.won);
            b.run(60, g.second);
            CHECK(b.went.empty());
        }
        {   // she was there in time: before the scene the first one lies dead for some seconds, then it plays, then she is below
            Below b(g);
            b.flags.insert(g.fight);
            b.follow.passed(g.script);
            b.mate = false;
            b.run(30, g.first);
            b.dead = true;
            b.run(3, g.first);
            b.mate = true;  // the host has skipped it
            CHECK(b.run(2, g.first).with_boss());
            b.on_feet = false;
            CHECK(b.run(90, g.first).with_boss());
            b.on_feet = true;
            CHECK(b.run(1, g.first).with_boss());
            b.down = true;
            CHECK(b.run(60, g.second).with_boss() && b.went.empty() && b.said.empty());
        }
        {   // his second body is not loaded here, so that its bar never came up
            Below b(g);
            b.flags.insert(g.fight);
            b.dead = true;
            b.run(Follow::kNoBar - 0.5, g.first);
            CHECK(b.went.empty());
            b.run(1, g.first);
            CHECK(b.went == "p");
        }
        {   // his mind, which the start of the map switched off: on a second after she is down, in place and through a load
            Below b(g);
            b.flags.insert(g.fight);
            b.mind = false;
            b.follow.passed(g.script);
            b.run(Follow::kAfter + 0.5, g.second);
            CHECK(b.down && b.minds == 0);
            b.run(Follow::kMindless + 0.2, g.second);
            CHECK(b.mind && b.minds == 1);
            b.run(60, g.second);
            CHECK(b.minds == 1);
            b.follow.load_begins();
            b.mind = false;
            b.mate = false;  // (the last one below: he is hers alone now)
            b.run(Follow::kMindless + 0.2, g.second);
            CHECK(b.mind && b.minds == 2);
        }
        {   // his bar never came up, and she was taken all the same
            Below b(g);
            b.flags.insert(g.fight);
            b.dead = b.down = true;
            b.mind = false;
            b.run(Follow::kMindless + 0.2, g.first);
            CHECK(b.minds == 1);
        }
        {   // not above, not while his body is hidden (the scene is still to come), not when nobody is fought, not when he is beaten
            Below b(g);
            b.flags.insert(g.fight);
            b.mind = b.mate = false;
            b.run(60, g.first);
            b.dead = true;
            b.run(60, g.first);
            b.run(60, g.second);
            CHECK(b.minds == 0 && !b.down);
            b.down = true;
            b.body = false;
            b.run(60, g.second);
            b.body = true;
            b.run(Follow::kMindless - 0.2, g.second);  // (her own scripts do it at once)
            b.mind = true;
            b.run(1, g.second);
            b.mind = false;
            b.run(60, -1);
            b.flags.insert(g.won);
            b.run(60, g.second);
            CHECK(b.minds == 0);
        }
        {   // the first form is fought: nobody is taken anywhere
            Below b(g);
            b.flags.insert(g.fight);
            b.follow.passed(g.script);
            CHECK(b.run(300, g.first).with_boss() && b.went.empty());
        }
        for (const int32_t bar : {g.first, g.second}) {  // the fight's flag, which the game itself puts on within a moment
            Below b(g);
            b.mate = false;
            b.run(1, bar);
            CHECK(b.said.empty());
            b.run(60, -1);
            CHECK(b.said.empty());
            b.run(Follow::kFlagOff + 0.2, bar);
            CHECK(b.said == "flag " && b.flags.count(g.fight));
            b.run(60, bar);
            CHECK(b.said == "flag ");
        }
        // The table: the forms of one fight, and rooms of one map.
        CHECK(fightstart::later_form(g.script, g.first, g.second));
        CHECK(fightstart::any_named(g.second, [&](uint32_t, uint32_t won) { return won == g.won; }));
        CHECK(!fightplace::one_floor(g.map, g.pos[1], g.map, g.pos[1] + 800) && fightplace::one_floor(g.map, g.pos[1], g.map, g.pos[1] + 30));
    }
    CHECK(!fightplace::one_floor(0x3C2A2400, 0, 0x3C2B2400, 400) && fightplace::one_floor(0x3C2A2400, 0, 0x3C2B2400, 40));
    CHECK(fightplace::one_floor(0x0E000000, 0, 0x0C010000, 800));  // two maps' own measures say nothing
}
void whose_bar() {
    using bossbars::Body;
    using bossbars::left_out;
    using bossbars::spent;
    struct Fights {
        uint32_t event;
        int32_t first, second;
        uint32_t chr, next;
        Body then;  // the first body when the second bar is up
    };
    const Body dead{true, false, 0, 1000}, gone{false, false, -1, 0};
    const Body half{true, true, 550, 1000}, last{true, true, 10, 1000};
    const Fights all[] = {
        {16002810, 904710000, 904710001, 16000801, 16000800, last},          // Rykard
        {13002810, 902110000, 902110001, 13000801, 13000800, half},          // Maliketh
        {14002810, 902030000, 902030001, 14000801, 14000800, dead},          // Rennala
        {19002810, 902190000, 902200000, 19000810, 19000800, dead},          // Radagon, the Elden Beast
        {12032810, 136100, 132500, 12030800, 12030810, dead},                // Fia's champions, the first
        {12032810, 136100, 132900, 12030800, 12030811, dead},
        {12032811, 132500, 132900, 12030810, 12030811, dead},                // ... the second
        {20012810, 905220000, 905220001, 20010801, 20010800, half},          // the last boss of the Land of Shadow
        {21012810, 905130000, 905130001, 21010801, 21010800, half},          // Messmer
        {31222810, 903560310, 903570310, 31220801, 31220802, dead},          // the Spiritcaller Snail's two, and itself
        {31222810, 903560310, 904140310, 31220801, 31220800, dead},
        {31222811, 903570310, 904140310, 31220802, 31220800, dead},
        {2050482810, 905230001, 905230002, 2050480812, 2050480811, dead},    // the Scadutree Avatar
        {2050482810, 905230001, 905230000, 2050480812, 2050480810, dead},
        {2050482811, 905230002, 905230000, 2050480811, 2050480810, dead},
        {11052810, 904720000, 904720001, 11050800, 11050800, {true, false, 700, 1000}},  // one body: Godfrey, Malenia, Morgott
        {15002810, 902120000, 902120001, 15000800, 15000800, {true, false, 800, 1000}},
        {11002810, 902130002, 902130003, 11000800, 11000800, {true, false, 600, 1000}},
    };
    for (const Fights& f : all) {
        CHECK(fightstart::later_form(f.event, f.first, f.second) && !fightstart::later_form(f.event, f.first, f.first));
        Game g;
        g.alive[f.next] = true;
        g.bodies[f.chr] = f.then;
        CHECK(g.order(f.event + 1, f.next, f.second));  // (whichever script it is: the place is free)
        CHECK(!g.order(f.event, f.chr, f.first) && g.bars.boss[0].name == f.second);
        // A bar that is left over from a boss who is dead or not there any more keeps nobody's place.
        g.alive[f.next] = false;
        CHECK(g.order(f.event, f.chr, f.first) && g.bars.boss[0].name == f.first);
        if (f.chr == f.next) continue;
        // Nor is a first form left out that is fought.
        g.alive[f.next] = true;
        g.bars.boss[0] = g.body(f.next, f.second);
        g.bodies[f.chr] = {true, false, 1000, 1000};
        CHECK(g.order(f.event, f.chr, f.first));
    }
    // Never both ways, and never between two fights.
    size_t n = 0;
    const fightstart::Start* const s = fightstart::starts(&n);
    for (size_t a = 0; a < n; ++a) {
        for (size_t b = 0; b < n; ++b) {
            for (const auto& one : s[a].boss) {
                for (const auto& two : s[b].boss) {
                    if (!one.chr || !two.chr || !fightstart::later_form(s[a].event, one.bar, two.bar)) continue;
                    CHECK(!fightstart::later_form(s[b].event, two.bar, one.bar));
                }
            }
        }
    }
    CHECK(!fightstart::later_form(16002855, 903570000, 904710001) && !fightstart::later_form(16002810, 904710000, 903570000));
    CHECK(!fightstart::later_form(16002810, 904710000, -1) && !fightstart::later_form(1052522810, 904760000, 903251600));
    CHECK(!fightstart::later_form(31002810, 130900, 130900));
    CHECK(!left_out(false, true, false, dead) && !left_out(true, false, false, dead) && !left_out(true, true, false, {true, false, 11, 1000}));
    CHECK(left_out(true, true, false, {true, false, 10, 1000}));  // the script that ends the Serpent asks for one hundredth
    CHECK(bossbars::left_over(true, dead) && bossbars::left_over(true, half) && bossbars::left_over(true, last));
    CHECK(!bossbars::left_over(false, dead) && !bossbars::left_over(true, gone) && !bossbars::left_over(true, {true, false, 600, 1000}));
    CHECK(spent(last) && spent(half) && spent(dead) && !spent(gone));
    CHECK(!spent({true, true, 1000, 1000}));   // Radagon, before he comes
    CHECK(!spent({true, false, 500, 1000}));
}

int main() {
    comes_late();
    goes_on_below();
    whose_bar();
    a_scene_on_the_way();
    carried_in();
    through_the_mist();
    the_first_meeting();
    whose_walk();
    nothing_begins();
    deep_rooms();
    no_bar_comes();
    resets_and_loads();
    again_and_again();
    midra();
    special_doors();
    the_table();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "fightstart: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
