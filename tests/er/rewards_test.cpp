// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of what a player is paid for in a session (src/er/coop/rewards.cpp, pastdeeds.cpp): the scripts' two calls that
// give a lot and an achievement, and the packet that lets a script of ours go on because another's did, over a flag manager in the
// game's layout. The parameters of the events are those of the game's files. That the list is whole is asked of the scripts
// themselves, by er-port's tools/data/pastpay.py. Built by build_flag_test.bat.
#include "../../src/er/coop/flagstore.cpp"

#include "../../src/er/coop/rewards.cpp"
#include "fakeflags.h"

#include <set>
#include <vector>

using namespace coop;
using namespace fake;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

session::Part g_part;
std::set<uint32_t> g_first;  // what was on in the host's first copy
bool g_known = true;         // the copy is here, and the session is not over
}  // namespace
namespace coop::session {
void add_part(const Part& part) { g_part = part; }
}  // namespace coop::session
namespace coop::worldflags {
bool before_us(uint32_t flag) { return flagstore::visiting() > 0 && (!g_known || g_first.count(flag) != 0); }  // as the real one
}  // namespace coop::worldflags
namespace coop::invaderside {
bool g_visits = false;
bool visits() { return g_visits; }
}  // namespace coop::invaderside
namespace {
std::vector<std::vector<uint32_t>> g_told;  // {event, lot}: what handout.cpp hears of (handout_test.cpp)
}  // namespace
namespace coop::handout {
bool g_withheld = false;
bool withheld(uint32_t event, uint32_t lot) { return g_withheld && event == 90005300 && lot == 10900; }
void by_script(uint32_t event, uint32_t lot) { g_told.push_back({event, lot}); }
}  // namespace coop::handout

namespace {
using session::Role;

// ---------------------------------------------------------------- the game
struct Event {
    uint8_t bytes[0x100] = {};
    std::vector<uint32_t> args;
    Event(uint32_t id, std::vector<uint32_t> a) : args(std::move(a)) {
        put(0x30, id);
        put(0xB0, static_cast<uint32_t>(args.size() * 4));
        put(0xB8, reinterpret_cast<uintptr_t>(args.data()));
    }
    Event(const Event&) = delete;
    template <class T>
    void put(size_t to, T v) {
        std::memcpy(bytes + to, &v, sizeof(v));
    }
};
uintptr_t g_emk[0x140 / 8];
uintptr_t g_emk_ptr = at(g_emk);
int g_lots = 0, g_unlocked = 0;
void game_award(uintptr_t man, uint32_t lot, uint32_t c, uint32_t d) {
    CHECK(man == 7 && lot == 10900 && c == 4 && d == 2);
    ++g_lots;
}
void game_unlock(uintptr_t trophy, const int* id) {
    CHECK(trophy == 8 && *id == 4);
    ++g_unlocked;
}
uint8_t g_code[2];

bool lot(uint32_t id, std::vector<uint32_t> args) {
    const Event e(id, std::move(args));
    g_emk[0x120 / 8] = at(e.bytes);
    const int before = g_lots;
    call_at(addr::kAwardLotCall, &game_award, 7, 10900, 4, 2);
    g_emk[0x120 / 8] = 0;
    return g_lots > before;
}
bool achievement(uint32_t id, std::vector<uint32_t> args) {
    const Event e(id, std::move(args));
    g_emk[0x120 / 8] = at(e.bytes);
    const int before = g_unlocked, number = 4;
    call_at(addr::kUnlockTrophyCall, &game_unlock, 8, &number);
    g_emk[0x120 / 8] = 0;
    return g_unlocked > before;
}
bool goes_on(uint32_t id, std::vector<uint32_t> args) {  // another game's script has passed this wait
    const Event e(id, std::move(args));
    return !rewards::takes_no_release(at(e.bytes));  // asked by waits.cpp
}
bool old(uint32_t id, std::vector<uint32_t> args) {
    const Event e(id, std::move(args));
    return rewards::old(at(e.bytes));
}
bool no_rune(uint32_t id, std::vector<uint32_t> args) {
    const Event e(id, std::move(args));
    return rewards::no_rune(at(e.bytes));
}

// Scripts of each kind: the parameters, and the flag that they stand for.
struct Script {
    uint32_t event;
    std::vector<uint32_t> args;
    uint32_t flag;
    pastdeeds::When when;
};
const Script kScripts[] = {
    {1100, {9190, 10900, 0, 510900}, 9190, pastdeeds::When::Waits},
    {1200, {9281, 20810, 0, 520810}, 9281, pastdeeds::When::Waits},
    {3053, {}, 1038419267, pastdeeds::When::Waits},  // one of three
    {4858, {1, 2049399743, 3, 4}, 2049399743, pastdeeds::When::Waits},
    {9300, {4, 10000800, 0}, 10000800, pastdeeds::When::Waits},
    {90005860, {12010850, 0, 12010850, 1, 30600, 0}, 12010850, pastdeeds::When::AtLoad},
    {90005861, {1034450800, 0, 1034450800, 1, 30210, 0}, 1034450800, pastdeeds::When::AtLoad},
    {2050402600, {}, 2050400600, pastdeeds::When::Door},
};

void flag(uint32_t f, bool on) { game_calls_set(f, on); }
void own_world() {
    state() = 0;
    for (const Script& s : kScripts) game_to_own(g_man_ptr, &s.flag);
}
void others_world() {
    state() = 1;
    for (const Script& s : kScripts) visit(s.flag / 1000);
    visit(1038419);
}

// ---------------------------------------------------------------- the tests
void table() {
    size_t n = 0;
    const pastdeeds::Row* r = pastdeeds::rows(&n);
    CHECK(n == 24);
    for (size_t i = 1; i < n; ++i) CHECK(r[i - 1].event < r[i].event);
    for (size_t i = 0; i < n; ++i) CHECK(pastdeeds::find(r[i].event) == &r[i] && (r[i].arg >= 0 || r[i].flags[0]));
    for (const uint32_t e : {0u, 1099u, 1101u, 9299u, 90005862u, 0xFFFFFFFFu}) CHECK(!pastdeeds::find(e));
    for (const Script& s : kScripts) {
        const pastdeeds::Row* row = pastdeeds::find(s.event);
        CHECK(row && row->when == s.when);
        uint32_t f[3] = {};
        const size_t count = pastdeeds::flags_of(*row, reinterpret_cast<const uint8_t*>(s.args.data()), s.args.size() * 4, f);
        CHECK(std::count(f, f + count, s.flag) == 1);
    }
    // Parameters that are cut off, and none.
    uint32_t f[3] = {};
    const uint32_t args[] = {9190, 10900};
    CHECK(pastdeeds::flags_of(*pastdeeds::find(1100), reinterpret_cast<const uint8_t*>(args), 3, f) == 0);
    CHECK(pastdeeds::flags_of(*pastdeeds::find(4858), reinterpret_cast<const uint8_t*>(args), 4, f) == 0);
}

void alone() {  // no session: everything is the game's, whatever the flags
    own_world();
    g_told.clear();
    for (const Script& s : kScripts) {
        CHECK(lot(s.event, s.args) && achievement(s.event, s.args) && goes_on(s.event, s.args) && !old(s.event, s.args));
    }
    CHECK(g_told.empty());  // there is nobody to tell
}

void guest() {
    others_world();
    g_part.begin(Role::Guest, 1);
    for (const Script& s : kScripts) {
        const bool waits = s.when == pastdeeds::When::Waits;
        // Done before we came.
        g_first = {s.flag};
        flag(s.flag, true);
        g_told.clear();
        CHECK(!lot(s.event, s.args) && !achievement(s.event, s.args));
        CHECK(g_told.empty());  // not paid here: nothing to tell
        CHECK(old(s.event, s.args) == (s.when != pastdeeds::When::Door));  // a door must hear that the world is its own
        CHECK(goes_on(s.event, s.args) == !waits);
        // It falls while we are here, wherever we are.
        g_first.clear();
        CHECK(lot(s.event, s.args) && achievement(s.event, s.args) && !old(s.event, s.args));
        CHECK(g_told.size() == 1 && g_told[0][0] == s.event && g_told[0][1] == 10900);
        // Not done: only the host's or another guest's game has gone on. AtLoad: this is the death itself, its flag comes after.
        flag(s.flag, false);
        g_errors = 0;
        CHECK(lot(s.event, s.args) == !waits && achievement(s.event, s.args) == !waits && !old(s.event, s.args));
        CHECK(g_errors == (waits ? 2 : 0));
        CHECK(goes_on(s.event, s.args) == !waits);
    }
    // Any other script is the game's, and so is a reward with no script.
    CHECK(lot(90005300, {1, 2, 3}) && goes_on(90005300, {1, 2, 3}) && !old(90005300, {1, 2, 3}));
    handout::g_withheld = true;  // not for us, but for the others
    g_told.clear();
    CHECK(!lot(90005300, {1, 2, 3}) && lot(90005301, {1, 2, 3}) && g_told.size() == 2);
    handout::g_withheld = false;
    CHECK(g_told[0] == (std::vector<uint32_t>{90005300, 10900}));
    g_emk[0x120 / 8] = 0;
    const int before = g_lots;
    call_at(addr::kAwardLotCall, &game_award, 7, 10900, 4, 2);
    CHECK(g_lots == before + 1);
    // No flag to be read: nothing to pay for here.
    CHECK(!lot(1100, {0, 10900}) && old(1100, {}) && !lot(90005860, {}));
    // The session is over and we are still there: nothing can be told apart any more.
    flag(9190, true);
    CHECK(lot(1100, kScripts[0].args));
    g_part.end();
    g_known = false;
    CHECK(!lot(1100, kScripts[0].args) && !goes_on(1100, kScripts[0].args));
    g_known = true;
    flag(9190, false);
}

// An invader: no script gives them anything, one that pays for a deed or not.
void invader() {
    others_world();
    g_told.clear();
    invaderside::g_visits = true;
    for (const Script& s : kScripts) CHECK(!lot(s.event, s.args) && !achievement(s.event, s.args));
    CHECK(!lot(90005300, {}) && !achievement(90005300, {}));
    CHECK(g_told.empty());
    invaderside::g_visits = false;
    CHECK(lot(90005300, {}) && achievement(90005300, {}));
    g_told.clear();
}

void home_in_a_session() {  // the host, and a guest who has not left yet
    own_world();
    g_part.begin(Role::Host, 1);
    for (const Script& s : kScripts) {
        const bool waits = s.when == pastdeeds::When::Waits;
        g_first = {s.flag};  // of nobody's concern here
        flag(s.flag, true);
        CHECK(lot(s.event, s.args) && achievement(s.event, s.args) && !old(s.event, s.args));
        // A guest whose own world is further on has passed the wait: not beaten here, not paid here.
        flag(s.flag, false);
        g_errors = 0;
        CHECK(goes_on(s.event, s.args) == !waits);
        CHECK(lot(s.event, s.args) == !waits && achievement(s.event, s.args) == !waits);
        CHECK(g_errors == (waits ? 2 : 0));
    }
    g_first.clear();
    g_part.end();
}

// The six towers of the great runes: only for a guest who has the rune, and has not restored it.
void towers() {
    const uint32_t kTower = pastdeeds::kRuneTower;
    for (uint32_t restored = 191; restored <= 196; ++restored) {
        const uint32_t rune = restored - 20;
        const std::vector<uint32_t> args{restored, 9101, 34101650, 34100500, 8148};
        for (int has = 0; has < 2; ++has) {
            for (int done = 0; done < 2; ++done) {
                own_world();  // our own: the game's rules, whatever we have
                game_to_own(g_man_ptr, &rune);
                flag(rune, has != 0);
                flag(restored, done != 0);
                CHECK(!no_rune(kTower, args));
                others_world();  // the host has both, and has neither: it does not matter
                visit(0);
                for (const bool host : {true, false}) {
                    flag(rune, host);
                    flag(restored, host);
                    CHECK(no_rune(kTower, args) == !(has && !done));
                    CHECK(!no_rune(kTower + 1, args));
                }
            }
        }
    }
    // What is no tower's parameter, or cannot be read: nothing is given, whatever the marks beside theirs say.
    own_world();
    for (const uint32_t beside : {170u, 177u}) {
        game_to_own(g_man_ptr, &beside);
        flag(beside, true);
        flag(beside + 20, false);
    }
    others_world();
    visit(0);
    CHECK(no_rune(kTower, {190}) && no_rune(kTower, {197}) && no_rune(kTower, {}) && no_rune(kTower, {0}));
    const uint8_t cut[] = {191, 0, 0};
    pastdeeds::TowerMarks m{};
    CHECK(!pastdeeds::tower_marks(cut, sizeof(cut), &m) && !pastdeeds::tower_marks(nullptr, 8, &m));
    own_world();
}

void hooks() {
    for (const char* name : {"kAwardLotCall", "kUnlockTrophyCall"}) {
        g_no_hook = name;
        CHECK(!rewards::install());
        CHECK(g_last_error_line.find(std::string("HOOK NOT IN: ") + name) != std::string::npos);
        g_no_hook = "";
        g_hooks.clear();
        g_calls.clear();
    }
    CHECK(rewards::install() && g_hooks.empty() && g_calls.size() == 2);
}
}  // namespace

int main() {
    set_up();
    addr::kCSEmkSystem = site(&g_emk_ptr);
    addr::kAwardLot = site(&game_award, "kAwardLot");
    addr::kUnlockTrophy = site(&game_unlock, "kUnlockTrophy");
    addr::kAwardLotCall = site(&g_code[0], "kAwardLotCall");
    addr::kUnlockTrophyCall = site(&g_code[1], "kUnlockTrophyCall");
    table();
    hooks();
    alone();
    invader();
    guest();
    alone();
    home_in_a_session();
    alone();
    towers();
    alone();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "rewards: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
