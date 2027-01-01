// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of what a guest's own world keeps of a visit (src/er/coop/homerules.cpp): random visits of two guests to one
// host, with deeds of every kind, the same deed twice, loads, copies, saves, crashes in the middle and people of the story
// who stand elsewhere at home. After every deed each guest's own world has to hold exactly what the rules say, worked out
// here once more in another way: from what was done and by whom, not from what the games tell each other. The questions of
// the scripts are written out by hand below, from the game's event files, and not taken from the tables; what enemies leave,
// what the dead show and what goes along with a boss the same.
// Built by build_flag_test.bat.
#include "../../src/er/coop/flagtable.h"
#include "../../src/er/coop/homegraces.h"
#include "../../src/er/coop/homerules.h"
#include "../../src/er/coop/signway.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <new>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace coop;
using homerules::By;
using homerules::Writer;

namespace {
int g_failed = 0;
std::string g_doing;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed < 25) std::printf("FAILED line %d: %s (%s)\n", line, what, g_doing.c_str());
}
#define CHECK(x) check((x), #x, __LINE__)

using Flags = std::set<uint32_t>;  // those that are on
bool has(const Flags& w, uint32_t f) { return w.count(f) != 0; }
void put(Flags* w, uint32_t f, bool on) { if (on) w->insert(f); else w->erase(f); }
constexpr uint32_t map4(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a << 24 | b << 16 | c << 8 | d; }
struct One {
    uint32_t flag;
    bool on;
};
using Changes = std::vector<One>;

// ---------------------------------------------------------------- the data, by hand
const uint32_t kStormveil = map4(10, 0, 0, 0), kLeyndell = map4(11, 0, 0, 0), kAcademy = map4(14, 0, 0, 0);
// A deed that no story hangs on: its flag, its script, the map it runs in, and what it asks for.
struct Script {
    uint32_t flag, event, map;
    std::vector<uint32_t> asks;
};
const Script kScripts[] = {
    {10000280, 90005300, kStormveil, {}},                      // one of the enemies that die once
    {10000851, 10002860, kStormveil, {10000850}},              // after a boss
    {11000801, 11002810, kLeyndell, {11000800}},
    {10018560, 10012560, map4(10, 1, 0, 0), {102}},            // how far the story is
    {10019200, 10010792, map4(10, 1, 0, 0), {50}},             // how often it was played
    {35008540, 35002600, map4(35, 0, 0, 0), {300}},            // the burning tree
    {1039520655, 1039522660, map4(60, 39, 52, 0), {1039530505}},  // the open world: a small tile's script
    {1039520502, 1039522700, map4(60, 39, 52, 0), {1039520655, 1039530505}},
    {11000389, 90005300, kLeyndell, {}},                       // one that leaves something (kLeaves)
    {13000180, 90005792, map4(13, 0, 0, 0), {}},
    {12010421, 90005300, map4(12, 1, 0, 0), {}},               // one whose own drop is what it leaves
    {16000540, 14002080, kAcademy, {}},                        // on another map than its flag names
};
// What a story hangs on: the script or the talk, what it writes, and what it asks for: single flags, and people of whom it
// asks for everything. `waits`: the people who wait for a deed that names nobody.
struct Story {
    By by;
    uint32_t id, map;
    std::vector<uint32_t> writes, asks, people, waits;
};
const Story kStories[] = {
    {By::Event, 10002500, kStormveil, {10000500}, {10000501, 10009355}, {}, {}},  // two that ask for each other, and one for
    {By::Event, 10002501, kStormveil, {10000501}, {10000500}, {}, {}},            // what a talk sets
    {By::Event, 90005704, kStormveil, {10009385}, {3260, 3261}, {3260}, {3260}},
    {By::Event, 10003733, kStormveil, {10000562}, {3263, 3265, 3266, 3267, 3268, 10009374, 10009377}, {3260}, {}},
    {By::Event, 11002500, kLeyndell, {11000500}, {}, {}, {3480}},
    {By::Event, 25000700, map4(25, 0, 0, 0), {2051459725}, {9440, 25000800, 2051450180}, {}, {}},
    {By::Event, 12010706, map4(12, 1, 0, 0), {12019280}, {12019257}, {}, {}},
    {By::Event, 1042363742, map4(60, 42, 36, 0), {1042369450}, {4680}, {}, {}},
    {By::Event, 14000742, kAcademy, {11109306}, {3943, 3948, 11109306}, {3940}, {3940}},
    {By::Event, 22000717, map4(22, 0, 0, 0), {22009275}, {20010800, 22009275}, {4280}, {4280}},
    {By::Event, 4601, 0, {14009202}, {14000800, 14009202, 14009205, 14009210}, {3460}, {}},
    {By::Talk, 302001000, 0, {10009351, 10009352},
     {3260, 3261, 3262, 3263, 3269, 3270, 10009351, 10009352, 10009353, 10009354, 10009355, 10009356, 10009360, 10009362,
      10009368, 10009370, 10009371, 10009373, 10009398, 10009399, 10009500, 10009501, 10009502, 10009512, 10009514,
      10009517, 30200800}, {}, {}},
    {By::Talk, 631006100, 0, {4890}, {4890}, {}, {}},  // a person with one flag alone
};
// People: the script that steps them, from which step to which, and what it asks for beside them; and the one that writes their
// death when they are killed.
struct Person {
    uint32_t first, script;
    uint32_t from, to;
    std::vector<uint32_t> asks;
    uint32_t killer;
    std::vector<uint32_t> killer_asks;
};
const Person kPeople[] = {
    {3260, 3279, 5, 10, {4229, 10000800, 10009360, 10009362, 10009390, 10009391, 10009392, 10009393, 10009510, 10009511, 10009512,
                         10009513, 10009514}, 90005702, {3263}},
    {3440, 3459, 5, 17, {110, 3827, 9122, 11109430, 16009405, 16009406, 16009416, 1037449205, 1037449206, 1039449263, 1039449285,
                         1039449316}, 90005702, {3443}},
    {3460, 3479, 5, 9, {3363, 3369, 9118, 14009263, 14009266, 1034509255, 1034509256, 1044369228}, 90005702, {3463}},
    {3560, 3579, 5, 17, {11109919, 1034509315, 1034509410, 1034509416, 1034509424, 1034509433}, 90005707,
     {3560, 3561, 3562, 3563, 1034509301}},
    {4730, 0, 0, 0, {}, 90005702, {4733}},  // one of those with five flags
};
const Person& person(uint32_t first) {
    return *std::find_if(std::begin(kPeople), std::end(kPeople), [first](const Person& p) { return p.first == first; });
}
// The person's flags that count: life and hostility (the first five), and the steps. Not the call (+18) and not the script's
// own number (+19).
std::vector<uint32_t> flags_of_person(uint32_t first) {
    std::vector<uint32_t> out;
    const uint32_t n = first >= 4820 || first == 4680 ? 1 : first >= 4720 ? 5 : 18;
    for (uint32_t i = 0; i < n; ++i) out.push_back(first + i);
    return out;
}
std::vector<uint32_t> steps(uint32_t first) {
    std::vector<uint32_t> out;
    if (first < 4720) for (uint32_t f = first + 5; f < first + 18; ++f) out.push_back(f);
    return out;
}
const Flags kLastSteps{3469, 3569, 4067, 4131, 4192, 4194, 4370, 4386, 4387, 4408, 4427, 4448, 4469, 4566};  // who dies by the step alone
// What shows that the person is dead, and what lies there: with the flag that says so, 0 for always.
const std::map<uint32_t, std::vector<uint32_t>> kShow{{3460, {3469}}, {3560, {3569, 1035509215, 1035509216}}};
// Whose death waits at home, and for what: Ranni's meeting asks for Seluvis.
const std::map<uint32_t, uint32_t> kHeld{{3560, 1034509416}};
struct Lies {
    uint32_t person, shown, lot;
};
const Lies kLies[] = {{3260, 0, 110500}, {3440, 0, 104510}, {3440, 0, 114500}, {3460, 0, 111000}, {3460, 3469, 101070},
                      {3560, 3569, 101480}, {3560, 1035509215, 101490}, {3560, 1035509216, 101495}, {4730, 0, 119010}};
// Bosses, named events, the burning: their flags in the script's order, and what each follows from: a script sets it with those
// before it, or because of them.
struct Boss {
    std::vector<uint32_t> flags;
    std::map<uint32_t, std::vector<uint32_t>> follows = {};
};
const Boss kBosses[] = {
    {{11000800, 9104}, {{9104, {11000800}}}},                                                       // Morgott
    {{10000850, 9100}, {{10000850, {11000800, 9104}}, {9100, {10000850, 11000800, 9104}}}},          // Margit, whom he takes along
    {{10000800, 9101}, {{9101, {10000800}}}},                                                       // Godrick
    {{13000800, 9116}, {{9116, {13000800}}}},                                                       // Maliketh
    {{1252380800, 9130, 9412}, {{9130, {1252380800}}, {9412, {1252380800, 9130}}}},                 // Radahn: three flags
    {{14000800, 9118, 14000804}, {{9118, {14000800}}, {14000804, {14000800, 9118}}}},               // Rennala
    {{16000800, 9122}, {{9122, {16000800}}}},                                                       // Rykard
    {{1033420800}},                                                                                 // Alecto, who pays (kLeaves)
    {{2048440800, 9190, 4925}, {{9190, {2048440800}}, {4925, {2048440800, 9190}}}},                 // Rellana
    {{110}},                                                                                        // the burning
    {{330}},                                                                                        // the sealing tree
};
// What goes along with it, once the host's world has it.
const std::map<uint32_t, std::vector<uint32_t>> kAlong{
    {110, {111, 112, 302}}, {330, {20010196}}, {9104, {11000500, 11000501}}, {11000800, {11000500, 11000501}},
    {9116, {110, 111, 112}}, {13000800, {110, 111, 112}}, {9130, {9410, 9411}}, {9412, {9410, 9411}}, {1252380800, {9410, 9411}},
    {9190, {4925}}, {2048440800, {4925}}};
const Flags kMelinaGoes{110, 9116, 13000800}, kMelinaGives{4680, 4681, 105};
const std::vector<uint32_t> kMelinasLots{100000, 100010};
// What an enemy that dies once, or such a boss, leaves: the own flags of all of it.
const std::map<uint32_t, std::vector<uint32_t>> kLeaves{
    {11000389, {11007998}}, {13000180, {400292, 400293, 400294, 400295}}, {1033420800, {530265}}, {12010421, {12017999}}};
// What a script takes something for.
struct Bought {
    uint32_t flag, event;
};
struct StoryPay {
    uint32_t event, person;
};
#include "../../src/er/coop/takes.inc"  // all of them, for `payments`
const Bought kPays[] = {{370, 34112150}, {10000575, 90005620}, {1033460611, 1033462611}, {191, 90005110}, {1035420150, 1035422150}};
const uint32_t kDoors[] = {10008250, 10008251, 11008542};
// What stays: lifts, a trade of several kinds, small talk, the Three Fingers' doors, the dragon's other place.
const Script kStay[] = {
    {10000520, 90005500, kStormveil, {}}, {10000522, 90005500, kStormveil, {}}, {10000524, 90005502, kStormveil, {}},
    {11000510, 11000519, kLeyndell, {}}, {1033400510, 90005500, map4(60, 33, 40, 0), {}}, {40000690, 40002690, map4(40, 0, 0, 0), {}},
    {35000500, 35002500, map4(35, 0, 0, 0), {}}, {35000501, 35002500, map4(35, 0, 0, 0), {}}, {11009251, 0, 0, {}}, {2050459250, 0, 0, {}},
    {1034500800, 1034502802, map4(60, 34, 50, 0), {}}};
// What never goes home, whoever does it: the host's alone, the Frenzied Flame, what stays with the world, endings, a machine's,
// the moment's.
const uint32_t kNever[] = {108, 109, 116, 120, 118, 300, 50, 101, 102, 20, 30, 9400, 3001, 100, 1042362200, 1054539201};
const uint32_t kOwnMark = 167, kOwnEvent = 720, kOwnAsks[] = {191, 192, 193, 194, 195, 196, 197};
const uint32_t kEyes = 9432, kEyesTalk = 301006000;  // the player's own, and a talk sets it

// ---------------------------------------------------------------- the games
struct Guest : homerules::Worlds {
    Flags home_now, saved;   // its own world, as it is in memory and as it was saved last
    Flags seen;              // the host's world, as this game knows it
    Flags first;             // ... and as it was when this guest came
    uint32_t stands = 0;     // its map
    bool in = false, loading = false;
    bool blind = false;      // nothing can be read
    uint32_t hidden = 0;     // this one cannot
    int writes = 0;
    uint32_t written = 0;    // the flag that was written last
    std::vector<uint32_t> lots, graces;
    double* clock = nullptr;
    homerules::Rules rules{this};
    // What its own world has to be, by the rules as they are worked out here.
    Flags wanted, wanted_saved;
    Flags followed;          // what its own world has changed with in this visit
    Flags owed, won;
    struct Death {
        uint32_t flag;
        bool before;         // dead at home already
    };
    std::map<uint32_t, Death> dead;
    std::vector<uint32_t> wanted_lots;
    bool melina = false;

    bool home(uint32_t f, bool* on) override { return *on = has(home_now, f) && f != hidden, !blind && f != hidden; }
    bool here(uint32_t f, bool* on) override { return *on = has(seen, f), !blind; }
    bool at_first(uint32_t f) override { return has(first, f); }
    bool place(uint32_t* map) override { return *map = stands, stands != 0; }
    double now() override { return *clock; }
    void write(uint32_t f, bool on, const std::string& why) override {
        CHECK(!why.empty() && has(home_now, f) != on);
        ::put(&home_now, f, on);
        ++writes;
        written = f;
    }
    void leave(uint32_t f, bool on, const std::string& why) override {
        CHECK(!why.empty());
        said += "; " + std::to_string(f) + (on ? " on: " : " off: ") + why;
    }
    std::string said;  // since the last deed, for the message of a failure
    void give(uint32_t lot, const char* why) override { CHECK(why && *why), lots.push_back(lot); }
    void light(uint32_t grace, const char* why) override { CHECK(why && *why), graces.push_back(grace); }
    // What the dead have left: `lie` in this game, but for those whose things this player has had.
    bool lie = false;
    Flags had;
    uint32_t too = 0;        // this one leaves something as well, and is nobody of the story
    bool things_wait(uint32_t f) override { return lie && (f == too || homerules::a_death(f)) && !has(had, f); }
    Flags in_save() {
        Flags f = home_now;
        for (const homerules::Change& c : rules.not_in_save()) ::put(&f, c.flag, c.on);
        return f;
    }
    // Of the dead whose things wait: how the person stood at home when they were alive, and how often this player had paid by then.
    struct Alive {
        Flags person;
        int bought;
    };
    std::map<uint32_t, Alive> alive;
    Flags calm;              // its own world, when it was last looked at
    int looked = 0;          // so often a save has had somebody alive

    void want(uint32_t f, bool on) {
        if (has(wanted, f) != on) followed.insert(f);
        ::put(&wanted, f, on);
    }
    // The host's world is again as this guest found it, and home has followed no change of this flag: no deed of the visit.
    bool stood_so(uint32_t f, bool on) const {
        return flagtable::shared(f) && has(first, f) == on && !followed.count(f) && has(wanted, f) != on;
    }
    // It goes on, or off, at home by the rules so far. One that leaves something: when all of that is ours.
    void takes(uint32_t f, bool on) {
        const auto own = kLeaves.find(f);
        if (!on) owed.erase(f);
        if (on && own != kLeaves.end() && !std::all_of(own->second.begin(), own->second.end(), [this](uint32_t x) { return has(wanted, x); })) {
            if (!has(wanted, f)) owed.insert(f);
            return;
        }
        const bool a_boss = std::any_of(std::begin(kBosses), std::end(kBosses), [f](const Boss& b) { return std::count(b.flags.begin(), b.flags.end(), f) != 0; });
        if (on && a_boss && !has(wanted, f)) won.insert(f);
        want(f, on);
    }
    bool same(const std::vector<uint32_t>& flags) const {
        return std::all_of(flags.begin(), flags.end(), [this](uint32_t f) { return has(seen, f) == has(wanted, f); });
    }
    bool alike(const std::vector<uint32_t>& people) const {
        return std::all_of(people.begin(), people.end(), [this](uint32_t p) { return same(flags_of_person(p)); });
    }
    bool held(uint32_t p) const { return kHeld.count(p) && !has(wanted, kHeld.at(p)); }
    static bool a_death(uint32_t f) { return has(kLastSteps, f) || (f >= 3100 && f < 4720 && f % 20 == 3 && f / 20 != 230 && f / 20 != 231); }
    // ---- what a deed does, worked out before it happens. `seen` and `wanted` are as they were.
    void hears_story(const Story& s, const Changes& changes) {
        std::vector<uint32_t> touched;
        for (const One& c : changes) {
            for (uint32_t p : {c.flag - c.flag % 20, c.flag - c.flag % 5, c.flag}) {
                const std::vector<uint32_t> all = p >= 3100 && p < 4900 ? flags_of_person(p) : std::vector<uint32_t>{};
                if (std::count(all.begin(), all.end(), c.flag)) { touched.push_back(p); break; }
            }
        }
        const bool waits = std::any_of(changes.begin(), changes.end(), [this](const One& c) {
            return c.on && !has(seen, c.flag) && a_death(c.flag) && held(c.flag - c.flag % 20);
        });
        const bool goes = !waits && same(s.asks) && alike(s.people) && alike(touched) && (!touched.empty() || s.by == By::Talk || alike(s.waits));
        for (const One& c : changes) {
            if (has(seen, c.flag) == c.on) continue;
            const uint32_t p = c.flag >= 3100 && c.flag < 4720 ? c.flag - c.flag % 20 : c.flag >= 4720 && c.flag < 4820 ? c.flag - c.flag % 5 : 0;
            const bool killed = p && c.flag == p + 3;
            if (c.on && !has(first, c.flag) && (killed || (has(kLastSteps, c.flag) && !dead.count(p)))) {
                bool before = has(wanted, c.flag) || has(wanted, p + 3);
                if (!killed) for (uint32_t f : steps(p)) before = before || (has(kLastSteps, f) && has(wanted, f));
                dead[p] = {c.flag, before};
            }
        }
        if (!goes) return;
        for (const One& c : changes) {
            const bool a_step = c.flag >= 3100 && c.flag < 4820;  // of one who has several: alike before it, and alike after it
            if (has(seen, c.flag) == c.on || (!a_step && stood_so(c.flag, c.on))) continue;
            want(c.flag, c.on);
        }
    }
    void hears_boss(const Boss& b) {
        Flags now = seen;
        for (uint32_t f : b.flags) {
            if (has(now, f)) continue;
            const auto before = b.follows.find(f);
            const bool follows = before == b.follows.end() || std::all_of(before->second.begin(), before->second.end(), [&](uint32_t x) { return has(now, x) == has(wanted, x); });
            if (!has(first, f) && follows) takes(f, true);
            now.insert(f);
        }
    }
    void did(uint32_t flag, bool on, uint32_t map, const std::vector<uint32_t>& asks) {
        if (!stands || !homerules::beside(map, stands) || !same(asks)) return;
        if (!stood_so(flag, on)) takes(flag, on);
    }
    // ---- and what follows from it a few seconds later, while the visit lasts
    void settle() {
        const Flags waiting = owed;
        for (uint32_t f : waiting) {
            const std::vector<uint32_t>& own = kLeaves.at(f);
            if (std::all_of(own.begin(), own.end(), [this](uint32_t x) { return has(wanted, x); })) owed.erase(f), takes(f, true);
        }
        for (const auto& [p, d] : dead) {
            if (d.before || held(p) || !has(seen, d.flag)) continue;
            if (!has(wanted, d.flag)) {
                if (d.flag == p + 3) for (uint32_t f = p; f < p + 5; ++f) want(f, f == d.flag);
                else for (uint32_t f : steps(p)) want(f, f == d.flag);
            }
            const auto last = [p = p](const Flags& w) {
                uint32_t at = 0;
                for (uint32_t f : steps(p)) if (has(w, f)) at = f;
                return at;
            };
            if (last(seen) > last(wanted)) for (uint32_t f : steps(p)) want(f, has(seen, f));
            if (const auto show = kShow.find(p); show != kShow.end()) for (uint32_t f : show->second) if (has(seen, f)) want(f, true);
        }
        for (uint32_t f : won) {
            if (const auto along = kAlong.find(f); along != kAlong.end()) for (uint32_t x : along->second) if (has(seen, x)) want(x, true);
            if (!has(kMelinaGoes, f)) continue;
            for (uint32_t x : kMelinaGives) want(x, true);
            if (!melina) wanted_lots.insert(wanted_lots.end(), kMelinasLots.begin(), kMelinasLots.end());
            melina = true;
        }
    }
    // The visit ends: what the dead leave.
    void over() {
        settle();
        for (const auto& [p, d] : dead) {
            if (held(p) || !has(seen, d.flag)) continue;
            for (const Lies& l : kLies) if (l.person == p && (!l.shown || has(seen, l.shown))) wanted_lots.push_back(l.lot);
        }
        forget();
    }
    void forget() {
        followed.clear();
        owed.clear();
        won.clear();
        dead.clear();
        melina = false;
        alive.clear();
    }
    static Flags only(const Flags& all, uint32_t p) {
        Flags of;
        for (uint32_t f : flags_of_person(p)) if (has(all, f)) of.insert(f);
        return of;
    }
    // A save that is made now. Whoever has died and left something that waits is in it just as they were before; all else that it leaves
    // out has come home in this visit; and with nothing that waits it is the own world as it is.
    void look_at_save() {
        const std::vector<homerules::Change> out = rules.not_in_save();
        const Flags save = in_save();
        for (const homerules::Change& c : out) CHECK(flagtable::of(c.flag).group != flagtable::kOwn);
        for (uint32_t f : home_now) {
            // (Killed, and their story's end besides: what counts is the first of the two.)
            const uint32_t p = homerules::person_of(f);
            const Flags before = only(calm, p);
            const bool was_dead = std::any_of(before.begin(), before.end(), &homerules::a_death) ||
                                  std::any_of(alive.begin(), alive.end(), [p](const auto& a) { return homerules::person_of(a.first) == p; });
            if (in && !was_dead && things_wait(f)) alive[f] = {before, rules.counters().bought};
        }
        for (auto it = alive.begin(); it != alive.end();) {
            const uint32_t f = it->first;
            if (!in || !things_wait(f) || !has(home_now, f)) { it = alive.erase(it); continue; }
            if (has(save, f)) {  // only what was paid for makes it stay
                CHECK(rules.counters().bought > it->second.bought);
                it = alive.erase(it);
                continue;
            }
            CHECK(only(save, homerules::person_of(f)) == it->second.person);
            ++looked, ++it;
        }
        CHECK(out.empty() || std::any_of(home_now.begin(), home_now.end(), [this](uint32_t f) { return things_wait(f); }));
        calm = home_now;
    }
};

struct Party {
    double clock = 1000;
    Flags host;
    Guest guest[2];
    std::mt19937 dice;
    explicit Party(uint32_t seed) : dice(seed) {
        for (Guest& g : guest) g.clock = &clock;
    }
    uint32_t roll(uint32_t n) { return static_cast<uint32_t>(dice() % n); }
    template <class T, size_t N>
    const T& any(const T (&list)[N]) { return list[roll(static_cast<uint32_t>(N))]; }

    // ---- what the games do
    // The host says so, in one message or, `split`, in one for each. `but`: who has done it knows it already.
    void tell(const Changes& changes, const Writer& writer, const Guest* but = nullptr, bool split = false) {
        for (const One& c : changes) ::put(&host, c.flag, c.on);
        for (Guest& g : guest) {
            if (&g == but || !g.in || g.loading) continue;
            for (const One& c : changes) {
                g.rules.others(c.flag, c.on, has(g.seen, c.flag), writer);
                ::put(&g.seen, c.flag, c.on);
                if (split) g.rules.boundary();
            }
            g.rules.boundary();
        }
    }
    static void own_sets(Guest* g, uint32_t flag, bool on, const Writer& writer) {
        g->rules.ours({flag, on, has(g->seen, flag), writer});
        ::put(&g->seen, flag, on);
    }
    // One run of a script or a talk: in the host's game (0) or in a guest's. Then some seconds pass, and all of it is settled.
    void runs(int who, const Changes& changes, const Writer& writer, bool split = false) {
        Guest* const g = who ? &guest[who - 1] : nullptr;
        if (g) {
            for (const One& c : changes) {
                own_sets(g, c.flag, c.on, writer);
                if (split) g->rules.boundary();
            }
            g->rules.boundary();
        }
        Changes told;
        for (const One& c : changes) if (has(host, c.flag) != c.on) told.push_back(c);
        tell(told, writer, g, split);
    }
    void pass(double seconds) {
        clock += seconds;
        for (Guest& g : guest) {
            if (!g.in) continue;
            g.rules.look_again();
            g.settle();
        }
    }
    bool there(int who) const { return who == 0 || (guest[who - 1].in && !guest[who - 1].loading); }

    void agree() {
        for (Guest& g : guest) {
            if (g.home_now == g.wanted && g.lots == g.wanted_lots) continue;
            Flags odd;
            std::set_symmetric_difference(g.home_now.begin(), g.home_now.end(), g.wanted.begin(), g.wanted.end(),
                                          std::inserter(odd, odd.begin()));
            for (uint32_t f : odd) g_doing += ", " + std::to_string(f) + (has(g.home_now, f) ? " on" : " off") + " at home";
            g_doing += g.said;
            CHECK(!"the own world and what is given are what the rules say");
            g.home_now = g.wanted;
            g.lots = g.wanted_lots;
        }
        for (Guest& g : guest) g.look_at_save(), g.said.clear();
    }

    // ---- the deeds
    template <class F>
    void each_there(F&& work) {
        for (Guest& g : guest) if (g.in && !g.loading) work(g);
    }
    // `other`: that game runs the script too, a while after.
    void script(const Script& s, int who, int other, bool on) {
        if (!there(who)) return;
        g_doing = "script " + std::to_string(s.event) + " in " + std::to_string(who) + ", " + std::to_string(other);
        const Writer writer{By::Event, s.event, s.map, 0};
        for (int i : {who, other}) if (i && roll(3)) guest[i - 1].stands = s.map;
        if (has(who ? guest[who - 1].seen : host, s.flag) == on) return;
        if (who) guest[who - 1].did(s.flag, on, s.map, s.asks);
        runs(who, {{s.flag, on}}, writer);
        const double after = roll(3) == 0 ? 11 : 1 + roll(8);
        pass(after);
        if (other == who || other == 0 || !there(other)) return;
        Guest& g = guest[other - 1];
        if (after <= 10) g.did(s.flag, on, s.map, s.asks);
        own_sets(&g, s.flag, on, writer);
        g.rules.boundary();
    }
    void door(int who) {
        const uint32_t flag = any(kDoors);
        if (!there(who)) return;
        g_doing = "a door by " + std::to_string(who);
        const bool on = !has(host, flag);
        if (who && roll(3)) guest[who - 1].stands = homerules::map_of(flag);
        if (who) guest[who - 1].did(flag, on, homerules::map_of(flag), {});
        runs(who, {{flag, on}}, {By::Object, 0, 0, 0});
    }
    void story(const Story& s, int who, const Changes& changes) {
        if (!there(who)) return;
        g_doing = std::string(s.by == By::Talk ? "talk " : "story ") + std::to_string(s.id) + " in " + std::to_string(who);
        Changes real;
        for (const One& c : changes) if (has(host, c.flag) != c.on) real.push_back(c);
        each_there([&](Guest& g) { g.hears_story(s, real); });
        // (in several messages only a step: of two old words said again the first is left, and the second then differs or not. And no
        // last step that has to wait at home: what comes before it is home by then)
        const bool a_last = std::any_of(real.begin(), real.end(), [](const One& c) { return c.on && Guest::a_death(c.flag); });
        runs(who, real, {s.by, s.id, s.map, 0}, !s.people.empty() && s.writes.empty() && !a_last && roll(3) == 0);
    }
    void any_story(int who) {
        const Story& s = any(kStories);
        Changes c;
        for (uint32_t f : s.writes) if (s.writes.size() == 1 || roll(2)) c.push_back({f, !has(host, f)});
        story(s, who, c);
    }
    void step(int who) {
        const Person& p = person(std::vector<uint32_t>{3260, 3440, 3460, 3560}[roll(4)]);
        Changes c;
        for (uint32_t f : steps(p.first)) if (has(host, f)) c.push_back({f, false});
        c.push_back({p.first + p.from + roll(p.to - p.from + 1), true});
        if (roll(4) == 0) for (uint32_t f : kShow.count(p.first) ? kShow.at(p.first) : std::vector<uint32_t>{}) if (!has(kLastSteps, f)) c.push_back({f, true});
        // (what shows the death is no flag of the person's script here: it goes home with the death alone)
        Changes shown;
        c.erase(std::remove_if(c.begin(), c.end(), [&](const One& x) { return x.flag > 5000 && (shown.push_back(x), true); }), c.end());
        story({By::Event, p.script, 0, {}, p.asks, {p.first}, {}}, who, c);
        for (Guest& g : guest) if (g.in && !g.loading) for (const One& x : shown) ::put(&g.seen, x.flag, true);
        for (const One& x : shown) ::put(&host, x.flag, true);
    }
    void kill(int who) {
        const Person& p = any(kPeople);
        Changes c;
        for (uint32_t f = p.first; f < p.first + 5; ++f) if (f != p.first + 3) c.push_back({f, false});
        c.push_back({p.first + 3, true});
        if (roll(2)) std::reverse(c.begin(), c.end());
        story({By::Event, p.killer, 0, {}, p.killer_asks, {}, {}}, who, c);
    }
    void boss(int who) {
        const Boss& b = any(kBosses);
        if (!there(who)) return;
        g_doing = "boss " + std::to_string(b.flags[0]) + " in " + std::to_string(who);
        each_there([&](Guest& g) { g.hears_boss(b); });
        Changes c;
        for (uint32_t f : b.flags) c.push_back({f, true});
        if (roll(3) == 0) {
            const auto along = kAlong.find(b.flags[0]);  // the host's game sets those a moment later
            if (along != kAlong.end()) for (uint32_t f : along->second) if (!has(kMelinaGoes, f)) afterwards.push_back(f);
        }
        runs(who, c, {By::Event, b.flags[0], 0, 0});
    }
    std::vector<uint32_t> afterwards;
    // What a game writes of the old state when a map loads: off, and on again.
    void replay(int who) {
        if (!there(who)) return;
        std::vector<uint32_t> on;
        for (uint32_t f : host) {
            const auto g = flagtable::of(f).group;
            if (g == flagtable::kWorldNpcStep || g == flagtable::kWorldDeed || g == flagtable::kTalk) on.push_back(f);
        }
        if (on.empty()) return;
        const uint32_t f = on[roll(static_cast<uint32_t>(on.size()))];
        g_doing = "the old state again, " + std::to_string(f) + " in " + std::to_string(who);
        const Writer writer = homerules::person_of(f) ? Writer{By::Event, person_script(f), 0, 0} : Writer{By::Object, 0, 0, 0};
        runs(who, {{f, false}}, writer);
        clock += roll(3) * 1.4;
        runs(who, {{f, true}}, writer);
    }
    static uint32_t person_script(uint32_t f) { return f - f % 20 + 19; }
    void never(int who) {
        if (!there(who)) return;
        const bool script = roll(2) != 0;
        const Script& s = any(kStay);
        const uint32_t f = script ? s.flag : any(kNever);
        g_doing = "what never goes, " + std::to_string(f);
        runs(who, {{f, !has(host, f)}}, {roll(2) && !script ? By::Talk : By::Event, s.event, s.map, 0});
    }
    void own(int one) {
        Guest& g = guest[one - 1];
        if (!g.in || g.loading) return;
        g_doing = "the player's own";
        if (roll(2)) {
            const bool on = !has(g.seen, kEyes);
            g.want(kEyes, on);
            own_sets(&g, kEyes, on, {By::Talk, kEyesTalk, 0, 0});
        } else {
            const bool on = !has(g.seen, kOwnMark);
            if (g.same({std::begin(kOwnAsks), std::end(kOwnAsks)})) g.want(kOwnMark, on);
            own_sets(&g, kOwnMark, on, {By::Event, kOwnEvent, 0, 0});
        }
        g.rules.boundary();
    }
    void buys(int one) {
        Guest& g = guest[one - 1];
        if (!g.in || g.loading) return;
        const Bought& b = any(kPays);
        const bool on = !has(g.seen, b.flag);
        g_doing = "paid for " + std::to_string(b.flag);
        const bool own_mark = flagtable::of(b.flag).group == flagtable::kOwn;
        // (the others hear of it, and it belongs to no story's run of theirs)
        for (Guest& o : guest) if (&o != &g && o.in && !o.loading && !own_mark && b.event == 1035422150) o.hears_story({By::Event, b.event, 0, {}, {}, {}, {3560, 3740, 4700}}, {{b.flag, on}});
        g.want(b.flag, on);
        own_sets(&g, b.flag, on, {By::Event, b.event, 0, 0});
        g.rules.boundary();
        if (!own_mark) tell({{b.flag, on}}, {By::Event, b.event, 0, 0}, &g);
    }
    // ---- coming and going
    void join(int one) {
        Guest& g = guest[one - 1];
        if (g.in) return;
        g_doing = "join";
        g.in = true;
        g.loading = false;
        g.first = g.seen = host;
        g.stands = kStormveil;
        g.lie = roll(3) != 0;
        g.had.clear();
        g.calm = g.home_now;
        g.rules.begin();
    }
    // The guest loads: it hears nothing, and then has the host's world as a copy. What fell meanwhile is found in that.
    void loads(int one) {
        Guest& g = guest[one - 1];
        if (!g.in) return;
        if (!g.loading) { g.loading = true; return; }
        g_doing = "back from a load";
        g.loading = false;
        g.seen = host;
        // By hand: the victories in the order in which they can only have happened, and the deaths.
        Guest* const v = &g;
        for (int turn = 0; turn < homerules::kTurns; ++turn) {
            for (const Boss& b : kBosses) for (uint32_t f : b.flags) {
                if (!has(host, f) || has(v->first, f) || has(v->wanted, f)) continue;
                const auto before = b.follows.find(f);
                if (before == b.follows.end() || v->same(before->second)) v->takes(f, true);
            }
        }
        for (const Person& p : kPeople) {
            std::vector<uint32_t> ends{p.first + 3};
            for (uint32_t f : steps(p.first)) if (has(kLastSteps, f)) ends.push_back(f);
            for (uint32_t f : ends) {
                if (!has(host, f) || has(v->first, f) || has(v->wanted, f) || (f != p.first + 3 && v->dead.count(p.first))) continue;
                bool before = f != p.first + 3 && has(v->wanted, p.first + 3);
                v->dead[p.first] = {f, before};
            }
        }
        for (int turn = 0; turn < homerules::kTurns; ++turn) {
            for (uint32_t f : homerules::always()) {
                if (!has(g.seen, f) || has(g.home_now, f) || has(g.first, f)) continue;
                g.rules.others(f, true, false, {});
            }
            g.rules.boundary();
        }
    }
    void goes(int one, bool crash) {
        Guest& g = guest[one - 1];
        if (!g.in) return;
        g_doing = crash ? "a crash" : "the way home";
        if (crash) {  // what was not saved is gone, on both sides
            g.home_now = g.saved;
            g.wanted = g.wanted_saved;
            g.in = false;
            g.rules.~Rules();
            new (&g.rules) homerules::Rules(&g);
            g.forget();
        } else {
            g.over();
            g.rules.end();
            g.in = false;
        }
        g.loading = false;
    }
    void at_home(int one) {
        Guest& g = guest[one - 1];
        if (g.in) return;
        g_doing = "at home";
        const Person& p = any(kPeople);
        const auto set = [&](uint32_t flag, bool on) { ::put(&g.home_now, flag, on), ::put(&g.wanted, flag, on); };
        if (roll(2)) {  // the person comes to where the host's stands, or the world does in one thing
            for (uint32_t x : flags_of_person(p.first)) set(x, has(host, x));
        } else {
            const uint32_t x = any_flag();
            set(x, roll(3) ? has(host, x) : roll(2) != 0);
        }
    }
    uint32_t any_flag() {
        std::vector<uint32_t> all;
        for (const Script& s : kScripts) all.push_back(s.flag), all.insert(all.end(), s.asks.begin(), s.asks.end());
        for (const Story& s : kStories) all.insert(all.end(), s.writes.begin(), s.writes.end()), all.insert(all.end(), s.asks.begin(), s.asks.end());
        for (const Boss& b : kBosses) all.insert(all.end(), b.flags.begin(), b.flags.end());
        for (const Person& p : kPeople) all.insert(all.end(), p.asks.begin(), p.asks.end());
        for (uint32_t f : kOwnAsks) all.push_back(f);
        return all[roll(static_cast<uint32_t>(all.size()))];
    }
    void drops(int one) {  // what an enemy or a boss has left is ours
        Guest& g = guest[one - 1];
        if (g.loading) return;
        g_doing = "picked up";
        static const uint32_t kOwn[] = {11007998, 400292, 400293, 400294, 400295, 530265, 12017999};
        const uint32_t f = any(kOwn);
        g.home_now.insert(f);
        g.wanted.insert(f);
        if (roll(3)) return;
        for (const auto& [p, d] : g.dead) g.had.insert(d.flag);  // and what the dead have left, too
    }
};

int g_alive = 0;  // so many saves of all parties had somebody alive whose things waited
void random_visits(uint32_t seed, int deeds, int* writes, homerules::Counters* all) {
    Party p(seed);
    const uint32_t maps[] = {kStormveil, map4(10, 1, 0, 0), kLeyndell, map4(60, 39, 52, 0), map4(60, 40, 51, 0), map4(60, 42, 52, 0),
                             kAcademy, map4(35, 0, 0, 0), map4(13, 0, 0, 0), map4(12, 1, 0, 0), 0};
    // The three worlds begin much alike: each differs in a few things.
    for (int i = 0; i < 30; ++i) p.host.insert(p.any_flag());
    for (const Person& who : kPeople) {
        p.host.insert(who.first);
        if (who.script) p.host.insert(who.first + who.from);
    }
    for (Guest& g : p.guest) {
        g.home_now = p.host;
        for (int i = 0; i < 6; ++i) put(&g.home_now, p.any_flag(), p.roll(2) != 0);
        if (p.roll(2)) {
            const Person& other = p.any(kPeople);
            if (other.script) g.home_now.erase(other.first + other.from), g.home_now.insert(other.first + other.from + 1);
        }
        g.saved = g.wanted = g.wanted_saved = g.home_now;
    }
    for (int i = 0; i < deeds; ++i) {
        for (Guest& g : p.guest) if (p.roll(4) == 0) g.stands = p.any(maps);
        const int who = static_cast<int>(p.roll(3)), other = static_cast<int>(p.roll(3)), one = 1 + static_cast<int>(p.roll(2));
        switch (p.roll(28)) {
            case 0: case 1: case 2: case 3: p.script(p.any(kScripts), who, other, p.roll(4) != 0); break;
            case 4: case 5: p.door(who); break;
            case 6: p.boss(who); break;
            case 7: case 8: case 9: case 10: p.any_story(who); break;
            case 11: case 12: case 13: p.step(who); break;
            case 14: if (p.roll(3) == 0) p.kill(who); break;
            case 15: case 16: p.replay(who); break;
            case 17: p.never(who); break;
            case 18: p.own(one); break;
            case 19: p.buys(one); break;
            case 20: case 21: p.join(one); break;
            case 22: p.loads(one); break;
            case 23: if (p.roll(3) == 0) p.goes(one, p.roll(3) == 0); break;
            case 24: case 25: p.at_home(one); break;
            case 26: p.drops(one); break;
            default: {
                Guest& g = p.guest[one - 1];
                if (g.in) p.pass(4), p.agree();
                g.saved = g.wanted_saved = g.in_save();
            }
        }
        p.pass(11);
        p.agree();
        for (uint32_t f : std::exchange(p.afterwards, {})) {  // (a deed of no known script: heard, and it goes home only beside a boss)
            put(&p.host, f, true);
            for (Guest& g : p.guest) if (g.in && !g.loading) put(&g.seen, f, true);
        }
        // The host's world begins anew here and there, or in the end everything has happened.
        if (p.roll(120) == 0 && !p.guest[0].in && !p.guest[1].in) {
            for (const Boss& b : kBosses) for (uint32_t f : b.flags) if (p.roll(3)) p.host.erase(f);
            for (const Person& x : kPeople) {
                for (uint32_t f : flags_of_person(x.first)) p.host.erase(f);
                p.host.insert(x.first);
                if (x.script) p.host.insert(x.first + x.from);
            }
            for (const auto& [f, along] : kAlong) for (uint32_t x : along) p.host.erase(x);
            for (const auto& [f, shows] : kShow) for (uint32_t x : shows) p.host.erase(x);
            for (Guest& g : p.guest) if (p.roll(3)) g.home_now = g.wanted = p.host;
        }
    }
    for (int who : {1, 2}) p.goes(who, false);
    p.agree();
    for (const Guest& g : p.guest) {
        const homerules::Counters& c = g.rules.counters();
        *writes += g.writes;
        g_alive += g.looked;
        all->deeds += c.deeds;
        all->victories += c.victories;
        all->story += c.story;
        all->own += c.own;
        all->deaths += c.deaths;
        all->bought += c.bought;
        all->elsewhere += c.elsewhere;
        all->apart += c.apart;
        all->astray += c.astray;
        all->unpaid += c.unpaid;
        all->stays += c.stays;
        all->old += c.old;
        all->again += c.again;
        all->unknown += c.unknown;
    }
}

// ---------------------------------------------------------------- single cases
const Writer kSteps{By::Event, 3279, 0, 0}, kKills{By::Event, 90005702, 0, 0}, kFoes{By::Event, 90005300, kStormveil, 0}, kHand{By::Object, 0, 0, 0};
Guest& fresh(Party* p, uint32_t stands = kStormveil) {
    Guest& g = p->guest[0];
    g.in = true;
    g.stands = stands;
    g.rules.begin();
    return g;
}
void worlds(Party* p, Guest* g, const Flags& there, const Flags& at_home) {
    g->first = g->seen = p->host = there;
    g->home_now = at_home;
}
void later(Party* p, Guest* g, double seconds) {
    p->clock += seconds;
    g->rules.look_again();
}

// Leda's fight. In the host's world she, Hornsent and Dane stand in it, Freyja and Moore do not.
void ledas_fight() {
    constexpr uint32_t kWon = homerules::kLedaIsBeaten, kSword = 10420;
    const Flags fight{4360, 4365, 4380, 4385, 4400, 4406, 4420, 4425, 4440, 4447, 4460, 4467, 4560, 4565, 4890, 4892, 4908, 4928, 20019257};
    // At home nobody has met them, but for Moore, who would stand there, and Thiollier.
    const Flags behind{4360, 4366, 4380, 4386 - 1, 4400, 4405, 4420, 4426, 4440, 4445, 4460, 4466, 4560, 4895, 4900, 2048459292, 2048459295, 2048459298};
    const Flags fallen{4370, 4448, 4566, 4896, 4898, 4909, 4902, 4924, kWon};
    const auto is_over = [&](const Guest& g) {
        for (uint32_t f : fallen) CHECK(has(g.home_now, f));
        for (uint32_t f : {4366, 4445, 4892, 4890, 2048459292, 2048459295, 2048459298}) CHECK(!has(g.home_now, f));  // (each has one step)
        CHECK(!has(g.home_now, 4895) && has(g.home_now, 4385) && !has(g.home_now, 4901));  // Moore was not in it, and lives on
        CHECK(has(g.home_now, 4426) && !has(g.home_now, 4897) && has(g.home_now, 4405) && !has(g.home_now, 4899));
        CHECK(has(g.home_now, 4466) && !has(g.home_now, 4900));  // Thiollier is where he was
        CHECK(!has(g.home_now, 4928) && g.written == kWon);         // the fight never began there; the victory after all that it needs
    };
    {
        g_doing = "Leda's people are beaten: a friend who fought, and whose world stands elsewhere";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, fight, behind);
        g.rules.leda_is_beaten(true);
        is_over(g);
        CHECK(g.lots.empty() && g.rules.counters().victories == 1);
        // The host's scripts end their stories later, and only those of whoever had come that far. Nothing comes twice.
        const int writes = g.writes;
        p.tell({{4447, false}, {4448, true}, {4896, true}}, {By::Event, 4843, 0, 0});
        later(&p, &g, 4);
        g.rules.leda_is_beaten(true);
        CHECK(g.writes == writes && g.lots.empty());
        g.rules.end();
        CHECK(std::count(g.lots.begin(), g.lots.end(), 105940u) == 1 && std::count(g.lots.begin(), g.lots.end(), 116100u) == 1);
        CHECK(std::count(g.lots.begin(), g.lots.end(), 107310u) == 1 && std::count(g.lots.begin(), g.lots.end(), 116000u) == 0);
        CHECK(std::count(g.lots.begin(), g.lots.end(), kSword) == 0);
        const size_t lots = g.lots.size();
        g.rules.leda_is_beaten(true);  // the visit is over
        CHECK(g.writes == writes && g.lots.size() == lots);
    }
    {
        g_doing = "Leda's people are beaten: a friend who was elsewhere in the session";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, fight, behind);
        p.tell({{4447, false}, {4448, true}}, {By::Event, 4843, 0, 0});
        CHECK(g.writes == 0);
        later(&p, &g, 2.5);
        CHECK(g.writes == 0);
        later(&p, &g, 0.6);
        is_over(g);
        CHECK(g.lots == std::vector<uint32_t>{kSword});
        later(&p, &g, 5);
        CHECK(g.lots.size() == 1);
        // The same when the visit ends before those three seconds.
        Party q(1);
        Guest& h = fresh(&q);
        worlds(&q, &h, fight, behind);
        q.tell({{4447, false}, {4448, true}}, {By::Event, 4843, 0, 0});
        h.rules.end();
        is_over(h);
        CHECK(std::count(h.lots.begin(), h.lots.end(), kSword) == 1);
    }
    {
        g_doing = "Leda's people are beaten: all of it alike at home";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, fight, fight);
        g.rules.leda_is_beaten(true);
        for (uint32_t f : {4370, 4448, 4566, 4896, 4898, 4909, 7625}) CHECK(has(g.home_now, f));
        // The fight has begun there: what is left is settled by the world's own scripts at the next load.
        for (uint32_t f : {4902, 4924, 4900, 4899}) CHECK(!has(g.home_now, f));
    }
    {
        g_doing = "Leda's people are beaten: beaten at home long ago, Hornsent dead in another way, Dane alive";
        Party p(1);
        Guest& g = fresh(&p);
        const Flags home{4363, 4367, 4380, 4385, 4440, 4448, 4560, 4562, 4895, 4896, 4902, 4924, 4900, 4467, kWon};
        worlds(&p, &g, fight, home);
        g.rules.leda_is_beaten(false);
        Flags then = home;
        for (uint32_t f : {4898, 4909, 4566}) then.insert(f);
        for (uint32_t f = 4565; f < 4578; ++f) if (f != 4566) then.erase(f);
        CHECK(g.home_now == then && g.lots.empty());
    }
}

// A death that would shut a way of the own world waits until that way has been gone.
void held_back() {
    struct Held {
        uint32_t person, death, step;
        Flags closed, open;
    };
    const Held held[] = {
        {3360, 3363, 3366, {}, {9130}},                                         // Jerren begins the festival
        {3560, 3563, 3566, {9130}, {1034509416}}, {3560, 3569, 3566, {}, {1034509416}},  // Ranni's meeting asks for Seluvis's image,
        {3760, 3763, 3766, {9130}, {1034509416}},                               // Iji's,
        {3600, 3603, 3609, {}, {9130}}, {3600, 3603, 3609, {1034509412, 9130}, {1034509416}}};  // and Blaidd's before Radahn's fall
    for (const Held& h : held) {
        g_doing = "a death that would shut a way: " + std::to_string(h.death);
        CHECK(homerules::a_death(h.death));
        CHECK(!homerules::a_death(4603) && !homerules::a_death(4623));  // (marks of scripts, nobody)
        const auto dies = [&](Party* p) {
            Changes c{{h.person, false}, {h.death, true}};
            if (h.death != h.person + 3) c[0].flag = h.step;
            p->tell(c, h.death == h.person + 3 ? kKills : Writer{By::Event, h.person + 19, 0, 0});
        };
        Flags world{h.person, h.step};
        world.insert(h.closed.begin(), h.closed.end());
        const auto lots = [&](const Guest& g) {
            return std::count_if(g.lots.begin(), g.lots.end(), [&](uint32_t lot) { return lot == 114000 || lot == 111400 || lot == 111600; });
        };
        {   // The same world at home, and still it waits; then the way has been gone, in this visit.
            Party p(1);
            Guest& g = fresh(&p);
            worlds(&p, &g, world, world);
            CHECK(g.rules.held(h.person));
            dies(&p);
            later(&p, &g, 4);
            CHECK(g.home_now == world && g.writes == 0);
            for (uint32_t f : h.open) g.home_now.insert(f);
            CHECK(!g.rules.held(h.person));
            later(&p, &g, 1);
            CHECK(has(g.home_now, h.death));
            if (h.death == h.person + 3) CHECK(!has(g.home_now, h.person));
        }
        {   // It is never gone: the person lives on at home, and nothing lies there.
            Party p(1);
            Guest& g = fresh(&p);
            worlds(&p, &g, world, world);
            dies(&p);
            g.rules.end();
            CHECK(g.home_now == world && g.writes == 0 && g.lots.empty());
        }
        {   // Gone long ago: the death goes home as any other.
            Party p(1);
            Guest& g = fresh(&p);
            Flags home = world;
            home.insert(h.open.begin(), h.open.end());
            worlds(&p, &g, world, home);
            dies(&p);
            g.rules.end();
            CHECK(has(g.home_now, h.death));
            if (h.person == 3360) CHECK(lots(g) == 1);
        }
    }
    const std::map<uint32_t, uint32_t> marks{{7601, 3180}, {7608, 3460}, {7609, 3360}, {7621, 4400}, {7623, 4360}};
    for (uint32_t m = 7600; m < 7650; ++m) CHECK(homerules::killed_by_mark(m) == (marks.count(m) ? marks.at(m) : 0));
    // Nobody else holds a way open. Ymir's chair does, and it opens by his death once his last step stands at home too.
    std::vector<uint32_t> who;
    Party none(1);
    Guest& nobody = fresh(&none);
    for (uint32_t person = 3100; person < 4900; person += 20) if (nobody.rules.held(person)) who.push_back(person);
    CHECK(who == std::vector<uint32_t>({3360, 3560, 3600, 3760, 4440}));  // (Leda killed in no fight of hers: 4443)
    g_doing = "Ymir's death takes his last step along";
    Party p(1);
    Guest& g = fresh(&p);
    worlds(&p, &g, {4502, 4506, 25000800, 2051450800}, {4500, 4505, 2051450800});
    p.tell({{4502, false}, {4503, true}}, {By::Event, 2051450726, 0, 0});
    later(&p, &g, 4);
    CHECK(has(g.home_now, 4503) && has(g.home_now, 4506) && !has(g.home_now, 4500) && !has(g.home_now, 4505));
}

// A save in the middle of the visit: whoever has died and left something that is not had yet is alive in it.
void things_of_the_dead() {
    const Writer their{By::Event, 3279, 0, 0};
    const auto dies = [](Party* p, uint32_t person) { p->tell({{person, false}, {person + 3, true}}, kKills); };
    {
        g_doing = "the things of the dead: alike at home";
        Party p(1);
        Guest& g = fresh(&p);
        const Flags world{3260, 3265, 3440, 3445};
        worlds(&p, &g, world, world);
        g.lie = true;
        CHECK(g.rules.not_in_save().empty());
        dies(&p, 3260);
        CHECK(has(g.home_now, 3263) && !has(g.home_now, 3260) && g.in_save() == world);
        later(&p, &g, 60);
        CHECK(has(g.home_now, 3263) && g.in_save() == world);
        // Another person's step, of a script that does not ask for them, is in it.
        p.tell({{3445, false}, {3446, true}}, {By::Event, 3459, 0, 0});
        CHECK(has(g.home_now, 3446) && g.in_save() == Flags({3260, 3265, 3440, 3446}));
        g.had = {3263};  // picked up: at once, and before anybody has looked
        CHECK(g.in_save() == g.home_now && g.rules.not_in_save().empty());
        later(&p, &g, 1);
        g.had.clear();   // (settled for good)
        CHECK(g.rules.not_in_save().empty());
        // The visit's end is as it was: the death is at home, and nothing is kept back any more.
        worlds(&p, &g, world, world);
        p.clock += 60;
        g.rules.begin();
        dies(&p, 3260);
        CHECK(g.in_save() == world);
        g.rules.end();
        CHECK(has(g.home_now, 3263) && g.in_save() == g.home_now);
        // They leave nothing.
        worlds(&p, &g, world, world);
        g.lie = false;
        g.rules.begin();
        dies(&p, 3260);
        g.lie = true;
        CHECK(has(g.home_now, 3263) && g.in_save() == g.home_now);
    }
    {
        g_doing = "the things of the dead: elsewhere at home, the death comes later";
        Party p(1);
        Guest& g = fresh(&p);
        const Flags home{3260, 3265};
        worlds(&p, &g, {3260, 3267}, home);
        g.lie = true;
        dies(&p, 3260);
        CHECK(g.home_now == home && g.in_save() == home);
        later(&p, &g, 4);
        CHECK(has(g.home_now, 3263) && !has(g.home_now, 3265) && g.in_save() == home);
        g.had = {3263};
        CHECK(g.in_save() == g.home_now);
    }
    {
        g_doing = "the things of the dead: what others do because of it";
        Party p(1);
        Guest& g = fresh(&p);
        const Flags world{4220, 3260, 3265};
        worlds(&p, &g, world, world);
        g.lie = true;
        dies(&p, 4220);  // 3260's script asks for this person
        CHECK(has(g.home_now, 4223));
        p.tell({{3265, false}, {3266, true}}, their);
        CHECK(has(g.home_now, 3266) && g.in_save() == world);
        // Their next one builds on that one.
        p.clock += 5;
        p.tell({{3266, false}, {3267, true}}, their);
        CHECK(has(g.home_now, 3267) && g.in_save() == world);
        g.had = {4223};
        CHECK(g.in_save() == Flags({4223, 3260, 3267}));
    }
    {
        g_doing = "the things of the dead: two of them";
        Party p(1);
        Guest& g = fresh(&p);
        const Flags world{4220, 3260, 3265};
        worlds(&p, &g, world, world);
        g.lie = true;
        dies(&p, 4220);
        p.clock += 5;
        dies(&p, 3260);
        CHECK(g.in_save() == world);
        g.had = {4223};
        CHECK(g.in_save() == Flags({4223, 3260, 3265}));
        g.had = {3263};
        CHECK(has(g.in_save(), 4220) && !has(g.in_save(), 4223));
        g.had = {3263, 4223};
        CHECK(g.in_save() == g.home_now);
    }
    {
        g_doing = "the things of the dead: this player has paid for what asks for the death";
        Party p(1);
        Guest& g = fresh(&p);
        const Flags world{3740, 3745};
        worlds(&p, &g, world, world);
        g.lie = true;
        p.tell({{3740, false}, {3743, true}}, {By::Event, 90005707, 0, 0});
        CHECK(has(g.home_now, 3743) && g.in_save() == world);
        Party::own_sets(&g, 10000575, true, {By::Event, 90005620, 0, 0});  // it asks for nobody
        g.rules.boundary();
        CHECK(has(g.in_save(), 10000575) && has(g.in_save(), 3740) && !has(g.in_save(), 3743));
        Party::own_sets(&g, 1035420150, true, {By::Event, 1035422150, 0, 0});
        g.rules.boundary();
        CHECK(has(g.home_now, 1035420150) && g.in_save() == g.home_now && has(g.in_save(), 3743));
    }
    {
        g_doing = "the things of the dead: the death is taken back";
        Party p(1);
        Guest& g = fresh(&p);
        const Flags world{3260, 3265};
        worlds(&p, &g, world, world);
        g.lie = true;
        dies(&p, 3260);
        CHECK(g.in_save() == world);
        p.clock += 5;
        p.tell({{3263, false}, {3260, true}}, kKills);
        CHECK(!has(g.home_now, 3263) && g.in_save() == g.home_now);
        // They live, take a step, and die again: they stand as they did before that.
        later(&p, &g, 20);
        p.tell({{3265, false}, {3266, true}}, kSteps);
        dies(&p, 3260);
        CHECK(has(g.home_now, 3263) && g.in_save() == Flags({3260, 3266}));
        // A script writes the old state anew, off and on: it is the same death.
        later(&p, &g, 20);
        for (const double after : {0.1, 1.5}) {
            p.tell({{3263, false}}, kKills);
            CHECK(g.in_save() == g.home_now);
            later(&p, &g, after);
            p.tell({{3263, true}}, kKills);
            CHECK(has(g.home_now, 3263) && g.in_save() == Flags({3260, 3266}));
            later(&p, &g, 20);
            CHECK(g.in_save() == Flags({3260, 3266}));
        }
    }
    {
        g_doing = "the things of the dead: dead at home before this visit";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3263, 3265}, {3263, 3265});
        g.lie = true;
        p.tell({{3263, false}}, kKills);
        p.tell({{3263, true}}, kKills);
        CHECK(g.home_now == Flags({3263, 3265}) && g.in_save() == g.home_now);
    }
}

// Every death that leaves something, and after it every script and every talk of the tables that asks for that person: as long as the
// things are not had, a save is the world as it was before.
namespace every {
enum class Table : uint8_t { Map, Enemy };
struct Kill {
    uint32_t flag, event, map;
    int32_t stands;
    uint32_t lot;
    Table table;
};
struct Deeds {
    uint32_t flag, event;
    uint16_t first, count;
};
struct Asker {
    uint32_t flag;
    uint16_t first, count;
};
struct Shows {
    uint32_t flag, shown;
    bool on;
};
struct Along {
    uint32_t flag, other;
};
struct Beside {
    uint32_t flag, shown, lot;
};
struct Fights {
    uint32_t flag, stands, step, gone;
};
struct Until {
    uint32_t flag, until, unless;
};
struct Mark {
    uint32_t flag, person;
};
#include "../../src/er/coop/leavings.inc"
#include "../../src/er/coop/homestory.inc"
}  // namespace every
void every_death() {
    int deaths = 0, after = 0, paid = 0;
    uint32_t last = 0;
    for (const every::Kill& k : every::kKills) {
        if (k.flag == last) continue;
        last = k.flag;
        const uint32_t person = homerules::person_of(k.flag);
        const auto of_them = [&](uint32_t f) { return f == k.flag || (person && homerules::person_of(f) == person); };
        const auto asks_for_them = [&](uint32_t first, uint32_t count) {
            return std::any_of(every::kStoryAsks + first, every::kStoryAsks + first + count, of_them);
        };
        const auto name = [&](uint32_t by) { g_doing = "the things of " + std::to_string(k.flag) + ", then " + std::to_string(by); };
        // Nothing of what is alike stands in the way: each of the others follows this one death alone.
        for (int which = -1; which < static_cast<int>(std::size(every::kDeeds) + std::size(every::kTalks)); ++which) {
            const every::Deeds* const d = which >= 0 && which < static_cast<int>(std::size(every::kDeeds)) ? &every::kDeeds[which] : nullptr;
            const every::Asker* const t = which >= 0 && !d ? &every::kTalks[which - std::size(every::kDeeds)] : nullptr;
            if (d && (!asks_for_them(d->first, d->count) || of_them(d->flag) || flagtable::of(d->flag).group == flagtable::kOwn)) continue;
            if (t && !asks_for_them(t->first, t->count)) continue;
            Party p(1);
            Guest& g = fresh(&p, k.map);
            // (9130, 1034509416: the ways that some of the deaths would shut are gone long ago)
            Flags world{9130, 1034509416, 7625};
            if (person) world.insert(person), world.insert(person + 5);
            worlds(&p, &g, world, world);
            g.lie = true;
            g.too = k.flag;
            CHECK(!g.rules.held(person));
            name(k.event);
            Changes dies{{k.flag, true}};
            if (person) dies.insert(dies.begin(), {person, false});
            if (person) p.tell(dies, {By::Event, k.event, k.map, 0});
            else Party::own_sets(&g, k.flag, true, {By::Event, k.event, k.map, 0}), g.rules.boundary();  // (a foe's, in our own game)
            later(&p, &g, 4);
            CHECK(g.in_save() == world);
            if (!homerules::leaves(k.flag).empty()) {  // (such an enemy lives at home until it has paid, in the game too)
                CHECK(k.flag == 12010421 && g.home_now == world);
                for (uint32_t f : homerules::leaves(k.flag)) g.home_now.insert(f);
                g.had.insert(k.flag);
                later(&p, &g, 1);
                CHECK(has(g.in_save(), k.flag));
                ++paid;
                break;
            }
            CHECK(has(g.home_now, k.flag));
            if (which < 0) {
                ++deaths;
                g.had.insert(k.flag);
                CHECK(g.in_save() == g.home_now);
                continue;
            }
            name(d ? d->event : t->flag);
            const int writes = g.writes;
            if (d) p.tell({{d->flag, !has(world, d->flag)}}, {By::Event, d->event, 0, 0});
            if (t) p.tell({{10009390, true}}, {By::Talk, t->flag, 0, 0});
            later(&p, &g, 4);
            after += g.writes != writes;
            CHECK(g.in_save() == world);
        }
    }
    std::printf("home: %d deaths that leave something, %d of what others do because of one; %d that pays first\n", deaths, after, paid);
    CHECK(deaths > 40 && after > 1000 && paid == 1);
}

void cases() {
    ledas_fight();
    held_back();
    things_of_the_dead();
    every_death();
    {
        g_doing = "a person's step in two messages, elsewhere at home";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3260, 3265}, {3260});  // not begun at home: between the two messages it looks alike
        p.tell({{3265, false}}, kSteps);
        p.clock += 0.1;
        p.tell({{3266, true}}, kSteps);
        CHECK(g.home_now == Flags({3260}) && g.writes == 0 && g.rules.counters().astray == 2);
        p.clock += 2.8;  // still remembered; and not of another script, nor of the same in another place
        g.seen = p.host = {3260};
        p.tell({{3267, true}}, kSteps);
        CHECK(g.writes == 0);
        g.seen = p.host = {3260};
        p.tell({{3267, true}}, {By::Event, 3279, 0, 1});
        CHECK(g.home_now == Flags({3260, 3267}));
        g.home_now = g.seen = p.host = {3260};
        p.clock += 3.1;
        p.tell({{3268, true}}, kSteps);
        CHECK(g.home_now == Flags({3260, 3268}));
        // Two scripts in one message are two runs: the one that does not stand alike does not hold the other one up.
        worlds(&p, &g, {3260, 3265, 3480}, {3260, 3265});
        p.clock += 11;
        g.rules.others(3266, true, false, kSteps);
        g.rules.others(3485, true, false, {By::Event, 3499, 0, 0});
        g.rules.boundary();
        CHECK(g.home_now == Flags({3260, 3265, 3266}));
    }
    {
        g_doing = "a person's step, alike";
        Party p(1);
        Guest& g = fresh(&p, 0);  // wherever we are
        worlds(&p, &g, {3260, 3265}, {3260, 3265});
        p.tell({{3265, false}, {3266, true}}, kSteps);
        CHECK(g.home_now == Flags({3260, 3266}));
        p.clock += 5;
        p.tell({{3266, false}}, kSteps);  // in two: alike before the first, and alike before the second
        p.tell({{3267, true}}, kSteps);
        CHECK(g.home_now == Flags({3260, 3267}));
        // The call to the person's script and the script's own number are no difference, and do not go home.
        g.seen.insert({3278, 3279});
        p.clock += 5;
        p.tell({{3267, false}, {3268, true}}, kSteps);
        CHECK(g.home_now == Flags({3260, 3268}));
        p.tell({{3278, false}, {3279, false}}, kSteps);
        CHECK(g.home_now == Flags({3260, 3268}));
        // Another person's step that the script asks for, a word somebody has said, a boss: one of them not the same at home.
        for (const uint32_t one : {4229u, 10009390u, 10000800u}) {
            for (const bool at_home : {false, true}) {
                Party q(1);
                Guest& h = fresh(&q);
                worlds(&q, &h, {3260, 3265}, {3260, 3265});
                put(at_home ? &h.home_now : &h.seen, one, true);
                const Flags before = h.home_now;
                q.tell({{3265, false}, {3266, true}}, kSteps);
                CHECK(h.home_now == before);
            }
        }
        // By a script that is not known to step them, by a door, by nobody: no.
        for (const Writer& w : {Writer{By::Event, 3459, 0, 0}, Writer{By::Object, 3279, 0, 0}, Writer{By::Other, 3279, 0, 0}, Writer{By::Talk, 3279, 0, 0}, Writer{}}) {
            Party q(1);
            Guest& h = fresh(&q);
            worlds(&q, &h, {3260, 3265}, {3260, 3265});
            q.tell({{3265, false}, {3266, true}}, w);
            Party::own_sets(&h, 3270, true, w);
            h.rules.boundary();
            CHECK(h.home_now == Flags({3260, 3265}) && h.rules.counters().unknown > 0);
        }
    }
    {
        g_doing = "the host was behind us, and has caught up";
        for (const bool split : {false, true}) {
            Party p(1);
            Guest& g = fresh(&p);
            worlds(&p, &g, {3260, 3265}, {3260, 3266});
            p.tell({{3265, false}, {3266, true}}, kSteps, nullptr, split);
            CHECK(g.writes == 0);
            p.clock += 60;
            p.tell({{3266, false}, {3267, true}}, kSteps, nullptr, split);
            CHECK(g.home_now == Flags({3260, 3267}));  // one step, not two
        }
        for (const bool with_a_step : {false, true}) {  // and what is said with it, though it was so when we came
            Party p(1);
            Guest& g = fresh(&p);
            worlds(&p, &g, {3265}, {3265, 10009388});
            g.seen.insert(10009388);
            p.tell(with_a_step ? Changes{{3262, true}, {10009388, false}} : Changes{{10009388, false}}, {By::Event, 90005703, 0, 0});
            CHECK(g.home_now == (with_a_step ? Flags({3265, 3262}) : Flags({3265, 10009388})));
        }
        g_doing = "a word of long ago, unsaid and said again";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {4927, 10009351}, {});
        for (const bool on : {false, true}) {
            p.tell({{4927, on}}, {By::Event, 2048462490, 0, 0});
            p.tell({{10009351, on}}, {By::Talk, 302001000, 0, 0});
            p.clock += 60;
        }
        CHECK(g.writes == 0 && g.rules.counters().old == 2);
    }
    {
        g_doing = "a number over five flags goes home whole";  // Gurranq's: the roots he has had, and those he has paid for
        constexpr uint32_t kGiven = 1051439230, kPaid = 1051439235;
        const Writer gurranq{By::Talk, 202006000, 0, 0};
        const auto number = [](const Flags& f, uint32_t first) {
            int n = 0;
            for (uint32_t i = 0; i < 5; ++i) n = n * 2 + (has(f, first + i) ? 1 : 0);
            return n;
        };
        const auto with = [&](int n) {
            Flags f;
            for (const uint32_t first : {kGiven, kPaid}) {
                for (uint32_t i = 0; i < 5; ++i) ::put(&f, first + i, (n >> (4 - i) & 1) != 0);
            }
            return f;
        };
        // The host's world had `there` when the guest came, whose own has `home`. The host gives until both are alike. Later the
        // two of them give by turns, one at a time or all at once. What the guest has paid for counts at home. Where nothing may go
        // home (right after a gift that found the two worlds unlike) nothing is taken from the guest, and home keeps its number.
        int paid = 0, kept = 0;
        for (const double pause : {0.5, 5.0, 100.0}) {
            for (int there = 0; there <= 8; ++there) {
                for (int home = there; home <= 8; ++home) {
                    for (const int at_once : {1, 9 - home}) {
                        Party p(1);
                        Guest& g = fresh(&p);
                        worlds(&p, &g, with(there), with(home));
                        p.clock += 100;
                        const auto gives = [&](bool host, int n) {
                            for (const uint32_t first : {kGiven, kPaid}) {
                                Changes c;
                                for (uint32_t i = 0; i < 5; ++i) {
                                    const bool on = (n >> (4 - i) & 1) != 0;
                                    if (has(g.seen, first + i) != on) c.push_back({first + i, on});
                                }
                                if (host) p.tell(c, gurranq);
                                else p.runs(1, c, gurranq);
                                p.clock += pause;
                            }
                        };
                        if (home > there) gives(true, home);
                        CHECK(number(g.home_now, kGiven) == home && number(g.home_now, kPaid) == home);
                        bool host = false;
                        for (int n = home + at_once; n <= 9; n += at_once, host = !host) {
                            const bool pays = !host && g.rules.may_give(gurranq.id);
                            const int before = number(g.home_now, kGiven);
                            gives(host, n);
                            g.rules.look_again();
                            const int now = number(g.home_now, kGiven);
                            CHECK(now == number(g.home_now, kPaid) && (now == n || (now == before && !pays)));
                            CHECK(now == n || pause < 5);
                            ++(now == n ? paid : kept);
                        }
                    }
                }
            }
        }
        CHECK(paid > 400 && kept > 20);  // both have come
    }
    {
        g_doing = "in our own game the same";
        for (const bool alike : {true, false}) {
            Party p(1);
            Guest& g = fresh(&p, 0);
            worlds(&p, &g, {3260, 3265}, alike ? Flags{3260, 3265} : Flags{3260, 3267});
            Party::own_sets(&g, 3265, false, kSteps);
            Party::own_sets(&g, 3266, true, kSteps);
            CHECK(g.writes == 0);  // decided whole, when the run is over
            g.rules.boundary();
            CHECK(g.home_now == (alike ? Flags{3260, 3266} : Flags{3260, 3267}));
        }
        g_doing = "two runs in one frame are two";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3260, 3265, 3440, 3445}, {3260, 3265, 3440, 3446});
        for (const One& c : Changes{{3265, false}, {3266, true}}) Party::own_sets(&g, c.flag, c.on, kSteps);
        for (const One& c : Changes{{3445, false}, {3447, true}}) Party::own_sets(&g, c.flag, c.on, {By::Event, 3459, 0, 0});
        for (const One& c : Changes{{3266, false}, {3267, true}}) Party::own_sets(&g, c.flag, c.on, kSteps);
        g.rules.boundary();
        CHECK(g.home_now == Flags({3260, 3267, 3440, 3446}));
    }
    {
        g_doing = "a death, elsewhere at home";
        for (const bool dead_first : {false, true}) {
            Party p(1);
            Guest& g = fresh(&p);
            worlds(&p, &g, {3261, 3264, 3269}, {3260, 3264, 3266, 3560});
            Changes c{{3261, false}, {3264, false}, {3263, true}};
            if (dead_first) std::reverse(c.begin(), c.end());
            p.tell(c, kKills);
            CHECK(g.writes == 0);
            later(&p, &g, 2.9);
            CHECK(g.writes == 0);  // the moment in which it may be taken back
            later(&p, &g, 0.2);
            CHECK(g.home_now == Flags({3263, 3269, 3560}));  // with the last step, and nobody else's flag
            p.clock += 60;
            p.tell({{3269, false}, {3270, true}}, kSteps);  // the script notices it later
            later(&p, &g, 1);
            CHECK(g.home_now == Flags({3263, 3270, 3560}));
            g.rules.end();
            CHECK(g.lots == std::vector<uint32_t>({110500}));
        }
        g_doing = "a death, with a step at home that is further";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3260, 3265}, {3260, 3268});
        p.tell({{3260, false}, {3263, true}}, kKills);
        g.rules.end();  // the visit ends in the same moment
        CHECK(g.home_now == Flags({3263, 3268}) && g.lots == std::vector<uint32_t>({110500}));
        g_doing = "who is dead at home already";
        Party q(1);
        Guest& h = fresh(&q);
        worlds(&q, &h, {3260, 3265}, {3263, 3266});
        q.tell({{3260, false}, {3263, true}}, kKills);
        q.tell({{3265, false}, {3270, true}}, kSteps);
        h.rules.end();
        CHECK(h.home_now == Flags({3263, 3266}));
        g_doing = "who was dead when we came";
        Party r(1);
        Guest& v = fresh(&r);
        worlds(&r, &v, {3263}, {3260});
        for (const bool on : {false, true}) r.tell({{3263, on}}, kKills), later(&r, &v, 60);
        v.rules.end();
        CHECK(v.home_now == Flags({3260}) && v.lots.empty());
        g_doing = "a death that is none";
        Party s(1);
        Guest& w = fresh(&s);
        worlds(&s, &w, {3260}, {3264});
        for (const bool on : {true, false}) s.tell({{3263, on}}, kKills), s.clock += 1;
        w.rules.end();
        CHECK(w.home_now == Flags({3264}) && w.lots.empty());
    }
    {
        g_doing = "a death in the visit, played again at a load";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3260, 3265}, {3260, 3266});
        p.tell({{3260, false}, {3263, true}}, kKills);
        later(&p, &g, 5);
        CHECK(g.home_now == Flags({3263, 3266}));
        p.clock += 60;
        for (const bool on : {false, true}) p.tell({{3263, on}}, kKills);
        later(&p, &g, 5);
        p.tell({{3265, false}, {3270, true}}, kSteps);
        g.rules.end();
        CHECK(g.home_now == Flags({3263, 3270}) && g.lots == std::vector<uint32_t>({110500}));  // it is a death of the visit still
    }
    {
        g_doing = "who dies by the last step alone";  // D: 3469. His armour's grave is one more thing
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3460, 3465}, {3460, 3467});
        p.tell({{3465, false}, {3469, true}}, {By::Event, 3479, 0, 0});
        later(&p, &g, 4);
        CHECK(g.home_now == Flags({3460, 3469}));
        g.rules.end();
        CHECK(g.lots == std::vector<uint32_t>({111000, 101070}));
        for (const bool lived : {false, true}) {  // first killed, and that taken back: this death counts all the same
            Party o(1);
            Guest& f = fresh(&o);
            worlds(&o, &f, {3460, 3465}, {3460, 3467});
            if (lived) {
                o.tell({{3463, true}}, kKills);
                o.clock += 1;
                o.tell({{3463, false}}, kKills);
            }
            o.tell({{3465, false}, {3469, true}}, {By::Event, 3479, 0, 0});
            later(&o, &f, 4);
            CHECK(f.home_now == Flags({3460, 3469}));
        }
        g_doing = "and what shows it, or hides it";
        Party q(1);
        Guest& h = fresh(&q);
        worlds(&q, &h, {4180, 4185, 1050389238}, {4180, 15009208, 15009209});
        q.tell({{4185, false}, {4192, true}}, {By::Event, 4199, 0, 0});
        h.rules.end();
        CHECK(h.home_now == Flags({4180, 4192, 1050389238}));
        CHECK(h.lots == std::vector<uint32_t>({113200, 113210, 103210}));
    }
    {
        g_doing = "a boss falls, and a story lets a person die with it";  // 3459: Diallos after Rykard
        const uint32_t kRykard = 16000800, kFallen = 9122;
        for (const bool met : {false, true}) {
            for (const bool death_first : {false, true}) {
                Party p(1);
                Guest& g = fresh(&p);
                worlds(&p, &g, {3440, 3447}, {3440, met ? 3447u : 3445u});
                p.tell({{kRykard, true}, {kFallen, true}}, {By::Event, 16002800, 0, 0});
                Changes end{{3447, false}, {3457, true}, {3440, false}, {3443, true}};
                if (death_first) std::reverse(end.begin(), end.end());
                p.tell(end, {By::Event, 3459, 0, 0});
                CHECK(g.home_now == (met ? Flags({kRykard, kFallen, 3443, 3457}) : Flags({kRykard, kFallen, 3440, 3445})));
                g.rules.end();  // a death goes home anyway, and the step with it
                CHECK(g.home_now == Flags({kRykard, kFallen, 3443, 3457}));
            }
        }
    }
    {
        g_doing = "a deed that names nobody, and who waits for it";  // Trina's charm breaks: all who followed Miquella
        const Flags waiting{4360, 4380, 4400, 4420, 4440, 4460, 4560};
        for (const uint32_t other : {0u, 4360u, 4460u, 4560u, 4340u}) {
            Party p(1);
            Guest& g = fresh(&p);
            worlds(&p, &g, waiting, waiting);
            if (other) g.home_now.insert(other + 6);
            p.tell({{4927, true}}, {By::Event, 2048462490, 0, 0});
            CHECK(has(g.home_now, 4927) == (other == 0 || other == 4340));  // (4340: nobody who waits)
        }
        g_doing = "the same beside a person's own step: the person decides";
        for (const bool with_a_step : {false, true}) {  // 3360 stands alike; 3600, who waits for the other flag, does not
            constexpr uint32_t kNamed = 1051369360;
            Party o(1);
            Guest& f = fresh(&o);
            worlds(&o, &f, {3360, 3611}, {3360});
            o.tell(with_a_step ? Changes{{3366, true}, {kNamed, true}} : Changes{{kNamed, true}}, {By::Event, 3379, 0, 0});
            CHECK(f.home_now == (with_a_step ? Flags({3360, 3366, kNamed}) : Flags({3360})));
        }
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3260}, {3260, 3480, 3485});  // 11000500 is waited for by 3480
        p.tell({{11000500, true}}, {By::Event, 11002500, kLeyndell, 0});
        CHECK(!has(g.home_now, 11000500));
        g.home_now = {3260, 3485};
        g.seen.insert(3485);
        p.clock += 11;
        p.tell({{11000501, true}}, {By::Event, 11002500, kLeyndell, 0});
        CHECK(g.home_now == Flags({3260, 3485}));  // not known to set that one
    }
    {
        g_doing = "a talk";
        const Writer talk{By::Talk, 302001000, 0, 0};
        for (const uint32_t other : {0u, 3269u, 10009517u, 3266u, 10009351u}) {
            Party p(1);
            Guest& g = fresh(&p, 0);
            worlds(&p, &g, {3260}, {3260});
            if (other) g.home_now.insert(other);
            Flags after = g.home_now;
            p.tell({{10009352, true}, {10009353, true}}, talk);
            if (!other || other == 3266) after.insert({10009352, 10009353});  // (3266 is nothing that it asks for)
            CHECK(g.home_now == after);
        }
        Party p(1);
        Guest& g = fresh(&p);
        p.tell({{10009352, true}}, {By::Talk, 999999999, 0, 0});
        CHECK(g.writes == 0 && g.rules.counters().unknown == 1);
        // What the player is goes with the player, whatever is said; what stays in a world stays.
        Party::own_sets(&g, kEyes, true, {By::Talk, 999999998, 0, 0});
        Party::own_sets(&g, 9411, true, talk);
        Party::own_sets(&g, 108, true, talk);
        g.rules.boundary();
        CHECK(g.home_now == Flags({kEyes}));
    }
    {
        g_doing = "Radahn's festival begins";
        for (const uint32_t other : {0u, 9130u, 1044369223u}) {
            Party p(1);
            Guest& g = fresh(&p);
            worlds(&p, &g, {}, other ? Flags{other} : Flags{});
            p.tell({{9410, true}, {9411, true}}, {By::Event, 3040, 0, 0});
            CHECK(has(g.home_now, 9410) == !other && has(g.home_now, 9411) == !other);
        }
    }
    {
        g_doing = "what another did counts with us beside it for ten seconds";
        for (const double after : {0.0, 9.0, 11.0}) {
            Party p(1);
            Guest& g = fresh(&p);
            p.tell({{10000280, true}}, kFoes);
            CHECK(g.home_now.empty());
            p.clock += after;
            Party::own_sets(&g, 10000280, true, kFoes);
            CHECK(has(g.home_now, 10000280) == (after < 10));
        }
        Party p(1);  // it went on, and ours takes it off without a change: nobody's deed
        Guest& g = fresh(&p);
        g.home_now = {10000280};
        p.tell({{10000280, true}}, kFoes);
        g.seen.erase(10000280);
        Party::own_sets(&g, 10000280, false, kFoes);
        CHECK(has(g.home_now, 10000280));
    }
    {
        g_doing = "what only follows from an old victory of the host's";
        const uint32_t kRennala = 14000800, kAfter = 14009202;
        for (const bool at_home_too : {false, true}) {
            Party p(1);
            Guest& g = fresh(&p, kAcademy);
            worlds(&p, &g, {kRennala}, at_home_too ? Flags{kRennala} : Flags{});
            Party::own_sets(&g, kAfter, true, {By::Event, 4601, 0, 0});
            g.rules.boundary();
            CHECK(has(g.home_now, kAfter) == at_home_too);
        }
        const uint32_t kSlain = 1034420800, kGone = 1034500800;  // the flag of the dragon's other place: never
        Party p(1);
        Guest& g = fresh(&p);
        p.tell({{kSlain, true}, {kGone, true}}, {By::Event, 1034502802, 0, 0});
        CHECK(g.home_now == Flags({kSlain}));
        // A victory goes home whatever else differs: the host has beaten Margit long ago.
        Party q(1);
        Guest& h = fresh(&q, kLeyndell);
        worlds(&q, &h, {10000850, 9100}, {11000850, 1045520500});
        for (uint32_t f : {11000800u, 9104u}) Party::own_sets(&h, f, true, {By::Event, 11002800, kLeyndell, 0});
        CHECK(h.home_now == Flags({11000800, 9104, 11000850, 1045520500}));
    }
    {
        g_doing = "a step in one message, of which the first half is not taken here";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3260, 3265}, {3260, 3265});
        g.rules.others(3265, false, true, kSteps);  // the guard refuses it: this world still has it on
        g.rules.others(3266, true, false, kSteps);
        g.rules.boundary();
        CHECK(g.home_now == Flags({3260, 3266}));  // both halves or none
    }
    {
        g_doing = "a new visit remembers nothing of the last";
        Party p(1);
        Guest& g = fresh(&p);
        p.tell({{10000280, true}}, kFoes);
        p.tell({{3263, true}}, kKills);
        p.tell({{16000800, true}}, {By::Event, 16002800, 0, 0});
        g.rules.end();
        g.home_now.clear();
        g.lots.clear();
        g.writes = 0;
        g.rules.begin();
        Party::own_sets(&g, 10000280, true, kFoes);
        later(&p, &g, 5);
        g.rules.end();
        CHECK(g.writes == 0 && g.lots.empty());
    }
    {
        g_doing = "nothing can be read";
        Party p(1);
        Guest& g = fresh(&p);
        g.blind = true;
        Party::own_sets(&g, 10000280, true, kFoes);
        p.tell({{10000850, true}, {3263, true}, {3266, true}, {10009351, true}, {110, true}}, kSteps);
        later(&p, &g, 5);
        g.rules.end();
        CHECK(g.writes == 0 && g.home_now.empty() && g.lots.empty() && g.graces.empty());
    }
    {
        g_doing = "before and after the visit";
        Party p(1);
        Guest& g = p.guest[0];
        g.stands = kStormveil;
        for (int turn = 0; turn < 2; ++turn) {
            g.rules.ours({10000280, true, false, kFoes});
            for (uint32_t f : {10000850u, 3266u, 3263u, 110u}) g.rules.others(f, true, false, kSteps);
            g.rules.boundary();
            later(&p, &g, 5);
            CHECK(g.writes == 0 && g.lots.empty());
            g.rules.begin();
            g.rules.end();
        }
    }
}

// The host's old state, played again at the load of a map: a dead person, a beaten boss, an opened door, an enemy that is
// gone. By our own game or by another player's, taken off first and put on again. Then the same, done during the visit.
void old_state() {
    constexpr uint32_t kDead = 3263, kEnd = 3270, kAlive = 3260, kStep = 3265, kBoss = 10000850, kMark = 9100, kDoor = 10008250, kFoe = 10000280;
    const auto all = {std::pair{kDead, 90005702u}, {kEnd, 3279u}, {kBoss, 10002800u}, {kMark, 10002800u}, {kDoor, 0u}, {kFoe, 90005300u}};
    for (const bool ours : {true, false}) {
        const auto set = [&](Party* p, Guest* g, uint32_t flag, uint32_t event, bool on) {
            const Writer w = event ? Writer{By::Event, event, kStormveil, 0} : kHand;
            if (ours) Party::own_sets(g, flag, on, w);
            else p->tell({{flag, on}}, w);
        };
        for (const double between : {0.0, 0.1, 2.9}) {
            for (const bool dead_at_home : {false, true}) {
                g_doing = std::string("the old state again, ") + (ours ? "in our game" : "in another's") + ", " + std::to_string(between) + " s";
                Party p(1);
                Guest& g = fresh(&p);
                const Flags before = dead_at_home ? Flags{kDead, kEnd} : Flags{kAlive, kStep};
                worlds(&p, &g, {kDead, kEnd, kBoss, kMark, kDoor, kFoe}, before);
                for (int turn = 0; turn < 3; ++turn) {
                    for (const auto& [flag, event] : all) {
                        set(&p, &g, flag, event, false);
                        if (between > 0) g.rules.boundary();
                        p.clock += between;
                        set(&p, &g, flag, event, true);
                        g.rules.boundary();
                        CHECK(g.home_now == before);
                    }
                    later(&p, &g, 11);
                }
                CHECK(g.home_now == before && (dead_at_home || g.writes == 0));
                g_doing += ", a boss after a while";
                const int writes = g.writes;
                for (uint32_t f : {kBoss, kMark}) {
                    set(&p, &g, f, 10002800, false);
                    p.clock += 60;
                    set(&p, &g, f, 10002800, true);
                }
                CHECK(g.home_now == before && g.writes == writes && g.rules.counters().old == 8);
                g_doing += ", a door too";
                set(&p, &g, kDoor, 0, false);
                p.clock += 60;
                set(&p, &g, kDoor, 0, true);
                CHECK(g.home_now == before && g.writes == writes && g.rules.counters().old == (ours ? 9 : 8));
                g.rules.end();
                CHECK(g.home_now == before && g.lots.empty());
            }
        }
        g_doing = std::string("the same done in the visit, ") + (ours ? "by us" : "by another");
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {kAlive, kStep}, {kAlive, kStep});
        set(&p, &g, kAlive, 90005702, false);
        set(&p, &g, kDead, 90005702, true);
        set(&p, &g, kStep, 3279, false);
        set(&p, &g, kEnd, 3279, true);
        for (uint32_t f : {kBoss, kMark}) set(&p, &g, f, 10002800, true);
        set(&p, &g, kDoor, 0, true);
        set(&p, &g, kFoe, 90005300, true);
        g.rules.boundary();
        const Flags seen{kDead, kEnd, kBoss, kMark}, done{kDead, kEnd, kBoss, kMark, kDoor, kFoe};
        CHECK(g.home_now == (ours ? done : seen) && g.rules.counters().again == 0);
        // And the load after it: what is at home stays there.
        for (const double between : {0.0, 0.1, 2.9}) {
            later(&p, &g, 11);
            for (const auto& [flag, event] : all) {
                set(&p, &g, flag, event, false);
                p.clock += between;
                set(&p, &g, flag, event, true);
            }
            g.rules.boundary();
            CHECK(g.home_now == (ours ? done : seen));
        }
    }
    g_doing = "a lever, and back, and again";
    Party p(1);
    Guest& g = fresh(&p);
    const auto pull = [&](bool on, double after) {
        Party::own_sets(&g, kDoor, on, kHand);
        p.clock += after;
        return has(g.home_now, kDoor);
    };
    CHECK(pull(true, 5) && !pull(false, 5) && pull(true, 1) && !pull(false, 1) && pull(true, 1) && !pull(false, 5) && pull(true, 5));
    g.first = {kDoor};  // it stood so when we came, there and at home
    CHECK(!pull(false, 5) && pull(true, 5));
    g_doing = "a lever that stood otherwise at home when we came";
    for (const bool there : {false, true}) {
        Party r(1);
        Guest& v = fresh(&r);
        put(&v.first, kDoor, there);
        put(&v.seen, kDoor, there);
        put(&v.home_now, kDoor, !there);
        for (const double after : {0.0, 60.0, 0.0, 5.0}) {
            for (const bool on : {!there, there}) {
                Party::own_sets(&v, kDoor, on, kHand);
                CHECK(has(v.home_now, kDoor) != there && v.writes == 0);
                r.clock += after;
            }
        }
        r.clock += 60;  // at home it stands as in the host's world by now, and from here on it goes along
        put(&v.home_now, kDoor, there);
        for (const bool on : {!there, there, !there}) {
            Party::own_sets(&v, kDoor, on, kHand);
            r.clock += 5;
            CHECK(has(v.home_now, kDoor) == on);
        }
        // It stood so at home too: nothing to say when it stands so again.
        Party s(1);
        Guest& w = fresh(&s);
        for (Flags* f : {&w.first, &w.seen, &w.home_now}) put(f, kDoor, there);
        s.tell({{kDoor, !there}}, kHand);
        s.clock += 60;
        Party::own_sets(&w, kDoor, there, kHand);
        CHECK(has(w.home_now, kDoor) == there && w.writes == 0 && w.rules.counters().old == 0);
        // What is taken back at once leaves no trace: afterwards it stands as we found it, again.
        Party q(1);
        Guest& h = fresh(&q);
        for (Flags* f : {&h.first, &h.seen, &h.home_now}) put(f, kDoor, there);
        for (const bool on : {!there, there}) Party::own_sets(&h, kDoor, on, kHand);
        CHECK(has(h.home_now, kDoor) == there);
        put(&h.home_now, kDoor, !there);
        q.clock += 60;
        for (const bool on : {!there, there}) Party::own_sets(&h, kDoor, on, kHand), q.clock += 60;
        CHECK(has(h.home_now, kDoor) != there);
    }
    g_doing = "a new visit remembers no change of the last";
    g.first.clear();
    g.home_now.clear();
    CHECK(!pull(false, 0));
    g.rules.begin();
    CHECK(pull(true, 60));
    g.first = {kDoor};
    g.home_now.clear();
    g.rules.begin();
    CHECK(!pull(false, 60) && !pull(true, 60));
    g.first.clear();
    g.home_now = {kDoor};
    g_doing = "a change taken back, where our own world could not be read at the first half";
    p.clock += 60;
    g.hidden = kDoor;
    CHECK(pull(false, 0));  // (it stays on at home)
    g.hidden = 0;
    CHECK(pull(true, 60));
    g_doing = "somebody else plays with what we have paid for";  // it was so before, and not at home
    constexpr uint32_t kHall = 370, kTurns = 34112150;
    g.seen.insert(kHall);
    p.tell({{kHall, false}}, {By::Event, kTurns, 0, 0});
    Party::own_sets(&g, kHall, true, {By::Event, kTurns, 0, 0});
    for (const bool on : {false, true}) p.tell({{kHall, on}}, {By::Event, kTurns, 0, 0});
    CHECK(has(g.home_now, kHall));
    g_doing = "what somebody else's load puts on again is no deed to share";
    Party q(1);
    Guest& h = fresh(&q);
    q.tell({{kFoe, true}}, kFoes);
    q.clock += 5;
    q.tell({{kFoe, false}}, kFoes);
    q.clock += 0.2;
    q.tell({{kFoe, true}}, kFoes);
    Party::own_sets(&h, kFoe, true, kFoes);
    CHECK(h.home_now.empty());
    g_doing = "what it leaves is still to come";
    const Writer there{By::Event, 90005300, kLeyndell, 0};
    Party::own_sets(&h, 11000389, true, there);
    CHECK(h.rules.counters().stays == 0);
    h.stands = kLeyndell;
    Party::own_sets(&h, 11000389, false, there);
    q.clock += 11;
    for (const bool on : {true, false}) Party::own_sets(&h, 11000389, on, there), q.clock += 11;
    h.home_now = {11007998};  // paid when it is on no more
    h.rules.look_again();
    CHECK(h.home_now == Flags({11007998}));
    h.home_now.clear();
    Party::own_sets(&h, 11000389, true, there);
    q.clock += 11;
    for (const bool on : {false, true}) Party::own_sets(&h, 11000389, on, there);
    h.home_now.insert(11007998);
    h.rules.look_again();
    CHECK(h.home_now == Flags({11000389, 11007998}));
}

// What a player pays into the host's world, every place there is.
void payments() {
    CHECK(std::is_sorted(std::begin(kBought), std::end(kBought), [](const Bought& a, const Bought& b) { return a.flag < b.flag; }));
    CHECK(std::size(kBought) == 141 && std::size(kStoryPays) == 1);
    for (const Bought& b : kBought) {
        g_doing = "paid for " + std::to_string(b.flag);
        const auto group = flagtable::of(b.flag).group;
        CHECK(group == flagtable::kWorldDeed || group == flagtable::kOwn);  // what write_home takes
        CHECK(homerules::bought(b.flag, b.event) && !homerules::bought(b.flag, b.event + 1) && !homerules::bought(b.flag + 1000, b.event));
        size_t n = 0;
        const uint32_t* asks = homerules::asks(b.flag, b.event, &n);
        if (!asks) asks = homerules::story_asks(b.flag, b.event, &n);
        const Writer payer{By::Event, b.event, map4(12, 3, 0, 0), 0};
        for (const bool on : {true, false}) {
            for (const bool there_already : {false, true}) {  // another player pays for the same in the same second
                Party p(1);
                Guest& g = fresh(&p, 0);  // nobody knows where the player stands
                for (size_t i = 0; i < n; ++i) {  // and nothing is the same at home
                    if (asks[i] != b.flag) g.seen.insert(asks[i]);
                }
                put(&g.home_now, b.flag, !on);
                put(&g.seen, b.flag, on == there_already);
                Party::own_sets(&g, b.flag, on, payer);
                CHECK(has(g.home_now, b.flag) == on && g.writes == 1 && g.rules.counters().bought == 1);
            }
        }
        // Not when another player has paid, nor when something else sets it.
        Party p(1);
        Guest& g = fresh(&p, 0);
        g.home_now = {3745, 3565, 4705};  // (the pact has people who wait for it: they stand elsewhere)
        const Flags before = g.home_now;
        p.tell({{b.flag, true}}, payer);
        for (const By by : {By::Talk, By::Object, By::Other}) Party::own_sets(&g, b.flag, true, {by, b.event, 0, 0});
        g.rules.boundary();
        CHECK(g.home_now == before);
        // The session is over while the script runs: the player has paid all the same.
        g.rules.end();
        g.writes = 0;
        g.rules.ours({b.flag, true, true, {By::Event, b.event, 0, 0}});
        CHECK(has(g.home_now, b.flag) && g.writes == 1);
    }
    // Nothing of the host's world can be read: nobody stands alike, for all we know.
    for (const bool blind : {false, true}) {
        g_doing = "a step, unseen";
        Party p(1);
        Guest& g = fresh(&p);
        worlds(&p, &g, {3260}, {3260});
        g.blind = blind;
        p.tell({{3260, false}, {3265, true}}, kSteps);
        CHECK(has(g.home_now, 3265) != blind && has(g.home_now, 3260) == blind);
    }
    // Ranni takes the ring only where she stands alike, and who else waits for it does not matter.
    constexpr uint32_t kPact = 1035422150, kRanni = 3740;
    g_doing = "the pact";
    Party p(1);
    Guest& g = fresh(&p);
    CHECK(g.rules.may_pay(kPact) && g.rules.may_pay(90005620) && g.rules.may_pay(0));
    for (uint32_t i = 0; i < 20; ++i) {
        g.seen = p.host = {kRanni + i};
        CHECK(g.rules.may_pay(kPact) == (i >= 18) && g.rules.may_pay(90005620));  // (18, 19: no steps)
        g.home_now = g.seen;
        CHECK(g.rules.may_pay(kPact));
        g.home_now.clear();
    }
    g.blind = true;
    CHECK(!g.rules.may_pay(kPact) && g.rules.may_pay(90005620));
    g.blind = false;
    CHECK(g.rules.may_pay(kPact));
    g.rules.end();
    CHECK(!g.rules.may_pay(kPact) && g.rules.may_pay(90005620));
}

// What a talk asks for its story: Gurranq and the Deathroot.
void a_talk_is_paid() {
    constexpr uint32_t kTalk = 202006000, kGurranq = 3640;
    size_t n = 0;
    const uint32_t* const asks = homerules::talk_asks(kTalk, &n);
    CHECK(asks && n > 4);
    g_doing = "a talk's payment";
    Party p(1);
    Guest& g = fresh(&p);
    CHECK(g.rules.may_give(kTalk) && !g.rules.may_give(999000));
    const auto apart = [&](uint32_t flag) {
        worlds(&p, &g, {flag}, {});
        const bool one = g.rules.may_give(kTalk);
        worlds(&p, &g, {}, {flag});
        const bool other = g.rules.may_give(kTalk);
        worlds(&p, &g, {flag}, {flag});
        CHECK(one == other && g.rules.may_give(kTalk));
        return !one;
    };
    for (size_t i = 0; i < n; ++i) CHECK(apart(asks[i]));
    for (uint32_t step = kGurranq; step < kGurranq + 18; ++step) CHECK(apart(step));  // also those that this talk does not ask for
    CHECK(!apart(3260));                                                               // somebody else's
    g.blind = true;
    CHECK(!g.rules.may_give(kTalk));
    g.blind = false;
    // Paid: the next steps go home, though somebody has moved on in the host's world alone meanwhile. For a minute.
    for (const bool paid : {true, false}) {
        for (const double after : {1.0, 59.0, 61.0}) {
            worlds(&p, &g, {kGurranq, kGurranq + 5}, {kGurranq, kGurranq + 5});
            if (paid) CHECK(g.rules.may_give(kTalk)); else CHECK(!g.rules.may_give(999000));
            p.tell({{kGurranq + 9, true}}, {By::Other, 0, 0, 0});
            CHECK(!has(g.home_now, kGurranq + 9));
            later(&p, &g, after);
            Party::own_sets(&g, kGurranq + 6, true, {By::Talk, kTalk, 0, 0});
            g.rules.boundary();
            CHECK(has(g.home_now, kGurranq + 6) == (paid && after < 60));
            later(&p, &g, 5);
        }
    }
    g.rules.end();
    CHECK(!g.rules.may_give(kTalk));
}

// The host meets Ensha alone, and the friends hear how it ended. Common 3056 sends Ensha to a player once, by the player's own
// marks: kEnshaComes goes on, and kSent, which says that it has been.
void ensha() {
    using signway::kEnshaComes;
    using signway::kEnshaFell;
    constexpr uint32_t kSent = 1035429213, kBurns = 110;
    const Writer fight{By::Event, 11100680, map4(11, 10, 0, 0), 0}, sent{By::Event, 3056, 0, 0};
    const auto dark = [](const Flags& home) { return signway::leads_to_ensha(has(home, kEnshaComes), has(home, kEnshaFell), false); };
    // The two changes come in one message, or in two, or the second one much later.
    const auto after = [&](const Flags& at_home, int how) {
        Party p(1);
        Guest& g = fresh(&p, map4(11, 0, 0, 0));
        worlds(&p, &g, {kEnshaComes, kSent}, at_home);
        if (how < 2) {
            p.tell({{kEnshaFell, true}, {kEnshaComes, false}}, fight, nullptr, how == 1);
        } else {
            p.tell({{kEnshaFell, true}}, fight), later(&p, &g, 20);
            p.tell({{kEnshaComes, false}}, fight);
        }
        later(&p, &g, 5);
        g.rules.end();
        CHECK(!has(p.host, kEnshaComes) && has(p.host, kEnshaFell));
        return g.home_now;
    };
    for (const int how : {0, 1, 2}) {
        g_doing = "Ensha was sent to both";
        CHECK((after({kEnshaComes, kSent}, how) == Flags{kEnshaFell, kSent}));
        // The friend's own marks send Ensha after that visit, and that meeting is still to come.
        g_doing = "Ensha was not sent to the friend yet";
        Flags home = after({}, how);
        CHECK(home.empty());
        for (const uint32_t f : {kEnshaComes, kSent}) home.insert(f);
        CHECK(dark(home));
        g_doing = "the friend has beaten Ensha, or burned the tree before";
        CHECK((after({kEnshaFell, kSent}, how) == Flags{kEnshaFell, kSent}) && (after({kBurns, kSent}, how) == Flags{kBurns, kSent}));
    }
    g_doing = "Ensha is sent to both in the visit";
    Party p(1);
    Guest& g = fresh(&p, map4(11, 0, 0, 0));
    worlds(&p, &g, {}, {});
    p.tell({{kEnshaComes, true}, {kSent, true}}, sent);
    later(&p, &g, 5);
    CHECK((g.home_now == Flags{kEnshaComes, kSent}) && dark(g.home_now));
    p.tell({{kEnshaFell, true}, {kEnshaComes, false}}, fight);
    later(&p, &g, 5);
    CHECK((g.home_now == Flags{kEnshaFell, kSent}));
    g.rules.end();
}

// The victories: always, and what goes along with them.
void victories() {
    struct Home {
        Flags flags;  // new ones
        std::vector<uint32_t> lots, graces;
        bool operator==(const Flags& f) const { return flags == f; }
    };
    const auto after = [](const Flags& at_home, const Flags& there, const std::vector<Changes>& messages, const Flags& later_there = {}) {
        Party p(1);
        Guest& g = fresh(&p, 0);
        worlds(&p, &g, there, at_home);
        for (const Changes& m : messages) p.tell(m, {By::Event, 1, 0, 0}), later(&p, &g, 1);
        g.seen.insert(later_there.begin(), later_there.end());
        g.rules.end();
        for (uint32_t f : at_home) CHECK(has(g.home_now, f)), g.home_now.erase(f);
        return Home{g.home_now, g.lots, g.graces};
    };
    const Changes maliketh{{9116, true}, {13000800, true}}, burning{{110, true}};
    const Flags melina{4680, 4681, 105};
    const auto with = [](Flags a, const Flags& b) { return a.insert(b.begin(), b.end()), a; };
    g_doing = "the burning";
    for (const Flags& kindling : {Flags{111}, Flags{112}}) {
        const Home h = after({}, {}, {burning}, with(kindling, {302, 300, 301, 118}));  // (300, 301, 118 a world makes by itself)
        CHECK(h == with(with(melina, kindling), {110, 302}));
        CHECK(h.lots == kMelinasLots && h.graces == std::vector<uint32_t>({71190}));
    }
    CHECK(after(melina, {}, {burning}) == Flags({110}));
    CHECK(after({110}, {}, {burning}, {111, 302}) == Flags{} && after({110}, {}, {burning}).lots.empty());  // burnt at home long ago
    CHECK(after({}, {110}, {burning}) == Flags{} && after({}, {110}, {burning}).lots.empty());              // and there
    g_doing = "the Frenzied Flame stays with the host";
    CHECK(after({}, {}, {{{108, true}, {109, true}, {116, true}}}, {111}) == Flags{} && after({}, {}, {{{108, true}}}).lots.empty());
    g_doing = "Maliketh";
    CHECK(after({}, {110, 111, 302, 300, 118}, {maliketh}) == with(melina, {9116, 13000800, 110, 111}));
    CHECK(after({}, {110, 112}, {maliketh}).lots == kMelinasLots);  // once, not for each of his flags
    CHECK(after({110, 111}, {110, 112}, {maliketh}) == with(melina, {9116, 13000800, 112}));
    g_doing = "Morgott, and the way up";
    const Changes morgott{{9104, true}, {11000800, true}};
    CHECK(after({}, {}, {morgott}) == Flags({9104, 11000800}));  // in either order
    CHECK(after({}, {}, {{{11000800, true}, {9104, true}}}, {11000500, 11000501}) == Flags({9104, 11000800, 11000500, 11000501}));
    CHECK(after({}, {}, {{{11000800, true}, {9104, true}, {10000850, true}, {9100, true}}}) == Flags({9104, 11000800, 10000850, 9100}));
    CHECK(after({}, {11000800, 9104}, {{{10000850, true}, {9100, true}}}) == Flags{});  // only because of the host's old victory
    g_doing = "Radahn, without the festival";
    CHECK(after({}, {9410, 9411}, {{{1252380800, true}, {9130, true}, {9412, true}}}, {310, 9413}) == Flags({1252380800, 9130, 9412, 9410, 9411}));
    g_doing = "the second flag of a victory, seconds later";  // alone it would shut the Elden Beast away for good
    const Changes radagon{{19000800, true}, {19001100, true}, {9123, true}};
    CHECK(after({}, {}, {{{19000804, true}}}) == Flags({19000804}));
    CHECK(after({}, {19000800, 19001100, 9123}, {{{19000804, true}}}) == Flags{});
    CHECK(after({}, {}, {radagon, {{19000804, true}}}) == Flags({19000800, 19001100, 9123, 19000804}));
    CHECK(after({9123, 19000800, 19001100}, {}, {radagon, {{19000804, true}}}) == Flags({19000804}));
    g_doing = "Rellana, and who went round her";
    CHECK(after({}, {4925}, {{{2048440800, true}, {9190, true}}}) == Flags({2048440800, 9190, 4925}));
    CHECK(after({}, {}, {{{2048440800, true}, {9190, true}}}, {4925}) == Flags({2048440800, 9190, 4925}));  // set a while after
    CHECK(after({}, {}, {{{4925, true}}}) == Flags({4925}));
    g_doing = "one of the questions cannot be answered";
    for (const uint32_t hidden : {0u, 11000800u, 530265u}) {
        Party p(1);
        Guest& g = fresh(&p);
        g.home_now = {530265};
        g.hidden = hidden;
        p.tell({{11000800, true}, {9104, true}, {1033420800, true}}, {By::Event, 1, 0, 0});
        CHECK(has(g.home_now, 9104) == (hidden != 11000800) && has(g.home_now, 1033420800) == (hidden != 530265));
    }
    g_doing = "what a boss or an enemy leaves";
    const Changes alecto{{1033420800, true}};
    CHECK(after({}, {}, {alecto}) == Flags{} && after({530265}, {}, {alecto}) == Flags({1033420800}));
    for (const bool all_four : {false, true}) {
        const Writer w{By::Event, 90005792, map4(13, 0, 0, 0), 0};
        Party p(1);
        Guest& g = fresh(&p, w.map);
        Party::own_sets(&g, 13000180, true, w);
        CHECK(g.home_now.empty());
        for (uint32_t f : {400292u, 400293u, 400295u, 400294u}) {
            CHECK(!has(g.home_now, 13000180));
            if (f != 400294 || all_four) g.home_now.insert(f), g.rules.look_again();
        }
        CHECK(has(g.home_now, 13000180) == all_four && g.rules.counters().deeds == (all_four ? 1 : 0));
        g.rules.end();
        CHECK(g.rules.counters().unpaid == (all_four ? 0 : 1));
        g.home_now.insert(400294);
        g.rules.begin();  // the next visit owes nothing
        g.rules.look_again();
        CHECK(has(g.home_now, 13000180) == all_four);
    }
    {
        const Writer w{By::Event, 90005300, kLeyndell, 0};
        Party p(1);  // it lives again before we were paid
        Guest& g = fresh(&p, kLeyndell);
        for (const bool on : {true, false}) Party::own_sets(&g, 11000389, on, w);
        g.home_now.insert(11007998);
        g.rules.look_again();
        CHECK(g.home_now == Flags({11007998}));
    }
    size_t n = 0;
    {
        g_doing = "what stays with the world, also when a talk sets it";
        Party p(1);
        Guest& g = fresh(&p);
        size_t blocks = 0;
        const uint32_t* const block = flagtable::world_blocks(&blocks);
        int asked = 0;
        for (size_t i = 0; i < blocks; ++i) {
            for (uint32_t f = block[i] * 1000; f < block[i] * 1000 + 1000; ++f) {
                if (flagtable::of(f).group != flagtable::kWorldStays || homerules::person_of(f)) continue;
                p.tell({{f, true}}, {By::Talk, 226006000, 0, 0});
                CHECK(g.home_now.empty() == (f != 330));  // the sealing tree is a victory
                g.home_now.clear();
                ++asked;
            }
        }
        CHECK(asked == 40);
    }
    g_doing = "every boss there is";
    const uint32_t* const all = flagtable::witnessed(&n);
    CHECK(n == 338 && std::is_sorted(all, all + n));
    int free = 0, paid = 0, never = 0, steps = 0;
    for (size_t i = 0; i < n; ++i) {
        CHECK(flagtable::of(all[i]).group == flagtable::kWorldWitnessed);
        const std::vector<uint32_t>& each = homerules::always();
        const bool left = !homerules::leaves(all[i]).empty(), stays = homerules::stays(all[i]) != nullptr;
        const bool a_step = !std::binary_search(each.begin(), each.end(), all[i]);
        ++(a_step ? steps : stays ? never : left ? paid : free);
        const Home h = after({}, {}, {{{all[i], true}}});
        CHECK(h == (a_step || stays || left ? Flags{} : kMelinaGoes.count(all[i]) ? with(melina, {all[i]}) : Flags{all[i]}));
    }
    CHECK(free == 322 && paid == 11 && never == 1 && steps == 4);
    g_doing = "everything has happened while we loaded";
    Party p(1);
    Guest& g = fresh(&p);
    for (uint32_t f : homerules::always()) g.seen.insert(f);
    for (int turn = 0; turn < homerules::kTurns; ++turn) {
        for (uint32_t f : homerules::always()) if (!has(g.home_now, f)) g.rules.others(f, true, false, {});
        g.rules.boundary();
    }
    later(&p, &g, 5);
    const Flags held{3563, 3569, 3763, 4443, 4448};  // (Ranni's meeting is not over, and Leda was killed in no fight of hers)
    for (uint32_t f : homerules::always()) {
        g_doing = std::to_string(f) + " fell while we loaded";
        CHECK(has(g.home_now, f) == (!homerules::stays(f) && homerules::leaves(f).empty() && !has(held, f)));
    }
}

void places() {
    g_doing = "the maps";
    using homerules::beside;
    CHECK(homerules::map_of(10000280) == map4(10, 0, 0, 0) && homerules::map_of(34142550) == map4(34, 14, 0, 0));
    CHECK(homerules::map_of(1042367200) == map4(60, 42, 36, 0) && homerules::map_of(1252380800) == map4(60, 52, 38, 0));
    CHECK(homerules::map_of(2049442800) == map4(61, 49, 44, 0));
    CHECK(homerules::map_of(4680) == 0 && homerules::map_of(780010) == 0 && homerules::map_of(4000000000u) == 0);
    CHECK(beside(map4(10, 0, 0, 0), map4(10, 0, 0, 0)) && !beside(map4(10, 0, 0, 0), map4(10, 1, 0, 0)));
    CHECK(!beside(map4(10, 0, 0, 0), map4(11, 0, 0, 0)) && !beside(0, 0) && !beside(0xFFFFFFFF, 0xFFFFFFFF));
    const uint32_t tile = map4(60, 42, 36, 0);
    for (int x = 38; x <= 46; ++x) {
        for (int y = 33; y <= 41; ++y) {
            const uint32_t at = map4(60, x, y, 0);
            CHECK(beside(tile, at) == (x >= 41 && x <= 43 && y >= 35 && y <= 37));
            CHECK(beside(map4(60, 21, 18, 1), at) == (x >= 41 && x <= 44 && y >= 35 && y <= 38));  // 42, 43; 36, 37
            CHECK(beside(map4(60, 10, 9, 2), at) == (x >= 39 && x <= 44 && y >= 35 && y <= 40));   // 40 to 43; 36 to 39
            CHECK(beside(map4(60, 42, 36, 10), at) == beside(tile, at));                          // another edition of it
        }
    }
    CHECK(!beside(tile, map4(61, 42, 36, 0)) && !beside(tile, map4(10, 0, 0, 0)));
}

// The tables say the same as what is written out above, and know what each row is about.
void table() {
    g_doing = "the table";
    using Set = std::set<uint32_t>;
    size_t n = 0;
    for (const Script& s : kScripts) {
        const uint32_t* const a = homerules::asks(s.flag, s.event, &n);
        CHECK(a && Set(a, a + n) == Set(s.asks.begin(), s.asks.end()));
        CHECK(!homerules::story_asks(s.flag, s.event, &n));
        CHECK(homerules::leaves(s.flag).empty() == !kLeaves.count(s.flag) && !homerules::stays(s.flag));
    }
    const auto check_story = [&](const Story& s) {
        Set want(s.asks.begin(), s.asks.end());
        for (uint32_t p : s.people) want.insert(p + 19);  // all of that person
        for (uint32_t f : s.writes) {
            g_doing = "the table, " + std::to_string(s.id) + ", " + std::to_string(f);
            const uint32_t* const a = s.by == By::Talk ? homerules::talk_asks(s.id, &n) : homerules::story_asks(f, s.id, &n);
            const Set is(a, a + n);
            // (a person's flags may stand there one by one as well)
            Set rest;
            std::set_symmetric_difference(is.begin(), is.end(), want.begin(), want.end(), std::inserter(rest, rest.begin()));
            for (uint32_t p : s.people) {
                bool every = has(is, p + 19);
                for (uint32_t i = 0; !every && i < 18; ++i) every = has(is, p + i) || flagtable::of(p + i).group != flagtable::kWorldNpcStep;
                CHECK(every);
                for (uint32_t i = 0; i < 20; ++i) rest.erase(p + i);
            }
            CHECK(a && rest.empty());
            const uint32_t* const w = homerules::waited_for_by(f, &n);
            CHECK(s.by == By::Talk || Set(w, w + n) == Set(s.waits.begin(), s.waits.end()));
        }
    };
    for (const Story& s : kStories) check_story(s);
    for (const Person& p : kPeople) {
        if (p.script) check_story({By::Event, p.script, 0, {p.first, p.first + p.from, p.first + p.to}, p.asks, {p.first}, {}});
        check_story({By::Event, p.killer, 0, {p.first, p.first + 3}, p.killer_asks, {}, {}});
    }
    g_doing = "the tables";
    CHECK(!homerules::asks(10000280, 90005999, &n) && !homerules::asks(1, 0, &n) && !homerules::asks(4000000000u, 5, &n));
    CHECK(!homerules::story_asks(3265, 3299, &n) && !homerules::talk_asks(302001001, &n) && !homerules::waited_for_by(3265, &n));
    for (const Boss& b : kBosses) {
        for (uint32_t f : b.flags) {
            const uint32_t* const a = homerules::asks(f, 0, &n);
            const auto follows = b.follows.find(f);
            CHECK(Set(a, a + n) == (follows == b.follows.end() ? Set{} : Set(follows->second.begin(), follows->second.end())));
        }
    }
    for (uint32_t f = 3000; f < 5000; ++f) {
        const uint32_t p = homerules::person_of(f);
        CHECK((p != 0) == ((f >= 3100 && f < 5000 && f != 4925)));
        CHECK(!p || (p <= f && f < p + homerules::flags_of(p)));
        CHECK(homerules::a_death(f) == (has(kLastSteps, f) || (p && f < 4820 && homerules::flags_of(p) > 1 && f == p + 3 && p != 4600 && p != 4620)));
        // A person's flags are all steps, but for the call and the script's number.
        const auto g = flagtable::of(f).group;
        CHECK(!p || g == flagtable::kWorldNpcStep || g == flagtable::kPulse || g == flagtable::kMachine || g == flagtable::kUnknown ||
              ((f == 4980 || f == 4985) && g == flagtable::kWorldDeed));
    }
    for (const auto& [f, own] : kLeaves) CHECK(homerules::leaves(f) == own);
    CHECK(homerules::leaves(10000280).empty() && homerules::leaves(4000000000u).empty());
    CHECK(homerules::gives(3260) == std::vector<uint32_t>({100500}) && homerules::gives(3440).empty());
    CHECK(homerules::gives(4160) == std::vector<uint32_t>({103100, 103110, 103120}));
    for (const Script& s : kStay) CHECK(homerules::stays(s.flag) != nullptr);
    for (uint32_t f : {16008540u, 31008521u, 31008522u, 31008523u}) CHECK(homerules::stays(f) != nullptr);
    CHECK(!homerules::stays(10000500) && !homerules::stays(10008250) && !homerules::stays(0) && !homerules::stays(4000000000u));
    // What the rules may never take home is in no row; and all that they write, write_home takes.
    const auto writable = [](uint32_t f) {
        const auto g = flagtable::of(f).group;
        return g == flagtable::kWorldDeed || g == flagtable::kWorldWitnessed || g == flagtable::kWorldNpcStep || g == flagtable::kOwn ||
               g == flagtable::kTalk || flagtable::goes_along(f);
    };
    for (uint32_t f : kNever) CHECK(!homerules::asks(f, 0, &n) && !writable(f) && !std::binary_search(homerules::always().begin(), homerules::always().end(), f));
    for (uint32_t f : homerules::always()) g_doing = std::to_string(f), CHECK(writable(f) || flagtable::of(f).group == flagtable::kUnknown);
    for (const auto& [f, along] : kAlong) for (uint32_t x : along) CHECK(writable(x));
    for (const auto& [f, shows] : kShow) for (uint32_t x : shows) CHECK(writable(x));
    for (uint32_t f : kMelinaGives) CHECK(writable(f));
}
}  // namespace

// The graces lit in a visit (homegraces.h): these by hand, from the event files and BonfireWarpParam; then all of the table.
void graces() {
    using homegraces::Answer;
    const std::function<Answer(uint32_t, const Flags&)> ask = [](uint32_t flag, const Flags& home) {
        std::string why;
        const Answer a = homegraces::ask(flag, [&](uint32_t f, bool* on) { return *on = has(home, f), true; }, &why);
        CHECK(why.empty() == (a == Answer::Stays));
        return a;
    };
    struct {
        uint32_t flag;
        std::vector<uint32_t> needs;
    } const hand[] = {
        {71000, {10000800}}, {71001, {10000850}},        // Godrick, Margit
        {71100, {11000800}}, {71101, {11000850}},        // Morgott, not the thorns behind him; Godfrey's shade
        {71120, {118, 11050800}}, {71122, {118}}, {71125, {118}},      // the ashen capital
        {71300, {110}}, {71301, {110, 13000830}}, {71302, {110, 13000850}}, {71310, {110}},  // Farum Azula
        {71900, {19000800}}, {72010, {20010800}}, {76422, {1252380800}},  // the last fights; Radahn, not the way to the star
        {76247, {1034500703}}, {76501, {400001}}, {76509, {400001, 1252520800}}, {76524, {400001, 1051570800}},
        {73017, {400001}}, {73018, {400001}}, {73122, {400001}},
        {71002, {}}, {71110, {}}, {71126, {}}, {71190, {}}, {71299, {}}, {71311, {}}, {76100, {}}, {76502, {}}, {76511, {}}, {76999, {}},
    };
    for (const auto& h : hand) {
        g_doing = std::to_string(h.flag);
        const Flags all(h.needs.begin(), h.needs.end());
        CHECK(ask(h.flag, all) == Answer::Stays);
        CHECK(ask(h.flag, {}) == (all.empty() ? Answer::Stays : Answer::GoesOff));
        for (uint32_t one : h.needs) {
            Flags but = all;
            but.erase(one);
            CHECK(ask(h.flag, but) == Answer::GoesOff);
        }
    }
    size_t count = 0;
    int bosses = 0;
    const homegraces::Row* const rows = homegraces::rows(&count);
    CHECK(count == 77);
    for (size_t i = 0; i < count; ++i) {
        const homegraces::Row& r = rows[i];
        g_doing = std::to_string(r.flag);
        CHECK(homegraces::is_grace(r.flag) && r.grace && (r.boss || r.place) && (i == 0 || rows[i - 1].flag < r.flag));
        CHECK(flagtable::of(r.flag).group == flagtable::kOwn || !flagtable::lasting_world(r.flag));
        // A boss's flag comes home with the victory: nobody who beat it in the visit loses the grace.
        if (r.boss && r.boss != 1034500703) CHECK(flagtable::of(r.boss).group == flagtable::kWorldWitnessed);
        bosses += r.boss != 0;
        // On the visit: shut while the boss of its room lives in that world, whatever else its place asks for; open again when he falls.
        // A flag that cannot be read there shuts nothing.
        bool beaten = false, known = true;
        uint32_t asked = 0;
        const auto world = [&](uint32_t f, bool* on) { return asked = f, *on = beaten, known; };
        const bool room = r.boss && r.boss != 1034500703;
        CHECK(homegraces::shut(r.flag, world) == room && asked == (room ? r.boss : 0));
        known = false;
        CHECK(!homegraces::shut(r.flag, world));
        beaten = known = true;
        CHECK(!homegraces::shut(r.flag, world));
        std::string why;
        for (uint32_t dark : {r.boss, r.place}) {
            if (!dark) continue;
            CHECK(homegraces::ask(r.flag, [dark](uint32_t f, bool* on) { return *on = f != dark, f != dark; }, &why) == Answer::Unknown);
        }
    }
    CHECK(bosses == 49);
    const auto nothing_beaten = [](uint32_t, bool* on) { return *on = false, true; };
    CHECK(homegraces::shut(71000, nothing_beaten) && homegraces::shut(71302, nothing_beaten));       // Godrick, Maliketh
    CHECK(!homegraces::shut(71303, nothing_beaten) && !homegraces::shut(76101, nothing_beaten));    // nobody's room; not in the table
    g_doing.clear();
}

int main(int argc, char** argv) {
    places();
    table();
    victories();
    graces();
    cases();
    old_state();
    payments();
    a_talk_is_paid();
    ensha();
    int writes = 0;
    homerules::Counters all;
    const uint32_t first = argc > 1 ? static_cast<uint32_t>(std::atoi(argv[1])) : 1, parties = argc > 2 ? std::atoi(argv[2]) : argc > 1 ? 1 : 400;
    for (uint32_t seed = first; seed < first + parties; ++seed) {
        const int before = g_failed;
        random_visits(seed, 1000, &writes, &all);
        if (g_failed > before) std::printf("   party %u\n", seed);
        if (g_failed > 40) break;
    }
    std::printf("home: %d writes: %d deeds, %d victories, %d of stories, %d of deaths, %d the player's own, %d paid for; left: %d done "
                "elsewhere, %d not the same at home, %d of stories elsewhere, %d not known, %d not paid, %d that stay\n", writes, all.deeds,
                all.victories, all.story, all.deaths, all.own, all.bought, all.elsewhere, all.apart, all.astray, all.unknown, all.unpaid,
                all.stays);
    // Each rule has had its turn.
    if (argc == 1) {
        CHECK(all.deeds > 1000 && all.victories > 1000 && all.story > 1000 && all.deaths > 1000 && all.own > 100 && all.bought > 1000);
        CHECK(all.elsewhere > 1000 && all.apart > 1000 && all.astray > 1000 && all.unknown > 100 && all.unpaid > 50);
        CHECK(all.stays > 1000 && all.old > 1000 && all.again > 1000);
        std::printf("home: %d saves had somebody alive whose things waited\n", g_alive);
        CHECK(g_alive > 1000);
    }
    std::printf(g_failed ? "%d check(s) FAILED\n" : "home: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
