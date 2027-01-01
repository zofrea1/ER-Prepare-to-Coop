// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the one place that writes another game's flag into this one (src/er/coop/flagstore.cpp): a flag
// manager in the game's layout (std::map's nodes are the game's trees), with the game's functions replaced by our own.
// Each condition of the guard is broken once, and no byte of our own world may change. Built by build_flag_test.bat.
#include "../../src/er/coop/flagstore.cpp"

#include "fakeflags.h"

#include <thread>

namespace {
using namespace coop;
using namespace fake;
using flagstore::Place;
using flagstore::Received;

int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

uint32_t __fastcall game_block_of(uintptr_t, uint32_t index) { return index < 5 ? 1042360 + index : 999999999; }

std::vector<flagstore::Changed> g_changes;
void on_changed(const flagstore::Changed& c) { g_changes.push_back(c); }
struct Asked {
    uint32_t flag;
    bool on;
    int packet;
};
std::vector<Asked> g_asked;
bool leave_out(uint32_t flag, bool on, uint8_t packet) {
    g_asked.push_back({flag, on, packet});
    return flag == 1042360100;
}
uint32_t g_refused = 0;
bool refuse(uint32_t flag, bool) { return flag == g_refused; }

void reset(bool guest) {
    tree().clear();
    visited().clear();
    fight_store().clear();
    g_buffers.clear();
    g_own_index.clear();
    std::fill(g_pool.begin(), g_pool.end(), static_cast<uint8_t>(0));
    state() = guest ? 1 : 0;
    role() = guest ? 6 : 3;
    on() = 1;
    *reinterpret_cast<uint32_t*>(g_man + 0x1C) = 1000;
    *reinterpret_cast<uint32_t*>(g_man + 0x20) = 125;
    *reinterpret_cast<uintptr_t*>(g_man + 0x28) = reinterpret_cast<uintptr_t>(g_pool.data());
    for (uint32_t block : {1042360u, 1042368u, 1042367u, 9u, 10009u}) {
        if (guest) {
            visit(block);
            pool_index(block);
        } else {
            tree()[block] = {1, pool_index(block)};
        }
    }
    g_changes.clear();
    g_liar = g_astray = false;
}
bool pool_is_empty() {
    return std::all_of(g_pool.begin(), g_pool.end(), [](uint8_t b) { return b == 0; });
}
constexpr uint32_t kDoor = 1042360200;  // a tile's, digit 0: the world's by its number

bool refused(Received::As as, uint32_t flag, const char* text) {
    Received r(as);
    const bool wrote = r.write(flag, true);
    if (wrote || std::strcmp(r.why(), text) != 0) {
        std::printf("   got: %s, \"%s\"\n", wrote ? "written" : "refused", r.why());
        return false;
    }
    return pool_is_empty();
}

void guest() {
    const auto G = Received::As::Guest;
    bool value = false;
    reset(true);
    {
        Received r(G);
        CHECK(r.write(kDoor, true));
    }
    CHECK(flagstore::get(kDoor, &value) && value && pool_is_empty());
    CHECK(g_changes.empty());  // our own write is not a change of the game
    reset(true);
    state() = 0;
    CHECK(refused(G, kDoor, "the flags in use are our own world's"));
    state() = 2;
    CHECK(refused(G, kDoor, "the flags in use are our own world's"));
    state() = 3;
    {
        Received r(G);
        CHECK(r.write(kDoor, true));
    }
    reset(true);
    role() = 3;
    CHECK(refused(G, kDoor, "the game is no guest"));
    role() = 6;
    on() = 0;
    CHECK(refused(G, kDoor, "the game is no guest"));
    on() = 1;
    CHECK(refused(G, 1042367200, "not a lasting flag of the world"));  // taken: digit 7
    CHECK(refused(G, 1042362200, "not a lasting flag of the world"));  // of the moment
    CHECK(refused(G, 1055550200, "the game has no such block"));
    game_to_own(0, &kDoor);
    CHECK(refused(G, kDoor, "the block is our own world's"));
    g_liar = true;
    CHECK(refused(G, kDoor, "the block lies in our own world's pool"));
    tree()[kDoor / 1000] = {2, reinterpret_cast<uintptr_t>(g_pool.data()) + 125 * 3};
    CHECK(refused(G, kDoor, "the block's place is inside our own world's pool"));
    std::vector<uint8_t> freed(125);
    tree()[kDoor / 1000] = {2, reinterpret_cast<uintptr_t>(freed.data())};
    CHECK(refused(G, kDoor, "the block is not in the visited store"));
    CHECK(std::all_of(freed.begin(), freed.end(), [](uint8_t b) { return !b; }));
    reset(true);
    *reinterpret_cast<uintptr_t*>(g_man + 0x160) += 1;  // the visited store's count and its nodes disagree
    CHECK(refused(G, kDoor, "the block is not in the visited store"));
    *reinterpret_cast<uintptr_t*>(g_man + 0x160) -= 1;
    *reinterpret_cast<uint32_t*>(g_man + 0x20) = 128;
    CHECK(refused(G, kDoor, "the game's flag manager is not there, or not as it was read"));
    *reinterpret_cast<uint32_t*>(g_man + 0x20) = 125;
    // The taken marks back to our own world.
    const uint32_t own[] = {1042367, 1042367, 7777777};
    CHECK(flagstore::make_own(own, 3) == 1);
    game_calls_set(1042367200, true);
    CHECK(!pool_is_empty() && g_changes.size() == 1 && g_changes[0].place == Place::Own);
}

// Who fights in the fight against Leda's people: into that world's store alone, and nothing but those flags.
void fight() {
    const auto F = Received::As::Fight;
    static constexpr uint32_t kSaid = 20012791;
    const auto in_there = [] {
        reset(true);
        state() = 2;
        visit(kSaid / 1000);
        pool_index(kSaid / 1000);
        fight_store().swap(visited());  // (state 2 has a store of its own)
    };
    bool value = false;
    in_there();
    {
        Received r(F);
        CHECK(r.write(kSaid, true) && r.write(20012765, true));
    }
    CHECK(flagstore::get(kSaid, &value) && value && pool_is_empty() && !flagstore::alarm() && g_changes.empty());
    in_there();
    CHECK(refused(F, 20012782, "not a flag of the fight"));
    CHECK(refused(F, 7630, "not a flag of the fight"));
    CHECK(refused(F, kDoor, "not a flag of the fight"));
    CHECK(refused(Received::As::Guest, kDoor, "the flags in use are our own world's"));
    for (const int outside : {0, 1, 3}) {
        in_there();
        state() = outside;
        CHECK(refused(F, kSaid, "we are not in the fight"));
    }
    in_there();
    role() = 3;
    CHECK(refused(F, kSaid, "the game is no guest"));
    in_there();
    fight_store().swap(visited());
    CHECK(refused(F, kSaid, "the block is not in the visited store"));
    in_there();
    game_to_own(0, &kSaid);
    CHECK(refused(F, kSaid, "the block is our own world's"));
}

void host() {
    const auto H = Received::As::Host;
    reset(false);
    {
        Received r(H);
        CHECK(r.write(kDoor, true));
    }
    bool value = false;
    CHECK(flagstore::get(kDoor, &value) && value && !pool_is_empty() && g_changes.empty());
    reset(false);
    state() = 1;
    CHECK(refused(H, kDoor, "the flags in use are not our own world's"));
    state() = 0;
    role() = 6;
    CHECK(refused(H, kDoor, "the game does not host"));
    role() = 3;
    CHECK(refused(H, 1042367200, "not a lasting flag of the world"));
}

// A flag of this game alone, put back: no other kind, no block that is not there, and nobody hears of it.
void alone() {
    constexpr uint32_t kGoingIn = 1033420805, kBoss = 1033420800;
    for (const bool guest : {false, true}) {
        reset(guest);
        bool on = false;
        if (guest) visit(kGoingIn / 1000); else game_to_own(g_man_ptr, &kGoingIn);
        g_changes.clear();
        CHECK(flagstore::set_alone(kGoingIn, true) && flagstore::get(kGoingIn, &on) && on);
        CHECK(flagstore::set_alone(kGoingIn, true) && flagstore::set_alone(kGoingIn, false) && flagstore::get(kGoingIn, &on) && !on);
        CHECK(!flagstore::set_alone(kBoss, true) && flagstore::get(kBoss, &on) && !on);
        CHECK(!flagstore::set_alone(171, true) && !flagstore::set_alone(1099002100, true));
        CHECK(g_changes.empty());
        tree().erase(kGoingIn / 1000);
        CHECK(!flagstore::set_alone(kGoingIn, true));
    }
}

// The flags of a number that a script counts in, put right: those alone, in the world that is in use, and nobody hears of it.
void counted() {
    constexpr uint32_t kNumber = 4861, kBoth = 4860, kPlace = 4875;
    for (const bool guest : {false, true}) {
        reset(guest);
        bool on = false;
        if (guest) visit(4); else game_to_own(g_man_ptr, &kNumber);
        g_changes.clear();
        for (const uint32_t f : {kNumber, kNumber + 3, kBoth}) {
            CHECK(flagstore::set_counted(f, true) && flagstore::get(f, &on) && on && flagstore::set_counted(f, false) && flagstore::get(f, &on) && !on);
        }
        CHECK(!flagstore::set_counted(kPlace, true) && !flagstore::set_counted(kNumber + 4, true) && !flagstore::set_counted(kBoth - 1, true));
        CHECK(flagstore::set_counted(kNumber, true) && g_changes.empty() && pool_is_empty() == guest);
        state() = 2;
        CHECK(!flagstore::set_counted(kNumber, false));
        state() = guest ? 1 : 0;
        tree().erase(4);
        CHECK(!flagstore::set_counted(kNumber, false));
    }
    reset(true);  // on a visit, and the block is our own world's
    game_to_own(g_man_ptr, &kNumber);
    CHECK(!flagstore::set_counted(kNumber, true) && pool_is_empty());
}

// The flags of Gurranq's healing: in our own world alone, and nobody hears of it.
void healed() {
    constexpr uint32_t kGiven = 1051439230, kStep = 3645, kOther = 1051439205;
    reset(false);
    for (const uint32_t f : {kGiven, kStep, kOther}) game_to_own(g_man_ptr, &f);
    g_changes.clear();
    bool on = false;
    for (const uint32_t f : {kGiven, kGiven + 9, kStep, kStep + 3, 3640u, 3642u, 1051439211u, 1051439212u}) {
        CHECK(flagstore::set_healed(f, true) && flagstore::get(f, &on) && on && flagstore::set_healed(f, false) && flagstore::get(f, &on) && !on);
    }
    for (const uint32_t f : {kGiven - 1, kGiven + 10, kStep - 1, kStep + 4, 3641u, 3643u, kOther}) CHECK(!flagstore::set_healed(f, true));
    CHECK(g_changes.empty());
    for (int visit = 1; visit < 4; ++visit) {
        state() = visit;
        CHECK(!flagstore::set_healed(kGiven, true) && !flagstore::set_healed(kStep, true));
    }
    state() = 0;
    CHECK(flagstore::get(kGiven, &on) && !on);
}

// Who set it; and the numbers that a talk counts in, which the game writes past the function we hook.
void who_sets() {
    using By = flagstore::By;
    constexpr uint32_t kSaid = 10009302, kNumber = 10009700;
    reset(false);
    game_calls_set(kDoor, true);
    talk_sets(kSaid, true);
    object_sets(kDoor, false);
    CHECK(g_changes.size() == 3 && g_changes[0].by == By::Other && g_changes[1].by == By::Talk);
    CHECK(g_changes.size() == 3 && g_changes[2].by == By::Object && g_changes[1].talk == g_talk && !g_changes[0].talk && !g_changes[2].talk);
    g_changes.clear();
    const uintptr_t lost[2] = {};  // a talk without an owner: a talk all the same
    Command says{kSaid, 0, 0};
    CHECK(call(&game_talk_does, reinterpret_cast<uintptr_t>(lost), reinterpret_cast<uintptr_t>(&says)) == 77);
    CHECK(g_changes.size() == 1 && g_changes[0].by == By::Talk && !g_changes[0].talk);
    g_changes.clear();
    talk_counts(kNumber, 4, 9);
    CHECK(g_changes.size() == 2 && g_changes[0].flag == kNumber && g_changes[1].flag == kNumber + 3);
    for (const flagstore::Changed& c : g_changes) CHECK(c.on && c.by == By::Talk && c.talk == g_talk && c.place == Place::Own && !c.packet && !c.to_everyone);
    g_changes.clear();
    talk_counts(kNumber, 4, 9);  // no change
    CHECK(g_changes.empty());
    talk_counts(kNumber, 4, 10);  // 1001 -> 1010, the first flag the lowest bit
    CHECK(g_changes.size() == 2 && g_changes[0].flag == kNumber && !g_changes[0].on && g_changes[1].flag == kNumber + 1 && g_changes[1].on);
    g_changes.clear();
    g_refused = kNumber + 2;  // one of its flags may not be set: the number stays as it is
    talk_counts(kNumber, 4, 15);
    g_refused = 0;
    bool on = false;
    CHECK(g_changes.empty() && flagstore::get(kNumber, &on) && !on && flagstore::get(kNumber + 2, &on) && !on);
    script_counts(kNumber, 4, 15);  // each game counts by itself
    CHECK(g_changes.empty() && flagstore::get(kNumber + 2, &on) && on);
    talk_counts(1055550200, 4, 15);  // no such block
    CHECK(g_changes.empty());
    reset(true);
    talk_counts(kNumber, 32, 0x80000001);
    CHECK(g_changes.size() == 2 && g_changes[1].flag == kNumber + 31 && g_changes[1].place == Place::Visited && pool_is_empty());
}

void hook() {
    reset(true);
    game_calls_set(kDoor, false);  // no change
    CHECK(g_changes.empty());
    game_calls_set(kDoor, true);
    game_calls_set(kDoor, true);
    CHECK(g_changes.size() == 1 && g_changes[0].flag == kDoor && g_changes[0].on &&
          g_changes[0].place == Place::Visited && !g_changes[0].packet);
    game_calls_set(1055550200, true);  // no such block
    CHECK(g_changes.size() == 1);
    const uint32_t kept = 1042360101, left = 1042360100;
    packet_1a(kept, true);
    packet_1a(left, true);
    CHECK(g_changes.size() == 2 && g_changes[1].packet == 0x1A && g_changes[1].flag == kept);
    game_calls_set(kDoor, false);
    CHECK(g_changes.size() == 3 && !g_changes[2].packet);
    // Packet 22's two calls of the setter: asked as the other packet is, and never "may our own game set it".
    CHECK(g_asked.size() == 2 && g_asked[1].flag == left && g_asked[1].on && g_asked[1].packet == 0x1A);
    g_asked.clear();
    packet_22_off(hooked_set(), kept);
    packet_22_on(hooked_set(), left);
    g_refused = kDoor;
    packet_22_on(hooked_set(), kDoor);
    g_refused = 0;
    bool left_on = true, door_on = false;
    CHECK(flagstore::get(left, &left_on) && !left_on && flagstore::get(kDoor, &door_on) && door_on);
    CHECK(g_changes.size() == 5 && g_changes[3].packet == 0x22 && g_changes[3].flag == kept && !g_changes[3].on && g_changes[4].packet == 0x22);
    CHECK(g_asked.size() == 3 && !g_asked[0].on && g_asked[1].on && g_asked[1].flag == left && g_asked[2].packet == 0x22);
    game_calls_set(left, true);  // our own game's
    game_calls_set(left, false);
    CHECK(g_asked.size() == 3 && g_changes.size() == 7 && !g_changes[6].packet);
    game_calls_set(kDoor, false);
    g_changes.resize(3);
    g_refused = kDoor;  // the game's own code may not set it; its packet may
    game_calls_set(kDoor, true);
    bool value = true;
    CHECK(g_changes.size() == 3 && flagstore::get(kDoor, &value) && !value);
    packet_1a(kDoor, true);
    CHECK(g_changes.size() == 4 && flagstore::get(kDoor, &value) && value);
    g_refused = 0;
}

// A guest's load. At home the game clears what is of the moment there; here the menu's flags alone go.
void own_place() {
    constexpr uint32_t kTable = 11102790, kSecondHalf = 10002802, kMark = 11102680;  // a boss's, each game's own; an event's end
    size_t n = 0;
    const uint32_t* const menu = flagtable::of_own_place(&n);
    CHECK(n == 41 && std::is_sorted(menu, menu + n) && std::adjacent_find(menu, menu + n) == menu + n);
    for (size_t i = 0; i < n; ++i) CHECK(flagtable::of(menu[i]).group == flagtable::kMachine && !flagtable::saved(menu[i]));
    CHECK(flagtable::of(kSecondHalf).group == flagtable::kMachine && !flagtable::saved(kSecondHalf));
    // Who lies down for Placidusax is there for themselves alone; that the fight has begun is told as ever.
    CHECK(std::binary_search(menu, menu + n, 13002834u) && !flagtable::of(13002834).game_sends);
    CHECK(!std::binary_search(menu, menu + n, 13002835u) && flagtable::of(13002835).group == flagtable::kMoment);
    const auto on = [](uint32_t flag) {
        bool value = false;
        return flagstore::get(flag, &value) && value;
    };
    const auto menu_on = [&] { return static_cast<int>(std::count_if(menu, menu + n, on)); };
    const auto stands = [&](bool guest) {
        reset(guest);
        std::vector<uint32_t> flags(menu, menu + n);
        flags.insert(flags.end(), {kSecondHalf, kMark});
        for (const uint32_t f : flags) {
            const uint32_t block = f / 1000;
            if (tree().count(block)) continue;
            pool_index(block);
            if (guest) visit(block); else tree()[block] = {1, pool_index(block)};
        }
        flags.push_back(kDoor);
        for (const uint32_t f : flags) game_calls_set(f, true);
        g_changes.clear();
        CHECK(menu_on() == 41);
    };
    for (const int which : {1, 3}) {
        stands(true);
        state() = which;
        const size_t told = g_packets.size();
        CHECK(flagstore::forget_own_place() == 41 && menu_on() == 0);
        // What the map's owner has just told of it stays, and what lasts. Nobody hears of it, and nothing goes into our own world.
        CHECK(on(kSecondHalf) && on(kMark) && on(kDoor) && g_changes.empty() && g_packets.size() == told && pool_is_empty());
        CHECK(flagstore::forget_own_place() == 0);
        game_calls_set(kTable, true);  // the load ends in the Roundtable: its script runs only now
        CHECK(on(kTable) && menu_on() == 1);
        CHECK(flagstore::forget_own_place() == 1 && !on(kTable));  // ... and in the next load we have left it
    }
    // A map whose flags are not there, and one whose flags are our own world's: left alone.
    stands(true);
    tree().erase(1054532);
    pool_index(11102);
    g_pool[size_t{pool_index(11102)} * 125 + flagtable::byte_of(kTable)] |= flagtable::bit_of(kTable);
    tree()[11102] = {1, pool_index(11102)};
    CHECK(flagstore::forget_own_place() == 38 && on(kTable) && menu_on() == 1);
    // The host's game clears for itself, also in the world of one of the game's people; at home likewise; a friend's in there is new.
    stands(false);
    CHECK(flagstore::forget_own_place() == 0 && menu_on() == 41);
    stands(true);
    role() = 3;
    CHECK(flagstore::forget_own_place() == 0 && menu_on() == 41);
    role() = 6;
    state() = 2;
    CHECK(flagstore::forget_own_place() == 0 && menu_on() == 41);
    stands(false);
    role() = 6;
    CHECK(flagstore::forget_own_place() == 0 && menu_on() == 41);
    reset(true);
}

// A guest's rest: every flag of the moment in the host's world goes, as the game has it at home. What is saved stays.
void a_rest() {
    // An ambush that has been sprung (90005250), its enemy's, a door on its way, the Roundtable's table, one of no map; first and last.
    constexpr uint32_t kGo[] = {1042372250, 1042372000, 1042372999, 1042373510, 1042375100, 11102790, 5000, 5999};
    // A door, a boss, a grace's, a talk's; a map's digits 0, 1, 4, 7, 8 and 9; and whose number only looks like one of the moment.
    constexpr uint32_t kStay[] = {kDoor, 1042368800, 1042371550, 1042374000, 1042377999, 1042379999, 9100, 2500, 3999, 76120, 65222};
    for (const uint32_t f : kGo) CHECK(!flagtable::saved(f));
    for (const uint32_t f : kStay) CHECK(flagtable::saved(f));
    const auto on = [](uint32_t flag) {
        bool value = false;
        return flagstore::get(flag, &value) && value;
    };
    constexpr int kAll = static_cast<int>(std::size(kGo));
    const auto go_on = [&] { return static_cast<int>(std::count_if(std::begin(kGo), std::end(kGo), on)); };
    const auto stands = [&](bool guest) {
        reset(guest);
        const auto put = [&](uint32_t f) {
            const uint32_t block = f / 1000;
            pool_index(block);
            if (!tree().count(block)) {
                if (guest) visit(block); else tree()[block] = {1, pool_index(block)};
            }
            game_calls_set(f, true);
        };
        for (const uint32_t f : kGo) put(f);
        for (const uint32_t f : kStay) put(f);
        g_changes.clear();
        CHECK(go_on() == kAll);
    };
    const auto all_stay = [&] { return std::all_of(std::begin(kStay), std::end(kStay), on); };
    for (const int which : {1, 3}) {
        stands(true);
        state() = which;
        const size_t told = g_packets.size();
        game_rests(g_man_ptr);
        CHECK(go_on() == kAll);  // the game's own does not reach them
        CHECK(flagstore::forget_the_moment() == kAll && go_on() == 0 && all_stay());
        CHECK(g_changes.empty() && g_packets.size() == told && pool_is_empty());  // nobody hears of it; our own world is as it was
        CHECK(flagstore::forget_the_moment() == 0);
        game_calls_set(1042372250, true);  // the scripts begin anew
        CHECK(on(1042372250) && go_on() == 1);
    }
    // One map alone, after a boss fight that was lost there: the others keep theirs, and what lasts stays.
    stands(true);
    const auto in_map = [&](uint32_t map) {
        return static_cast<int>(std::count_if(std::begin(kGo), std::end(kGo), [&](uint32_t f) { return on(f) && flagtable::of_map(f, map); }));
    };
    for (const uint32_t map : {0x3C2A2500u, 0x0B0A0000u}) {
        const int here = in_map(map), before = go_on();
        CHECK(here > 0 && flagstore::forget_the_moment_of(map) == here && in_map(map) == 0);
        CHECK(go_on() == before - here && all_stay() && pool_is_empty());
        CHECK(flagstore::forget_the_moment_of(map) == 0);
    }
    CHECK(flagstore::forget_the_moment_of(0x3C010100) == 0);
    // Which map a flag is of: a dungeon's, a small tile's of the open world, and the same in the big tiles that hold it.
    CHECK(flagtable::of_map(10002790, 0x0A000000) && !flagtable::of_map(10012790, 0x0A000000) && !flagtable::of_map(5000, 0x0A000000));
    CHECK(flagtable::of_map(1043362250, 0x3C2B2400) && !flagtable::of_map(1043372250, 0x3C2B2400) && !flagtable::of_map(2043362250, 0x3C2B2400));
    CHECK(flagtable::of_map(1252382250, 0x3C0D0902) && flagtable::of_map(1052382250, 0x3C1A1301) && !flagtable::of_map(1048382250, 0x3C0D0902));
    CHECK(flagtable::of_map(2048442250, 0x3D302C00) && !flagtable::of_map(1048442250, 0x3D302C00));
    // A map whose flags are our own world's in this visit: the game's own rest has that. And one that lies in neither place.
    stands(true);
    const uint32_t own[] = {11102};
    g_pool[size_t{pool_index(11102)} * 125 + flagtable::byte_of(11102790)] |= flagtable::bit_of(11102790);
    CHECK(flagstore::make_own(own, 1) == 1 && on(11102790));
    uint8_t elsewhere[125] = {};
    elsewhere[flagtable::byte_of(5000)] |= flagtable::bit_of(5000);
    tree()[5] = {2, reinterpret_cast<uintptr_t>(elsewhere)};
    CHECK(flagstore::forget_the_moment() == kAll - 3 && on(11102790) && on(5000) && go_on() == 2 && all_stay());
    game_rests(g_man_ptr);
    CHECK(!on(11102790));
    // A tree that is not as it was read: nothing.
    for (const uintptr_t count_at : {uintptr_t{0x40}, uintptr_t{0x160}}) {
        stands(true);
        size_t& count = *reinterpret_cast<size_t*>(g_man + count_at);
        for (const int wrong : {-1, 1}) {
            count += wrong;
            CHECK(flagstore::forget_the_moment() == 0);
            count -= wrong;
        }
        CHECK(go_on() == kAll);
    }
    // The host's game clears for itself; at home, and in the world of one of the game's people, nobody asks.
    stands(false);
    CHECK(flagstore::forget_the_moment() == 0 && go_on() == kAll);
    game_rests(g_man_ptr);
    CHECK(go_on() == 0 && all_stay());
    stands(true);
    role() = 3;
    CHECK(flagstore::forget_the_moment() == 0);
    role() = 6;
    for (const int which : {0, 2}) {
        state() = which;
        CHECK(flagstore::forget_the_moment() == 0);
    }
    state() = 1;
    fake::on() = 0;  // no session
    CHECK(flagstore::forget_the_moment() == 0 && go_on() == kAll);
    reset(true);
}

// An ending that has waited is asked for again: the six flags that the game acts on, in our own world, and the answer is
// whether it is on now.
void asking() {
    for (const bool visit_too : {false, true}) {
        reset(visit_too);
        for (uint32_t block : {0u, 9u, 3u}) {
            tree()[block] = {1, pool_index(block)};
            if (visit_too) visit(block);
        }
        for (uint32_t f = 0; f < 60; ++f) {
            const bool one = (f >= 20 && f <= 24) || f == 30;
            bool on = false;
            CHECK(flagstore::ask_for_ending(f) == (one && !visit_too));
            CHECK(!flagstore::get(f, &on) || on == (one && !visit_too));
        }
        CHECK(!flagstore::ask_for_ending(9400) && !flagstore::ask_for_ending(3001));
    }
    reset(false);
    CHECK(!flagstore::ask_for_ending(20));  // no such block
    tree()[0] = {1, pool_index(0)};
    g_refused = 20;
    CHECK(!flagstore::ask_for_ending(20) && flagstore::ask_for_ending(21));
    g_refused = 0;

    // The yes to the next journey is taken back: that flag alone, and in our own world's flags alone.
    for (const bool visit_too : {false, true}) {
        reset(visit_too);
        bool on = false;
        CHECK(!flagstore::take_back_yes());  // no such block
        tree()[3] = {1, pool_index(3)};
        if (visit_too) visit(3);
        CHECK(!flagstore::take_back_yes());  // it is off
        for (uint32_t f = 3000; f < 3003; ++f) game_calls_set(f, true);
        g_changes.clear();
        CHECK(flagstore::take_back_yes() == !visit_too);
        for (uint32_t f = 3000; f < 3003; ++f) CHECK(flagstore::get(f, &on) && on == (visit_too || f != 3001));
        CHECK(visit_too ? g_changes.empty() : g_changes.size() == 1 && !g_changes[0].to_everyone && !g_changes[0].on);
        CHECK(!flagstore::take_back_yes());
    }
    // In a visit not even where that block is still our own: no yes of a guest's is held here.
    reset(true);
    tree()[3] = {1, pool_index(3)};
    game_calls_set(3001, true);
    bool on = false;
    CHECK(!flagstore::take_back_yes() && flagstore::get(3001, &on) && on);
}

// What the hook tells of a flag that is about to be set in the visited world, and by whom.
std::vector<flagstore::Setting> g_settings;
void on_setting(const flagstore::Setting& s) { g_settings.push_back(s); }
// A number that a talk counts in: what is announced before is what is written then. A guest's home goes by it.
void number_announced() {
    constexpr uint32_t kNumber = 10009700;
    for (uint32_t was = 0; was < 16; ++was) {
        for (uint32_t is = 0; is < 16; ++is) {
            reset(true);
            script_counts(kNumber, 4, was);
            g_settings.clear();
            talk_counts(kNumber, 4, is);
            CHECK(g_settings.size() == g_changes.size());
            for (size_t i = 0; i < g_settings.size() && i < g_changes.size(); ++i) {
                CHECK(g_settings[i].flag == g_changes[i].flag && g_settings[i].on == g_changes[i].on && g_settings[i].was != g_settings[i].on);
                CHECK(g_settings[i].on == ((is >> (g_settings[i].flag - kNumber) & 1) != 0));
            }
        }
    }
}
void before_it_is_set() {
    reset(true);
    tree()[7] = {1, pool_index(7)};  // a block that is our own in the visit
    g_settings.clear();
    game_calls_set(kDoor, true);
    game_calls_set(kDoor, true);  // no change: told all the same
    talk_sets(kDoor, false);
    object_sets(kDoor, true);
    using By = flagstore::By;
    CHECK(g_settings.size() == 4);
    if (g_settings.size() == 4) {
        CHECK(g_settings[0].flag == kDoor && g_settings[0].on && !g_settings[0].was && g_settings[0].by == By::Other);
        CHECK(g_settings[1].on && g_settings[1].was && !g_settings[2].on && g_settings[2].was && !g_settings[3].was);
        CHECK(g_settings[2].by == By::Talk && g_settings[3].by == By::Object);
    }
    game_calls_set(7000, true);   // our own world's
    packet_1a(kDoor, false);      // another game's
    g_refused = kDoor;
    game_calls_set(kDoor, true);  // refused
    g_refused = 0;
    game_calls_set(5000000, true);  // no such block
    CHECK(g_settings.size() == 4);
    reset(false);  // no visit
    game_calls_set(kDoor, true);
    CHECK(g_settings.size() == 4);
}

// The one way home: into our own world alone, and nobody hears of it.
void home_way() {
    const uint32_t block = kDoor / 1000;
    const auto fresh = [&](int game_role) {
        reset(true);
        for (uint32_t b : {block, 3u, 0u, 9u, 10009u}) {
            tree()[b] = {1, pool_index(b)};
            visit(b);
        }
        role() = game_role;
        g_settings.clear();
        g_packets.clear();
        g_changes.clear();
    };
    const char* why = "";
    bool on = false;
    const auto refused = [&](uint32_t flag, const char* reason) {
        const std::vector<uint8_t> before = g_pool;
        why = "";
        const bool no = !flagstore::write_home(flag, true, &why) && std::strstr(why, reason) && g_pool == before;
        if (!no) std::printf("   %u: \"%s\", not \"%s\"\n", flag, why, reason);
        return no;
    };
    fresh(6);
    for (const bool value : {true, false, true}) {
        CHECK(flagstore::write_home(kDoor, value, &why));
        CHECK(flagstore::get_home(kDoor, &on) && on == value && flagstore::get_visited(kDoor, &on) && !on);
        CHECK(tree()[block].type == 2);
    }
    CHECK(g_packets.empty() && g_changes.empty() && g_settings.empty());
    CHECK(flagstore::write_home(3260, true, &why) && flagstore::write_home(9101, true, &why) &&
          flagstore::write_home(10009302, true, &why));  // a person's, a boss, what somebody remembers
    // The kinds of flags that never go home.
    for (uint32_t f : {20u, 118u, 300u, 101u, 3278u, 9400u, 10009999u}) CHECK(refused(f, "not a flag that goes home"));
    tree().erase(block);
    CHECK(refused(kDoor, "no such block") && !flagstore::get_home(kDoor, &on) && !flagstore::get_visited(kDoor, &on));
    tree()[block] = {1, pool_index(block)};
    CHECK(refused(kDoor, "own world's in this visit") && !flagstore::get_visited(kDoor, &on));
    constexpr uint32_t kMark = 7625;  // the player's own, in a block that stays theirs: there is one value
    CHECK(flagtable::of(kMark).group == flagtable::kOwn);
    if (!tree().count(7)) tree()[7] = {1, pool_index(7)};
    CHECK(tree()[7].type == 1);
    for (const bool value : {true, false}) CHECK(flagstore::write_home(kMark, value, &why) && flagstore::taken(kMark) == value);
    for (const int game_role : {0, 3}) {
        fresh(game_role);
        CHECK(refused(kDoor, "no guest"));
    }
    fresh(6);
    CHECK(flagstore::write_home(kDoor, true, &why));
    state() = 0;  // 5D20C0: and every block is our own world's again
    for (auto& [b, slot] : tree()) slot = {1, pool_index(b)};
    CHECK(refused(3260, "are our own world's") && !flagstore::get_visited(kDoor, &on));
    CHECK(flagstore::get_home(kDoor, &on) && on);  // this can be read at any time
    fresh(6);
    {
        flagstore::Received r(flagstore::Received::As::Guest);
        CHECK(refused(kDoor, "are being written"));
    }
    CHECK(flagstore::write_home(kDoor, true, &why) && !flagstore::alarm());
    // The game's function does something else than it should: the alarm, and nothing more after it.
    for (int broken = 1; broken <= 3; ++broken) {
        fresh(6);
        g_own_set_broken = broken;
        const int errors = g_errors;
        CHECK(!flagstore::write_home(kDoor, true, &why) && flagstore::alarm() && g_errors == errors + 1);
        g_own_set_broken = 0;
        fresh(6);
        CHECK(refused(kDoor, "after an alarm"));
        flagstore::g_alarm = false;
    }
}

void packets() {
    reset(true);
    std::vector<uint32_t> d(4 + 3 * 1, 0);
    std::vector<uint8_t> data(16 + 3 * 129);
    const uint32_t head[] = {0x45464E49, 2, 3, 125};
    std::memcpy(data.data(), head, 16);
    const uint32_t ids[] = {4, 0, 70};
    for (int i = 0; i < 3; ++i) std::memcpy(data.data() + 16 + i * 129, &ids[i], 4);
    const uint32_t size = static_cast<uint32_t>(data.size());
    const std::vector<uint32_t> blocks = flagstore::blocks_of_packet(data.data(), size);
    CHECK((blocks == std::vector<uint32_t>{1042364, 1042360}));
    CHECK(flagstore::blocks_of_packet(data.data(), size - 1).empty());
    CHECK(flagstore::blocks_of_packet(data.data(), 8).empty() && flagstore::blocks_of_packet(nullptr, size).empty());
    data[0] = 0;
    CHECK(flagstore::blocks_of_packet(data.data(), size).empty());
}

void the_alarm() {
    // The game's own write of a flag of our world, from another thread in the same moment: no alarm.
    reset(true);
    const uint32_t own[] = {1042367};
    flagstore::make_own(own, 1);
    {
        Received r(Received::As::Guest);
        std::thread([] { game_calls_set(1042367300, true); }).join();
        CHECK(r.write(kDoor, true));
    }
    CHECK(!flagstore::alarm());
    // A byte of our own world changes under a write: the alarm, and nothing more is written.
    const int before = g_errors;
    g_astray = true;
    {
        Received r(Received::As::Guest);
        r.write(kDoor, false);
    }
    g_astray = false;
    CHECK(flagstore::alarm() && g_errors == before + 1);
    Received r(Received::As::Guest);
    CHECK(!r.write(kDoor, true) && std::strcmp(r.why(), "after an alarm nothing is written") == 0);
    visit(11102);
    game_calls_set(11102790, true);
    CHECK(flagstore::forget_the_moment() == 0);
}

}  // namespace

int main() {
    set_up();
    addr::kFlagBlockOfIndex = site(&game_block_of);
    {
        reset(true);
        Received r(Received::As::Guest);
        CHECK(!r.write(kDoor, true) && std::strcmp(r.why(), "the hook is not in") == 0);
    }
    // A hook that does not go in: the co-op hears it, and the log says which.
    g_no_hook = "kSetEventFlag";
    CHECK(!flagstore::install(&on_changed, &leave_out, &refuse) && g_last_error_line.find("HOOK NOT IN: kSetEventFlag") != std::string::npos);
    g_no_hook = "";
    CHECK(flagstore::install(&on_changed, &leave_out, &refuse, &on_setting));
    who_sets();
    number_announced();
    guest();
    fight();
    host();
    hook();
    own_place();
    a_rest();
    alone();
    counted();
    healed();
    asking();
    before_it_is_set();
    home_way();
    packets();
    the_alarm();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "flagstore: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
