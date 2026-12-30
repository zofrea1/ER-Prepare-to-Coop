// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of what falls once where somebody dies (src/er/coop/leavings.cpp): one player's game, with things on its ground in
// the game's layout. That everybody hears of the death is homewire_test.cpp's, the giver handout_test.cpp's. Built by
// build_flag_test.bat.
#include "../../src/er/coop/flagstore.cpp"

#include "../../src/er/coop/leavings.cpp"
#include "fakeflags.h"

#include <set>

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

using leavings::Table;
double g_now = 1000;
bool g_can = true, g_in_game = true;
std::wstring g_name = L"0One";
std::set<uint32_t> g_marks;  // this player has had it
struct Given {
    uint32_t lot;
    Table table;
};
std::vector<Given> g_given;
bool g_giver_waits = false, g_never = false;  // the giver has something still to give; what it is asked for is not for this player
// By table and lot; the jar's two things have one mark, Millicent's lots a mark each.
const std::map<std::pair<Table, uint32_t>, std::vector<uint32_t>> kLots = {
    {{Table::Map, 111800}, {400189, 400189}}, {{Table::Map, 110600}, {400069}}, {{Table::Map, 113200}, {400323}},
    {{Table::Map, 113210}, {400321}}, {{Table::Map, 104510}, {400451, 400452}}, {{Table::Map, 114500}, {400451}},
    {{Table::Map, 111600}, {400163}}, {{Table::Enemy, 449020001}, {1039447980, 1039447980}}, {{Table::Enemy, 360062000}, {12017999}}};
}  // namespace
namespace coop::game {
double now() { return g_now; }
bool in_game() { return g_in_game; }
std::wstring own_character() { return g_name; }
}  // namespace coop::game
namespace coop::handout {
std::vector<uint32_t> marks(uint32_t lot, Table table) {
    const auto it = kLots.find({table, lot});
    CHECK(it != kLots.end());
    return it == kLots.end() ? std::vector<uint32_t>{} : it->second;
}
bool has(uint32_t lot, Table table) {
    const std::vector<uint32_t> m = marks(lot, table);
    return !m.empty() && std::all_of(m.begin(), m.end(), [](uint32_t x) { return g_marks.count(x) != 0; });
}
bool can_take() { return g_can; }
bool waits() { return g_giver_waits; }
void give(uint32_t lot, const char*, Table table) {
    g_given.push_back({lot, table});
    if (g_giver_waits || g_never) return;
    for (const uint32_t m : marks(lot, table)) g_marks.insert(m);
}
}  // namespace coop::handout

namespace {
// ---------------------------------------------------------------- the ground
struct Thing {
    uintptr_t next = 0, unused[4] = {};
    uint32_t mark = 0, more = 0;
};
static_assert(offsetof(Thing, mark) == 0x28);
uintptr_t g_items[16], g_items_ptr = at(g_items);
Thing g_things[4];
void ground(int which, std::initializer_list<uint32_t> marks) {
    std::fill(std::begin(g_items), std::end(g_items), uintptr_t{0});
    uintptr_t* link = &g_items[4 + 2 * which];
    size_t i = 0;
    for (const uint32_t m : marks) {
        g_things[i] = {};
        g_things[i].mark = m;
        *link = at(&g_things[i]);
        link = &g_things[i++].next;
    }
}
void bare() { ground(0, {}); }

void pass(double seconds) {
    for (double t = 0; t < seconds; t += 0.05) {
        g_now += 0.05;
        leavings::tick();
    }
}
constexpr uint32_t map4(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a << 24 | b << 16 | c << 8 | d; }
flagsync::Writer script(uint32_t event, uint32_t map) {
    flagsync::Writer w;
    w.by = flagsync::By::Script;
    w.id = event;
    w.map = map;
    return w;
}
bool only(uint32_t lot, Table table = Table::Map) {
    const bool yes = g_given.size() == 1 && g_given[0].lot == lot && g_given[0].table == table;
    g_given.clear();
    return yes;
}
bool nothing() { return g_given.empty(); }
void again() {  // whatever still waits is given first
    bare();
    g_can = true;
    pass(20);
    g_given.clear();
    g_marks.clear();
}

constexpr uint32_t kPatches = 3683, kCave = map4(31, 0, 0, 0), kEdgar = 3403, kShack = map4(60, 43, 31, 0);
void patches() { leavings::changed(kPatches, true, script(31003706, kCave)); }

// ---------------------------------------------------------------- the tests
// Far away, in a load, in another cave: nothing falls here.
void far_away() {
    again();
    patches();
    pass(7.5);
    CHECK(nothing());
    pass(1);
    CHECK(only(111800));
    pass(20);
    patches();  // (told again: they have had it)
    pass(20);
    CHECK(nothing());
    // Our own script and another player's word, in one moment.
    again();
    patches();
    patches();
    pass(20);
    CHECK(only(111800));
    // They have had it before, from another journey's death or in another game.
    again();
    g_marks = {400189};
    patches();
    pass(20);
    CHECK(nothing());
    // No table of what lies on the ground.
    again();
    g_items_ptr = 0;
    patches();
    pass(20);
    CHECK(only(111800));
    g_items_ptr = at(g_items);
}

// We stood there: it lies before us, in whichever of the game's lists.
void it_lies_here() {
    for (int which = 0; which < 5; ++which) {
        again();
        patches();
        pass(1);
        ground(which, {0, 77, 400189, 400189});
        pass(100);
        CHECK(nothing());
        g_marks.insert(400189);  // picked up
        bare();
        pass(100);
        CHECK(nothing());
        // Not picked up, and the next load has not laid it there again.
        again();
        patches();
        ground(which, {400189});
        pass(100);
        CHECK(nothing());
        g_can = false;
        bare();
        pass(5);
        g_can = true;
        pass(7.5);
        CHECK(nothing());
        pass(1);
        CHECK(only(111800));
    }
    again();
    patches();
    ground(2, {400188});  // something else
    pass(9);
    CHECK(only(111800));
}

// We lay dead beside it. The next load lays the person's things there again, for some of them: then it is ours to pick up, and
// never given besides.
void we_lay_dead() {
    for (const bool lays : {true, false}) {
        again();
        g_can = false;
        leavings::changed(kEdgar, true, script(90005702, kShack));
        pass(60);
        CHECK(nothing());
        g_can = true;
        pass(2);  // the scripts of the map have run by then
        if (lays) ground(1, {400069});
        pass(60);
        CHECK(lays ? nothing() : only(110600));
    }
    // A moment on their feet between two loads is not enough.
    again();
    g_can = false;
    leavings::changed(kEdgar, true, script(90005702, kShack));
    for (int i = 0; i < 5; ++i) {
        g_can = true;
        pass(5);
        g_can = false;
        pass(5);
    }
    CHECK(nothing());
}

// Only a death by somebody's hand, as its own script writes it in its own map.
void what_counts() {
    again();
    leavings::changed(kPatches, false, script(31003706, kCave));
    leavings::changed(kPatches, true, script(3699, kCave));  // the story's
    leavings::changed(kPatches, true, script(90005702, kShack));
    flagsync::Writer talk = script(31003706, kCave);
    talk.by = flagsync::By::Talk;
    leavings::changed(kPatches, true, talk);
    leavings::changed(kPatches - 1, true, script(31003706, kCave));
    leavings::changed(kPatches + 1, true, script(31003706, kCave));
    leavings::changed(0, true, script(31003706, kCave));
    leavings::changed(0xFFFFFFFF, true, script(31003706, kCave));
    pass(20);
    CHECK(nothing());
    // Yura, at the last of his places; an enemy's own lots.
    leavings::changed(1044389209, true, script(90005702, map4(60, 44, 38, 0)));
    pass(20);
    CHECK(only(111600));
    leavings::changed(1039440736, true, script(90005702, map4(60, 39, 44, 0)));
    pass(20);
    CHECK(only(449020001, Table::Enemy));
    leavings::changed(12010421, true, script(90005300, map4(12, 1, 0, 0)));
    pass(20);
    CHECK(only(360062000, Table::Enemy));
    // What the dead leave when a visit ends goes the same way.
    again();
    leavings::fell(111800, 0, "a test");
    patches();
    ground(3, {400189});
    pass(20);
    CHECK(nothing());
    bare();
    pass(20);
    CHECK(only(111800));
}

// What a save in the middle of the visit asks: whether the dead have left something that this player has not had.
void what_waits() {
    again();
    CHECK(!leavings::wait(kPatches));
    patches();
    CHECK(leavings::wait(kPatches) && !leavings::wait(kEdgar) && !leavings::wait(0));  // before the next frame, too
    pass(7);
    CHECK(leavings::wait(kPatches));
    pass(2);
    CHECK(only(111800) && !leavings::wait(kPatches));
    // Two of them, and one lies before us.
    again();
    patches();
    leavings::changed(kEdgar, true, script(90005702, kShack));
    ground(2, {400069});
    pass(60);
    CHECK(only(111800) && !leavings::wait(kPatches) && leavings::wait(kEdgar));
    g_marks.insert(400069);  // picked up: at once
    CHECK(!leavings::wait(kEdgar));
    bare();
    // The giver has not come to it yet; and what is not for this player is waited for by nobody.
    again();
    g_giver_waits = true;
    patches();
    pass(20);
    CHECK(only(111800) && leavings::wait(kPatches));
    g_marks.insert(400189);
    CHECK(!leavings::wait(kPatches));
    g_giver_waits = false;
    again();
    g_never = true;
    patches();
    pass(20);
    CHECK(only(111800) && !leavings::wait(kPatches));
    g_never = false;
    // They had it before; what the end of a visit asks for; another character.
    again();
    g_marks = {400189};
    patches();
    CHECK(!leavings::wait(kPatches));
    again();
    leavings::fell(111800, kEdgar, "a test");
    CHECK(!leavings::wait(kPatches) && !leavings::wait(0) && leavings::wait(kEdgar));
    again();
    g_can = false;
    patches();
    pass(1);
    CHECK(leavings::wait(kPatches));
    g_name = L"1Two";
    pass(1);
    CHECK(!leavings::wait(kPatches));
    g_name = L"0One";
    pass(1);
}

// One person in two places of one map, at two points of the story: what the one carried who stood there.
void one_of_two() {
    const uint32_t jars = map4(60, 39, 44, 0), haligtree = map4(15, 0, 0, 0);
    for (const bool step : {true, false}) {
        again();
        game_calls_set(3450, step);
        game_calls_set(4190, step);
        leavings::changed(3443, true, script(90005702, jars));
        pass(20);
        CHECK(only(step ? 114500 : 104510));
        leavings::changed(4183, true, script(90005702, haligtree));
        pass(20);
        CHECK(only(step ? 113200 : 113210));
    }
}

void another_character() {
    again();
    patches();
    pass(2);
    g_name = L"";  // the title screen
    g_in_game = false;
    pass(2);
    g_name = L"1Two";
    g_in_game = true;
    pass(20);
    CHECK(nothing());
    again();
    patches();
    pass(2);
    g_in_game = false;
    pass(2);
    g_in_game = true;
    pass(20);
    CHECK(only(111800));  // the same one again
}

// Quit Game in the visit: the save that is loaded then has the person alive, and this list is still here. At home their things are not
// ours any more. A death that the save has is as it was, and so is all that happens within a session.
void they_live_again() {
    enum class End { QuitGame, Saved, AMoment, AsGuest, AsHost };
    for (const End end : {End::QuitGame, End::Saved, End::AMoment, End::AsGuest, End::AsHost}) {
        for (const bool at_the_end : {false, true}) {  // heard of in the visit, or asked for as it ends
            again();
            on() = 1, role() = 6;
            if (!at_the_end) patches();
            game_calls_set(kPatches, true);
            if (!at_the_end) pass(2);
            CHECK(at_the_end || leavings::wait(kPatches));
            if (at_the_end) leavings::fell(111800, kPatches, "a test");
            role() = end == End::AsGuest ? 6 : end == End::AsHost ? 3 : 0;
            g_can = g_in_game = false;  // the title screen
            if (end != End::Saved) game_calls_set(kPatches, false);
            pass(6);
            g_can = g_in_game = true;
            pass(end == End::AMoment ? 1 : 6);
            if (end == End::AMoment) game_calls_set(kPatches, true);
            CHECK(nothing() && leavings::wait(kPatches) == (end != End::QuitGame));
            pass(20);
            CHECK(end == End::QuitGame ? nothing() : only(111800));
            on() = role() = 0;
            game_calls_set(kPatches, false);
            // It is theirs again the next time.
            patches();
            pass(20);
            CHECK(end == End::QuitGame ? only(111800) : nothing());
        }
    }
}

void the_table() {
    const auto* const end = std::end(leavings::kKills);
    CHECK(std::is_sorted(leavings::kKills, end, [](const auto& a, const auto& b) { return a.flag < b.flag; }));
    CHECK(std::all_of(leavings::kKills, end, [](const auto& k) { return k.flag && k.event && k.lot && k.map; }));
}
}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    set_up();
    state() = 0;
    for (const uint32_t b : {3u, 4u, 400u}) tree()[b] = {1, pool_index(b)};
    addr::kMapItemMan = site(&g_items_ptr);
    the_table();
    far_away();
    it_lies_here();
    we_lay_dead();
    what_counts();
    what_waits();
    one_of_two();
    another_character();
    they_live_again();
    CHECK(g_errors == 0);
    std::printf(g_failed ? "%d check(s) FAILED\n" : "leavings: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
