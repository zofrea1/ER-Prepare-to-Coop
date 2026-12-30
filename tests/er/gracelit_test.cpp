// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of what a grace does that a co-op player lights: it is lit for the others, burns in their games, and they read it
// (src/er/coop/gracelit.cpp). Built by
// build_flag_test.bat.
#include "../../src/er/coop/gracelit.cpp"

#include <cstdio>
#include <map>
#include <set>
#include <string>

using namespace coop;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

// Three graces: one in the open, one more there, and one in a boss's room, which has no place in graceplaces.inc.
constexpr uint32_t kElleh = 1042361950, kFirstStep = 1042361951, kGodrick = 10001950;
constexpr uint32_t kEllehMark = 76100, kFirstStepMark = 76101, kGodrickMark = 71000;
const std::map<uint32_t, uint32_t> g_marks = {{kElleh, kEllehMark}, {kFirstStep, kFirstStepMark}, {kGodrick, kGodrickMark}};

std::set<uint32_t> g_ours;
bool g_flags_known = true, g_held = false;
double g_now = 1000;
std::vector<session::PeerInfo> g_peers;
std::vector<uint32_t> g_sent;
std::vector<std::wstring> g_shown;
bool g_loading = false;
int g_visiting = 1;                // 0: at home, 2: in a person's world
std::set<uint32_t> g_burns;        // entities, in this game
std::vector<uint32_t> g_kindled;
int g_asked = 0;
session::Part g_part;
}  // namespace

void log_write(const char*, const char*, ...) {}
std::wstring tr_line(const std::wstring& s) { return s; }
namespace coop::flagstore {
bool get(uint32_t flag, bool* on) {
    *on = g_ours.count(flag) != 0;
    return g_flags_known;
}
int visiting() { return g_visiting; }
bool persons() { return g_visiting == 2; }
}  // namespace coop::flagstore
namespace coop::game {
double now() { return g_now; }
bool loading() { return g_loading; }
bool in_game() { return true; }
}  // namespace coop::game
namespace coop::gracetouch {
uint32_t mark_on_map(uint32_t entity) { return g_marks.count(entity) ? g_marks.at(entity) : 0; }
bool kindle(uint32_t entity) {
    if (!entity || !g_burns.insert(entity).second) return false;
    g_kindled.push_back(entity);
    return true;
}
}  // namespace coop::gracetouch
namespace coop::mapscreen {
std::wstring grace_name(uint32_t grace) { return grace ? L"#" + std::to_wstring(grace) : L""; }
}  // namespace coop::mapscreen
namespace coop::session {
void add_part(const Part& part) { g_part = part; }
const std::vector<PeerInfo>& peers() { return g_peers; }
bool no_travel() { return g_held; }
bool send(uint64_t to, const void* data, uint32_t size) {
    CHECK(to == 0 && size == sizeof(protocol::GraceLitMsg));
    g_sent.push_back(static_cast<const protocol::GraceLitMsg*>(data)->flag);
    return true;
}
}  // namespace coop::session
namespace coop::takehome {
bool lit_by_another(uint32_t flag) {
    ++g_asked;
    if (g_loading) return false;
    g_ours.insert(flag);
    return true;
}
}  // namespace coop::takehome
namespace coop::text {
void show(const std::wstring& line, int times, bool) {
    CHECK(times == 1);
    g_shown.push_back(line);
}
}  // namespace coop::text

namespace {
session::PeerInfo peer(uint64_t id, const wchar_t* name, bool invader = false) {
    session::PeerInfo p;
    p.id = id;
    p.char_name = name;
    p.invader = invader;
    p.arrived = true;
    return p;
}
void hear(uint64_t from, uint32_t flag) {
    protocol::GraceLitMsg m;
    m.h = {protocol::kMagic, protocol::kGraceLit};
    m.flag = flag;
    g_part.message(from, protocol::kGraceLit, reinterpret_cast<const uint8_t*>(&m), sizeof(m));
}
std::wstring line() { return g_shown.empty() ? L"" : g_shown.back(); }

void what_is_sent() {
    gracelit::lit(kEllehMark);
    CHECK(g_sent.empty());  // on whatever thread: the tick sends
    gracelit::tick();
    gracelit::tick();
    CHECK(g_sent == std::vector<uint32_t>{kEllehMark});
    g_sent.clear();
    gracelit::lit(60100), gracelit::lit(77000), gracelit::tick();  // no graces
    CHECK(g_sent.empty());
    for (uint32_t flag = 76100; flag < 76110; ++flag) gracelit::lit(flag);
    gracelit::tick();
    CHECK(g_sent.empty());  // a script's work
}

void what_is_read() {
    g_peers = {peer(1, L"wade"), peer(2, L"vera"), peer(3, L"thief", true)};
    hear(1, kEllehMark);
    CHECK(line() == L"wade has lit a site of grace: #1042361950. You can travel there from the map");
    hear(2, kGodrickMark);
    CHECK(line() == L"vera has lit a site of grace: #10001950. You can travel there from the map");
    CHECK(g_shown.size() == 2);
    hear(3, kFirstStepMark), hear(9, kFirstStepMark);  // an invader, a stranger
    hear(1, 60100);
    CHECK(g_shown.size() == 2);
    g_ours = {kFirstStepMark};
    hear(1, kFirstStepMark);  // lit here already
    CHECK(g_shown.size() == 2);
    g_held = true;
    hear(1, kGodrickMark);  // an invader is here: no word of travelling.
    CHECK(line() == L"wade has lit a site of grace: #10001950");
    g_held = false;
    hear(1, 71260);  // one that no table has
    CHECK(line() == L"wade has lit a site of grace");
}

void many_players() {
    g_ours.clear();
    g_shown.clear();
    g_now += 100;
    for (uint64_t id = 4; id < 14; ++id) g_peers.push_back(peer(id, L"somebody"));
    hear(1, kEllehMark), hear(2, kFirstStepMark);
    CHECK(g_shown.size() == 1);  // one line in a while
    g_now += 20;
    hear(2, kGodrickMark);
    CHECK(g_shown.size() == 2);
}

// A frame, and the frame a second later.
void frames() {
    gracelit::tick();
    g_now += 1.1;
    gracelit::tick();
}
void what_is_lit() {
    g_part.end();
    g_ours.clear(), g_burns.clear(), g_kindled.clear(), g_shown.clear(), g_sent.clear();
    g_peers = {peer(1, L"wade"), peer(2, L"vera"), peer(3, L"thief", true), peer(4, L"")};
    using Marks = std::set<uint32_t>;
    using Order = std::vector<uint32_t>;
    hear(1, kEllehMark);
    CHECK(g_ours.empty() && g_shown.size() == 1);
    frames();
    CHECK(g_ours == Marks{kEllehMark} && g_kindled == Order{kElleh} && g_sent.empty());
    g_asked = 0;
    frames(), hear(2, kEllehMark), frames();  // done with
    CHECK(g_asked == 0 && g_kindled.size() == 1 && g_shown.size() == 1);

    // While we load it waits, and it is lit after it; the load has made the graces anew.
    g_loading = true;
    hear(4, kGodrickMark);  // whose name we do not know: lit all the same
    frames();
    CHECK(g_ours == Marks{kEllehMark} && g_kindled.size() == 1 && g_shown.size() == 1);
    g_loading = false;
    g_burns.clear();
    frames();
    CHECK(g_ours == (Marks{kEllehMark, kGodrickMark}) && g_burns == (Marks{kElleh, kGodrick}));

    // Neither an invader's nor a stranger's, nor what is no grace.
    hear(3, kFirstStepMark), hear(9, kFirstStepMark), hear(1, 60100);
    frames();
    CHECK(g_ours.size() == 2);

    // One that is on our own map already burns for us too; our own does after each load, and so it does for nobody whose mark is off.
    g_ours.insert(kFirstStepMark);
    hear(1, kFirstStepMark);
    frames();
    CHECK(g_burns.count(kFirstStep) && g_shown.size() == 1);
    g_ours.erase(kFirstStepMark);
    g_burns.clear();
    frames();
    CHECK(g_burns == (Marks{kElleh, kGodrick}));
    g_visiting = 2;
    g_burns.clear();
    frames();
    CHECK(g_burns.empty());

    // At home, after it: what is still ours burns there. In another host's world it is as that host has it.
    g_visiting = 0;
    g_part.end();
    g_ours.erase(kGodrickMark);
    frames();
    CHECK(g_burns == Marks{kElleh});
    g_burns.clear();
    g_visiting = 1;
    frames();
    CHECK(g_burns.empty());
    // What still waited when the session ended is not lit in the next one.
    g_loading = true;
    hear(1, kGodrickMark), g_part.end();
    g_loading = false;
    frames();
    CHECK(!g_ours.count(kGodrickMark));
    // The one we light ourselves: told, and it burns here after a load.
    g_ours.insert(kFirstStepMark);
    gracelit::lit(kFirstStepMark);
    frames();
    CHECK(g_sent == Order{kFirstStepMark} && g_burns == Marks{kFirstStep});
    // Said once in a session, though the touch says it and the mark that comes on after it. What another has lit is said by them.
    gracelit::lit(kFirstStepMark), gracelit::lit(kFirstStepMark);
    frames();
    CHECK(g_sent.size() == 1);
    hear(1, kGodrickMark);
    frames();
    gracelit::lit(kGodrickMark);
    frames();
    CHECK(g_sent.size() == 1 && g_ours.count(kGodrickMark));
    // The next host has not lit it: our mark is on for long, and our touch lights it there.
    g_part.end();
    g_sent.clear();
    gracelit::lit(kFirstStepMark), gracelit::lit(kFirstStepMark), gracelit::lit(kEllehMark), gracelit::lit(kEllehMark);
    frames();
    CHECK(g_sent == (Order{kFirstStepMark, kEllehMark}));
}
}  // namespace

int main() {
    gracelit::install();
    CHECK(!g_part.invaders && g_part.first == protocol::kGraceLit);
    what_is_sent();
    what_is_read();
    many_players();
    what_is_lit();
    if (g_failed) {
        std::printf("gracelit_test: %d FAILED\n", g_failed);
        return 1;
    }
    std::printf("gracelit_test: all passed\n");
    return 0;
}
