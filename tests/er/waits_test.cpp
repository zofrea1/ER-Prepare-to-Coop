// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the map scripts' waits (src/er/coop/waits.cpp, waitrules.cpp): two or three games run the same scripts, each
// for its own player, and packet 31 goes between them with a delay. The scripts are the game's, by their own line numbers; the
// two functions that send and take the packet are the game's in small. Built by build_flag_test.bat.
#include "../../src/er/coop/flagstore.cpp"

#include "../../src/er/coop/waits.cpp"
#include "fakeflags.h"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <random>
#include <vector>

using namespace coop;
using namespace fake;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed < 40) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

session::Part g_part;
uint32_t g_reward_script = 0;  // rewards.h: takes no release
double g_clock = 0;
constexpr uint32_t kStoneAt = 1033421805, kBossOut = 1033422806, kRingWon = 1033420800;
bool g_near = false, g_free_now = true;  // the player of the game that a packet comes to
}  // namespace
namespace coop::game {
double now() { return g_clock; }
}  // namespace coop::game
namespace coop::ownworld {
bool near_us(uint32_t entity, float metres) {
    CHECK(entity == kStoneAt && metres == 3.0f);
    return g_near;
}
}  // namespace coop::ownworld
namespace coop::session {
void add_part(const Part& part) { g_part = part; }
}  // namespace coop::session
namespace coop::rewards {
bool takes_no_release(uintptr_t event) {
    return g_reward_script && std::memcmp(reinterpret_cast<const void*>(event + 0x30), &g_reward_script, 4) == 0;
}
}  // namespace coop::rewards

namespace {
// ---------------------------------------------------------------- the scripts
enum Do {
    kNothing,
    // main waits
    kButton, kNear, kFar, kDead, kTime,
    // what is done to the player: 10000, or whoever runs this
    kPlayer, kHere,
    kWorld,  // done to the world
    kOn, kOff, kIfOn,  // a flag that goes to all; go to line `to` if it is on
    kIfSaidNo,         // the box's answer; go to line `to`
    kIfOther, kIfHasItem,  // go to line `to`
    kAgain, kEnd,
};
struct Line {
    int line;
    Do what;
    int a = 0, to = 0;
};
enum { kTurns = 1, kNoCollision, kCollision, kWarp, kScene, kAsks, kLit, kFlipped, kTakes, kBoss, kHeld };  // what is done
struct Script {
    uint32_t event;
    std::vector<Line> lines;
};
const Script kCircle{1042373700, {{6, kNear}, {7, kOn, 1}, {11, kFar}, {12, kOff, 1}, {13, kAgain}}};
const Script kMedal{922, {{3, kButton}, {4, kHere, kWarp}, {5, kEnd}}};
const Script kDeath{9910, {{3, kDead}, {4, kWorld, kLit}, {23, kAgain}}};
const Script kTorch{12022601, {{12, kButton}, {13, kPlayer, kNoCollision}, {14, kPlayer, kTurns}, {16, kTime, 39}, {17, kOn, 2},
                               {18, kWorld, kLit}, {23, kTime, 60}, {24, kPlayer, kCollision}, {25, kEnd}}};
extern const Script kStone, kRing;
const Script kStone{90005881, {{9, kButton}, {10, kHere, kAsks}, {11, kIfSaidNo, 0, 23}, {16, kPlayer, kHeld}, {17, kTime, 1},
                               {18, kPlayer, kTurns}, {19, kTime, 45}, {20, kPlayer, kWarp}, {22, kEnd}, {23, kAgain}}};
// In the ring: the boss comes out when the player is 12 m from the middle ("near" here).
const Script kRing{90005882, {{34, kTime, 60}, {39, kNear}, {46, kWorld, kBoss}, {49, kTime, 60}, {50, kEnd}}};
const Script kGaol{2049442802, {{13, kTime, 1}, {36, kNear}, {38, kWorld, kBoss}, {41, kTime, 60}, {42, kEnd}}};
// Before the gaol: each game's own flag says that its player has answered ("near" here), and the script carries them in.
const Script kDane{2049442801, {{7, kNear}, {12, kTime, 90}, {14, kPlayer, kWarp}, {15, kEnd}}};
const Script kHall{34112150, {{0, kIfOn, 3, 48}, {13, kButton}, {16, kIfHasItem, 0, 22}, {17, kTime, 6}, {18, kIfOther, 0, 20},
                              {19, kHere, kAsks}, {20, kAgain}, {22, kOn, 3}, {24, kIfOther, 0, 28}, {25, kHere, kScene},
                              {28, kTime, 1}, {30, kHere, kTakes}, {31, kWorld, kFlipped}, {47, kTime, 1}, {48, kWorld, kFlipped},
                              {62, kButton}, {63, kEnd}}};
const Script kFog{9005800, {{21, kButton}, {26, kPlayer, kTurns}, {27, kEnd}}};

// ---------------------------------------------------------------- the games
struct Game;
struct Mail {
    int due;
    Game* to;
    uint32_t event, next;
    int from;
    int flag;  // 0: packet 31
    bool on;
};
std::deque<Mail> g_mail;
int g_now = 0, g_sent = 0;
std::vector<Game*> g_games;
constexpr int kDelay = 3;

struct Done {
    int what, player;
};
struct Game {
    int me = 0;
    const Script* script = nullptr;
    alignas(16) uint8_t event[0x100] = {};
    uint32_t own[12] = {};  // the script's parameters
    size_t at = 0;  // in the script's lines
    int waits_since = 0;
    bool button = false, near_it = false, dead = false, item = true, unloaded = false;
    bool beside = false, busy = false, says_no = false;  // at an Evergaol's stone
    bool flags[8] = {};
    std::vector<Done> to_player;  // what was done to which player here
    std::vector<int> world;

    uint32_t& field(size_t to) { return *reinterpret_cast<uint32_t*>(event + to); }
    uintptr_t object() { return reinterpret_cast<uintptr_t>(event); }
    void start(const Script& s) {
        script = &s;
        field(0x30) = s.event;
        const uint32_t stone[] = {1033420800, 1033420805, 1033422801, 1033422802, 20300, kStoneAt, 2761020, 1033422805};
        const uint32_t ring[] = {kRingWon, 1033420805, 1033422800, 1033420800, kBossOut, 1033425810};
        std::fill(std::begin(own), std::end(own), 0);
        if (s.event == kStone.event) std::copy(std::begin(stone), std::end(stone), own);
        if (s.event == kRing.event) std::copy(std::begin(ring), std::end(ring), own);
        field(0xB0) = sizeof(own);
        *reinterpret_cast<uint32_t**>(event + 0xB8) = own;
        begin();
    }
    void begin() {
        at = 0;
        waits_since = g_now;
        field(0x78) = 20000;
        field(0x6C) = 0;
    }
    int count(int what, int player) const {
        return static_cast<int>(std::count_if(to_player.begin(), to_player.end(),
                                              [&](const Done& d) { return d.what == what && d.player == player; }));
    }
    int count(int what) const {
        return static_cast<int>(std::count_if(to_player.begin(), to_player.end(), [&](const Done& d) { return d.what == what; }));
    }
    bool holds(const Line& l) const {
        switch (l.what) {
        case kButton: return button;
        case kNear: return near_it;
        case kFar: return !near_it;
        case kDead: return dead;
        default: return g_now - waits_since >= l.a;
        }
    }
    void frame();
};

// 584FA0 and 585050 in small. `from` is the player's number, the packet its line.
void game_released(uintptr_t event, uintptr_t from, uintptr_t packet) {
    const auto field = [&](size_t to) -> uint32_t& { return *reinterpret_cast<uint32_t*>(event + to); };
    if (field(0x68) != packet) return;
    field(0x78) = 10001 + static_cast<uint32_t>(from);
    field(0x6C) = static_cast<uint32_t>(packet);
}
Game* g_running = nullptr;
void tell(int flag, bool on, uint32_t next, uint32_t event = 0) {
    for (Game* g : g_games) {
        if (g != g_running) g_mail.push_back({g_now + kDelay, g, event ? event : g_running->script->event, next, g_running->me, flag, on});
    }
}
bool g_repeats = false;  // sent once more by the co-op, from what it has kept
int g_repeated = 0;
void game_passed(uintptr_t event) {
    CHECK(g_repeats || event == g_running->object());
    ++(g_repeats ? g_repeated : g_sent);
    const auto field = [&](size_t to) { return *reinterpret_cast<const uint32_t*>(event + to); };
    tell(0, true, field(0x68), field(0x30));
}

void Game::frame() {
    if (!script || unloaded) return;
    g_running = this;
    for (int steps = 0; at < script->lines.size(); ++steps) {
        if (steps > 60) std::abort();
        const Line& l = script->lines[at];
        const auto go = [&](int line) {
            at = std::find_if(script->lines.begin(), script->lines.end(), [&](const Line& x) { return x.line == line; }) -
                 script->lines.begin();
            waits_since = g_now;
        };
        const auto who = [&] { return field(0x78) == 20000 ? me : static_cast<int>(field(0x78)) - 10001; };
        const bool other = waits::as_phantom(object());
        switch (l.what) {
        case kButton: case kNear: case kFar: case kDead: case kTime:
            field(0x68) = static_cast<uint32_t>(l.line) + 1;
            if (field(0x6C) == field(0x68)) {  // let past
            } else if (holds(l)) {
                field(0x78) = 20000;
                call(&game_passed, object());
            } else {
                return;
            }
            field(0x6C) = 0;
            if (l.what == kButton) button = false;
            break;
        case kPlayer: to_player.push_back({l.a, who()}); break;
        case kHere: to_player.push_back({l.a, me}); break;
        case kWorld: world.push_back(l.a); break;
        case kOn: case kOff:
            flags[l.a] = l.what == kOn;
            tell(l.a, l.what == kOn, 0);
            break;
        case kIfOn: if (flags[l.a]) { go(l.to); continue; } break;
        case kIfSaidNo: if (says_no) { go(l.to); continue; } break;
        case kIfOther: if (other) { go(l.to); continue; } break;
        case kIfHasItem: if (!other && item) { go(l.to); continue; } break;
        case kAgain: begin(); return;  // the next frame
        default: at = script->lines.size(); return;
        }
        ++at;
        waits_since = g_now;
    }
}

void g_pool_flag(bool on) { on ? game_calls_set(kBossOut, true) : game_calls_set(kBossOut, false); }

struct Session {
    std::vector<Game> games;
    explicit Session(int n, const Script& s) : games(static_cast<size_t>(n)) {
        g_mail.clear();
        g_games.clear();
        g_sent = 0;
        for (int i = 0; i < n; ++i) {
            games[i].me = i;
            g_games.push_back(&games[i]);
            games[i].start(s);
        }
        g_part.begin(session::Role::Guest, 0);
    }
    ~Session() { g_part.end(); }
    Game& operator[](size_t i) { return games[i]; }
    void run(int frames) {
        for (int i = 0; i < frames; ++i) {
            ++g_now;
            g_clock += 1.0 / 30;
            while (!g_mail.empty() && g_mail.front().due <= g_now) {
                const Mail m = g_mail.front();
                g_mail.pop_front();
                if (m.flag) {
                    m.to->flags[m.flag] = m.on;
                } else if (!m.to->unloaded && m.to->script->event == m.event) {
                    g_near = m.to->beside;
                    g_free_now = !m.to->busy;
                    const auto keep = waits::g_boss;
                    call(&game_released, m.to->object(), m.from, m.next);
                    if (m.to->me != 0) waits::g_boss = keep;
                }
            }
            for (Game& g : games) {
                const auto keep = waits::g_boss;  // what the co-op remembers is the first game's
                g.frame();
                if (g.me != 0) waits::g_boss = keep;
            }
        }
    }
};

// ---------------------------------------------------------------- the tests
void table() {
    using waitrules::Kind;
    size_t n = 0;
    const waitrules::Row* r = waitrules::rows(&n);
    CHECK(n > 300);
    for (size_t i = 1; i < n; ++i) {
        CHECK(r[i - 1].event < r[i].event || (r[i - 1].event == r[i].event && r[i - 1].line < r[i].line));
    }
    for (size_t i = 0; i < n; ++i) CHECK(waitrules::at(r[i].event, r[i].line) == r[i].kind);
    CHECK(waitrules::at(922, 3) == Kind::Own && waitrules::at(922, 2) == Kind::Shared && waitrules::at(1, 3) == Kind::Shared);
    CHECK(waitrules::at(4000000000u, 0) == Kind::Shared);
    CHECK(waitrules::at(10010791, 3) == Kind::Own);  // it takes one thing and gives another
    CHECK(waitrules::at(3051, 6) == Kind::Own);      // so does this one, for a flag of the player's own save
    CHECK(waitrules::at(936, 4) == Kind::Own);       // the great lift: it would carry every friend, wherever they are
    CHECK(waitrules::at(12082848, 12) == Kind::Own && waitrules::at(12082848, 4) == Kind::Shared);  // back from the ancestors
    // As the game has them: the wall of mist, a person turns hostile, an Evergaol's fight, a seal, Mohg appears.
    for (uint32_t e : {9005800u, 90005700u, 90005882u, 1039522660u, 12052810u, 11052800u}) {
        for (uint32_t line = 0; line < 200; ++line) CHECK(waitrules::at(e, line) == Kind::Shared);
    }
    for (uint32_t e : {90005881u, 1039502575u, 1042332575u}) CHECK(waitrules::asks(e, 9) && !waitrules::alone(e, 9));
    CHECK(waitrules::alone(90005881, 19) && waitrules::alone(1039502575, 18) && !waitrules::asks(922, 3));
}

void circle() {
    // One player beside the place of grace and one far away: seen in the game, the flag went on and off four times a second.
    Session s(2, kCircle);
    s[0].near_it = true;
    int turns = 0;
    bool was = false;
    for (int i = 0; i < 300; ++i) {
        s.run(1);
        turns += s[0].flags[1] != was;
        was = s[0].flags[1];
    }
    CHECK(turns == 1 && was && g_sent == 0);
    s[0].near_it = false;
    s.run(20);
    CHECK(!s[0].flags[1] && !s[1].flags[1] && g_sent == 0);
}

void one_players_own() {
    Session s(3, kMedal);
    s[0].button = true;
    s.run(30);
    CHECK(s[0].count(kWarp, 0) == 1 && s[1].to_player.empty() && s[2].to_player.empty() && g_sent == 0);
    call(&game_released, s[1].object(), 0, 4);  // a packet that comes all the same, from a game that has not begun yet
    s.run(30);
    CHECK(s[1].to_player.empty() && s[1].script->lines[s[1].at].line == 3);
    s[1].button = true;  // it is still there for the others
    s.run(30);
    CHECK(s[1].count(kWarp, 1) == 1 && s[2].to_player.empty());
}

void two_at_once() {
    for (int apart = 0; apart < 60; ++apart) {
        Session s(2, kStone);
        s[0].button = true;
        s.run(apart);
        s[1].button = true;
        s.run(120);
        for (int i : {0, 1}) {
            CHECK(s[i].to_player.size() == 4 && s[i].count(kAsks, i) == 1 && s[i].count(kHeld, i) == 1 && s[i].count(kTurns, i) == 1 &&
                  s[i].count(kWarp, i) == 1);
        }
    }
}

// One presses an Evergaol's stone. Who stands beside it is asked too, each for themselves.
void the_stone_asks() {
    for (int late = 0; late < 40; late += 13) {
        Session s(6, kStone);
        s[0].button = true;
        s[1].beside = s[2].beside = s[3].beside = s[5].beside = true;  // the fifth is far away
        s[2].says_no = true;
        s[3].busy = true;  // on the horse, or in a menu
        s.run(1 + late);
        s[5].button = true;  // they press as well
        s.run(120);
        for (int i : {0, 1, 5}) {
            CHECK(s[i].to_player.size() == 4 && s[i].count(kAsks, i) == 1 && s[i].count(kHeld, i) == 1 && s[i].count(kTurns, i) == 1 &&
                  s[i].count(kWarp, i) == 1);
        }
        CHECK(s[2].count(kAsks, 2) >= 1 && s[2].count(kWarp) == 0 && s[2].count(kTurns) == 0);
        CHECK(s[3].to_player.empty() && s[4].to_player.empty());
        for (int i : {2, 3, 4}) CHECK(s[i].script->lines[s[i].at].line == 9);  // the stone is still there for them
        s[2].says_no = false;
        s[2].button = true;
        s.run(120);
        CHECK(s[2].count(kWarp, 2) == 1 && s[3].to_player.empty() && s[4].to_player.empty());
    }
    // A packet for another line of the script: nobody is asked, and nobody is theirs by it.
    {
        Session s(2, kStone);
        s[1].beside = g_near = g_free_now = true;
        s[1].frame();
        s[1].field(0x78) = 10003;
        call(&game_released, s[1].object(), 0, 18);
        CHECK(s[1].field(0x78) == 10003);
        s.run(60);
        CHECK(s[1].to_player.empty());
    }
    // A script without parameters, or with too few: nobody is asked.
    for (uint32_t size : {0u, 20u, 23u}) {
        Session s(2, kStone);
        s[1].field(0xB0) = size;
        s[1].beside = s[0].button = true;
        s.run(60);
        CHECK(s[0].count(kWarp, 0) == 1 && s[1].to_player.empty());
    }
}

// Who answers Dane goes in, and nobody else, whoever stands beside him; two of them each for themselves.
void who_answers_goes_in() {
    for (int late = 0; late < 120; late += 7) {
        Session s(4, kDane);
        s[1].beside = s[2].beside = true;
        s[0].near_it = true;
        s.run(1 + late);
        s[2].near_it = true;
        s.run(200);
        CHECK(s[1].to_player.empty() && s[3].to_player.empty());
        for (int i : {0, 2}) CHECK(s[i].to_player.size() == 1 && s[i].count(kWarp, i) == 1);
        for (int i : {1, 3}) CHECK(s[i].script->lines[s[i].at].line == 7);
    }
}

// In the ring. Ours is the first game; the co-op's tick runs there.
void ring_run(Session& s, int frames) {
    for (int i = 0; i < frames; ++i) {
        s.run(1);
        const std::vector<int>& w = s[0].world;
        if (s[0].script && std::count(w.begin(), w.end(), static_cast<int>(kBoss))) g_pool_flag(true);
        g_running = &s[0];
        g_repeats = true;
        call(&waits::tick);
        g_repeats = false;
    }
}
void the_boss_is_out() {
    const uint32_t flag = kBossOut;
    game_to_own(0, &flag);  // the map with the ring is loaded
    g_pool_flag(false);
    g_repeated = 0;
    Session s(3, kRing);
    s[1].unloaded = s[2].unloaded = true;
    ring_run(s, 100);
    CHECK(s[0].world.empty() && g_repeated == 0);  // the first one still stands in the middle
    s[0].near_it = true;
    ring_run(s, 100);
    CHECK(s[0].world == std::vector<int>{kBoss} && g_repeated > 4 && g_repeated < 9);
    s[1].unloaded = false;  // a friend comes in, and stands in the middle: the boss is there after the wait for a second
    s[1].start(kRing);
    ring_run(s, 58);
    CHECK(s[1].world.empty());
    ring_run(s, 25);
    CHECK(s[1].world == std::vector<int>{kBoss} && s[2].world.empty());
    ring_run(s, 300);
    CHECK(s[0].world.size() == 1 && s[1].world.size() == 1);  // once
    // It is over: the flag goes off with the ring. Nothing is sent any more, and a new fight waits for its players.
    g_pool_flag(false);
    s[0].world.clear();
    ring_run(s, 40);
    const int sent = g_repeated;
    s[2].unloaded = false;
    s[2].start(kRing);
    ring_run(s, 300);
    CHECK(g_repeated == sent && s[2].world.empty());

    // Let out by a friend's packet, not by our own player: then our game tells the third as well.
    Session r(3, kRing);
    r[2].unloaded = true;
    ring_run(r, 70);
    r[1].near_it = true;
    ring_run(r, 30);
    CHECK(r[0].world == std::vector<int>{kBoss});
    r[1].unloaded = true;
    r[2].unloaded = false;
    r[2].start(kRing);
    ring_run(r, 85);
    CHECK(r[2].world == std::vector<int>{kBoss});
    // A long frame between the packet and our script's next turn, which puts the flag on: not forgotten. Off again: forgotten.
    const auto tick = [&](double seconds) {
        const int before = g_repeated;
        g_clock += seconds;
        g_running = &r[0];
        g_repeats = true;
        call(&waits::tick);
        g_repeats = false;
        return g_repeated > before;
    };
    for (const double late : {1.0, 6.0}) {
        g_pool_flag(false);
        waits::g_boss = {};
        r[0].start(kRing);
        r[0].field(0x68) = 40;
        call(&game_released, r[0].object(), 1, 40);
        CHECK(!tick(late));
        g_pool_flag(true);
        CHECK(tick(0.01) == (late < 5));
        g_pool_flag(false);
        CHECK(!tick(1));
        g_pool_flag(true);
        CHECK(!tick(1));
    }
    // Won: the boss's own flag stays on for the session, and there is nothing to send any more.
    const uint32_t won = kRingWon;
    game_to_own(0, &won);
    for (const bool first : {false, true}) {
        waits::g_boss = {};
        call(&game_released, r[0].object(), 1, 40);
        CHECK(first || tick(1));
        game_calls_set(kRingWon, true);
        CHECK(!tick(1));
        game_calls_set(kRingWon, false);
        CHECK(!tick(1) && !tick(10));
    }
    // The session is over: not a word more, though the flag is on.
    call(&game_released, r[0].object(), 1, 40);
    CHECK(tick(1));
    const int told = g_repeated;
    g_part.end();
    ring_run(r, 100);
    CHECK(g_repeated == told);
    g_pool_flag(false);
}

// The gaol's boss stands there with no will of his own until its script goes on: that is told again too, by its own two flags.
void the_gaols_boss_is_out() {
    const uint32_t out = 2049442805, won = 2049440800;
    game_to_own(0, &out);
    game_to_own(0, &won);
    Session s(1, kGaol);
    waits::g_boss = {};
    const auto tick = [&](double seconds) {
        const int before = g_repeated;
        g_clock += seconds;
        g_running = &s[0];
        g_repeats = true;
        call(&waits::tick);
        g_repeats = false;
        return g_repeated > before;
    };
    s.run(3);
    CHECK(!tick(1));
    s[0].near_it = true;
    s.run(3);
    CHECK(s[0].world == std::vector<int>{kBoss} && waits::g_boss.flag == out && waits::g_boss.won == won);
    game_calls_set(out, true);
    CHECK(tick(1) && tick(1));
    game_calls_set(won, true);
    CHECK(!tick(1) && !tick(1));
    game_calls_set(won, false);
    game_calls_set(out, false);
}

void a_dead_player() {
    Session s(2, kDeath);
    s[1].dead = true;
    s.run(100);
    CHECK(s[1].world.size() > 50 && s[0].world.empty() && g_sent == 0);
}

void torch() {
    for (int late : {0, 1, 5, 30}) {  // the friend's game is late by some frames
        Session s(3, kTorch);
        s[0].button = true;
        s.run(10);
        for (int i = 0; i < late; ++i) ++g_now;
        s.run(200);
        for (int i : {0, 1, 2}) {
            CHECK(s[i].world == std::vector<int>{kLit});  // all see it burn
            CHECK(s[i].to_player.size() == 3);
            for (int what : {kNoCollision, kTurns, kCollision}) CHECK(s[i].count(what, 0) == 1);
        }
    }
    // Two torches of one kind: the one who lit the last is not remembered for the next.
    Session s(2, kTorch);
    s[0].button = true;
    s.run(200);
    s[1].start(kTorch);
    s[1].button = true;
    s.run(200);
    CHECK(s[1].count(kNoCollision, 1) == 1 && s[1].count(kCollision, 1) == 1);
}

void hall() {
    for (int who : {0, 1}) {
        Session s(2, kHall);
        Game &a = s[who], &b = s[1 - who];
        a.button = true;
        s.run(60);
        CHECK(a.count(kScene, who) == 1 && a.count(kTakes, who) == 1);
        CHECK(b.to_player.empty());  // no scene, and nothing is taken from them, though they have it too
        CHECK(!b.world.empty() && b.world.back() == kFlipped && b.script->lines[b.at].line == 62);
        CHECK(a.script->lines[a.at].line == 62);
    }
    // They have not what it takes: they are told so, and nobody else is.
    Session s(2, kHall);
    s[0].item = false;
    s[0].button = true;
    s.run(60);
    CHECK(s[0].count(kAsks, 0) == 1 && s[1].to_player.empty() && s[1].world.empty() && !s[1].flags[3]);
    // The friend's own turn after it: it is its own world again.
    s[1].button = true;
    s.run(60);
    CHECK(s[1].count(kScene, 1) == 1 && s[1].count(kTakes, 1) == 1 && s[0].count(kScene) == 0 && s[0].world.back() == kFlipped);
}

// Who asks for it hears of each wait that a script goes past, and by whom.
struct Told {
    uintptr_t script;
    uint32_t event, line;
    bool own;
};
std::vector<Told> g_told_of;
void told() {
    const auto took = [] { return std::exchange(g_told_of, {}); };
    waits::set_passed([](uintptr_t script, uint32_t event, uint32_t line, bool own) { g_told_of.push_back({script, event, line, own}); });
    {
        Session s(2, kFog);
        s[0].button = true;
        s.run(20);
        const std::vector<Told> t = took();
        CHECK(t.size() == 2);
        CHECK(t.size() == 2 && t[0].own && t[0].script == s[0].object() && t[0].event == 9005800 && t[0].line == 21);
        CHECK(t.size() == 2 && !t[1].own && t[1].script == s[1].object() && t[1].event == 9005800 && t[1].line == 21);
    }
    {
        Session s(2, kFog);  // a packet for another line
        s.run(1);
        call(&game_released, s[1].object(), 0, 40);
        CHECK(took().empty());
    }
    {
        Session s(2, kMedal);  // each game's own: another's does not get us past it
        s[0].button = true;
        s.run(20);
        const std::vector<Told> t = took();
        CHECK(t.size() == 1 && t[0].own && t[0].script == s[0].object());
        call(&game_released, s[1].object(), 0, 4);
        CHECK(took().empty());
    }
    {
        Session s(2, kFog);  // alone, too
        g_part.end();
        s[0].button = true;
        s.run(1);
        const std::vector<Told> t = took();
        CHECK(t.size() == 1 && t[0].own);
    }
    waits::set_passed(nullptr);
    // Where a script stands: by the game's chain of those that run.
    Game a, b, c;
    a.start(kFog), b.start(kMedal), c.start(kFog);
    a.field(0x68) = 22, b.field(0x68) = 4, c.field(0x68) = 40;
    *reinterpret_cast<uintptr_t*>(a.event + 0x28) = b.object();
    *reinterpret_cast<uintptr_t*>(b.event + 0x28) = c.object();
    static uintptr_t emk[4] = {};
    static uintptr_t to_emk = reinterpret_cast<uintptr_t>(emk);
    emk[0] = a.object();
    const auto keep = addr::kCSEmkSystem.rva;
    addr::kCSEmkSystem.rva = reinterpret_cast<uintptr_t>(&to_emk) - coop::image();
    CHECK(waits::next_line(a.object(), 9005800) == 22 && waits::next_line(b.object(), 922) == 4 && waits::next_line(c.object(), 9005800) == 40);
    CHECK(waits::next_line(b.object(), 9005800) == -1 && waits::next_line(0x1234, 922) == -1);
    *reinterpret_cast<uintptr_t*>(b.event + 0x28) = 0;
    CHECK(waits::next_line(c.object(), 9005800) == -1);
    *reinterpret_cast<uintptr_t*>(b.event + 0x28) = b.object();  // a chain that leads nowhere
    CHECK(waits::next_line(c.object(), 9005800) == -1);
    to_emk = 0;
    CHECK(waits::next_line(a.object(), 9005800) == -1);
    addr::kCSEmkSystem.rva = keep;
    CHECK(waits::parameter(a.object(), 200) == 0);
    b.start(kStone);
    CHECK(waits::parameter(b.object(), 20) == kStoneAt && waits::parameter(b.object(), 48) == 0);
}

void as_the_game() {
    Session s(2, kFog);
    s[0].button = true;
    s.run(20);
    CHECK(s[1].count(kTurns, 0) == 1 && s[1].count(kTurns, 1) == 0 && g_sent == 1);
    // What pays for an old deed waits for its flag alone (rewards.h).
    g_reward_script = kFog.event;
    Session r(2, kFog);
    r[0].button = true;
    r.run(20);
    CHECK(r[1].to_player.empty());
    g_reward_script = 0;
}

void without_a_session() {
    Session s(2, kMedal);
    g_part.end();
    s[0].button = true;
    s.run(20);
    CHECK(g_sent == 1 && s[1].count(kWarp, 1) == 1);  // the game's own multiplayer is none of ours
}

void at_random() {
    std::mt19937 rng(20261223);
    const auto roll = [&](int n) { return static_cast<int>(rng() % static_cast<uint32_t>(n)); };
    for (int round = 0; round < 3000; ++round) {
        const Script& script = round % 2 ? kTorch : kStone;
        Session s(3, script);
        bool pressed[3] = {}, asked[3] = {};
        for (int i = 0; i < 12; ++i) {
            const int p = roll(3);
            if (roll(3) == 0) {
                s[p].unloaded = true;  // far away for a while: its script begins again then
            } else if (s[p].unloaded) {
                s[p].unloaded = false;
                s[p].start(script);
            } else if (s[p].script->lines[std::min(s[p].at, s[p].script->lines.size() - 1)].what == kButton) {
                s[p].button = pressed[p] = true;
                const int other = roll(3);  // stands at the stone, or not
                s[other].beside = roll(2) != 0;
            }
            for (int k : {0, 1, 2}) asked[k] |= s[k].beside;
            s.run(roll(40));
        }
        for (Game& g : s.games) g.unloaded = false;
        s.run(200);
        for (int i : {0, 1, 2}) {
            if (&script == &kStone) {
                CHECK(pressed[i] || asked[i] || s[i].to_player.empty());
                for (const Done& d : s[i].to_player) CHECK(d.player == i);
            } else {
                for (int p : {0, 1, 2}) {
                    CHECK(pressed[p] || (s[i].count(kNoCollision, p) == 0 && s[i].count(kCollision, p) == 0));
                }
            }
        }
    }
}

void hooks() {
    for (const char* name : {"kWaitReleased", "kWaitPassed"}) {
        g_no_hook = name;
        CHECK(!waits::install());
        CHECK(g_last_error_line.find(std::string("HOOK NOT IN: ") + name) != std::string::npos);
        g_no_hook = "";
        g_hooks.clear();
    }
    CHECK(waits::install() && g_hooks.size() == 2);
}
}  // namespace

int main() {
    set_up();
    addr::kWaitReleased = site(&game_released, "kWaitReleased");
    addr::kWaitPassed = site(&game_passed, "kWaitPassed");
    table();
    hooks();
    circle();
    one_players_own();
    two_at_once();
    waits::set_free([] { return g_free_now; });
    the_stone_asks();
    who_answers_goes_in();
    the_boss_is_out();
    the_gaols_boss_is_out();
    a_dead_player();
    torch();
    hall();
    told();
    as_the_game();
    without_a_session();
    at_random();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "waits: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
