// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the key things that earlier builds lost on a visit (src/er/coop/lostkeys.cpp), with the list as it is and a
// player's marks and bag; and of the hook that keeps them now (guestshare.cpp), with a bag in the game's layout. Built by
// build_flag_test.bat.
#include "../../src/er/coop/guestshare.cpp"
#include "../../src/er/coop/lostkeys.cpp"
#include "../../src/er/coop/flagtable.h"

#include <excpt.h>

#include "fakeflags.h"

#include <map>
#include <set>

using namespace coop;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

// ---------------------------------------------------------------- the player and the game
struct Save {
    std::set<uint32_t> marks;  // and the other flags of the own world
    std::map<uint32_t, int> bag, box;
};
Save g_save;
std::wstring g_name = L"0One";
double g_now = 100;
int g_visiting = 0;
bool g_guest = false, g_invader = false, g_persons = false, g_can = true, g_waits = false;
bool g_room = true, g_arrives = true, g_mod = false;
size_t g_most_at_once = 0;
int g_gifts = 0, g_shown = 0;
std::vector<std::string> g_lines;
}  // namespace
namespace coop::flagstore {
int visiting() { return g_visiting; }
bool taken(uint32_t flag) { return g_save.marks.count(flag) != 0; }
void mark_taken(uint32_t flag, const void*, bool on) { on ? (void)g_save.marks.insert(flag) : (void)g_save.marks.erase(flag); }
}  // namespace coop::flagstore
namespace coop::game {
double now() { return g_now; }
bool persons_world() { return g_persons; }
std::wstring own_character() { return g_name; }
}  // namespace coop::game
namespace coop::session {
bool guest() { return g_guest; }
bool invader() { return g_invader; }
}  // namespace coop::session
namespace coop::handout {
bool can_take() { return g_can; }
bool waits() { return g_waits; }
}  // namespace coop::handout
namespace coop::items {
int count(int32_t id, int* box) {
    const auto of = [id](const std::map<uint32_t, int>& m) { return m.count(id) ? m.at(id) : 0; };
    *box = of(g_save.box);
    return of(g_save.bag);
}
bool give(const std::vector<Thing>& things) {
    if (!g_room) return false;
    g_most_at_once = std::max(g_most_at_once, things.size());
    for (const Thing& t : things) {
        CHECK(t.number > 0);
        ++g_gifts;
        if (g_arrives) g_save.bag[t.id] += t.number;
    }
    return true;
}
}  // namespace coop::items
namespace coop::text {
void show(const std::wstring&, int, bool) { ++g_shown; }
}  // namespace coop::text

namespace coop::ownworld {
bool g_is_guest = false;
bool guest() { return g_is_guest; }
}  // namespace coop::ownworld
namespace coop::rules {
State g_state;
State& state() { return g_state; }
bool redirect(const addr::Site& call, const addr::Site& target, const void* fn) {
    return coop::redirect_call(call.rva, target.rva, fn, nullptr);
}
bool detour(const addr::Site&, void*, void** original) {
    *original = original;
    return true;
}
}  // namespace coop::rules

namespace {
void pass(double seconds) {
    for (double t = 0; t < seconds; t += 0.1) {
        g_now += 0.1;
        lostkeys::tick();
    }
}
int has(uint32_t goods) { return g_save.bag.count(goods) ? g_save.bag[goods] : 0; }
bool looked() { return g_save.marks.count(lostkeys::kLooked) != 0; }
bool said(const char* what) {
    return std::any_of(g_lines.begin(), g_lines.end(), [what](const std::string& s) { return s.find(what) != std::string::npos; });
}

// ---------------------------------------------------------------- the bag's two lists of key things (714A30)
struct Entry {
    uint32_t handle, item;
    int32_t number;
    uint32_t order, flag, group;
};
static_assert(sizeof(Entry) == 0x18);
alignas(8) uint8_t g_equip[0x400];  // EquipGameData
Entry g_own[8], g_visit[8];
template <class T>
T& in_bag(size_t at) {
    return *reinterpret_cast<T*>(g_equip + 0x160 + at);
}
uintptr_t bag_at() { return reinterpret_cast<uintptr_t>(g_equip); }
bool counts(const Entry* list) { return in_bag<const Entry*>(0x48) == list; }
int g_asked_visit = 0, g_asked_own = 0;
bool g_own_fails = false;
bool __fastcall games_visit(uintptr_t bag, bool visit) {
    CHECK(bag == bag_at() && visit);
    ++g_asked_visit;
    in_bag<int>(0x30) = 0;
    for (int i = 0; i < 8; ++i) {
        g_visit[i] = {};
        if (g_own[i].item != (0x40000000 | 191)) continue;  // a great rune goes along, a key item does not
        g_visit[i] = g_own[i];
        ++in_bag<int>(0x30);
    }
    in_bag<const Entry*>(0x48) = g_visit;
    in_bag<int*>(0x50) = &in_bag<int>(0x30);
    return true;
}
bool __fastcall games_own(uintptr_t bag) {
    CHECK(bag == bag_at());
    ++g_asked_own;
    if (g_own_fails) return true;
    in_bag<const Entry*>(0x48) = g_own;
    in_bag<int*>(0x50) = &in_bag<int>(0x20);
    return true;
}
// The first load into another's world: the call in the game's code, with what stands in front of it.
void visit_begins(const Entry* before = g_own) {
    std::memset(g_equip, 0, sizeof(g_equip));
    g_own[0] = {1, 0x40000000 | 8951, 1, 0, 0, 0};
    g_own[1] = {2, 0x40000000 | 191, 1, 0, 0, 0};
    in_bag<int>(0x20) = 2;
    in_bag<const Entry*>(0x18) = g_own;
    in_bag<const Entry*>(0x28) = g_visit;
    in_bag<const Entry*>(0x48) = before;
    in_bag<int*>(0x50) = &in_bag<int>(0x20);
    g_asked_visit = g_asked_own = 0;
    g_lines.clear();
    fake::call_at(addr::kAskKeysForVisit, &games_visit, bag_at(), true);
}
void the_visits_list() {
    addr::kKeysForVisit = fake::site(&games_visit);
    addr::kKeysOwn = fake::site(&games_own);
    static const uint8_t kCall[] = "call";
    addr::kAskKeysForVisit = addr::Site{0x1234, kCall, 5, false, "kAskKeysForVisit"};
    addr::kFlaskShare = addr::Site{0x1235, kCall, 5, false, "a"};
    addr::kChargesOfOne = addr::Site{0x1236, kCall, 5, false, "b"};
    addr::kChargesOfGroup = addr::Site{0x1237, kCall, 5, false, "c"};
    CHECK(guestshare::install() == 0);

    ownworld::g_is_guest = true;  // from the host's welcome on
    visit_begins();
    CHECK(counts(g_own) && !g_asked_visit && g_asked_own == 1 && said("our own list counts in this visit, with 2 in it"));
    visit_begins(g_visit);  // (whatever stood there before)
    CHECK(counts(g_own));
    const int errors = fake::g_errors;
    std::printf("(one error line is expected here)\n");
    g_own_fails = true;
    visit_begins(g_visit);
    g_own_fails = false;
    CHECK(fake::g_errors == errors + 1 && !said("our own list counts"));
    ownworld::g_is_guest = false;

    g_persons = true;  // a host goes into a person's world
    rules::g_state.active = rules::g_state.host = true;
    visit_begins();
    CHECK(counts(g_own));
    rules::g_state = {};  // the same without a session of ours
    visit_begins();
    CHECK(counts(g_visit) && !g_asked_own && !said("Key things"));
    g_persons = false;
    rules::g_state.active = rules::g_state.invader = true;
    visit_begins();
    CHECK(counts(g_visit) && !g_asked_own);
    rules::g_state = {};
}

// The lots as the list has them, and those of a mod that lays other things there.
struct LotRow {
    uint32_t things[8] = {}, kinds[8] = {};
};
// As the game's (5585C0, D3F3C0): 0 ItemLotParam_enemy, 1 _map; it has no row for any other number.
void* lot_row(void* out, uint32_t lot, uint8_t table, int lap) {
    const uint8_t ours = table == 0 ? lostkeys::kEnemyLot : table == 1 ? lostkeys::kMapLot : 0xFF;
    static LotRow row;
    CHECK(lap == -1);
    row = {};
    size_t i = 0;
    for (const lostkeys::Thing& t : lostkeys::kSure) {
        for (size_t f = 0; f < t.marks; ++f) {
            const lostkeys::Flag& flag = lostkeys::kFlags[t.first + f];
            if (flag.lot != lot || flag.table != ours || i > 7) continue;
            row.kinds[7 - i] = 1;  // (the last place counts as well)
            row.things[7 - i++] = g_mod && t.goods == 8600 ? 1000 : t.goods;
        }
    }
    struct {
        uint32_t id, kind;
        uintptr_t row;
    } const found{lot, table, reinterpret_cast<uintptr_t>(&row)};
    std::memcpy(out, &found, sizeof(found));
    return out;
}

// The game starts again, with this save.
void start(const Save& save, const wchar_t* name = L"0One") {
    lostkeys::g_next = 0, lostkeys::g_stands_since = -1;
    lostkeys::g_who.clear();
    lostkeys::g_given = lostkeys::g_before = 0;
    lostkeys::g_stopped = false;
    g_save = save;
    g_name = name;
    g_visiting = 0;
    g_guest = g_invader = g_persons = g_waits = g_mod = false;
    g_can = g_room = g_arrives = true;
    g_most_at_once = 0;
    g_gifts = g_shown = 0;
    g_lines.clear();
}

// ---------------------------------------------------------------- the tests
constexpr uint32_t kBearing = 8920, kBearingMark = 400049, kWares = 11109720;  // Kalé's

void the_list() {
    std::set<uint32_t> things;
    const auto of = [&things](const lostkeys::Thing& t, bool sure) {
        CHECK(things.insert(t.goods).second);
        CHECK(t.marks > 0 && t.most > 0 && (sure || !t.gone));
        CHECK(static_cast<size_t>(t.first) + t.marks + t.gone <= std::size(lostkeys::kFlags));
    };
    for (const lostkeys::Thing& t : lostkeys::kSure) of(t, true);
    for (const lostkeys::Thing& t : lostkeys::kUsedUp) of(t, false);
    for (const lostkeys::Flag& f : lostkeys::kFlags) CHECK(f.flag && f.flag != lostkeys::kLooked && !f.lot == !f.table && f.table < 3);
    // Maps, a cookbook, a whetblade, Memory Stones, Pouches, a tear, pots, the crafting kit, a medallion, a great rune.
    for (const uint32_t g : {8600, 8618, 2008604, 9300, 8970, 10030, 10040, 11000, 9500, 8500, 8105, 191, 8148}) CHECK(things.count(g));
    for (const lostkeys::Thing& t : lostkeys::kSure) CHECK(t.goods != 8000 && t.goods != 8185 && t.goods != 2008033 && t.goods != 10060);
}

// As seen in the game: got on a visit, its mark at home, the thing nowhere, its wares shut.
void the_bell_bearing() {
    start({{kBearingMark}, {}, {}});
    pass(2.9);
    CHECK(has(kBearing) == 0 && !looked());
    pass(2);
    CHECK(has(kBearing) == 1 && looked() && g_shown == 1 && said("back in the bag: 8920"));
    pass(60);
    CHECK(has(kBearing) == 1 && g_gifts == 1 && g_shown == 1);
    // Handed over later, by whatever way: it never comes again.
    Save save = g_save;
    save.bag.clear();
    start(save);
    pass(10);
    CHECK(has(kBearing) == 0 && !g_shown);

    start({{kBearingMark, kWares}, {}, {}});  // handed over
    pass(10);
    CHECK(has(kBearing) == 0 && looked() && !g_shown);
    start({{kBearingMark}, {{kBearing, 1}}, {}});
    pass(10);
    CHECK(has(kBearing) == 1 && looked() && !g_shown);
    start({{kBearingMark}, {}, {{kBearing, 1}}});  // in the box
    pass(10);
    CHECK(has(kBearing) == 0 && looked());
    start({{}, {}, {}});  // never got
    pass(10);
    CHECK(g_save.bag.empty() && looked() && !g_shown);
}

// Review 17: Millicent has her prosthesis (8977). The two marks beside the talk that took it go off again once her story goes on
// (common event 4199), and so it came back: the mark that the talk itself leaves stays.
void handed_over_long_ago() {
    constexpr uint32_t kGot = 1039547300, kTalkTook = 1038519257;
    start({{kGot, kTalkTook, 1042559208, 1042559209}, {}, {}});  // just now
    pass(10);
    CHECK(has(8977) == 0 && !g_shown);
    start({{kGot, kTalkTook, 4193}, {}, {}});  // her story went on
    pass(10);
    CHECK(has(8977) == 0 && looked() && !g_shown);
    start({{kGot}, {}, {}});  // lost on a visit
    pass(10);
    CHECK(has(8977) == 1 && g_shown == 1);
}

void several_of_a_kind() {
    start({{60400, 60410, 60420}, {{10030, 1}}, {}});
    pass(10);
    CHECK(has(10030) == 3 && g_gifts == 1);
    // As many as there can be, however many marks are on.
    Save all;
    for (const lostkeys::Thing& t : lostkeys::kSure) {
        for (int i = 0; t.goods == 10030 && i < t.marks; ++i) all.marks.insert(lostkeys::kFlags[t.first + i].flag);
    }
    CHECK(all.marks.size() == 9);
    start(all);
    pass(10);
    CHECK(has(10030) == 8);
}

// Everything lost, and the game goes down in the middle: each thing comes once.
void a_crash() {
    Save save;
    for (const lostkeys::Thing& t : lostkeys::kSure) {
        for (int i = 0; i < t.marks; ++i) save.marks.insert(lostkeys::kFlags[t.first + i].flag);
    }
    for (const lostkeys::Thing& t : lostkeys::kSure) {
        for (int i = 0; i < t.gone; ++i) save.marks.erase(lostkeys::kFlags[t.first + t.marks + i].flag);
    }
    start(save);
    pass(4.5);
    CHECK(g_gifts > 0 && g_gifts < 100 && !looked());
    start(Save(g_save));
    pass(60);
    CHECK(looked() && g_most_at_once == 8 && g_shown == 1);
    for (const lostkeys::Thing& t : lostkeys::kSure) {
        const auto on = std::count_if(lostkeys::kFlags + t.first, lostkeys::kFlags + t.first + t.marks, [](const lostkeys::Flag& f) {
            return g_save.marks.count(f.flag) && !gifts::shut({f.flag}, &flagstore::taken);
        });
        CHECK(has(t.goods) == std::min<int>(static_cast<int>(on), t.most));
    }
}

void only_at_home() {
    bool* const away[] = {&g_guest, &g_invader, &g_persons, &g_waits};
    for (bool* const is : away) {
        start({{kBearingMark}, {}, {}});
        *is = true;
        pass(10);
        CHECK(g_save.bag.empty() && !looked());
        *is = false;
        pass(2.5);
        CHECK(g_save.bag.empty());  // (three seconds of standing, from now)
        pass(2);
        CHECK(has(kBearing) == 1 && looked());
    }
    for (const int store : {-1, 1, 3}) {
        start({{kBearingMark}, {}, {}});
        g_visiting = store;
        pass(10);
        CHECK(g_save.bag.empty() && !looked());
    }
    start({{kBearingMark}, {}, {}});
    pass(2);
    g_guest = true;  // off to a friend at once
    pass(5);
    g_guest = false;
    pass(2);
    CHECK(g_save.bag.empty() && !looked());
    pass(2);
    CHECK(has(kBearing) == 1 && looked());
    start({{kBearingMark}, {}, {}});
    g_can = false;  // a load, a cutscene, dead
    pass(10);
    CHECK(g_save.bag.empty() && !looked());
}

void what_goes_wrong() {
    start({{kBearingMark}, {}, {}});
    g_room = false;
    pass(20);
    CHECK(g_save.bag.empty() && !looked() && !g_shown);
    CHECK(std::count_if(g_lines.begin(), g_lines.end(), [](const std::string& s) { return s.find("no room") != std::string::npos; }) == 1);
    start(Save(g_save));  // the next start
    pass(10);
    CHECK(has(kBearing) == 1 && looked());

    start({{kBearingMark}, {}, {}});
    g_arrives = false;
    const int errors = fake::g_errors;
    std::printf("(one error line is expected here)\n");
    pass(20);
    CHECK(g_gifts == 1 && fake::g_errors == errors + 1 && !looked() && !g_shown);

    start({{kBearingMark}, {}, {}});
    g_mod = true;  // a map piece's lot has something else in it
    pass(20);
    CHECK(g_save.bag.empty() && !looked() && said("another mod"));
}

// A mark that is on because the other side's reward shuts it is no thing that was got (gifts.h).
void the_other_side() {
    constexpr uint32_t kIgon = 2008907, kInnards = 8222;
    Save save{{400712}, {{kIgon, 1}}, {}};
    g_save = save;
    for (const gifts::Shut& s : gifts::to_shut(&flagstore::taken)) save.marks.insert(s.flag);
    CHECK(save.marks.count(400714) && save.marks.count(400711));
    start(save);
    pass(10);
    CHECK(has(kIgon) == 1 && looked() && !g_gifts);
    save = {{400175}, {}, {}};  // Alexander's innards: never got, only shut
    g_save = save;
    for (const gifts::Shut& s : gifts::to_shut(&flagstore::taken)) save.marks.insert(s.flag);
    CHECK(save.marks.count(400174));
    start(save);
    pass(10);
    CHECK(has(kInnards) == 0 && looked());
}

void used_up() {
    start({{10007370, 10007470, 10007920}, {{8000, 1}}, {}});  // three Stonesword Keys got
    pass(10);
    CHECK(has(8000) == 1 && looked() && !g_gifts && said("8000: 3 got, 1 here"));
    start({{10007370}, {{8000, 2}}, {}});
    pass(10);
    CHECK(looked() && !said("used up"));
}

void two_characters() {
    start({{kBearingMark}, {}, {}});
    pass(10);
    CHECK(looked());
    g_save = {{kBearingMark}, {}, {}};  // the title, and another one
    g_can = false;
    pass(1);
    g_name = L"1Two";
    g_can = true;
    pass(10);
    CHECK(has(kBearing) == 1 && looked() && g_shown == 2);
}

void the_command() {
    start({{kBearingMark}, {}, {}});
    pass(10);
    g_save.bag.clear();
    pass(10);
    CHECK(has(kBearing) == 0);
    lostkeys::command({"lostkeys"});
    CHECK(said("looked at already; lost: 8920; the item lots are the game's") && has(kBearing) == 0);
    lostkeys::command({"lostkeys", "again"});
    pass(10);
    CHECK(has(kBearing) == 1 && looked());
}
}  // namespace

int main() {
    fake::g_lines = &g_lines;
    addr::kLotRow = fake::site(&lot_row);
    the_visits_list();
    the_list();
    the_bell_bearing();
    handed_over_long_ago();
    several_of_a_kind();
    a_crash();
    only_at_home();
    what_goes_wrong();
    the_other_side();
    used_up();
    two_characters();
    the_command();
    if (g_failed) {
        std::printf("lostkeys_test: %d FAILED\n", g_failed);
        return 1;
    }
    std::printf("lostkeys_test: all passed\n");
    return 0;
}
