// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the giver and of the gifts for everybody at the game's side (src/er/coop/handout.cpp): the calls of a talk and
// of a script that give a lot or a gesture, what is told of them, and what our own game is asked to give, over a flag manager in
// the game's layout. The list itself is gifts_test.cpp's. Built by build_flag_test.bat.
#include "../../src/er/coop/flagstore.cpp"

#include "../../src/er/coop/handout.cpp"
#include "fakeflags.h"

#include <string>
#include <type_traits>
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
std::vector<std::vector<uint8_t>> g_sent;
bool g_standing = true, g_trip = false, g_cutscene = false, g_in_game = true;
double g_now = 100;
std::wstring g_name = L"One";
int g_place = 0;  // in the save file
}  // namespace
namespace coop::session {
void add_part(const Part& part) { g_part = part; }
bool send(uint64_t to, const void* data, uint32_t size) {
    CHECK(to == 0);
    const auto* const p = static_cast<const uint8_t*>(data);
    g_sent.emplace_back(p, p + size);
    return true;
}
}  // namespace coop::session
namespace coop::invaderside {
bool g_visits = false;
bool visits() { return g_visits; }
}  // namespace coop::invaderside
namespace coop::game {
double now() { return g_now; }
bool standing() { return g_standing; }
bool on_trip() { return g_trip; }
bool in_game() { return g_in_game; }
std::wstring own_character() { return g_name.empty() ? g_name : std::to_wstring(g_place) + g_name; }
}  // namespace coop::game

namespace {
using session::Role;

// ---------------------------------------------------------------- the game
// Lots: two rows with a mark each; one row; an exchange, without; one that has marks for a part of it only; Millicent's two
// rewards, which exclude each other.
constexpr uint32_t kPair = 106700, kOne = 101740, kExchange = 100100, kMixed = 100300, kWith = 104800, kAgainst = 103220;
const std::map<uint32_t, uint32_t> kRows = {{kPair, 400020}, {kPair + 1, 400021}, {kOne, 400174}, {kExchange, 0},
                                            {kMixed, 400300}, {kMixed + 1, 0}, {kWith, 400480}, {kAgainst, 400323}};
// And what enemies carry: a row by chance, and after it what falls once, two things with one mark. One number is in both tables.
constexpr uint32_t kChance = 449020000, kFalls = kChance + 1;
const std::map<uint32_t, uint32_t> kEnemyRows = {{kChance, 0}, {kFalls, 400798}, {kFalls + 1, 400798}, {kOne, 400799}};
const std::map<uint32_t, uint32_t>& table_of(uint8_t map) { return map ? kRows : kEnemyRows; }
std::map<uint32_t, std::vector<uint8_t>> g_rows;
struct RowOut {
    uint32_t id, kind;
    uintptr_t row;
};
void* lot_row(void* out, uint32_t lot, uint8_t map, int none) {
    CHECK(map <= 1 && none == -1);
    const auto it = table_of(map).find(lot);
    if (it != table_of(map).end()) {
        std::vector<uint8_t>& row = g_rows[lot];
        row.assign(0x98, 0);
        std::memcpy(row.data() + 0x80, &it->second, 4);
        *static_cast<RowOut*>(out) = {lot, map, at(row.data())};
    }
    return out;
}

uintptr_t g_items = 7, g_items_ptr = at(&g_items);
struct Roll {
    uint32_t lot, table;
};
// Its fourth is the item discovery, a float in xmm3 (56423B; 5580A4 stores it).
void* lot_roll(void* out, uint32_t lot, uint8_t table, float discovery, uint8_t e) {
    CHECK(discovery == 1.25f && e == 0);
    *static_cast<Roll*>(out) = {lot, table};
    return out;
}
// (A hook that took the discovery for a whole number worked by luck: nothing between its entry and the call on used xmm3.)
static_assert(std::is_same_v<decltype(&handout::hk_award_roll), decltype(&lot_roll)>);
int g_shown = 0;         // item boxes, with anything in them
int g_enemys = 0;        // ... of an enemy's lot, by both of the award's looks
uintptr_t g_broken = 0;  // the game's function writes there, and crashes
bool g_mute = false;     // it does nothing
void game_award(uintptr_t man, uint32_t lot, uint32_t c, uint32_t d) {
    CHECK(man == at(&g_items) && c == 4 && d == 2);
    if (g_broken) *reinterpret_cast<volatile int*>(g_broken) = 1;
    if (g_mute) return;
    // Both with the number of ItemLotParam_map in the code (56423E, 5643DB).
    Roll roll{};
    RowOut row{0, 1, 0};
    call_at(addr::kAwardRollCall, &lot_roll, &roll, lot, 1, 1.25f, 0);
    call_at(addr::kAwardRowCall, &lot_row, &row, lot, 1, -1);
    CHECK(roll.table == row.kind);
    g_enemys += roll.table == 0;
    const std::map<uint32_t, uint32_t>& rows = table_of(static_cast<uint8_t>(roll.table));
    bool any = false;
    for (auto it = rows.find(lot); it != rows.end() && it->first == lot; ++it, ++lot) {
        if (it->second && flagstore::taken(it->second)) continue;
        any = true;
        if (it->second) flagstore::mark_taken(it->second, nullptr);
    }
    g_shown += any;
}
std::vector<int> g_gestures;
void game_gesture(int gesture) { g_gestures.push_back(gesture); }
bool game_cutscene() { return g_cutscene; }

uint8_t g_code[5];
uintptr_t g_emk[0x140 / 8];
uintptr_t g_emk_ptr = at(g_emk);
void script_gives_gesture(uint32_t event, int gesture) {
    uint8_t e[0x100] = {};
    std::memcpy(e + 0x30, &event, 4);
    g_emk[0x120 / 8] = at(e);
    call_at(addr::kScriptGestureCall, &game_gesture, gesture);
    g_emk[0x120 / 8] = 0;
}
// The talks' commands: 104 gives a lot, 131 a gesture (EA87F0).
struct Gives {
    bool gesture;
    uint32_t id;
};
uintptr_t a_talk(uintptr_t, uintptr_t command) {
    const Gives& g = *reinterpret_cast<const Gives*>(command);
    if (g.gesture) {
        call_at(addr::kTalkGestureCall, &game_gesture, g.id);
    } else {
        call_at(addr::kTalkLotCall, &game_award, g_items_ptr, g.id, 4, 2);
    }
    return 77;
}
constexpr uint32_t kTalk = 316002000;
void talk_gives(bool gesture, uint32_t id) {
    alignas(8) uint8_t owner[0x28] = {};
    std::memcpy(owner + 0x20, &kTalk, 4);
    const uintptr_t talk[2] = {0, at(owner)};
    const Gives g{gesture, id};
    call(&a_talk, at(talk), at(&g));
}

std::vector<uint8_t> g_world_man(0x1E520);
uintptr_t g_world_ptr = at(g_world_man.data());
alignas(8) uint8_t g_chr[0x198], g_data[0x140];
uintptr_t g_modules = at(g_data);
void health(int hp) { std::memcpy(g_data + 0x138, &hp, 4); }

void set_game() {
    set_up();
    const uintptr_t chr = at(g_chr), modules = at(&g_modules);
    std::memcpy(g_world_man.data() + 0x1E508, &chr, 8);
    std::memcpy(g_chr + 0x190, &modules, 8);
    health(500);
    addr::kWorldChrMan = site(&g_world_ptr);
    addr::kMapItemMan = site(&g_items_ptr);
    addr::kCSEmkSystem = site(&g_emk_ptr);
    addr::kLotRow = site(&lot_row);
    addr::kCutscenePlays = site(&game_cutscene);
    addr::kAwardLot = site(&game_award, "kAwardLot");
    addr::kAwardGesture = site(&game_gesture, "kAwardGesture");
    addr::kTalkLotCall = site(&g_code[0], "kTalkLotCall");
    addr::kTalkGestureCall = site(&g_code[1], "kTalkGestureCall");
    addr::kScriptGestureCall = site(&g_code[2], "kScriptGestureCall");
    addr::kLotRoll = site(&lot_roll);
    addr::kAwardRollCall = site(&g_code[3], "kAwardRollCall");
    addr::kAwardRowCall = site(&g_code[4], "kAwardRowCall");
    addr::kTalkDoes = site(&a_talk, "kTalkDoes");
}

const uint32_t kBlocks[] = {7, 60, 400};
void own_world() {
    state() = 0;
    for (const uint32_t b : kBlocks) tree()[b] = {1, pool_index(b)};
}
void others_world() {
    state() = 1;
    for (const uint32_t b : kBlocks) visit(b);
}
std::vector<uint32_t> g_given;  // what on_given has said
void new_story() {              // nobody has anything
    std::fill(g_pool.begin(), g_pool.end(), uint8_t{0});
    g_gestures.clear();
    g_sent.clear();
    g_given.clear();
    g_shown = 0;
}
handout::GiftMsg sent(size_t i) {
    handout::GiftMsg m{};
    if (i < g_sent.size() && g_sent[i].size() == sizeof(m)) std::memcpy(&m, g_sent[i].data(), sizeof(m));
    return m;
}
bool is(const handout::GiftMsg& m, uint8_t kind, uint32_t id, uint32_t by) {
    return m.h.type == protocol::kGifts && m.kind == kind && m.id == id && m.by == by;
}
void told(uint8_t kind, uint32_t id) {
    const handout::GiftMsg m{{protocol::kMagic, protocol::kGifts}, kind, id, 1};
    g_part.message(5, protocol::kGifts, reinterpret_cast<const uint8_t*>(&m), sizeof(m));
}
void ticks(int n = 3) {
    for (int i = 0; i < n; ++i) handout::tick();
}

// ---------------------------------------------------------------- the tests
void hooks() {
    for (const char* name : {"kTalkLotCall", "kTalkGestureCall", "kScriptGestureCall"}) {
        g_no_hook = name;
        CHECK(!handout::install());
        CHECK(g_last_error_line.find(std::string("HOOK NOT IN: ") + name) != std::string::npos);
        CHECK(g_calls.size() == 4);  // the other ways work
        g_no_hook = "";
        g_calls.clear();
    }
    // Without both of the award's calls no enemy's lot is asked for: it would roll the other table's lot of that number.
    own_world();
    for (const char* name : {"kAwardRollCall", "kAwardRowCall"}) {
        new_story();
        g_no_hook = name;
        CHECK(!handout::install() && g_last_error_line.find(std::string("HOOK NOT IN: ") + name) != std::string::npos);
        g_no_hook = "";
        g_errors = 0;
        handout::give(kOne, "a test", handout::Table::Enemy);
        ticks();
        CHECK(g_shown == 0 && !handout::has(kOne) && !handout::has(kOne, handout::Table::Enemy) && g_errors == 2);
        g_calls.clear();
    }
    new_story();
    CHECK(handout::install() && g_calls.size() == 5);
    CHECK(!g_part.invaders && g_part.first == protocol::kGifts && g_part.last == protocol::kGifts);
    CHECK(flagstore::install([](const flagstore::Changed&) {}, [](uint32_t, bool, uint8_t) { return false; },
                             [](uint32_t, bool) { return false; }));
    handout::on_given([](uint32_t lot) {
        CHECK(handout::has(lot));
        g_given.push_back(lot);
    });
}

void we_give(Role role) {
    new_story();
    role == Role::Host ? own_world() : others_world();
    g_part.begin(role, 1);
    talk_gives(false, kPair);
    CHECK(g_shown == 1 && flagstore::taken(400020) && g_sent.empty());  // the game's own, as before; told from the tick
    ticks();
    CHECK(g_sent.size() == 1 && is(sent(0), 0, kPair, kTalk));
    // The one who talks has had it: the others may not.
    talk_gives(false, kPair);
    ticks();
    CHECK(g_shown == 1 && g_sent.size() == 2);
    // An exchange is between two; so is a lot that has a mark for a part of it.
    g_sent.clear();
    talk_gives(false, kExchange);
    talk_gives(false, kMixed);
    ticks();
    CHECK(g_shown == 3 && g_sent.empty());
    // Gestures: of a talk every one that has a flag, of a script those of the table.
    talk_gives(true, 41);
    talk_gives(true, 7);
    script_gives_gesture(1420, 114);
    script_gives_gesture(701, 1);
    ticks();
    CHECK(g_gestures == (std::vector<int>{41, 7, 114, 1}));
    CHECK(g_sent.size() == 2 && is(sent(0), 1, 41, kTalk) && is(sent(1), 1, 114, 1420));
    // Lots of scripts.
    g_sent.clear();
    handout::by_script(4930, kPair);
    handout::by_script(1100, kPair);
    handout::by_script(90005860, kPair);
    ticks();
    CHECK(g_sent.size() == 1 && is(sent(0), 0, kPair, 4930));
    // What a module of ours passes on.
    g_sent.clear();
    handout::tell(kOne, 5);
    handout::tell(kExchange, 5);
    handout::tell_gesture(41, 5);
    ticks();
    CHECK(g_sent.size() == 2 && is(sent(0), 0, kOne, 5) && is(sent(1), 1, 41, 5));
    CHECK(g_given.empty());  // nobody asked for any of these
    g_sent.clear();
    talk_gives(false, kOne);
    g_part.end();
    ticks();
    CHECK(g_sent.empty());  // the session is over: there is nobody
}

// An invader in the host's world: no talk and no script gives them anything, and what their own journey owes them waits.
void an_invader() {
    new_story();
    others_world();
    invaderside::g_visits = true;
    handout::give(kOne, "a test");
    talk_gives(false, kPair);
    talk_gives(true, 41);
    script_gives_gesture(1420, 114);
    ticks();
    CHECK(g_shown == 0 && g_gestures.empty() && g_sent.empty() && g_given.empty());
    invaderside::g_visits = false;
    own_world();
    ticks();
    CHECK(g_shown == 1 && handout::has(kOne) && !handout::has(kPair));
}

void nobody_to_tell() {
    new_story();
    own_world();
    for (const Role role : {Role::None, Role::Invader}) {
        if (role != Role::None) g_part.begin(role, 1);
        talk_gives(false, kPair);
        talk_gives(true, 41);
        script_gives_gesture(1420, 114);
        handout::by_script(4930, kPair);
        ticks();
        CHECK(g_sent.empty());
        if (role != Role::None) g_part.end();
    }
    CHECK(g_shown == 1 && g_gestures.size() == 4);
    // A guest who has been let in and still stands in their own world gives there.
    g_part.begin(Role::Guest, 1);
    talk_gives(false, kOne);
    ticks();
    CHECK(g_sent.empty() && g_shown == 2);
    g_part.end();
}

void we_get(Role role) {
    new_story();
    role == Role::Host ? own_world() : others_world();
    g_part.begin(role, 1);
    CHECK(!handout::has(kPair) && handout::can_take());
    told(0, kPair);
    told(0, kPair);
    told(1, 41);
    handout::tick();
    CHECK(g_shown == 1 && g_gestures.empty());  // one a frame, in order
    ticks();
    CHECK(g_shown == 1 && g_gestures == std::vector<int>{41});
    CHECK(flagstore::taken(400020) && flagstore::taken(400021) && flagstore::taken(60819));
    CHECK(g_sent.empty());  // what we were given because it was told is not told again
    CHECK(g_given == std::vector<uint32_t>{kPair} && handout::has(kPair));
    told(0, kPair);
    told(1, 41);
    ticks();
    CHECK(g_shown == 1 && g_gestures.size() == 1 && g_given.size() == 2);  // never twice
    handout::give_gesture(41, "a test");
    handout::give_gesture(90, "a test");
    ticks();
    CHECK(g_gestures == (std::vector<int>{41, 90}) && flagstore::taken(60832));
    // Nothing without a mark, and no gesture that nobody knows.
    g_errors = 0;
    for (const uint32_t lot : {kExchange, kMixed, 999u}) told(0, lot);
    told(1, 7);
    told(2, 5);
    told(3, 5);  // (no kind of gift)
    ticks();
    CHECK(g_errors == 5 && g_shown == 1 && g_gestures.size() == 2);
    CHECK(!handout::has(kExchange) && !handout::has(999));
    // Cut off.
    const handout::GiftMsg m{{protocol::kMagic, protocol::kGifts}, 0, kOne, 1};
    g_part.message(5, protocol::kGifts, reinterpret_cast<const uint8_t*>(&m), sizeof(m) - 1);
    ticks();
    CHECK(g_shown == 1);
    g_part.end();
}

void it_waits(Role role) {
    role == Role::Guest ? others_world() : own_world();
    if (role != Role::None) g_part.begin(role, 1);
    for (int what = 0; what < 5; ++what) {
        new_story();
        const auto keeps = [what](bool yes) {
            if (what == 0) g_trip = yes;
            if (what == 1) g_cutscene = yes;
            if (what == 2) g_standing = !yes;
            if (what == 3) health(yes ? 0 : 1);
            if (what == 4) g_now += yes ? 0 : 31;
        };
        if (what == 4) handout::command({"gift", "wait", "30"});
        keeps(true);
        CHECK(!handout::can_take());
        handout::give(kOne, "a test");
        handout::give(kOne, "a test");
        ticks();
        CHECK(!g_shown && !handout::has(kOne) && g_given.empty());
        keeps(false);
        CHECK(handout::can_take());
        ticks();
        CHECK(g_shown == 1 && handout::has(kOne) && g_given == std::vector<uint32_t>{kOne} && g_sent.empty());
        handout::give(kOne, "a test");
        ticks();
        CHECK(g_shown == 1 && g_given.size() == 2);
    }
    health(500);
    if (role != Role::None) g_part.end();
}

// What an enemy carries: the row that always falls, once, and neither the row by chance nor the other table's lot of that number.
void an_enemys_lot() {
    using handout::Table;
    const Role roles[] = {Role::None, Role::Host, Role::Guest};
    for (const Role role : roles) {
        new_story();
        role == Role::Guest ? others_world() : own_world();
        if (role != Role::None) g_part.begin(role, 1);
        g_enemys = g_errors = 0;
        CHECK(handout::marks(kFalls, Table::Enemy) == (std::vector<uint32_t>{400798, 400798}) && handout::marks(kFalls).empty());
        CHECK(handout::marks(kChance, Table::Enemy).empty() && handout::marks(kOne) == std::vector<uint32_t>{400174});
        handout::give(kFalls, "a test", Table::Enemy);
        handout::give(kFalls, "a test", Table::Enemy);
        CHECK(!handout::has(kFalls, Table::Enemy));
        ticks();
        CHECK(g_shown == 1 && g_enemys == 1 && handout::has(kFalls, Table::Enemy) && flagstore::taken(400798));
        handout::give(kFalls, "a test", Table::Enemy);
        ticks();
        CHECK(g_shown == 1 && g_enemys == 1);  // never a second time
        handout::give(kOne, "a test", Table::Enemy);
        ticks();
        CHECK(g_enemys == 2 && flagstore::taken(400799) && !handout::has(kOne) && !flagstore::taken(400174));
        handout::give(kOne, "a test");  // and the award knows its own table again
        ticks();
        CHECK(g_shown == 3 && g_enemys == 2 && handout::has(kOne) && g_errors == 0);
        CHECK(g_given == std::vector<uint32_t>{kOne} && g_sent.empty());  // (what waits for a thing of the world asks for that alone)
        handout::give(kChance, "a test", Table::Enemy);
        ticks();
        CHECK(g_errors == 1 && g_shown == 3);  // rolled by chance: nobody could say whether they have had it
        if (role != Role::None) g_part.end();
    }
    // The game's function crashes in it: the next lot is the world's again.
    new_story();
    own_world();
    g_broken = 8;
    g_errors = 0;
    handout::give(kFalls, "a test", Table::Enemy);
    ticks();
    g_broken = 0;
    CHECK(g_errors == 2 && g_shown == 0);
    g_enemys = 0;
    talk_gives(false, kOne);  // the game's own call of the award
    CHECK(g_shown == 1 && g_enemys == 0 && handout::has(kOne));
    // No message brings one, and none tells of one.
    told(3, kFalls);
    ticks();
    CHECK(g_shown == 1);
    handout::command({"gift", "enemy", std::to_string(kFalls)});
    handout::command({"gift", "told", "enemy", std::to_string(kFalls)});
    ticks();
    CHECK(g_shown == 2 && g_enemys == 1 && g_sent.empty());
}

// One row of two is theirs already, from wherever: the other one is still given.
void a_part_of_it() {
    new_story();
    own_world();
    flagstore::mark_taken(400020, nullptr);
    CHECK(!handout::has(kPair));
    handout::give(kPair, "a test");
    ticks();
    CHECK(g_shown == 1 && handout::has(kPair) && flagstore::taken(400021));
}

void one_of_two() {
    new_story();
    others_world();
    g_part.begin(Role::Guest, 1);
    // Both told: the first is theirs, the other never.
    told(0, kWith);
    told(0, kAgainst);
    ticks();
    CHECK(g_shown == 1 && handout::has(kWith) && !handout::has(kAgainst) && g_given == std::vector<uint32_t>{kWith});
    handout::give(kAgainst, "a test");
    ticks();
    CHECK(g_shown == 1 && !handout::has(kAgainst));
    // Nor by a talk or a script of our own in another's world; the others are told all the same.
    CHECK(handout::withheld(90005774, kAgainst) && !handout::withheld(90005774, kWith) && !handout::withheld(90005774, kOne));
    CHECK(!handout::withheld(90005750, kAgainst));  // what they pick up themselves is no gift
    talk_gives(false, kAgainst);
    ticks();
    CHECK(g_shown == 1 && !handout::has(kAgainst) && g_sent.size() == 1 && is(sent(0), 0, kAgainst, kTalk));
    g_part.end();
    // At home the talks are the game's own, until the end of the visit has shut the other side.
    own_world();
    CHECK(!handout::withheld(90005774, kAgainst));
    handout::only_say(true);  // TestNoHomeWrites
    const std::vector<uint8_t> before = g_pool;
    handout::shut_other_sides();
    CHECK(g_pool == before && !handout::withheld(90005774, kAgainst));
    handout::only_say(false);
    handout::shut_other_sides();
    CHECK(handout::withheld(90005774, kAgainst) && !handout::withheld(90005774, kWith));
    CHECK(flagstore::taken(400323) && !handout::has(kAgainst) && handout::has(kWith));
    talk_gives(false, kAgainst);
    CHECK(g_shown == 1);
    // The host has it so: what is shut is told to nobody as had (takehome.cpp asks has()).
    new_story();
    talk_gives(false, kAgainst);
    CHECK(g_shown == 1 && handout::has(kAgainst));  // another story, another choice
    // One that comes home with the player, after the visit's end, shuts the other side too.
    new_story();
    others_world();
    g_part.begin(Role::Guest, 1);
    health(0);
    told(0, kAgainst);
    ticks();
    g_part.end();
    handout::shut_other_sides();
    CHECK(!flagstore::taken(400480));
    own_world();
    health(500);
    ticks();
    CHECK(g_shown == 1 && handout::has(kAgainst) && flagstore::taken(400480) && !handout::has(kWith));
    // How Millicent's last fight went: one of two words, and it is no thing.
    new_story();
    others_world();
    g_part.begin(Role::Guest, 1);
    told(2, 7611);
    told(2, 7610);
    told(2, 7612);
    ticks();
    CHECK(flagstore::taken(7611) && !flagstore::taken(7610) && !flagstore::taken(7612) && g_shown == 0 && g_given.empty());
    told(3, 7610);
    g_part.end();
    new_story();
    own_world();
    g_part.begin(Role::Host, 1);
    handout::tell_mark(7610, 4180);
    ticks();
    CHECK(g_sent.size() == 1 && is(sent(0), 2, 7610, 4180));
    g_part.end();
}

void the_way_home() {
    new_story();
    others_world();
    g_part.begin(Role::Guest, 1);
    health(0);
    told(0, kOne);
    handout::give(kPair, "a test");
    ticks();
    g_part.end();
    health(500);
    ticks();
    CHECK(!g_shown);  // the session is over, and this is still the host's world
    own_world();
    ticks();
    CHECK(g_shown == 2 && handout::has(kOne) && handout::has(kPair));
    // An invader's game keeps no marks of what it is given there: at home, then.
    new_story();
    others_world();
    g_part.begin(Role::Invader, 1);
    handout::give(kOne, "a test");
    ticks();
    CHECK(!g_shown && !handout::can_take());
    g_part.end();
    own_world();
    ticks();
    CHECK(g_shown == 1);
    // The title screen, and the same character again: it waits. Another one gets nothing that was the last one's.
    new_story();
    g_standing = false;
    handout::give(kOne, "a test");
    ticks();
    g_in_game = false;
    g_name = L"Two";  // whatever stands there on the title screen
    ticks();
    g_in_game = true;
    g_name = L"";
    ticks();
    g_name = L"One";
    ticks();
    g_standing = true;
    ticks();
    CHECK(g_shown == 1);
    new_story();
    g_standing = false;
    handout::give(kOne, "a test");
    ticks();
    CHECK(handout::waits());
    g_name = L"Two";
    g_standing = true;
    ticks();
    CHECK(!g_shown && !handout::waits());
    // Two characters may have one name.
    g_standing = false;
    handout::give(kOne, "a test");
    CHECK(handout::waits());  // asked for, and not looked at yet
    ticks();
    g_place = 1;
    g_standing = true;
    ticks();
    CHECK(!g_shown && !handout::waits());
    handout::give(kOne, "a test");
    ticks();
    CHECK(g_shown == 1 && !handout::waits());
    g_place = 0;
    new_story();
    // And what is told to the new one in the frame in which the session begins stays.
    g_name = L"One";
    g_part.begin(Role::Host, 1);
    told(0, kOne);
    ticks();
    CHECK(g_shown == 1);
    g_part.end();
}

void the_game_fails() {
    new_story();
    own_world();
    g_errors = 0;
    g_broken = 8;
    handout::give(kOne, "a test");
    ticks();
    g_broken = 0;
    CHECK(g_errors == 2 && !g_shown);  // the exception, and that it was not given
    g_items_ptr = 0;                   // no item manager
    handout::give(kOne, "a test");
    ticks();
    g_items_ptr = at(&g_items);
    CHECK(g_errors == 4 && !g_shown);
    g_mute = true;
    handout::give(kOne, "a test");
    ticks();
    g_mute = false;
    CHECK(g_errors == 5 && !g_shown && g_given.empty());
    handout::give(kOne, "a test");
    ticks();
    CHECK(g_errors == 5 && g_shown == 1 && g_given.size() == 1);
}

void commands() {
    new_story();
    own_world();
    g_part.begin(Role::Host, 1);
    handout::command({"gift", "lot", std::to_string(kPair)});
    ticks();
    CHECK(g_shown == 1 && g_sent.size() == 1 && is(sent(0), 0, kPair, 0));
    handout::command({"gift", "gesture", "41"});
    ticks();
    CHECK(g_gestures == std::vector<int>{41} && g_sent.size() == 2 && flagstore::taken(60819));
    handout::command({"gift", "gesture", "7"});
    handout::command({"gift", "told", "lot", std::to_string(kOne)});
    handout::command({"gift"});
    ticks();
    CHECK(g_shown == 2 && g_sent.size() == 2 && g_gestures.size() == 1);
    for (const std::vector<std::string>& w : std::vector<std::vector<std::string>>{
             {"gift", "lot"}, {"gift", "sword", "5"}, {"gift", "lot", "0"}, {"gift", "told"}, {"gift", "wait"},
             {"gift", "lot", "5", "6"}}) {
        handout::command(w);
    }
    ticks();
    CHECK(g_shown == 2 && g_sent.size() == 2);
    g_part.end();
}
}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    set_game();
    hooks();
    for (const Role role : {Role::Host, Role::Guest}) {
        we_give(role);
        we_get(role);
    }
    nobody_to_tell();
    an_invader();
    for (const Role role : {Role::Host, Role::Guest, Role::None}) it_waits(role);
    a_part_of_it();
    an_enemys_lot();
    one_of_two();
    the_way_home();
    the_game_fails();
    commands();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "handout: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
