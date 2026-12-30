// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the healing of Gurranq's numbers (src/er/coop/gurranq.h and .cpp). His talk (t202006000) and his scripts
// (3659, 1051430700, 702, 703) as a model that goes every way they can go: first as the game has them, in one journey and with
// roots left from an earlier one; then with the visits of the builds that turned the bits round. No character of the first kind
// may be touched; one of the second gets back what is true, or nothing is done. Then the part with the game in it, on a save of
// our own. Built by build_flag_test.bat.
#include "../../src/er/coop/gurranq.cpp"
#include "../../src/er/coop/flagtable.h"

#include <excpt.h>

#include "fakeflags.h"

#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <tuple>

using namespace coop;
using namespace coop::gurranq;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed < 20) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

// ---------------------------------------------------------------- his story
struct Life {
    Seen s;
    uint32_t handed = 0;  // how many roots he really got
    uint32_t given = 0, paid = 0;  // what the numbers would be, had the last visit taken them home the right way round
    int faults = 0;       // visits that took a number home the wrong way round
    bool went_on = false;  // roots handed over, or paid for, at home after the last of them
    bool cut = false;      // the player went away with a root handed over, before he paid
    bool lost = false;     // the game ended in the one frame between his number and the reward
    // (With the fault only one of the two, once: both are rare, and the one that is healed is not to be left for their sake.)
    auto key() const {
        return std::make_tuple(s.given | s.paid << 5 | s.marks << 10 | (s.is - 3640) << 19 | (s.step - 3645) << 21 | s.thanked << 23 | s.raging << 24,
                               handed, given | paid << 8, faults, went_on, cut, lost);
    }
};
uint32_t first_rewards(uint32_t n) { return (1u << n) - 1; }                              // lots 102304 - n and all after it
uint32_t later_rewards(uint32_t n) { return n < 5 ? 0 : first_rewards(n) & ~first_rewards(4); }  // 102319 - n, from the fifth on

// What the talk makes of the number of roots: x10.
struct Pay {
    uint32_t paid, marks;
};
Pay pay(uint32_t given, bool after) {
    if (after) return given >= 9 ? Pay{9, later_rewards(9)} : Pay{given, later_rewards(given)};
    return given >= 5 ? Pay{4, first_rewards(4)} : Pay{given, first_rewards(given)};
}
bool owes(const Seen& s) { return s.step != kAfter && s.given >= 4 ? s.paid < 4 : s.paid < s.given; }  // x11
bool talks(const Seen& s) { return s.is == kCalm && s.paid < 9 && s.step != kRage; }

void load(Seen* s) {  // 3659, then the map's own
    if (s->is == kHostile) s->is = kCalm;
    if (s->is == kCalm) {
        if (s->step == kFirstStep && s->paid >= 4) {
            s->step = kRage;
            s->is = kRages;
            s->raging = true;
        }
        if (s->step == kRage && s->is == kCalm) s->step = kAfter;
        if (s->step == kAfter && s->paid >= 9) s->step = kGone;
    }
    if (s->is == kCalm) s->raging = false;                        // 1051430700
    if (s->step == kAfter && s->paid >= 9) s->raging = true;      // 1051430703
}

// So many rewards he would still pay for what he has been handed, that the player has not got.
uint32_t still_to_come(const Seen& s) {
    uint32_t n = 0;
    for (uint32_t i = s.paid + 1; i <= 9 && i <= s.given; ++i) n += !(s.marks >> (i - 1) & 1);
    return n;
}

using Alike = std::set<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>>;
auto story(const Seen& s) { return std::make_tuple(s.given, s.paid, s.is, s.step); }

// Every character there can be. `roots`: all that can be handed over in one world, the friends' own among them (what a guest
// hands over there counts in the same number). `hosts`: with the fault, whom they can visit: only where both worlds tell the
// same of him do the numbers go home.
std::vector<Life> everybody(uint32_t roots, bool first_journey, const Alike* hosts) {
    std::map<decltype(Life().key()), Life> seen;
    std::deque<Life> todo;
    const auto add = [&](const Life& l) {
        if (seen.emplace(l.key(), l).second) todo.push_back(l);
    };
    Life first;
    first.s.is = kCalm;
    first.s.step = kFirstStep;
    first.s.first_journey = first_journey;
    add(first);
    while (!todo.empty()) {
        const Life l = todo.front();
        todo.pop_front();
        Life t = l;
        load(&t.s);
        add(t);
        t = l;
        t.s.is = kDead;
        add(t);
        if (l.s.is == kCalm) {
            t = l;
            t.s.is = kHostile;
            add(t);
        }
        if (l.s.is == kRages) {  // 1051430702: beaten in his rage, and the eight seconds after it
            t = l;
            t.s.is = kCalm;
            t.s.raging = true;
            add(t);
        }
        if (l.s.raging && l.s.is == kCalm && l.s.paid < 9) {
            t = l;
            t.s.raging = false;
            add(t);
        }
        if (l.s.is == kCalm && l.s.step == kRage) {
            t = l;
            t.s.thanked = true;
            add(t);
        }
        // In somebody else's world, or in our own with a friend: what he pays another, everybody gets.
        for (uint32_t n = 1; n <= 9; ++n) {
            t = l;
            t.s.marks |= n < 5 ? first_rewards(n) : later_rewards(n);
            add(t);
        }
        if (!talks(l.s)) continue;
        const bool after = l.s.step == kAfter;
        for (uint32_t k = 0; l.handed + k <= roots && l.s.given + k <= 31; ++k) {
            if (!k && !owes(l.s)) continue;
            const uint32_t given = l.s.given + k;
            const Pay p = pay(given, after);
            Life at_home = l;  // handed over; the player may go before he pays
            at_home.handed += k;
            at_home.given += k;
            at_home.s.given = given;
            at_home.went_on = at_home.went_on || (l.faults && k);
            if (!hosts || !(l.cut || l.lost)) {
                Life cut = at_home;
                cut.cut = hosts != nullptr;
                add(cut);
            }
            at_home.s.paid = at_home.paid = p.paid;
            at_home.went_on = at_home.went_on || l.faults;
            if (!l.lost && !(hosts && l.cut)) {
                Life ended = at_home;
                ended.lost = true;
                add(ended);
            }
            at_home.s.marks |= p.marks;
            add(at_home);
            if (!hosts || !hosts->count(story(l.s)) || l.faults > 1) continue;
            Life visit = l;  // the same as a guest: the numbers that changed go home, turned round
            visit.handed += k;
            visit.went_on = false;
            visit.given = given;
            visit.paid = l.s.paid;
            ++visit.faults;
            if (k) visit.s.given = turned(given);
            Life cut = visit;
            cut.cut = true;
            load(&cut.s);  // the way home is a load
            if (!l.cut && !l.lost) add(cut);
            if (p.paid != l.s.paid) visit.s.paid = turned(p.paid);
            visit.paid = p.paid;
            visit.s.marks |= p.marks;
            load(&visit.s);
            add(visit);
        }
    }
    std::vector<Life> all;
    for (const auto& [k, l] : seen) all.push_back(l);
    return all;
}

void every_way() {
    size_t healthy_ones = 0, touched = 0, with_friends = 0;
    struct Count {
        size_t healed = 0, unseen = 0, dead = 0, left = 0;
    } once, more;  // nothing handed over at home since the wrong visit; and with that
    // One player's roots of a first journey; the same with friends who bring theirs (until 2026-12-25 not in here: a true 12 handed
    // over with 4 paid was made 6, review 28); and with what is left from an earlier journey.
    const struct {
        uint32_t roots;
        bool first_journey;
    } kWorlds[] = {{kMost, true}, {10, true}, {kMost, false}};  // (what can be with friends first: a save does not say whose they were)
    std::set<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, bool, bool, bool>> can;
    for (const auto& world : kWorlds) {
        const std::vector<Life> healthy = everybody(world.roots, world.first_journey, nullptr);
        Alike hosts;
        const auto whole = [](const Seen& s) { return std::make_tuple(s.given, s.paid, s.marks, s.is, s.step, s.thanked, s.raging, s.first_journey); };
        for (const Life& l : healthy) {
            Seen to;
            const Found f = look(l.s, &to);
            CHECK(f != Found::Healed);  // the one that matters most
            touched += f == Found::Healed;
            CHECK(f == Found::Right || (l.lost && rewards(l.s.marks) < l.s.paid));  // said, and left alone
            CHECK(l.s.given == l.handed && l.given == l.handed && l.s.paid == l.paid);
            hosts.insert(story(l.s));
            can.insert(whole(l.s));
        }
        healthy_ones += healthy.size();
        // By what can be seen: whatever led to it, it must come out right.
        for (const Life& l : everybody(world.roots, world.first_journey, &hosts)) {
            if (!l.faults) continue;
            Count& count = l.went_on ? more : once;
            Seen to;
            const Found f = look(l.s, &to);
            if (f != Found::Healed) {
                ++(f == Found::Right ? count.unseen : f == Found::Dead ? count.dead : count.left);
                CHECK(f != Found::Right || can.count(whole(l.s)));
                continue;
            }
            ++count.healed;
            // Never worse than left alone, and he pays for no more than he truly got.
            CHECK(still_to_come(to) >= still_to_come(l.s));
            CHECK(std::min(to.given, 9u) <= std::min(std::max(l.given, l.handed), 9u));
            // The last wrong visit is undone, exactly; and if it was the only one, he has got what is written now. (Of two the
            // first may be past seeing. With more roots than one player has in a journey, friends' among them, other true
            // numbers can lead to the same: then only what stands above holds.)
            if (world.first_journey && world.roots > 10 && (l.handed > 10 || l.given > 10)) {
                ++with_friends;
            } else {
                if (l.faults == 1) CHECK(to.given == l.given && to.given == l.handed);
                if (!l.went_on) CHECK(to.given == l.given && to.paid == l.paid);
            }
            CHECK(can.count(whole(to)));      // as one who never had the fault
            CHECK(to.marks == l.s.marks && l.s.is != kDead);
            Seen again, still = to;
            load(&still);                     // his scripts leave it so
            CHECK(look(to, &again) == Found::Right);
            CHECK(to.paid == 4 || (still.paid == to.paid && still.step == to.step && still.is != kRages));  // (four: he rages, rightly)
        }
    }
    CHECK(healthy_ones > 1000 && once.healed > 1000);
    CHECK(with_friends > 100);
    std::printf("gurranq: %zu healthy characters, %zu touched\n", healthy_ones, touched);
    for (const auto* c : {&once, &more}) {
        std::printf("gurranq: %s: %zu put right, %zu cannot be told from healthy ones, %zu dead, %zu left with a word\n",
                    c == &once ? "with the fault" : "and went on at home", c->healed, c->unseen, c->dead, c->left);
    }
}

// The plain case, for each true number: a guest hands over one root more in a world like their own; then they go home, load, beat
// him if he rages, talk to him, load again.
void each_number() {
    for (uint32_t n = 0; n <= 9; ++n) {
        Seen s;
        s.first_journey = true;
        s.is = kCalm;
        s.step = kFirstStep;
        const auto through = [](Seen* x) {  // a load, and whatever comes of it
            load(x);
            if (x->is == kRages) {
                x->is = kCalm;
                x->raging = true;
                x->thanked = true;
                load(x);
            }
        };
        for (uint32_t i = 1; i < n; ++i) {
            s.given = i;
            const Pay p = pay(i, s.step == kAfter);
            s.paid = p.paid;
            s.marks |= p.marks;
            through(&s);
        }
        Seen right = s, wrong = s;
        if (n) {
            const Pay p = pay(n, s.step == kAfter);
            right.given = n;
            right.paid = p.paid;
            right.marks |= p.marks;
            wrong = right;
            wrong.given = turned(n);
            wrong.paid = turned(p.paid);
        }
        CHECK(right.paid == n);
        for (int later = 0; later < 4; ++later) {
            for (uint32_t told = n; told <= 9; ++told) {  // what the others handed over after them in that session
                Seen w = wrong, r = right, to;
                w.marks |= first_rewards(told);
                r.marks |= first_rewards(told);
                // Two that went home as eight: once he has raged and been beaten, the rewards alone tell it.
                const bool lost = n == 2 && told >= 4 && (w.step == kAfter || w.step == kGone);
                const Found f = look(w, &to);
                CHECK(f == (n == 0 || n == 4 ? Found::Right : lost ? (told < 8 ? Found::Unclear : Found::Right) : Found::Healed));
                if (f != Found::Healed) continue;
                CHECK(n == 9 || (to.is == kCalm && !to.raging));
                through(&to);
                through(&r);
                CHECK(to == r);  // from here on nothing tells the two apart
            }
            if (later == 0) load(&wrong);
            else through(&wrong);
        }
    }
    // Two at home as eight, and one root more there: he paid the fifth to the ninth, and the third and fourth are lost. No clear
    // answer: nothing.
    Seen s;
    s.first_journey = true;
    s.is = kCalm;
    s.step = kGone;
    s.given = s.paid = 9;
    s.marks = first_rewards(2) | later_rewards(9);
    Seen to;
    CHECK(look(s, &to) == Found::Unclear);
}
}  // namespace

// ---------------------------------------------------------------- the part with the game in it
namespace {
std::map<uint32_t, bool> g_flags;
std::wstring g_name = L"0One";
double g_now = 100;
int g_visiting = 0, g_writes = 0;
uint32_t g_refused = 0;
bool g_active = false, g_persons = false, g_stands = true, g_near = false, g_mod = false, g_unread = false;
uint32_t g_journey = 0;
std::vector<std::string> g_lines;
}  // namespace
namespace coop::flagstore {
int visiting() { return g_visiting; }
bool get(uint32_t flag, bool* on) {
    if (g_unread) return false;
    *on = g_flags[flag];
    return true;
}
bool taken(uint32_t flag) { return g_flags[flag]; }
void mark_taken(uint32_t flag, const void*, bool on) {
    CHECK(flag == kLooked);
    g_flags[flag] = on;
}
bool set_healed(uint32_t flag, bool on) {
    CHECK(healed_flag(flag));
    ++g_writes;
    if (flag != g_refused) g_flags[flag] = on;
    return flag != g_refused;
}
}  // namespace coop::flagstore
namespace coop::game {
double now() { return g_now; }
bool standing() { return g_stands; }
bool persons_world() { return g_persons; }
std::wstring own_character() { return g_name; }
}  // namespace coop::game
namespace coop::session {
bool active() { return g_active; }
}  // namespace coop::session
namespace coop::handout {
std::vector<uint32_t> marks(uint32_t lot, Table) {
    if (lot == 102300) return {400235, 400236, 400237, g_mod ? 0u : 400238u, 400239};
    return lot == 102310 ? std::vector<uint32_t>{400230, 400231, 400232, 400233, 400234} : std::vector<uint32_t>{};
}
}  // namespace coop::handout

namespace {
class TestGame final : public Game {
public:
    bool his_map_is_loaded() override { return g_near; }
    uint32_t journey() override { return g_journey; }
} g_test_game;
void pass(double seconds) {
    for (double t = 0; t < seconds; t += 0.1) {
        g_now += 0.1;
        tick(g_test_game);
    }
}
void put(uint32_t first, uint32_t bits, uint32_t value) {
    for (uint32_t i = 0; i < bits; ++i) g_flags[first + i] = value >> i & 1;
}
uint32_t number(uint32_t first) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < kBits; ++i) n |= g_flags[first + i] << i;
    return n;
}
// One root handed over on a visit, and at home he has raged and is gone.
void hurt() {
    g_flags.clear();
    put(kGiven, kBits, 16);
    put(kPaid, kBits, 16);
    for (const uint32_t f : {400239u, 400238u, kCalm, kGone, kThanked, kRaging}) g_flags[f] = true;
    g_flags[1051439205] = true;  // they have spoken with him: that stays
    g_lines.clear();
    g_writes = 0;
}
bool as_it_was() { return g_writes == 0 && number(kGiven) == 16 && number(kPaid) == 16 && g_flags[kGone]; }
bool said(const char* what) {
    return std::any_of(g_lines.begin(), g_lines.end(), [what](const std::string& s) { return s.find(what) != std::string::npos; });
}

void with_the_game() {
    hurt();
    // Not on a visit, in a session, in a person's world, in a load, with his map there, or before the flags can be read.
    for (bool* const no : {&g_active, &g_persons, &g_near, &g_unread}) {
        *no = true;
        pass(5);
        CHECK(as_it_was() && !g_flags[kLooked]);
        g_stands = false;
        pass(1);
        *no = false;
        pass(5);
        CHECK(as_it_was() && !g_flags[kLooked]);
        g_stands = true;
        pass(0.4);
        CHECK(as_it_was());  // a moment first
    }
    for (g_visiting = 1; g_visiting < 4; ++g_visiting) {
        pass(5);
        CHECK(as_it_was() && !g_flags[kLooked]);
    }
    g_visiting = 0;
    pass(2);
    CHECK(number(kGiven) == 1 && number(kPaid) == 1 && g_flags[kCalm] && g_flags[kFirstStep] && g_flags[1051439205]);
    for (const uint32_t f : {kGone, kAfter, kRage, kRages, kThanked, kRaging}) CHECK(!g_flags[f]);
    CHECK(g_flags[kLooked] && g_lines.size() == 1 && said("handed over 16, paid for 16") && said("handed over 1, paid for 1"));
    // Once: also with a number that is wrong again.
    const int writes = g_writes;
    put(kPaid, kBits, 24);  // three, and only the first reward is had
    pass(20);
    CHECK(g_writes == writes && number(kPaid) == 24 && g_lines.size() == 1);
    command({"gurranq", "again"});
    pass(2);
    CHECK(g_writes == writes && number(kPaid) == 24 && said("no clear answer") && g_flags[kLooked]);

    // He rages at home, for one root.
    hurt();
    g_name = L"0Four";
    for (const uint32_t f : {kCalm, kGone, kThanked}) g_flags[f] = false;
    g_flags[kRages] = g_flags[kRage] = true;
    pass(5);
    CHECK(number(kPaid) == 1 && g_flags[kCalm] && !g_flags[kRages] && g_flags[kFirstStep] && !g_flags[kRage] && !g_flags[kRaging]);
    // Two steps at once: whatever that is, it is not ours to judge.
    hurt();
    g_flags[kAfter] = true;
    pass(5);
    CHECK(as_it_was() && g_flags[kAfter] && g_flags[kLooked] && said("no clear answer"));

    // Whoever is right hears nothing of it, and nothing is written.
    g_flags.clear();
    g_lines.clear();
    g_writes = 0;
    g_name = L"0Two";
    pass(5);
    CHECK(g_writes == 0 && g_flags[kLooked] && g_lines.empty());

    // Another mod's lots: the marks may mean anything.
    hurt();
    g_mod = true;
    pass(5);
    CHECK(as_it_was() && g_flags[kLooked] && said("another mod"));
    g_mod = false;

    // Dead: nothing.
    hurt();
    g_flags[kCalm] = false;
    g_flags[kDead] = true;
    pass(5);
    CHECK(as_it_was() && g_flags[kDead] && g_flags[kLooked] && said("dead"));

    // Less handed over than he has paid for: in the first journey only does that say something. (Eight are two then.)
    for (const uint32_t journey : {0u, 1u}) {
        g_journey = journey;
        hurt();
        put(kGiven, kBits, 2);
        put(kPaid, kBits, 4);
        g_flags[kGone] = g_flags[kRaging] = g_flags[kThanked] = false;
        for (const uint32_t f : {kAfter, 400237u, 400236u, 400235u}) g_flags[f] = true;
        pass(5);
        CHECK(number(kGiven) == (journey ? 2u : 8u) && number(kPaid) == 4 && g_flags[kAfter] && g_lines.size() == 1);
    }
    g_journey = 0;

    // The game refuses a flag: said, and not tried again in this run.
    hurt();
    g_refused = kGone;
    pass(5);
    CHECK(said("NOT") && !g_flags[kLooked]);
    const int tried = g_writes;
    pass(20);
    CHECK(g_writes == tried);
    g_refused = 0;
    g_name = L"0Three";
    hurt();
    pass(5);
    CHECK(number(kPaid) == 1);
}
}  // namespace

int main() {
    fake::g_lines = &g_lines;
    each_number();
    every_way();
    with_the_game();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "gurranq: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
