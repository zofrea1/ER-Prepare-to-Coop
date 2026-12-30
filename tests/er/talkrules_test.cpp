// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of what a co-op guest may say and give in the host's world (src/er/coop/talkrules.h), and of its hooks
// (guesttalks.cpp) over stand-ins for the game's calls: what a talk takes, and what it hears of the bag. That an answer goes home, or
// is written at home at once, is home_test.cpp's and homewire_test.cpp's. Built by build_flag_test.bat.
#include "../../src/er/coop/flagstore.cpp"

#include "../../src/er/coop/guesttalks.cpp"
#include "../../src/er/coop/flagtable.h"
#include "fakeflags.h"

#include <algorithm>
#include <iterator>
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
double g_seconds = 100;
bool g_guest = false, g_pays = true;
std::pair<uint32_t, uint32_t> g_asked;  // the talk and the thing that takehome.cpp was asked about
}  // namespace
namespace coop::session {
void add_part(const Part& part) { g_part = part; }
}  // namespace coop::session
namespace coop::game {
double now() { return g_seconds; }
}  // namespace coop::game
namespace coop::ownworld {
bool guest() { return g_guest; }
}  // namespace coop::ownworld
namespace coop::rules {
bool g_together = false;
bool together_as_guest() { return g_together; }
}  // namespace coop::rules
namespace coop::takehome {
bool pays(uint32_t talk, uint32_t item) { return g_asked = {talk, item}, g_pays; }
}  // namespace coop::takehome

namespace {
using talkrules::Pay;
constexpr uint32_t kGoods = 0x40000000, kTwins = 600001110;

void who_is_open() {
    CHECK(!talkrules::open_to_guests(607001900));  // the figure of the ending
    for (const uint32_t talk : {1000u, 3000u, 602006000u, 316002000u, 603006000u, kTwins}) CHECK(talkrules::open_to_guests(talk));
}

struct Wares {
    uint32_t talk, first, last, flag;
};
struct Things {
    uint32_t talk, first, last;
};
#include "../../src/er/coop/talkpays.inc"

void what_is_paid() {
    uint32_t flag = 1;
    const auto is = [&](uint32_t talk, uint32_t id, Pay pay, uint32_t opens = 0) {
        return talkrules::pays(talk, kGoods | id, &flag) == pay && flag == opens;
    };
    // By hand, from the talks: the first and the last of the Twin Maidens' bells, the additional content's, a scroll in three hands.
    CHECK(is(kTwins, 8910, Pay::Wares, 11109710) && is(kTwins, 8965, Pay::Wares, 11109765) && is(kTwins, 8966, Pay::Story));
    CHECK(is(kTwins, 2008900, Pay::Wares, 11109790) && is(kTwins, 2008909, Pay::Wares, 11109799) && is(kTwins, 8909, Pay::Story));
    CHECK(is(316006000, 8850, Pay::Wares, 1044369244) && is(316301400, 8866, Pay::Wares, 1044369250) && is(316006000, 8852, Pay::Story));
    CHECK(is(307006000, 8851, Pay::Wares, 1034509451) && is(307006000, 8866, Pay::Wares, 1034509455));
    CHECK(is(330006000, 8850, Pay::Wares, 1037469300) && is(330006000, 8863, Pay::Wares, 1037469313) && is(330006000, 8866, Pay::Wares, 1037469316));
    CHECK(is(351001110, 8855, Pay::Wares, 11109874) && is(351006000, 8865, Pay::Wares, 11109884) && is(351001110, 8866, Pay::Story));
    CHECK(is(200001400, 8185, Pay::Own) && is(1000, 10010, Pay::Own) && is(330016000, 130, Pay::Stays) && is(202006000, 2090, Pay::Story));
    CHECK(talkrules::pays(kTwins, 8910, &flag) == Pay::Story);  // a weapon with that number
    CHECK(talkrules::opens_wares(11109710) && talkrules::opens_wares(11109765) && !talkrules::opens_wares(11109709));
    for (const Wares& w : kWares) {
        CHECK(w.first <= w.last && w.first >> 28 == 4 && w.last - w.first < 60);
        for (uint32_t f = w.flag; f <= w.flag + (w.last - w.first); ++f) {
            // Everybody's; three numbers among the Twin Maidens' are nobody's bell.
            CHECK(talkrules::opens_wares(f) && flagtable::shared(f) != (f == 11109714 || f == 11109749 || f == 11109750));
        }
    }
}

void the_purse() {
    talkrules::Purse p;
    CHECK(p.empty() && p.left(5, 3) == 3);
    p.keep(5, 2);
    CHECK(!p.empty() && p.left(5, 3) == 1 && p.left(5, 2) == 0 && p.left(5, 1) == 0 && p.left(6, 3) == 3);
    p.keep(5, 1);
    CHECK(p.left(5, 3) == 0 && p.left(5, 4) == 1);
    p.clear();
    CHECK(p.empty() && p.left(5, 3) == 3);
}

void when_a_talk_ends() {
    constexpr uint32_t kTalk = 302001000, kDeed = 10009353, kStep = 3266, kMemory = 10009352, kBell = 11109710;
    CHECK(flagtable::of(kMemory).group == flagtable::kTalk);
    talkrules::Settled s;
    for (const uint32_t f : {kMemory, kBell, 10002705u}) {  // what was said, wares, a sign for a script
        s.another(kTalk, f, 100);
        CHECK(!s.ends(kTalk, 100));
    }
    for (const uint32_t f : {kDeed, kStep}) {
        s.another(kTalk, f, 100);
        CHECK(s.ends(kTalk, 100.01) && s.ends(kTalk, 100.4) && !s.ends(kTalk, 100.6) && !s.ends(kTalk + 1000, 100.01));
        s.clear();
        CHECK(!s.ends(kTalk, 100.01));
        for (const uint32_t grace : {1000u, 3000u}) {
            s.another(grace, f, 100);
            CHECK(!s.ends(grace, 100.01));
        }
    }
}

// ---- the hooks
struct Took {
    uint32_t kind, thing;
    int count;
    bool operator==(const Took& o) const { return kind == o.kind && thing == o.thing && count == o.count; }
};
std::vector<Took> g_took;
void game_takes(uint32_t kind, uint32_t thing, int count) { g_took.push_back({kind, thing, count}); }
uintptr_t a_talk(uintptr_t, uintptr_t command) {
    const Took& t = *reinterpret_cast<const Took*>(command);
    call_at(addr::kTalkTakesCall, &game_takes, t.kind, t.thing, t.count);
    return 77;
}
void takes(uint32_t talk, uint32_t id, int count) {
    alignas(8) uint8_t owner[0x28] = {};
    std::memcpy(owner + 0x20, &talk, 4);
    const uintptr_t t[2] = {0, at(owner)};
    const Took what{kGoods, id, count};
    call(&a_talk, at(t), at(&what));
}
int counts(uint32_t item, int has, bool chest = false) {
    uint32_t stack[32] = {};
    stack[0x58 / 4] = item;
    Regs r{};
    r.rsp = at(stack);
    r.rbx = chest;
    r.r12 = static_cast<uint32_t>(has);
    g_mids.at(addr::kTalkCounts.rva)(r);
    CHECK(r.rip == 0);
    return static_cast<int>(static_cast<uint32_t>(r.r12));
}

void hooks() {
    static uint8_t code[3];
    set_up();
    addr::kItemTake = site(&game_takes, "kItemTake");
    addr::kTalkDoes = site(&a_talk, "kTalkDoes");
    addr::kTalkTakesCall = site(&code[0], "kTalkTakesCall");
    addr::kTalkCounts = site(&code[1], "kTalkCounts");
    addr::kTalkIsClient = site(&code[2], "kTalkIsClient");
    for (const char* name : {"kTalkTakesCall", "kTalkCounts", "kTalkIsClient"}) {
        g_no_hook = name;
        CHECK(!guesttalks::install() && g_last_error_line.find("HOOK NOT IN") != std::string::npos);
        g_no_hook = "";
        g_calls.clear();
        g_mids.clear();
    }
    CHECK(guesttalks::install() && !g_part.invaders && g_part.first == 0);
    CHECK(flagstore::install([](const flagstore::Changed&) {}, [](uint32_t, bool, uint8_t) { return false; }, [](uint32_t, bool) { return false; }));
}

// "Am I a client", where the game would say yes: past it with a no, or on into the game's own answer.
void the_answer() {
    const auto hears_no = [](uint32_t talk) {
        uint32_t env[8] = {};
        env[4] = talk;
        Regs r{};
        r.rdi = at(env);
        r.r12 = 0x55AA01;
        g_mids.at(addr::kTalkIsClient.rva)(r);
        CHECK(r.rip == 0 ? r.r12 == 0x55AA01 : r.rip == addr::kTalkIsClient.rva + addr::kTalkIsClient.size && r.r12 == 0x55AA00);
        return r.rip != 0;
    };
    for (const bool guest : {false, true}) {  // the host, an invader and anybody alone: the game's own
        rules::g_together = guest;
        for (const uint32_t talk : {1000u, 602006000u, 800006000u, 319001110u, kTwins}) CHECK(hears_no(talk) == guest);
        CHECK(!hears_no(607001900));
    }
}

void a_guests_bag() {
    constexpr uint32_t kRoot = 2090, kTalk = 202006000;
    const auto took = [](std::vector<Took> what) { return std::exchange(g_took, {}) == what; };
    // The host, and anybody alone: the game's own.
    g_pays = false;
    takes(kTalk, kRoot, -2);
    CHECK(took({{kGoods, kRoot, -2}}) && g_asked.first == 0 && counts(kGoods | kRoot, 5) == 5);
    g_guest = true;
    g_part.begin(session::Role::Guest, 1);
    g_pays = true;
    takes(kTalk, kRoot, -2);
    CHECK(took({{kGoods, kRoot, -2}}) && g_asked == std::pair(kTalk, kGoods | kRoot) && counts(kGoods | kRoot, 5) == 5);
    // It stays: this visit's talks hear that it is gone, all of them. What is in the chest is no matter of theirs.
    g_pays = false;
    takes(kTalk, kRoot, -2);
    CHECK(took({}) && counts(kGoods | kRoot, 5) == 3 && counts(kGoods | kRoot, 1) == 0 && counts(kGoods | kRoot, 5, true) == 5);
    CHECK(counts(kRoot, 5) == 5 && counts(kGoods | (kRoot + 1), 5) == 5);
    takes(kTalk + 1000, kRoot, -1);
    CHECK(took({}) && counts(kGoods | kRoot, 5) == 2);
    // What a talk gives is given.
    g_asked = {};
    takes(kTalk, kRoot, 1);
    CHECK(took({{kGoods, kRoot, 1}}) && g_asked.first == 0);
    // At home it is all there; and in the next visit.
    g_guest = false;
    CHECK(counts(kGoods | kRoot, 5) == 5);
    g_guest = true;
    CHECK(counts(kGoods | kRoot, 5) == 2);
    guesttalks::another(kTalk, 3266);
    CHECK(guesttalks::ends(kTalk) && !guesttalks::ends(kTalk + 1000));
    g_part.begin(session::Role::Guest, 2);
    CHECK(counts(kGoods | kRoot, 5) == 5 && !guesttalks::ends(kTalk));
    guesttalks::another(kTalk, 3266);
    g_seconds += 1;
    CHECK(!guesttalks::ends(kTalk));
}
}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    who_is_open();
    what_is_paid();
    the_purse();
    when_a_talk_ends();
    hooks();
    the_answer();
    a_guests_bag();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "talkrules: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
