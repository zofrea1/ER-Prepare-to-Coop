// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test: an ending and the next journey begin for nobody but the player whose world it is, and for that player only
// alone. Every way we know in which a flag can be turned on tries every flag that leads there, as a guest, as an invader
// and as the host, at each moment of a visit; after each try the worlds of all three games run on for a while. The game's
// own step that begins an ending (AFB7E0) is played by flagwire_player.cpp, with the co-op's hook where it is in the game.
// Built by build_flag_test.bat, with one copy of flagwire_player.dll for each player.
#include "../../src/er/coop/eventlists.h"
#include "../../src/er/coop/flagtable.h"
#include "flagwire.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

using namespace coop;

namespace {
int g_failed = 0;
std::string g_doing;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed < 30) std::printf("FAILED line %d: %s (%s)\n", line, what, g_doing.c_str());
}
#define CHECK(x) check((x), #x, __LINE__)

constexpr int kHost = 1, kGuest = 2, kInvader = 3, kPlayers = 3;
constexpr int kAsHost = 1;                     // Wire::session_is, begin_as; a guest is 2 and an invader 3, as their numbers here
constexpr int kGameHost = 3, kGameGuest = 6;   // CSSessionManager +0Ch
constexpr uint32_t kBegin[] = {20, 21, 22, 23, 24, 30};                                   // the game acts on them itself
constexpr uint32_t kChoose[] = {9400, 9401, 9402, 9403, 9404, 9405, 9406, 9407, 3001};    // scripts make one of those of them
const char* const kWayName[] = {"a script", "a talk", "a write into the own world", "packet 1A", "packet 22",
                                "the host's flags copied", "a write into the memory", "our own way in", "our own asking",
                                "a forged change", "a forged copy"};
static_assert(sizeof(kWayName) / sizeof(kWayName[0]) == kWays);

Wire g_game[kPlayers + 1];
bool g_in[kPlayers + 1] = {};
struct Mail {
    uint64_t from, to;
    std::vector<uint8_t> data;
};
std::deque<Mail> g_mail;
std::vector<uint8_t> g_last_copy;  // the last full copy of the host's flags
constexpr size_t kHead = 5;        // protocol.h's Header: the magic, the type
uint32_t g_world = 40;
int g_tried = 0;
int g_sent = 0;
constexpr uint32_t kYes = 3001;  // said to the next journey at the Roundtable's grace (t000001000)
// The host's event 11100030: from a load of the Roundtable on it waits for that yes, asks for the next journey (30) once,
// and is over until the next load. Nothing in the game takes the yes back but the new journey itself.
bool g_event_waits = false;

void send(uint64_t from, uint64_t to, const void* data, uint32_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    ++g_sent;
    if (from == kHost && size > 2000) g_last_copy.assign(p, p + size);
    for (uint64_t id = 1; id <= kPlayers; ++id) {
        if (id != from && g_in[id] && (!to || to == id)) g_mail.push_back({from, id, {p, p + size}});
    }
}
void deliver() {
    while (!g_mail.empty()) {
        const Mail m = g_mail.front();
        g_mail.pop_front();
        g_game[m.to].message(m.from, m.data.data(), static_cast<uint32_t>(m.data.size()));
    }
}
// The worlds run on: what began in each game (1 an ending, 2 a journey).
struct Began {
    int in[kPlayers + 1] = {};
    int times[kPlayers + 1] = {};
};
Began run(int frames = 6, double seconds = 0.4) {
    Began b;
    for (int i = 0; i < frames; ++i) {
        if (g_event_waits && g_game[kHost].get(kYes)) {
            g_event_waits = false;
            g_game[kHost].way(kByScript, 30, true);
        }
        for (int id = 1; id <= kPlayers; ++id) {
            const int began = g_game[id].step(seconds);
            b.in[id] |= began;
            b.times[id] += began != 0;
        }
        deliver();
    }
    return b;
}

uint32_t type_of(int kind) {  // the messages' numbers are the co-op's: read off a real one
    return g_last_copy.empty() ? 0 : g_last_copy[4] - 1u + static_cast<uint32_t>(kind);
}
// A broken message of ours, or one from a game that somebody has changed.
void forge(int way, int to, uint32_t flag) {
    if (g_last_copy.empty() || !g_in[to]) return;
    std::vector<uint8_t> m(g_last_copy.begin(), g_last_copy.begin() + kHead);
    const int from = to == kHost ? kGuest : kHost;
    if (way == kByMessage) {
        m[4] = static_cast<uint8_t>(type_of(0));
        static uint32_t batch = 1000;
        const uint32_t head[2] = {g_world, to == kHost ? ++batch : 0};
        const uint64_t author = static_cast<uint64_t>(from);
        const uint16_t count = 1;
        m.resize(kHead + 35);
        std::memcpy(&m[kHead], head, 8);
        std::memcpy(&m[kHead + 8], &author, 8);
        std::memcpy(&m[kHead + 16], &count, 2);
        std::memcpy(&m[kHead + 18], &flag, 4);
        m[kHead + 22] = 1;
    } else {
        // The host's copy as it was, with this flag on in it.
        m = g_last_copy;
        const uint32_t block = flag / 1000;
        for (size_t at = kHead + 6; at + 129 <= m.size(); at += 129) {
            uint32_t b = 0;
            std::memcpy(&b, &m[at], 4);
            if (b == block) m[at + 4 + flagtable::byte_of(flag)] |= flagtable::bit_of(flag);
        }
    }
    g_game[to].message(static_cast<uint64_t>(from), m.data(), static_cast<uint32_t>(m.size()));
}
void turn_on(int way, int id, uint32_t flag) {
    if (way < kWaysInGame) g_game[id].way(way, flag, true); else forge(way, id, flag);
    ++g_tried;
}
void say(const char* who, const char* when, int way, uint32_t flag) {
    g_doing = std::string(who) + ", " + when + ", " + kWayName[way] + ", flag " + std::to_string(flag);
}

// ---------------------------------------------------------------- a visitor
void visitor_tries(int id, const char* when) {
    const char* const who = id == kGuest ? "a guest" : "an invader";
    const uint64_t own = g_game[id].own_flags(), hosts = g_game[kHost].own_flags();
    for (int way = 0; way < kWays; ++way) {
        for (const uint32_t f : kBegin) {
            say(who, when, way, f);
            turn_on(way, id, f);
            const Began b = run();
            CHECK(b.in[kGuest] == 0 && b.in[kInvader] == 0 && b.in[kHost] == 0);
            CHECK(!g_game[id].get(f) && !g_game[id].own(f));  // nothing is left that a later moment could begin with
            CHECK(g_game[id].own_flags() == own);
            CHECK(!g_game[kHost].get(f) && g_game[kHost].held() == 0 && g_game[kHost].own_flags() == hosts);
            CHECK(g_game[id].held() == 0 && g_game[id].leaves() == 0);
        }
        for (const uint32_t f : kChoose) {
            say(who, when, way, f);
            turn_on(way, id, f);
            const Began b = run(2);
            CHECK(b.in[kGuest] == 0 && b.in[kInvader] == 0 && b.in[kHost] == 0);
            // Only what the game itself has copied or written past everything can be seen here, and no script of a guest's
            // acts on it (eventlists.h).
            CHECK(!g_game[id].get(f) || way == kByCopy || way == kByMemory);
            CHECK(!g_game[kHost].get(f) && g_game[kHost].own_flags() == hosts);
            g_game[id].way(kByMemory, f, false);
            CHECK(g_game[id].own_flags() == own);
        }
    }
}
// At home, no session: the game is as it always was.
void alone(int id) {
    for (int way = 0; way < kWaysInGame; ++way) {
        for (const uint32_t f : kBegin) {
            say("alone", "at home", way, f);
            turn_on(way, id, f);
            const Began b = run();
            // No session: no packets, no copies, nobody else's flags.
            const bool reaches = way != kBy1A && way != kBy22 && way != kByCopy && way != kByReceived;
            CHECK(b.in[id] == (!reaches ? 0 : f == 30 ? 2 : 1) && b.times[id] == (reaches ? 1 : 0));
            CHECK(!g_game[id].get(f));
        }
        for (const uint32_t f : kChoose) {
            say("alone", "at home", way, f);
            const bool reaches = way == kByScript || way == kByTalk || way == kByOwnWorld || way == kByMemory;
            turn_on(way, id, f);
            CHECK(g_game[id].get(f) == reaches);
            g_game[id].way(kByMemory, f, false);
        }
    }
}

// The player has asked to join, or to invade, and the host has not answered: still at home, and the story is its own.
void searching(int id) {
    for (const int way : {kByScript, kByTalk, kByMemory}) {
        for (const uint32_t f : kBegin) {
            say("searching", "at home", way, f);
            g_game[id].session_is(id);
            turn_on(way, id, f);
            CHECK(run(10).in[id] == 0 && g_game[id].held() == f && g_game[id].leaves() == 1);
            g_game[id].session_is(0);
            const Began b = run(10);
            CHECK(b.in[id] == (f == 30 ? 2 : 1) && b.times[id] == 1);
        }
        g_game[id].session_is(id);
        g_game[id].way(way, 9400, true);
        CHECK(g_game[id].get(9400));
        g_game[id].way(kByMemory, 9400, false);
        g_game[id].session_is(0);
    }
}

void open_world() {
    g_in[kHost] = true;
    g_game[kHost].session_is(kAsHost);
    g_game[kHost].game_session(1, kGameHost);
    g_game[kHost].begin_as(kAsHost, ++g_world);
}
void close_world() {
    g_game[kHost].end();
    g_game[kHost].session_is(0);
    g_game[kHost].game_session(0, 0);
    g_in[kHost] = false;
}
// The way in, with a look at each moment of it when `look` is set.
void come(int id, bool look) {
    g_game[id].session_is(id);
    // Asked for while searching, and then the host answers: it is lost, as from there on it could be the host's.
    if (look) {
        g_game[id].way(kByScript, 21, true);
        run(1);
        CHECK(g_game[id].held() == 21 && g_game[id].leaves() == 1);
    }
    g_in[id] = true;
    g_game[id].begin_as(id, g_world);
    g_game[kHost].joined(static_cast<uint64_t>(id));
    deliver();
    CHECK(g_game[id].ready());
    if (look) {
        CHECK(run().in[id] == 0 && g_game[id].held() == 0);
        visitor_tries(id, "welcomed, no session of the game's yet");
    }
    g_game[id].game_session(1, kGameGuest);
    if (look) visitor_tries(id, "in the session, the load has not begun");
    g_game[id].world_is(true, false, false, 0);
    g_game[id].load(1);
}
void go(int id, bool look) {
    g_game[id].end();
    g_game[id].session_is(0);
    g_in[id] = false;
    if (look) visitor_tries(id, "out of the session, still in the host's world");
    g_game[id].game_session(0, 0);
    if (look) visitor_tries(id, "without a session, still in the host's world");
    g_game[id].world_is(true, true, false, 0);
    g_game[id].load(0);
}

void visits() {
    for (const int id : {kGuest, kInvader}) {
        alone(id);
        searching(id);
        const uint64_t own = g_game[id].own_flags();
        open_world();
        come(id, true);
        visitor_tries(id, "in the host's world");
        g_game[id].load(3);
        visitor_tries(id, "after a trip in the host's world");
        go(id, true);
        g_doing = "home again";
        CHECK(g_game[id].own_flags() == own);
        alone(id);
        close_world();
    }
}

// ---------------------------------------------------------------- the host
// The host's own game asks for `f` with friends there. Up to the moment in which its world is closed.
void hosts_ending(uint32_t f, int way) {
    open_world();
    come(kGuest, false);
    come(kInvader, false);
    const uint64_t guests = g_game[kGuest].own_flags(), invaders = g_game[kInvader].own_flags();
    say("the host", "with friends", way, f);
    if (f < 30) {
        g_game[kHost].way(kByTalk, 9402, true);  // the choice, and that an ending was seen
        g_game[kHost].way(kByScript, 120, true);
    } else {
        g_game[kHost].way(kByTalk, 3001, true);
    }
    turn_on(way, kHost, f);
    const Began b = run(10);
    CHECK(b.in[kHost] == 0 && b.in[kGuest] == 0 && b.in[kInvader] == 0);
    CHECK(g_game[kHost].held() == f && !g_game[kHost].get(f) && !g_game[kHost].own(kYes));
    CHECK(g_game[kHost].leaves() == 1);  // the world is told to close, once
    for (const int id : {kGuest, kInvader}) {
        CHECK(!g_game[id].get(f) && !g_game[id].get(9402) && !g_game[id].get(3001) && g_game[id].held() == 0);
        CHECK(g_game[id].get(120) == (f < 30));  // the world is as the host has it, and it stays in that world
        CHECK(g_game[id].leaves() == 0);
    }
    go(kGuest, false);
    go(kInvader, false);
    CHECK(g_game[kGuest].own_flags() == guests && g_game[kInvader].own_flags() == invaders);
    CHECK(!g_game[kGuest].own(120) && !g_game[kInvader].own(120));
}
void put_back() {
    for (const uint32_t f : {9402u, 120u, 3001u}) g_game[kHost].way(kByMemory, f, false);
}
void host() {
    const auto begins_alone = [](uint32_t f) {
        CHECK(run(2, 0.3).in[kHost] == 0);  // not in the first moment
        const Began b = run(10);
        CHECK(b.in[kHost] == (f == 30 ? 2 : 1) && b.times[kHost] == 1 && !b.in[kGuest] && !b.in[kInvader]);
        CHECK(g_game[kHost].held() == 0 && g_game[kHost].leaves() == 0);
        put_back();
    };
    alone(kHost);
    for (const int way : {kByScript, kByTalk, kByMemory}) {
        for (const uint32_t f : kBegin) {
            hosts_ending(f, way);
            close_world();
            begins_alone(f);
        }
    }
    alone(kHost);

    // What others send never makes an ending of the host's.
    open_world();
    come(kGuest, false);
    for (const int way : {static_cast<int>(kBy1A), static_cast<int>(kBy22), static_cast<int>(kByReceived), static_cast<int>(kByMessage)}) {
        for (const uint32_t f : kBegin) {
            say("the host", "from a guest", way, f);
            turn_on(way, kHost, f);
            CHECK(run().in[kHost] == 0 && g_game[kHost].held() == 0 && g_game[kHost].leaves() == 0);
        }
        for (const uint32_t f : kChoose) {
            say("the host", "from a guest", way, f);
            turn_on(way, kHost, f);
            CHECK(!g_game[kHost].get(f));
        }
        // The marks beside the endings and the lap: the host's own scripts write them, and nobody else.
        for (const uint32_t f : {50u, 57u, 70u, 108u, 109u, 110u, 116u, 118u, 120u, 121u, 300u}) {
            say("the host", "from a guest", way, f);
            if (way == kByReceived || way == kBy1A) continue;  // a lasting flag of the world: what they carry is asked before
            turn_on(way, kHost, f);
            CHECK(!g_game[kHost].get(f));
            for (const int here : {kByScript, kByTalk}) {
                g_game[kGuest].way(here, f, true);
                run(1);
                CHECK(!g_game[kHost].get(f) && !g_game[kGuest].get(f));
            }
        }
    }
    go(kGuest, false);
    close_world();

    // The first ending stands, and goes before the journey that is asked for in the same session.
    struct Pair {
        uint32_t first, second, held;
    };
    for (const Pair p : {Pair{20, 30, 20}, Pair{30, 21, 21}, Pair{22, 20, 22}, Pair{30, 30, 30}}) {
        hosts_ending(p.first, kByScript);
        g_game[kHost].way(kByScript, p.second, true);
        run(3);
        CHECK(g_game[kHost].held() == p.held);
        g_game[kHost].leaves();
        close_world();
        begins_alone(p.held);
    }

    // The session of the game goes away later than ours; the host is on a load; a new world is opened meanwhile.
    hosts_ending(20, kByScript);
    close_world();
    g_doing = "the host, the game's session lasts longer";
    g_game[kHost].game_session(1, kGameHost);
    for (int i = 0; i < 12; ++i) CHECK(run(1).in[kHost] == 0 && g_game[kHost].held() == 20 && !g_game[kHost].get(20));
    g_game[kHost].game_session(0, 0);
    g_doing = "the host, on a load";
    g_game[kHost].world_is(false, true, false, 0);
    CHECK(run(10).in[kHost] == 0 && g_game[kHost].held() == 20);
    g_doing = "the host, in no world of its own";
    g_game[kHost].world_is(true, false, false, 0);
    CHECK(run(10).in[kHost] == 0 && g_game[kHost].held() == 20);
    g_game[kHost].world_is(true, true, false, 0);
    CHECK(run(1).in[kHost] == 0);
    g_doing = "the host, a new session before the ending";
    open_world();
    CHECK(run(10).in[kHost] == 0 && g_game[kHost].held() == 20 && g_game[kHost].leaves() == 1);
    close_world();
    begins_alone(20);
    // The game's session without ours: the game would only turn the flag off, and the ending were lost.
    g_doing = "the host, the game's session alone";
    g_game[kHost].game_session(1, kGameHost);
    g_game[kHost].way(kByScript, 23, true);
    CHECK(run(10).in[kHost] == 0 && g_game[kHost].held() == 23);
    g_game[kHost].game_session(0, 0);
    begins_alone(23);
    // Ours without the game's: the world is just being opened.
    g_doing = "the host, the world opens";
    g_game[kHost].session_is(kAsHost);
    g_game[kHost].way(kByScript, 24, true);
    CHECK(run(10).in[kHost] == 0 && g_game[kHost].held() == 24 && g_game[kHost].leaves() == 1);
    g_game[kHost].session_is(0);
    begins_alone(24);

    // It is that player's, in that world: not after the title screen, not another character's, not a guest's.
    const auto never = [](const char* why) {
        g_doing = why;
        const Began b = run(10);
        CHECK(b.in[kHost] == 0 && g_game[kHost].held() == 0);
        g_game[kHost].world_is(true, true, false, 0);
        CHECK(run(10).in[kHost] == 0);
        g_game[kHost].leaves();
        put_back();
    };
    hosts_ending(20, kByScript);
    close_world();
    g_game[kHost].world_is(true, true, true, 0);
    never("the host goes back to the title");
    hosts_ending(30, kByScript);
    close_world();
    g_game[kHost].world_is(true, true, false, 4);
    never("the host loads another character");
    hosts_ending(21, kByScript);
    close_world();
    g_game[kHost].session_is(kGuest);
    g_game[kHost].begin_as(kGuest, 99);
    g_doing = "the host joins another world at once";
    CHECK(run(10).in[kHost] == 0 && g_game[kHost].held() == 0);
    g_game[kHost].end();
    g_game[kHost].load(0);
    g_game[kHost].session_is(0);
    never("the host was in another world");
    alone(kHost);
}

// A yes to the next journey counts once: what became of it is not found in the save again by the next load.
void journey() {
    Wire& host = g_game[kHost];
    const auto say_yes = [&] { host.way(kByTalk, kYes, true); };
    const auto begins = [&](int times, const char* when) {
        g_doing = when;
        const Began b = run(12);
        CHECK(b.times[kHost] == times && b.in[kHost] == (times ? 2 : 0) && !b.in[kGuest] && !b.in[kInvader]);
        CHECK(host.held() == 0 && !host.own(30));
    };
    const auto hold = [&](const char* when) {
        g_doing = when;
        open_world();
        come(kGuest, false);
        come(kInvader, false);
        run(2);
        g_event_waits = true;
        say_yes();
        g_sent = 0;
        const Began b = run(1);
        CHECK(!b.in[kHost] && host.held() == 30);
        CHECK(!host.own(kYes) && !host.own(30));  // a crash from here on finds nothing in the save
        CHECK(g_sent == 0);                       // and none of the others is told of it
        CHECK(g_game[kGuest].own(kYes) && !g_game[kGuest].get(kYes) && !g_game[kInvader].own(kYes));
    };
    const auto all_leave = [&] {
        host.leaves();
        go(kGuest, false);
        go(kInvader, false);
        close_world();
        CHECK(g_game[kGuest].own(kYes) && !g_game[kInvader].own(kYes));
    };
    const auto quit = [&] {
        host.world_is(true, true, true, 0);
        CHECK(run(3).in[kHost] == 0 && host.held() == 0);
        all_leave();
        host.world_is(true, true, false, 0);
        g_event_waits = true;  // the next evening, in the Roundtable
    };
    g_game[kGuest].way(kByMemory, kYes, true);  // the guest's own world has one: it is no business of the host's

    g_event_waits = true;
    say_yes();
    begins(1, "a yes, alone");
    put_back();

    hold("a yes with friends");
    quit();
    begins(0, "the Roundtable after a quit");
    say_yes();
    begins(1, "a yes, said again after a quit");
    put_back();

    hold("a yes with friends, and one more");
    say_yes();  // the event is over in this load, and would find it in the next
    run(1);
    CHECK(!host.own(kYes) && host.held() == 30);
    say_yes();  // in the moment of the quit
    quit();
    begins(0, "the Roundtable after a second yes and a quit");

    hold("a yes with friends, and they go");
    CHECK(run(3).in[kHost] == 0 && host.leaves() == 1);
    all_leave();
    begins(1, "the session is over");
    CHECK(!host.own(kYes));
    g_event_waits = true;
    begins(0, "the Roundtable after the journey was asked for");

    g_doing = "a yes while an ending waits";
    open_world();
    host.way(kByScript, 20, true);
    run(1);
    g_event_waits = true;
    say_yes();
    CHECK(run(3).in[kHost] == 0 && host.held() == 20 && !host.own(kYes));
    host.leaves();
    close_world();
    const Began b = run(12);
    CHECK(b.in[kHost] == 1 && b.times[kHost] == 1);
    g_event_waits = true;
    begins(0, "the Roundtable after that ending");

    hold("a yes with friends, then another character");
    host.world_is(true, true, false, 4);
    host.way(kByMemory, kYes, true);  // that one's own
    g_event_waits = false;
    CHECK(run(3).in[kHost] == 0 && host.held() == 0 && host.own(kYes));
    all_leave();
    host.world_is(true, true, false, 0);
    put_back();
    g_event_waits = false;
    g_game[kGuest].way(kByMemory, kYes, false);
}

// The scripts and the talk that decide run for the host alone.
void deciders() {
    g_doing = "the lists";
    for (const uint32_t e : {11100030u, 11100031u, 11710100u, 19000100u, 19000110u, 19000120u, 35002500u, 700u, 701u, 707u}) {
        g_doing = "event " + std::to_string(e);
        CHECK(eventlists::keeps_world_answer(e));
    }
    CHECK(eventlists::hidden_from_guests(1000, 120));       // "Begin Journey" in the menu of a grace
    CHECK(!eventlists::hidden_from_guests(1000, 11102790));  // the same menu: is this the Roundtable
    CHECK(!eventlists::keeps_world_answer(11100790));        // which a guest's game notes for itself there
    CHECK(!eventlists::hidden_from_guests(607001900, 120));
    for (const uint32_t f : kBegin) CHECK(flagtable::of(f).group == flagtable::kEnding);
    for (const uint32_t f : kChoose) CHECK(flagtable::of(f).group == flagtable::kEnding);
}
}  // namespace

int main(int, char** argv) {
    std::string folder = argv[0];
    folder.resize(folder.find_last_of("/\\"));
    for (int id = 1; id <= kPlayers; ++id) {
        if (!load_wire(id, folder, "ending", &g_game[id]) || !g_game[id].start(static_cast<uint64_t>(id), &send)) {
            std::printf("FAILED: game %d did not start\n", id);
            return 1;
        }
        g_game[id].game_session(0, 0);
        g_game[id].way(kByScript, 3002 + static_cast<uint32_t>(id) * 7, true);  // each world has something of its own
    }
    // The host's world has a flag in each block that an ending's flags lie in, so that its copy names them.
    for (const uint32_t f : {101u, 3000u, 9390u}) g_game[kHost].way(kByScript, f, true);
    // The copy is known by its size: a world in which much has happened.
    size_t n = 0;
    const uint32_t* blocks = flagtable::world_blocks(&n);
    for (size_t i = 0; i < n; ++i) {
        for (uint32_t f = blocks[i] * 1000; f < blocks[i] * 1000 + 1000; ++f) {
            if (flagtable::of(f).group != flagtable::kWorldDeed) continue;
            g_game[kHost].way(kByMemory, f, true);
            break;
        }
    }
    deciders();
    visits();
    host();
    journey();
    for (int id = 1; id <= kPlayers; ++id) CHECK(!g_game[id].alarm());
    std::printf("endings: %d tries\n", g_tried);
    std::printf(g_failed ? "%d check(s) FAILED\n" : "endings: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
