// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of a guest who passes time at a grace (src/er/coop/passtime.cpp): one game that is the guest's first and the host's
// then, with a clock as the game's, and the message between them. Built by build_flag_test.bat.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../../src/er/coop/flagtable.h"
#include "../../src/er/coop/passtime.cpp"

#include "fakeflags.h"

#include <algorithm>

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

constexpr uint64_t kHost = 1, kVera = 2, kWade = 3;
uint64_t g_self = kHost;
double g_now = 1000;
bool g_loading = false, g_in_game = true, g_no_rest = false, g_together = true, g_invader = false;
uint32_t g_sign = 0;
uint64_t g_apart = 0;
session::Part g_part;
struct Sent {
    uint64_t to;
    std::vector<uint8_t> data;
};
std::vector<Sent> g_sent;
std::vector<session::PeerInfo> g_peers;
std::vector<std::wstring> g_box;  // the box on the screen
rules::State g_state;

// ---------------------------------------------------------------- the game
struct Clock {
    int hour = 9, minute = 41, second = 7;
    bool held = false;
    int set = 0;
} g_clock;
uintptr_t g_clock_ptr = at(&g_clock), g_params = 1;
bool game_set_time(uintptr_t clock, int h, int m, int s) {
    Clock& c = *reinterpret_cast<Clock*>(clock);
    if (c.held) return false;
    if (g_self == kHost) c.hour = h, c.minute = m, c.second = s, ++c.set;  // 644750: not in another's world
    return true;
}
uint8_t g_row[0x100];
void* game_common(uintptr_t* out) {
    out[0] = at(g_row);
    return out;
}
// The step behind the fade at a grace, for the menu's hours and for a rest.
void grace_sets(int h, int m = 0, int s = 0) { call_at(addr::kGraceSetsTime, &game_set_time, g_clock_ptr, h, m, s); }
void rest() { grace_sets(g_clock.hour, g_clock.minute, g_clock.second); }

struct TeamGame : teamlogic::Game {
    double now() override { return g_now; }
    void send(teamlogic::Id, const teamlogic::Message&) override {}
    bool in_world() override { return true; }
    bool resetting() override { return false; }
    void reset_world() override { CHECK(!"passing time puts no world back"); }
    bool mark(uint32_t) override { return true; }
    void death_goes_on(teamlogic::Release) override {}
    bool can_show(teamlogic::Id) override { return false; }
    void show(teamlogic::Id) override {}
    void nobody_to_show() override {}
    void reload_goes(teamlogic::Reload) override {}
    void fight_lost(const teamlogic::Fight&) override {}
    bool fight_runs(const teamlogic::Fight&) override { return false; }
    bool bosses_dead(const teamlogic::Fight&) override { return false; }
    void refused(teamlogic::Id) override {}
    void scene_goes_on() override {}
    void teammate_died(teamlogic::Id) override {}
    void fight_begun(teamlogic::Id, const teamlogic::Fight&) override {}
    void rested(teamlogic::Id, teamlogic::Why, uint32_t) override {}
    void log(const std::string&) override {}
    std::string name(teamlogic::Id) override { return "somebody"; }
} g_team_game;
teamlogic::Team g_team(g_team_game);
}  // namespace

namespace coop::game {
double now() { return g_now; }
bool in_game() { return g_in_game; }
bool loading() { return g_loading; }
}  // namespace coop::game
namespace coop::rules {
State& state() {
    g_state.host = g_together && g_self == kHost;
    return g_state;
}
bool together_as_guest() { return g_together && !g_invader && g_self != kHost; }
bool redirect(const addr::Site& call, const addr::Site& target, const void* fn) { return coop::redirect_call(call, target, fn); }
}  // namespace coop::rules
namespace coop::session {
void add_part(const Part& part) { g_part = part; }
const std::vector<PeerInfo>& peers() { return g_peers; }
uint64_t host_id() { return g_together ? kHost : 0; }
bool no_rest() { return g_no_rest; }
bool send(uint64_t to, const void* data, uint32_t size) {
    const auto* const p = static_cast<const uint8_t*>(data);
    g_sent.push_back({to, {p, p + size}});
    return true;
}
}  // namespace coop::session
namespace coop::signfight {
uint32_t fight() { return g_sign; }
bool apart(uint64_t id) { return id == g_apart; }
}  // namespace coop::signfight
namespace coop::steam {
uint64_t self() { return g_self; }
}  // namespace coop::steam
namespace coop::team {
teamlogic::Team& logic() { return g_team; }
std::string name(uint64_t) { return "a player"; }
}  // namespace coop::team
namespace coop::text {
void show(const std::wstring& line, int, bool) { g_box.push_back(line); }
}  // namespace coop::text
const wchar_t* tr(const wchar_t* english) { return english; }

namespace {
void be(uint64_t who) {
    g_self = who;
    g_sent.clear(), g_box.clear(), g_peers.clear();
    g_loading = g_no_rest = g_invader = false;
    g_in_game = g_together = true;
    g_sign = 0, g_apart = 0;
    g_clock = {};
    g_team.end();
    g_team.begin(who == kHost, who);
    for (const uint64_t id : {kHost, kVera, kWade}) {
        if (id == who) continue;
        g_team.joined(id, id == kHost);
        session::PeerInfo p;
        p.id = id;
        p.char_name = id == kHost ? L"Host" : id == kVera ? L"Vera" : L"Wade";
        g_peers.push_back(p);
    }
    g_part.begin(who == kHost ? session::Role::Host : session::Role::Guest, 1);
}
void fights(uint64_t who, bool yes) {
    teamlogic::Message m;
    m.status.phase = teamlogic::Phase::Standing;
    if (yes) m.status.fight.boss[0] = {904800, 5, 6};
    g_team.message(who, m);
}
int told() {  // what the host was told, and nothing else
    if (g_sent.size() != 1 || g_sent[0].to != kHost) return g_sent.empty() ? passtime::kNone : -100;
    const std::vector<uint8_t> d = g_sent[0].data;
    g_sent.clear();
    CHECK(d.size() == sizeof(protocol::HourMsg) && d[4] == protocol::kHour);
    return passtime::read(d.data(), static_cast<uint32_t>(d.size()));
}
void hear(uint64_t from, uint8_t choice, uint32_t size = sizeof(protocol::HourMsg)) {
    protocol::HourMsg m;
    m.h = {protocol::kMagic, protocol::kHour};
    m.choice = choice;
    g_part.message(from, protocol::kHour, reinterpret_cast<const uint8_t*>(&m), size);
}
bool said(const wchar_t* line) {  // this line once, or with nullptr nothing
    const std::vector<std::wstring> lines = std::move(g_box);
    g_box.clear();
    return line ? lines.size() == 1 && lines[0] == line : lines.empty();
}
bool it_is(int hour) { return g_clock.hour == hour && g_clock.minute == 0 && g_clock.second == 0; }

void the_guest() {
    be(kVera);
    const int hours[] = {6, 12, 20};
    for (int i = 0; i < passtime::kChoices; ++i) {
        grace_sets(hours[i]);
        CHECK(g_sent.empty());  // on whatever thread: the tick tells
        passtime::tick(), passtime::tick();
        CHECK(told() == i);
        CHECK(g_clock.set == 0);  // our own clock follows the host's packet
    }
    rest(), passtime::tick();
    grace_sets(20, 0, 1), passtime::tick();
    CHECK(told() == passtime::kNone);
    g_no_rest = true, grace_sets(20), passtime::tick();
    CHECK(told() == passtime::kNone);
    g_no_rest = false, passtime::tick();
    CHECK(told() == passtime::kNone);  // a no is a no: nothing waits
    g_sign = 7, grace_sets(20), passtime::tick();
    CHECK(told() == passtime::kNone);
    CHECK(said(nullptr));  // nobody's boss fight: only the log says why
    g_sign = 0, fights(kWade, true), grace_sets(20), passtime::tick();
    CHECK(told() == passtime::kNone && said(L"Wade is in a boss fight"));
    fights(kWade, false), grace_sets(20), passtime::tick();
    CHECK(told() == 2 && said(nullptr));
    // An invader, and nobody's guest any more.
    g_invader = true, grace_sets(20), passtime::tick();
    g_invader = false, g_together = false, grace_sets(20), passtime::tick();
    CHECK(told() == passtime::kNone);
    g_together = true, grace_sets(20), g_together = false, passtime::tick();  // the session ends in between
    CHECK(told() == passtime::kNone);
}

void the_host() {
    be(kHost);
    grace_sets(12), passtime::tick();  // our own menu: the game's own way
    CHECK(it_is(12) && g_sent.empty() && g_clock.set == 1);
    // ... which waits for a guest's boss fight too, and says whose it is. A rest there goes on, and alone nothing waits.
    fights(kVera, true), passtime::tick(), grace_sets(20);
    CHECK(it_is(12) && g_clock.set == 1 && said(nullptr));
    passtime::tick();
    CHECK(said(L"Vera is in a boss fight"));
    passtime::tick();
    CHECK(said(nullptr));
    g_clock.minute = 30, rest(), passtime::tick();
    CHECK(g_clock.set == 2 && g_clock.minute == 30 && said(nullptr));
    g_together = false, grace_sets(20), g_together = true;
    CHECK(it_is(20) && g_clock.set == 3);
    fights(kVera, false), passtime::tick(), grace_sets(12), passtime::tick();
    CHECK(it_is(12) && g_clock.set == 4 && said(nullptr));
    g_clock.set = 1;
    hear(kVera, 2);
    CHECK(it_is(12));
    passtime::tick(), passtime::tick();
    CHECK(it_is(20) && g_clock.set == 2);
    hear(kVera, 0), hear(kWade, 1), passtime::tick();  // the last word counts
    CHECK(it_is(12) && g_clock.set == 3);
    // Only one of the three, and only whole.
    hear(kVera, 3), hear(kVera, 255), hear(kVera, 2, sizeof(protocol::HourMsg) - 1), passtime::tick();
    CHECK(it_is(12) && g_clock.set == 3);
    const auto stays = [](const char* what) {
        hear(kVera, 2), passtime::tick();
        const bool ok = it_is(12) && g_clock.set == 3;
        if (!ok) std::printf("   %s\n", what);
        return ok;
    };
    g_clock.held = true;
    CHECK(stays("a script holds the clock"));
    g_clock.held = false, passtime::tick();
    CHECK(it_is(12));  // ... and it is not made up for
    g_sign = 7;
    CHECK(stays("we are in a fight at a sign"));
    g_sign = 0, g_apart = kVera;
    CHECK(stays("the guest is in one"));
    g_apart = 0, fights(kWade, true);
    CHECK(stays("another guest fights a boss"));
    fights(kWade, false);
    g_clock_ptr = 0;
    CHECK(stays("no world"));
    g_clock_ptr = at(&g_clock), g_params = 0;
    CHECK(stays("no params"));
    g_params = 1;
    // A load of ours: after it, unless that is long.
    g_loading = true;
    CHECK(stays("a load"));
    g_now += 5, passtime::tick(), g_loading = false, passtime::tick();
    CHECK(it_is(20));
    g_loading = true, hear(kVera, 0), g_now += 16, passtime::tick(), g_loading = false, passtime::tick();
    CHECK(it_is(20));
    g_loading = true, hear(kVera, 0), g_part.end(), g_loading = false, passtime::tick();
    CHECK(it_is(20));
    // Another guest is no host.
    be(kWade);
    hear(kVera, 2), passtime::tick();
    CHECK(g_clock.set == 0);
}
}  // namespace

int main() {
    const uint8_t hours[] = {6, 0, 0, 12, 0, 0, 20, 0, 0};
    std::copy(std::begin(hours), std::end(hours), g_row + 0x5C);
    addr::kGraceSetsTime = addr::Site{0x60F9C7, reinterpret_cast<const uint8_t*>("kGraceSetsTime"), 5, false, "kGraceSetsTime"};
    addr::kSetWorldTime = site(&game_set_time);
    addr::kGameSystemCommon = site(&game_common);
    addr::kWorldAreaTime = site(&g_clock_ptr);
    addr::kSoloParamRepository = site(&g_params);
    CHECK(passtime::install());
    CHECK(!g_part.invaders && g_part.first == protocol::kHour && g_part.last == protocol::kHour);
    the_guest();
    the_host();
    if (g_failed) {
        std::printf("passtime_test: %d FAILED\n", g_failed);
        return 1;
    }
    std::printf("passtime_test: all passed\n");
    return 0;
}
