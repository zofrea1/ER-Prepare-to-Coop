// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the whole way of a world flag between three games, with the hooks as they are in the game: the script
// of one game sets the flag, the game sends its own packet 1A for the 520 flags it does that for, the co-op leaves the
// packet out, and its own message has to bring the same. A flag that is left out and not sent would be missing without a
// word, so every lasting flag is tried from every player, on and off, and the 520 in quick turns too.
// Then what is taken in the shared world: every player's own, here and at home.
// Built by build_flag_test.bat, with one copy of flagwire_player.dll for each player.
#include "../../src/er/coop/flagsync.h"
#include "../../src/er/coop/flagtable.h"
#include "flagwire.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <deque>
#include <string>
#include <utility>
#include <vector>

using namespace coop;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed < 20) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

constexpr int kPlayers = 3;
Wire g_game[kPlayers + 1];
bool g_in[kPlayers + 1] = {};
struct Mail {
    uint64_t from, to;
    std::vector<uint8_t> data;
};
std::deque<Mail> g_mail;

void send(uint64_t from, uint64_t to, const void* data, uint32_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (uint64_t id = 1; id <= kPlayers; ++id) {
        if (id != from && g_in[id] && (!to || to == id)) g_mail.push_back({from, id, {p, p + size}});
    }
}
void settle() {
    for (int i = 0; i < 6; ++i) {
        for (int id = 1; id <= kPlayers; ++id) g_game[id].tick();
        while (!g_mail.empty()) {
            const Mail m = g_mail.front();
            g_mail.pop_front();
            g_game[m.to].message(m.from, m.data.data(), static_cast<uint32_t>(m.data.size()));
        }
    }
}
// The script's instruction as the game runs it: set here, and the packet to everyone for those it sends.
void script(int id, uint32_t flag, bool on) {
    g_game[id].script(flag, on);
    if (!flagtable::of(flag).game_sends) return;
    for (int other = 1; other <= kPlayers; ++other) {
        if (other == id) continue;
        const bool before = g_game[other].get(flag);
        g_game[other].packet_1a(flag, on);
        CHECK(g_game[other].get(flag) == before);  // left out: only our own message counts
    }
}
int wrong(const std::vector<uint32_t>& flags, bool on) {
    int n = 0;
    for (uint32_t f : flags) {
        for (int id = 1; id <= kPlayers; ++id) {
            if (g_game[id].get(f) == on) continue;
            if (n++ < 5) std::printf("   flag %u is not %d in game %d\n", f, on, id);
        }
    }
    return n;
}

void visit(int id, uint32_t world) {
    g_in[id] = true;
    g_game[id].begin(world);
    g_game[1].joined(id);
    settle();
    CHECK(g_game[id].ready());
    g_game[id].load(1);
}
void home(int id) {
    g_game[id].end();
    g_in[id] = false;
    g_game[id].load(0);
}
// Nobody hears of it: a mark of taking is no flag of the world.
void quiet(int line) {
    for (int id = 1; id <= kPlayers; ++id) g_game[id].tick();
    check(g_mail.empty(), "a mark went to the others", line);
    settle();
}

// The start of Enir-Ilim forgets how far the fight there has come: not while a friend is in it.
void a_fight_goes_on() {
    constexpr uint32_t kEnirIlim = 0x14010000, kElsewhere = 0x14000000, kForgets = 20010738;
    for (const int comes : {1, 2}) {  // the host, a guest; each with flags of its own: one that changes too often is passed on no more
        const std::vector<uint32_t> fight = comes == 1 ? std::vector<uint32_t>{20019235, 20019280, 20019340, 20019350, 20019400, 20019500}
                                                       : std::vector<uint32_t>{20019249, 20019295, 20019341, 20019355, 20019403, 20019549};
        const auto on = [&fight](int who) { return std::count_if(fight.begin(), fight.end(), [who](uint32_t f) { return g_game[who].get(f); }); };
        const int other = 3 - comes;
        for (const uint32_t friend_in : {kEnirIlim, 0u, kElsewhere}) {
            for (uint32_t f : fight) g_game[other].script(f, true);
            settle();
            CHECK(on(1) == 6 && on(2) == 6);
            g_game[comes].friend_in(friend_in);
            g_game[comes].event_in(20010741, kEnirIlim);  // another script of that map writes as ever
            if (comes == 1) g_game[comes].script(fight[0], false);
            g_game[comes].event_in(kForgets, kEnirIlim);
            for (uint32_t f : fight) g_game[comes].script(f, false);
            const bool kept = friend_in == kEnirIlim;
            CHECK(on(comes) == (kept ? comes == 1 ? 5 : 6 : 0));  // at once, in the game that comes
            settle();
            CHECK(on(1) == on(2) && on(1) == (kept ? comes == 1 ? 5 : 6 : 0));
            g_game[comes].event_in(0, 0);
        }
        g_game[comes].friend_in(0);
        // Who is in it says so to the others, by a mark that the game keeps for each player alone.
        CHECK(!g_game[comes].fights() && !g_game[other].fights());
        g_game[comes].script(7630, true);
        settle();
        CHECK(g_game[comes].fights() && !g_game[other].fights());
        g_game[comes].script(7630, false);
        CHECK(!g_game[comes].fights());
    }
}

// A friend who has done everything joins a story that has just begun: what the scripts of its game work out from its own
// marks changes nothing in the host's world, and nothing in its copy of it.
void own_marks() {
    constexpr int kHost = 1, kGuest = 2;
    constexpr uint32_t kStep = 3426, kNext = 3427;  // steps of one of the story's people
    for (const auto& [event, flag] : {std::pair{6911u, kStep}, {16003704u, kStep}, {20010741u, 20019224u}, {1044363713u, kStep}}) {
        g_game[kGuest].event(event);
        g_game[kGuest].script(flag, true);
        quiet(__LINE__);
        CHECK(!g_game[kGuest].get(flag) && !g_game[kHost].get(flag));
        g_game[kHost].event(event);  // the host's own marks do count, for everybody
        g_game[kHost].script(flag, true);
        settle();
        CHECK(g_game[kGuest].get(flag) && g_game[kHost].get(flag));
        g_game[kGuest].script(flag, false);
        quiet(__LINE__);
        CHECK(g_game[kGuest].get(flag) && g_game[kHost].get(flag));
        g_game[kHost].script(flag, false);
        settle();
        CHECK(!g_game[kGuest].get(flag));
    }
    // The host's alone, whoever asks for it: a talk (no event), any script.
    for (const uint32_t f : {1054539200u, 1054539201u, 1054539205u, 1054539206u}) {
        for (const uint32_t event : {0u, 1054533703u}) {
            g_game[kGuest].event(event);
            g_game[kHost].event(event);
            g_game[kGuest].script(f, true);
            quiet(__LINE__);
            CHECK(!g_game[kGuest].get(f) && !g_game[kHost].get(f));
            g_game[kHost].script(f, true);
            settle();
            CHECK(g_game[kGuest].get(f) && g_game[kHost].get(f));
            g_game[kGuest].script(f, false);
            quiet(__LINE__);
            CHECK(g_game[kGuest].get(f) && g_game[kHost].get(f));
            g_game[kHost].script(f, false);
            settle();
            CHECK(!g_game[kGuest].get(f) && !g_game[kHost].get(f));
        }
    }
    // A call about a person that such a script makes is left out too; any other script's reaches the host, once.
    constexpr uint32_t kCall = 3438;
    for (const uint32_t event : {16003704u, 16003705u}) {
        g_game[kGuest].event(event);
        g_game[kGuest].script(kCall, true);
        settle();
        CHECK(!g_game[kGuest].get(kCall) && g_game[kHost].get(kCall) == (event == 16003705u));
    }
    // Such a script counts as running while one of the people is spoken to: what the talk writes is the talk's.
    constexpr uint32_t kSaid = 10009353;
    g_game[kGuest].event(16003704);
    g_game[kGuest].talks(302001000);
    for (const bool on : {true, false}) {
        g_game[kGuest].by_talk(kSaid, on);
        settle();
        CHECK(g_game[kGuest].get(kSaid) == on && g_game[kHost].get(kSaid) == on);
    }
    g_game[kGuest].talks(226006000);  // (the test's own)
    g_game[kHost].event(3439);
    g_game[kHost].script(kCall, false);
    quiet(__LINE__);
    g_game[kGuest].event(16003705);  // any other script
    g_game[kGuest].script(kNext, true);
    settle();
    CHECK(g_game[kGuest].get(kNext) && g_game[kHost].get(kNext));
    g_game[kGuest].event(0);
    g_game[kHost].event(0);
    g_game[kHost].script(kNext, false);
    settle();
}

// "This is the Roundtable" (11100790 of m11_10), which every grace's menu reads: each game notes it for itself, and the game's
// packet for it stays out. With a friend at the Table of Lost Grace every grace of the open world was that table.
void roundtable() {
    constexpr uint32_t kHere = 11102790;
    for (int there = 1; there <= kPlayers; ++there) {
        g_game[there].event(11100790);
        g_game[there].script(kHere, true);
        g_game[there].event(0);
        for (int id = 1; id <= kPlayers; ++id) {
            if (id != there) g_game[id].packet_1a(kHere, true);
        }
        settle();
        for (int id = 1; id <= kPlayers; ++id) CHECK(g_game[id].get(kHere) == (id == there));
        g_game[there].script(kHere, false);
    }
}

// A helper of the story is out, and all rest: "is called" is on again behind the clearing, in every game, and nobody is told. Then
// the host's word that they are gone: a friend's flag goes off. No other kind of flag can be set this way.
void helper_stays() {
    constexpr uint32_t kOn = 10002164, kOff = 10002165, kSaid = 10002705, kSaved = 11100030, kOther = 11102680;
    for (int id = 1; id <= kPlayers; ++id) {
        g_game[id].script(kOn, true);
        g_game[id].script(kOther, true);
        g_game[id].helper(kOn);
    }
    settle();
    for (int id = 1; id <= kPlayers; ++id) g_game[id].rests();
    for (int id = 1; id <= kPlayers; ++id) {
        CHECK(g_game[id].flags_go() == 1 && g_game[id].get(kOn) && !g_game[id].get(kOff) && !g_game[id].get(kOther));
        quiet(__LINE__);
        g_game[id].helper(0);
        CHECK(!g_game[id].owners(kSaid, true) && !g_game[id].owners(kSaved, true) && !g_game[id].owners(kOther, true));
        CHECK(!g_game[id].get(kSaid) && !g_game[id].get(kOther));
        CHECK(g_game[id].owners(kOn, false) && !g_game[id].get(kOn));
        quiet(__LINE__);
    }
    settle();
}

// All rest, each game for itself. The flags of the moment go in every game: the mark that an ambush has been sprung (90005250; seen on
// two PCs, 2026-12-25: 17 of them were set anew at the host's, none at the guest's, for there they had never gone), a grace's menu, a
// fight's. What lasts stays, nobody is told of it, and our own worlds keep what they have.
void all_rest() {
    constexpr uint32_t kGo[] = {11102680, 1051362255, 11102790, 1054532702, 1042372701, 1033422800}, kHere = 11102790;
    constexpr uint32_t kSaid = 10002705, kWord = 16002731, kSaved = 11100030;
    constexpr int kHost = 1, kGuest = 2, kOther = 3;
    const bool was = g_game[kHost].get(kSaved);
    for (int id = 1; id <= kPlayers; ++id) {
        for (const uint32_t f : kGo) g_game[id].script(f, true);
    }
    g_game[kHost].script(kSaved, true);
    for (const int id : {kGuest, kOther}) g_game[id].stands_at(0x0A000000);
    g_game[kHost].talk(kSaid, true);
    settle();
    for (int id = 1; id <= kPlayers; ++id) g_game[id].rests();
    for (int id = 1; id <= kPlayers; ++id) {
        for (const uint32_t f : kGo) CHECK(g_game[id].get(f));
        CHECK(g_game[id].flags_go() == 1);
        for (const uint32_t f : kGo) CHECK(!g_game[id].get(f));
        CHECK(!g_game[id].get(kSaid) && g_game[id].get(kSaved));
        if (id != kHost) CHECK(!g_game[id].own(kSaved));
        g_game[id].script(kHere, true);  // the scripts begin anew, at the Roundtable
        CHECK(g_game[id].get(kHere));
        quiet(__LINE__);
        for (int other = id + 1; other <= kPlayers; ++other) CHECK(g_game[other].get(kGo[0]));  // theirs is still to come
    }
    settle();
    // A script of the host's says a word right behind its own: it is here before one guest's flags have gone, and stays.
    for (const int id : {kGuest, kOther}) g_game[id].stands_at(0x10000000);
    for (int id = 1; id <= kPlayers; ++id) g_game[id].rests();
    CHECK(g_game[kHost].flags_go() == 1 && g_game[kOther].flags_go() == 1);
    g_game[kHost].script(kWord, true);
    settle();
    CHECK(g_game[kGuest].get(kWord) && g_game[kOther].get(kWord));
    CHECK(g_game[kGuest].flags_go() == 1 && g_game[kGuest].get(kWord) && !g_game[kGuest].get(kHere));
    settle();
    CHECK(g_game[kGuest].get(kWord) && g_game[kGuest].flags_go() == 1 && !g_game[kGuest].get(kWord));
    g_game[kHost].script(kWord, false);
    g_game[kHost].script(kSaved, was);
    settle();
    for (const int id : {kGuest, kOther}) g_game[id].stands_at(0);
}

// What the game's packet 22 brings the host of a map that the host has not loaded: what a guest's scripts there set of the moment,
// "this is the Roundtable" among it (seen on two PCs, 2026-12-25). What is each game's own stays out this way too, all else comes.
int carry_22(int from, int to) {
    uint32_t flags[64];
    bool on[64];
    const int n = g_game[from].sends_22(flags, on, 64);
    if (n) g_game[to].packet_22(flags, on, n);
    return n;
}
void of_the_moment() {
    constexpr int kHost = 1, kGuest = 2, kOther = 3;
    // Asked for outside their map: by every grace's menu (a friend sits at the Forge's grace, at one where Ranni or Melina speaks,
    // what she said there), by the great lifts' script (whose flag carries the player who hears of it). And an Evergaol's.
    constexpr uint32_t kOwn[] = {11102790, 1054532702, 1054532703, 12012710, 1042372701, 1042372703, 1049532500, 1049532504, 1033422800, 1033422806};
    // The marks of events that have ended (the log of that day), the map's owner's word on a person. And two words that scripts wait
    // for, which go our way as well: each is said once, for what changes too often is passed on late.
    constexpr uint32_t kTaken[] = {11105026, 11105024, 11102680, 11102602, 11102100, 11102180, 1051362739, 1051362702};
    constexpr uint32_t kWords[] = {1051362739, 1051362702};
    constexpr uint32_t kSaved = 11100030, kWhereItCounts = 0x3C332400;
    const auto maps = [&](int id, bool loaded, bool mine) {
        for (const uint32_t f : kOwn) g_game[id].map(f / 1000, loaded, mine);
        for (const uint32_t f : kTaken) g_game[id].map(f / 1000, loaded, mine);
        g_game[id].map(kSaved / 1000, loaded, mine);
    };
    const auto is_word = [&](uint32_t f) { return f == kWords[0] || f == kWords[1]; };
    const auto all_set = [&](bool on, uint32_t word) {
        for (const uint32_t f : kOwn) g_game[kGuest].script_22(f, on);
        for (const uint32_t f : kTaken) {
            if (!is_word(f) || f == word) g_game[kGuest].script_22(f, on);
        }
    };
    constexpr int kAll = static_cast<int>(std::size(kOwn) + std::size(kTaken)) - 1;
    // Without a session it is the game's own business.
    maps(kGuest, true, true);
    const bool yes = true, no = false;
    g_game[kHost].end();
    g_game[kHost].packet_22(&kOwn[0], &yes, 1);
    CHECK(g_game[kHost].get(kOwn[0]));
    g_game[kHost].packet_22(&kOwn[0], &no, 1);
    CHECK(!g_game[kHost].get(kOwn[0]));

    g_in[kHost] = true;
    g_game[kHost].begin(8);
    visit(kGuest, 8);
    visit(kOther, 8);
    uint32_t flags[64];
    bool on[64];
    g_game[kGuest].sends_22(flags, on, 64);  // (what was queued before this)
    // The model's sender: what lasts is not in it, nor what is of a map that another game owns.
    g_game[kGuest].script_22(kSaved, true);
    CHECK(carry_22(kGuest, kHost) == 0);
    g_game[kGuest].script_22(kSaved, false);
    settle();
    maps(kGuest, true, false);
    all_set(true, 0);
    CHECK(carry_22(kGuest, kHost) == 0);
    all_set(false, 0);
    settle();
    maps(kGuest, true, true);
    g_game[kGuest].sends_22(flags, on, 64);

    for (const bool loaded : {false, true}) {
        maps(kHost, loaded, false);
        for (const int id : {kGuest, kOther}) g_game[id].stands_at(kWhereItCounts);
        g_game[kHost].here(0);
        const uint32_t word = kWords[loaded];
        all_set(true, word);
        CHECK(carry_22(kGuest, kHost) == kAll);
        for (const uint32_t f : kOwn) {
            CHECK(g_game[kGuest].get(f) && !g_game[kHost].get(f));
        }
        for (const uint32_t f : kTaken) {
            if (!is_word(f) || f == word) CHECK(g_game[kGuest].get(f) && g_game[kHost].get(f) == !loaded);
        }
        settle();  // the word comes our way, whether the host stands there or not
        for (const uint32_t f : kTaken) CHECK(g_game[kOther].get(f) == (f == word) && (f != word || g_game[kHost].get(f)));
        for (const uint32_t f : kOwn) CHECK(!g_game[kOther].get(f) && !g_game[kHost].get(f));
        // The host's own stay as they are when the guest's go off.
        for (const uint32_t f : kOwn) g_game[kHost].script(f, true);
        all_set(false, word);
        CHECK(carry_22(kGuest, kHost) == kAll);
        for (const uint32_t f : kOwn) CHECK(!g_game[kGuest].get(f) && g_game[kHost].get(f));
        for (const uint32_t f : kTaken) CHECK(!g_game[kHost].get(f) || (loaded && f == word));
        for (const uint32_t f : kOwn) g_game[kHost].script(f, false);
        settle();  // (the word stays for the scripts to see it, some seconds: flagsync_test.cpp)
        for (int id = 1; id <= kPlayers; ++id) g_game[id].script(word, false);
        settle();
    }
    maps(kHost, false, false);
    for (const int id : {kGuest, kOther}) g_game[id].stands_at(0);

    // On and off again in one frame, as the great lift's: the packet has all that go on first.
    g_game[kGuest].script_22(1049532500, true);
    g_game[kGuest].script_22(1049532500, false);
    CHECK(carry_22(kGuest, kHost) == 2 && !g_game[kHost].get(1049532500));
    settle();

    // What the packet brought is the guest's word, not ours: the host's game tells nobody of it, neither of the word that goes
    // our way. (Said again by the host, it would come after the guest's next one and undo it.) The same for packet 1A.
    for (const uint32_t f : kTaken) {
        g_game[kHost].here(f);
        g_game[kHost].packet_22(&f, &yes, 1);
        CHECK(g_game[kHost].get(f) && g_game[kHost].here(f) == 0);
        quiet(__LINE__);
        g_game[kHost].packet_22(&f, &no, 1);
        CHECK(!g_game[kHost].get(f) && g_game[kHost].here(f) == 0);
        quiet(__LINE__);
        for (const int id : {1, 2}) {
            g_game[id].packet_1a(f, true);
            CHECK(g_game[id].get(f));
            quiet(__LINE__);
            g_game[id].packet_1a(f, false);
            quiet(__LINE__);
        }
    }
    // The host's memory of a map that nobody stands in any more: who comes next gets it with the block.
    const uint32_t mark = kTaken[0];
    g_game[kHost].packet_22(&mark, &yes, 1);
    g_game[kOther].packet_43(mark, g_game[kHost].get(mark));
    CHECK(g_game[kOther].get(mark));

    // The host loads the block of an Evergaol that a friend is in: its owner's copy says "inside", and the host is not.
    constexpr uint32_t kInside = 1033422800, kBossOut = 1033422806;
    for (const uint32_t f : {kInside, kBossOut}) {
        g_game[kHost].packet_43(f, true);
        CHECK(!g_game[kHost].get(f));
        g_game[kHost].script(f, true);  // ... or is, and the owner is not
        g_game[kHost].packet_43(f, false);
        CHECK(g_game[kHost].get(f));
        g_game[kHost].script(f, false);
    }
    home(kGuest);
    home(kOther);
    // At home with the session over: the game's own packets as always.
    g_game[kHost].end();
    g_game[kHost].packet_22(&kOwn[1], &yes, 1);
    CHECK(g_game[kHost].get(kOwn[1]));
    g_game[kHost].packet_22(&kOwn[1], &no, 1);
}

// A lot of each kind, by where its mark lies: a map's block of taken marks, the same of the whole game (100-599), and in
// the middle of the host's: a great rune, the Haligtree's Golden Seed.
constexpr uint32_t kOwnLots[] = {1042367200, 30007030, 400050, 171, 15001200};
constexpr uint32_t kRing = 114;  // the Dark Moon Ring: its lot's mark is a mark of the world's story as well

void taking() {
    constexpr int kHost = 1, kGuest = 2, kOther = 3;
    constexpr uint32_t kNever = 12010850;  // a boss that nobody has beaten
    // As a visitor of the game's own multiplayer (and an invader of ours): the game's answers, and it marks nothing.
    g_game[kOther].load(1);
    g_game[kOther].take(kOwnLots[0], 3);
    CHECK(g_game[kOther].lies(kOwnLots[0], 1) && !g_game[kOther].own(kOwnLots[0]));
    g_game[kOther].load(0);

    g_game[kHost].end();
    g_in[kHost] = true;
    g_game[kHost].begin(6);
    visit(kGuest, 6);
    visit(kOther, 6);
    own_marks();
    roundtable();
    all_rest();
    helper_stays();
    a_fight_goes_on();
    int roll = 0;
    for (uint32_t lot : kOwnLots) {
        roll = roll == 1 ? 2 : 1;
        const int type = roll == 1 ? 3 : 2;
        for (int id = 1; id <= kPlayers; ++id) CHECK(g_game[id].lies(lot, roll));
        // The guest takes it. The host loads: it is there. The guest loads: it is gone. The third player's is there.
        g_game[kGuest].take(lot, type);
        quiet(__LINE__);
        CHECK(g_game[kHost].lies(lot, roll) && !g_game[kHost].get(lot));
        CHECK(!g_game[kGuest].lies(lot, roll) && g_game[kGuest].own(lot));
        CHECK(g_game[kGuest].get(lot));  // the scripts of the visit see it too
        g_game[kGuest].load(1);
        CHECK(!g_game[kGuest].lies(lot, roll) && g_game[kGuest].own(lot));
        CHECK(g_game[kOther].lies(lot, roll) && !g_game[kOther].own(lot));
        // The host takes it: that is the host's, and the third player still finds it.
        g_game[kHost].take(lot, type);
        settle();
        CHECK(!g_game[kHost].lies(lot, roll));
        CHECK(g_game[kOther].lies(lot, roll) && !g_game[kOther].own(lot));
        g_game[kOther].load(1);
        CHECK(g_game[kOther].lies(lot, roll) && !g_game[kOther].own(lot));
    }
    // The ring: a guest's taking leaves the host's story alone, and the host's own taking leaves the guest its ring.
    g_game[kGuest].take(kRing, 3);
    quiet(__LINE__);
    CHECK(!g_game[kHost].get(kRing) && g_game[kHost].lies(kRing, 1));
    CHECK(!g_game[kGuest].get(kRing) && !g_game[kGuest].lies(kRing, 1) && g_game[kGuest].own(kRing));
    g_game[kHost].take(kRing, 3);
    settle();
    CHECK(g_game[kGuest].get(kRing) && g_game[kOther].get(kRing));  // the story
    CHECK(g_game[kOther].lies(kRing, 1) && !g_game[kOther].own(kRing));

    // What a script gives: once to each, in every game.
    constexpr uint32_t kGift = 15001210;
    CHECK(g_game[kGuest].reward(kGift) && !g_game[kGuest].reward(kGift));
    quiet(__LINE__);
    CHECK(g_game[kHost].reward(kGift) && !g_game[kHost].reward(kGift));
    settle();
    CHECK(g_game[kOther].reward(kGift) && !g_game[kOther].reward(kGift));

    // In a fight at a sign (the host's state there is a visitor's) what the script pays is the host's at home as well.
    constexpr uint32_t kSword = 510420;
    g_game[kHost].load(2);
    CHECK(g_game[kHost].reward(kSword) && g_game[kHost].own(kSword) && !g_game[kHost].reward(kSword));
    g_game[kHost].load(0);
    CHECK(g_game[kHost].get(kSword) && !g_game[kHost].reward(kSword));
    settle();

    // What a player laid down for the others is one player's alone: the host's game says who has it, by packet 2C. For
    // everybody else it is gone, and nothing is marked as taken.
    constexpr uint32_t kLaidDown = 1042367210;
    for (const int type : {1, 2, 3}) {
        g_game[kGuest].gone(kLaidDown, type);
        g_game[kOther].gone(kLaidDown, type);
    }
    g_game[kGuest].take(kLaidDown, 1);
    quiet(__LINE__);
    CHECK(!g_game[kGuest].own(kLaidDown) && !g_game[kOther].own(kLaidDown) && !g_game[kHost].get(kLaidDown));
    g_game[kGuest].take(kLaidDown, 3);  // and the next one it takes itself is marked again
    CHECK(g_game[kGuest].own(kLaidDown) && !g_game[kOther].own(kLaidDown));

    // Home: what the guest took is taken there, and what only the host took is there.
    CHECK(!g_game[kGuest].before_us(kNever));
    g_game[kGuest].end();  // the session is over and we still stand there: nothing can be told apart
    CHECK(g_game[kGuest].before_us(kNever));
    home(kGuest);
    home(kOther);
    CHECK(!g_game[kGuest].before_us(kNever));
    g_game[kGuest].load(3);  // in no session, alone in Ensha's fight: that is our own deed
    CHECK(!g_game[kGuest].before_us(kNever));
    g_game[kGuest].load(0);
    for (uint32_t lot : kOwnLots) {
        CHECK(!g_game[kGuest].lies(lot, 1) && g_game[kGuest].get(lot));
        CHECK(g_game[kOther].lies(lot, 1) && !g_game[kOther].get(lot));
    }
    CHECK(!g_game[kGuest].lies(kRing, 1) && g_game[kOther].lies(kRing, 1));
    CHECK(!g_game[kGuest].lies(kGift, 1) && !g_game[kOther].lies(kGift, 1));
    // And at home taking is the game's own again.
    g_game[kOther].take(kOwnLots[1], 3);
    CHECK(!g_game[kOther].lies(kOwnLots[1], 1) && g_game[kOther].get(kOwnLots[1]));
}

// An Evergaol's way in: each player's own (rings.h).
void evergaols() {
    constexpr int kHost = 1, kGuest = 2, kOther = 3;
    constexpr uint32_t kBoss = 1033420800, kGoingIn = 1033420805, kInside = 1033422800, kBossOut = 1033422806;
    const auto is = [&](uint32_t flag, bool host, bool guest, bool other) {
        return g_game[kHost].get(flag) == host && g_game[kGuest].get(flag) == guest && g_game[kOther].get(flag) == other;
    };
    const auto press = [&](int id, bool on) {  // the script's own packet goes to everybody
        g_game[id].script(kGoingIn, on);
        for (int other = 1; other <= kPlayers; ++other) {
            if (other == id) continue;
            const bool before = g_game[other].get(kGoingIn);
            g_game[other].packet_1a(kGoingIn, on);
            CHECK(g_game[other].get(kGoingIn) == before);  // at once: a script may read it in this frame
        }
        quiet(__LINE__);
    };
    // The host's save has it on, from a link that was lost: put off before anybody loads the place.
    g_game[kHost].memory(kGoingIn, true);
    g_game[kHost].tick();
    CHECK(!g_game[kHost].get(kGoingIn));
    g_game[kHost].end();
    g_in[kHost] = true;
    g_game[kHost].begin(7);
    g_game[kGuest].memory(kGoingIn, true);  // the host goes in while the guest is on the way
    g_game[kGuest].memory(kBossOut, true);
    visit(kGuest, 7);
    g_game[kOther].script(kGoingIn, true);  // pressed at home, and then away to a friend
    visit(kOther, 7);
    CHECK(is(kGoingIn, false, false, false) && is(kBossOut, false, false, false));

    // The guest presses. In the load comes the host's block.
    press(kGuest, true);
    CHECK(is(kGoingIn, false, true, false));
    g_game[kGuest].block_away(kGoingIn / 1000);
    g_game[kGuest].tick();
    g_game[kGuest].packet_43(kGoingIn, false);
    g_game[kGuest].packet_43(kInside, false);  // (the block of what is of the moment is made with the map)
    CHECK(is(kGoingIn, false, true, false));
    press(kGuest, false);
    g_game[kGuest].script(kInside, true);
    g_game[kGuest].script(kBossOut, true);
    g_game[kGuest].packet_43(kInside, false);
    CHECK(is(kGoingIn, false, false, false) && is(kInside, false, true, false) && is(kBossOut, false, true, false));
    g_game[kGuest].packet_10(kInside, false);
    CHECK(is(kInside, false, true, false));
    // The other loads the place while the fight is on.
    g_game[kOther].packet_43(kInside, true);
    g_game[kOther].packet_43(kBossOut, true);
    g_game[kOther].packet_43(kGoingIn, true);
    CHECK(is(kInside, false, true, false) && is(kBossOut, false, true, false) && is(kGoingIn, false, false, false));
    // The host loads it too, and the owner of the map is the guest in there: the host is not.
    for (const uint32_t f : {kInside, kBossOut}) {
        g_game[kHost].packet_43(f, true);
        CHECK(!g_game[kHost].get(f));
        g_game[kHost].script(f, true);  // ... or is, and the owner is not
        g_game[kHost].packet_43(f, false);
        CHECK(g_game[kHost].get(f));
        g_game[kHost].script(f, false);
    }
    // The other presses too, and the host.
    press(kOther, true);
    press(kHost, true);
    CHECK(is(kGoingIn, true, false, true));
    press(kOther, false);
    press(kHost, false);
    // The boss is dead: everybody's.
    g_game[kGuest].script(kBoss, true);
    settle();
    CHECK(is(kBoss, true, true, true));
    // The link is lost right after the stone was pressed. At home nothing is left of it, nor of what an old build left there.
    g_game[kOther].script(kGoingIn, true);
    home(kOther);
    g_game[kOther].tick();
    CHECK(!g_game[kOther].get(kGoingIn) && !g_game[kHost].get(kGoingIn) && !g_game[kOther].get(kInside));
    home(kGuest);
    g_game[kHost].end();
    // Alone it is the game's own again: a packet counts, but is no press of ours; what we press stays.
    g_game[kOther].packet_1a(kGoingIn, true);
    CHECK(g_game[kOther].get(kGoingIn));
    g_game[kOther].tick();
    CHECK(!g_game[kOther].get(kGoingIn));
    g_game[kOther].script(kGoingIn, true);
    g_game[kOther].tick();
    CHECK(g_game[kOther].get(kGoingIn));
    g_game[kOther].script(kGoingIn, false);
}

// What the world's people have said, whoever they said it to; and who wrote a flag, as each game knows it.
void what_was_said() {
    using By = flagsync::By;
    constexpr int kHost = 1, kGuest = 2, kOther = 3;
    constexpr uint32_t kSaid = 10009302, kAlone = 12079006, kNumber = 14009220, kDoor = 1042360200;
    constexpr uint32_t kEvent = 1042362200;
    constexpr uint32_t kHosts = 1054539200;  // the burning is decided
    const auto wrote = [&](uint32_t flag, By by, uint64_t who) {
        int ok = 0;
        for (int id = 1; id <= kPlayers; ++id) {
            uint32_t b[4] = {99, 99, 99, 99};
            ok += g_game[id].writer(flag, b) == who && b[0] == static_cast<uint32_t>(by) &&
                  b[1] == (by == By::Script ? kEvent : by == By::Talk ? 226006000u : 0u) &&
                  b[2] == (by == By::Script ? 0x3C2A2400u : 0u) && b[3] == (by == By::Script ? kEvent % 7 : 0u);
        }
        return ok == kPlayers;
    };
    const auto number = [&](int id) {
        int n = 0;
        for (uint32_t i = 0; i < 10; ++i) n |= g_game[id].get(kNumber + i) << i;
        return n;
    };
    const auto all_have = [&](int n) { return number(kHost) == n && number(kGuest) == n && number(kOther) == n; };
    for (int id = 1; id <= kPlayers; ++id) {
        for (const uint32_t f : {kSaid, kAlone}) g_game[id].script(f, false);
        g_game[id].script_counts(kNumber, 10, 0);
    }
    g_game[kHost].talk(kSaid, true);  // said before anybody came
    g_game[kHost].talk_counts(kNumber, 10, 3);
    g_game[kGuest].talk(kAlone, true);  // said to the guest at home: another world's
    g_in[kHost] = true;
    g_game[kHost].begin(8);
    visit(kGuest, 8);
    visit(kOther, 8);
    CHECK(g_game[kGuest].get(kSaid) && g_game[kOther].get(kSaid) && !g_game[kGuest].get(kAlone) && !g_game[kHost].get(kAlone) && all_have(3));
    CHECK(wrote(kSaid, By::Unknown, 0));
    for (const int id : {kHost, kGuest}) {  // the game's own packet for such a flag is left out, like for the world's
        g_game[id].packet_1a(kSaid, false);
        CHECK(g_game[id].get(kSaid));
    }

    g_game[kHost].event(kEvent);  // (a script that runs in the same moment is not who speaks)
    g_game[kHost].talk(kAlone, true);
    settle();
    CHECK(wrote(kAlone, By::Talk, kHost) && g_game[kGuest].get(kAlone) && g_game[kOther].get(kAlone));
    g_game[kHost].script(kDoor, true);
    settle();
    CHECK(wrote(kDoor, By::Script, kHost));
    g_game[kHost].event(0);
    g_game[kGuest].object(kDoor, false);
    settle();
    CHECK(wrote(kDoor, By::Object, kGuest) && !g_game[kHost].get(kDoor));
    g_game[kOther].script(kDoor, true);
    settle();
    CHECK(wrote(kDoor, By::Engine, kOther) && g_game[kHost].get(kDoor));
    // A guest's talk (closed today, but for the grace's menu).
    g_game[kGuest].talk(kSaid, false);
    settle();
    CHECK(wrote(kSaid, By::Talk, kGuest) && !g_game[kHost].get(kSaid) && !g_game[kOther].get(kSaid));

    // A number that a talk counts in: whole, in every game.
    for (const int id : {kHost, kGuest}) {
        g_game[id].talk_counts(kNumber, 10, 511 + id);
        settle();
        CHECK(all_have(511 + id));
    }
    CHECK(wrote(kNumber + 9, By::Talk, kHost) && wrote(kNumber, By::Talk, kGuest));  // 3, 512, 513
    // A script's: each game counts, nothing is sent.
    g_game[kHost].script_counts(1035449230, 3, 5);
    quiet(__LINE__);
    CHECK(g_game[kHost].get(1035449230) && !g_game[kGuest].get(1035449230));
    g_game[kHost].script_counts(1035449230, 3, 0);
    // A number with one of the host's own flags in it is not a guest's to write.
    g_game[kGuest].talk_counts(kHosts - 1, 2, 3);
    quiet(__LINE__);
    CHECK(!g_game[kGuest].get(kHosts) && !g_game[kGuest].get(kHosts - 1));

    // Home: the guest's own world has said what it had said, and nothing of the host's.
    home(kGuest);
    home(kOther);
    CHECK(g_game[kGuest].get(kAlone) && !g_game[kGuest].get(kSaid) && number(kGuest) == 0 && !g_game[kOther].get(kAlone));
    uint32_t by[4] = {9, 9, 9, 9};
    CHECK(g_game[kGuest].writer(kSaid, by) == 0 && by[0] == 0);
    g_game[kHost].end();
}

// A fight begun at a sign takes the host's game into the world of one of the people. What friends do meanwhile is there
// when the host is back; what that world's scripts do goes to nobody, and into no other world.
void the_host_is_away() {
    constexpr uint32_t kDoor = 1042360200, kSaid = 10009302, kTheirs = 1042360210, kDeed = 7602;
    const int errors = g_game[1].errors();
    for (int id = 1; id <= kPlayers; ++id) {
        for (const uint32_t f : {kDoor, kSaid, kTheirs, kDeed}) g_game[id].script(f, false);
    }
    g_in[1] = true;
    g_game[1].begin(9);
    visit(2, 9);
    visit(3, 9);
    g_game[1].load(1);
    CHECK(!g_game[1].get(kDoor));
    script(2, kDoor, true);
    g_game[3].talk(kSaid, true);
    g_game[1].script(kTheirs, true);
    g_game[1].script(kDeed, true);  // the deed's mark is each player's own, in whatever world
    settle();
    CHECK(!g_game[1].own(kDoor) && !g_game[1].own(kSaid) && !g_game[1].get(kDoor) && g_game[1].own(kDeed) && !g_game[1].own(kTheirs));
    CHECK(!g_game[3].get(kDoor) && !g_game[2].get(kTheirs) && !g_game[2].get(kDeed));
    g_game[1].load(0);
    settle();
    CHECK(g_game[1].errors() == errors && !g_game[1].alarm());  // nothing was tried and refused
    for (int id = 1; id <= kPlayers; ++id) {
        CHECK(g_game[id].get(kDoor) && g_game[id].get(kSaid) && !g_game[id].get(kTheirs));
        uint32_t by[4];
        CHECK(g_game[id].writer(kSaid, by) == 3 && g_game[id].writer(kDoor, by) == 2);
    }
    home(2);
    home(3);
    g_game[1].end();
}
// The same with a friend at the host's side. What that world's scripts do goes between the two of them by the game's own
// packet, and to nobody outside; what is done outside is there for both when they are back, the friend first.
void a_friend_goes_along() {
    constexpr uint32_t kDoor = 1042360200, kSaid = 10009302, kTheirs = 1042360210, kFriends = 1042360215, kAfter = 1042360220;
    const int errors = g_game[1].errors(), errors2 = g_game[2].errors();
    for (int id = 1; id <= kPlayers; ++id) {
        for (const uint32_t f : {kDoor, kSaid, kTheirs, kFriends, kAfter}) g_game[id].script(f, false);
    }
    for (const uint32_t f : {kDoor, kSaid, kTheirs, kFriends, kAfter}) CHECK(flagtable::shared(f));
    g_in[1] = true;
    g_game[1].begin(10);
    visit(2, 10);
    visit(3, 10);
    g_game[3].talk(kSaid, true);
    settle();
    CHECK(g_game[2].get(kSaid));
    g_game[1].load(1);
    g_game[2].load(2);
    CHECK(!g_game[2].get(kSaid));  // an empty world
    g_game[1].script(kTheirs, true);
    g_game[2].packet_1a(kTheirs, true);
    g_game[3].packet_1a(kTheirs, true);
    g_game[2].script(kFriends, true);
    g_game[1].packet_1a(kFriends, true);
    CHECK(g_game[2].get(kTheirs) && g_game[1].get(kFriends) && !g_game[3].get(kTheirs));
    script(3, kDoor, true);
    settle();
    CHECK(!g_game[1].own(kTheirs) && !g_game[1].own(kFriends) && !g_game[3].get(kTheirs) && !g_game[3].get(kFriends));
    CHECK(!g_game[2].get(kSaid));
    g_game[2].load(1);  // the friend falls; the host fights on
    settle();
    CHECK(g_game[2].get(kSaid) && !g_game[2].get(kTheirs) && !g_game[2].get(kFriends));
    g_game[2].script(kAfter, true);  // and plays on out there
    settle();
    CHECK(!g_game[1].own(kAfter) && !g_game[1].get(kAfter));  // (the host's game keeps it until it is home)
    g_game[1].load(0);
    settle();
    CHECK(g_game[1].errors() == errors && g_game[2].errors() == errors2 && !g_game[1].alarm() && !g_game[2].alarm());
    for (int id = 1; id <= kPlayers; ++id) {
        CHECK(g_game[id].get(kSaid) && g_game[id].get(kDoor) && g_game[id].get(kAfter) && !g_game[id].get(kTheirs) && !g_game[id].get(kFriends));
    }
    home(2);
    home(3);
    g_game[1].end();
}
}  // namespace

// A boss's dice (dice.h): what is thrown goes to everybody, behind what the script itself tells them, and whoever comes late to the
// fight changes nothing and tells nothing. The scripts themselves, frame by frame: tests/er_dice_test.h.
void a_boss_throws() {
    constexpr uint32_t kSnail = 30030800, kWhole = 30032822, kFirst = 30032823, kLast = 30032834, kThere = 30032839;
    constexpr uint32_t kBegins = 30032810, kThrows = 30032821, kCarries = 30032838, kBelow = 30032845;
    for (uint32_t f = kWhole; f <= kThere; ++f) {  // nothing of it is ever saved, or goes home with a guest
        CHECK(flagtable::of(f).group == flagtable::kMoment);
        CHECK(!flagtable::saved(f) && !flagtable::shared(f) && !flagtable::lasting_world(f));
    }
    // What this game has told since the last question; `on`: it comes to the others.
    const auto told = [](int id, bool on) {
        uint32_t flags[64];
        bool values[64];
        const int n = g_game[id].told(flags, values, 64);
        std::vector<std::pair<uint32_t, bool>> out;
        for (int i = 0; i < n; ++i) {
            out.push_back({flags[i], values[i]});
            for (int other = 1; on && other <= kPlayers; ++other) {
                if (other != id) g_game[other].packet_1a(flags[i], values[i]);
            }
        }
        return out;
    };
    const auto turn = [&](int id, uint32_t to) {  // 30032821 from its thirteenth line on
        g_game[id].event(kThrows);
        g_game[id].script_told(kFirst, kLast, false);
        g_game[id].script(to, true);
        g_game[id].script_told(kThere, kThere, false);
        g_game[id].event(0);
    };
    const auto begins = [&](int id) {
        g_game[id].event(kBegins);
        g_game[id].script_told(kWhole, kThere, false);
        g_game[id].script_told(kWhole, kWhole, true);
        g_game[id].script_told(kThere, kThere, true);
        g_game[id].event(0);
    };
    const auto places = [&](int id) {
        std::vector<uint32_t> on;
        for (uint32_t f = kWhole; f <= kThere; ++f) if (g_game[id].get(f)) on.push_back(f);
        return on;
    };
    using Flags = std::vector<uint32_t>;
    // Alone: the game's own business, whatever his health.
    g_game[1].foe(kSnail, 500, 1000, 0);
    begins(1);
    CHECK(told(1, false).size() == 20 && places(1) == (Flags{kWhole, kThere}));
    turn(1, 30032830);
    CHECK(told(1, false).size() == 13 && places(1) == (Flags{kWhole, 30032830}));
    g_game[1].script_told(kWhole, kThere, false);
    told(1, false);

    g_in[1] = true;
    g_game[1].begin(12);
    visit(2, 12);
    visit(3, 12);
    for (int id = 1; id <= kPlayers; ++id) g_game[id].foe(kSnail, 1000, 1000, id == 1 ? 1 : 2);
    begins(2);  // the fight begins: as the game does it, whoever it is
    CHECK(told(2, true).size() == 20);
    for (int id = 1; id <= kPlayers; ++id) {
        CHECK(places(id) == (Flags{kWhole, kThere}));
        g_game[id].foe(kSnail, 899, 1000, id == 1 ? 1 : 2);
    }
    g_game[2].event(kBelow);
    g_game[2].script_told(kWhole, kWhole, false);
    g_game[2].script_told(kLast, kLast, true);
    g_game[2].event(0);
    CHECK(told(2, true).size() == 2);
    for (int id = 1; id <= kPlayers; ++id) CHECK(places(id) == (Flags{kLast, kThere}));
    // Whoever runs him throws: all have it, in the script's order, and nobody says it again. The others' scripts change nothing.
    for (int id = 1; id <= kPlayers; ++id) {
        for (int other = 1; other <= kPlayers; ++other) g_game[other].foe(kSnail, 899, 1000, other == id ? 1 : 2);
        const Flags before = places(1);
        for (int other = 1; other <= kPlayers; ++other) {
            if (other == id) continue;
            turn(other, 30032833);
            g_game[other].event(kCarries);
            g_game[other].script_told(kThere, kThere, true);
            g_game[other].event(0);
            CHECK(told(other, true).empty() && places(other) == before);
        }
        const uint32_t to = kFirst + static_cast<uint32_t>(id);
        turn(id, to);
        const auto out = told(id, true);
        CHECK(out.size() == 14 && out[11] == std::pair(kLast, false) && out[12] == std::pair(to, true) && out[13] == std::pair(kThere, false));
        for (int other = 1; other <= kPlayers; ++other) CHECK(places(other) == Flags{to} && told(other, false).empty());
    }
    // While nobody runs him, as before: two throw at once, each has the other's place then, and there is one in every game.
    for (int id = 1; id <= kPlayers; ++id) g_game[id].foe(kSnail, 899, 1000, 0);
    turn(1, 30032830);
    turn(2, 30032831);
    CHECK(told(1, true).size() == 14 && told(2, true).size() == 14);
    CHECK(places(1) == Flags{30032831} && places(2) == Flags{30032830} && places(3) == Flags{30032831});
    // ... and the next one by somebody who runs him is right again.
    for (int id = 1; id <= kPlayers; ++id) g_game[id].foe(kSnail, 899, 1000, id == 1 ? 1 : 2);
    turn(1, 30032825);
    told(1, true);
    for (int id = 1; id <= kPlayers; ++id) CHECK(places(id) == Flags{30032825});
    // Another script's flag, and his own by another script: only as that script does it.
    g_game[1].event(kBelow);
    g_game[1].script(30032833, true);
    g_game[1].script(30032833, false);
    g_game[1].event(kThrows);
    g_game[1].script(30032850, true);
    g_game[1].script(30032850, false);
    g_game[1].event(0);
    CHECK(told(1, false).empty());
    // A friend comes late, to any game: nothing here, nothing there.
    turn(1, 30032826);
    told(1, true);
    for (int id = 1; id <= kPlayers; ++id) {
        begins(id);
        CHECK(told(id, true).empty());
        g_game[id].event(kBelow);  // (his health is known, so this one runs at once in the late one's game: no second place)
        g_game[id].script_told(kWhole, kWhole, false);
        g_game[id].script_told(kLast, kLast, true);
        g_game[id].event(0);
        CHECK(told(id, true).size() == 1);
        for (int other = 1; other <= kPlayers; ++other) CHECK(places(other) == Flags{30032826});
    }
    g_game[3].event(kBegins);  // ... and its other lines are as they were
    g_game[3].script_told(30032812, 30032812, true);
    g_game[3].event(0);
    CHECK(told(3, false).size() == 1 && g_game[3].get(30032812));
    g_game[3].script(30032812, false);
    // He is not there, or whole again after a lost fight: the game's own way.
    for (const int most : {0, 1000}) {
        turn(1, 30032826);
        told(1, true);
        g_game[2].foe(most ? kSnail : 0, most, most, 2);
        begins(2);
        CHECK(told(2, true).size() == 20 && places(1) == (Flags{kWhole, kThere}) && places(3) == places(1));
    }
    turn(1, 30032826);
    told(1, true);
    home(2);
    home(3);
    for (int id = 2; id <= kPlayers; ++id) CHECK(places(id).empty() && g_game[id].own(30032826) == false);  // nothing of it came along
    g_game[1].script_told(kFirst, kLast, false);
    told(1, false);
    g_game[1].end();
    for (int id = 1; id <= kPlayers; ++id) g_game[id].foe(0, 0, 0, 0);
}

int main(int, char** argv) {
    std::string folder = argv[0];
    folder.resize(folder.find_last_of("/\\"));
    for (int id = 1; id <= kPlayers; ++id) {
        if (!load_wire(id, folder, "player", &g_game[id]) || !g_game[id].start(id, &send)) {
            std::printf("FAILED: game %d did not start\n", id);
            return 1;
        }
        g_game[id].no_home(true);  // the test key: the own worlds stay as they are (homewire_test.cpp has it off)
    }
    std::vector<uint32_t> all, sent;
    size_t n = 0;
    const uint32_t* blocks = flagtable::world_blocks(&n);
    for (size_t i = 0; i < n; ++i) {
        for (uint32_t f = blocks[i] * 1000; f < blocks[i] * 1000 + 1000; ++f) {
            const flagtable::Entry e = flagtable::of(f);
            if (e.group == flagtable::kUnknown || !flagtable::shared(f)) continue;
            all.push_back(f);
            if (e.game_sends) sent.push_back(f);
        }
    }
    CHECK(all.size() == 5264 + 1156 && sent.size() == 520);

    // Without a session the game's packet does what it always does.
    g_game[2].packet_1a(sent[0], true);
    CHECK(g_game[2].get(sent[0]));
    g_game[2].script(sent[0], false);

    // Each guest has flags of its own world on: they must not be seen on the visit, and stand as they were after it.
    uint32_t mine[kPlayers + 1] = {};
    for (int id = 2; id <= kPlayers; ++id) g_game[id].script(mine[id] = all[1000 + id], true);
    g_game[1].script(all[3], true);
    g_in[1] = true;
    g_game[1].begin(5);
    for (int id = 2; id <= kPlayers; ++id) {
        g_in[id] = true;
        g_game[id].begin(5);
        g_game[1].joined(id);
        CHECK(!g_game[id].ready());
        settle();
        CHECK(g_game[id].ready());
        g_game[id].load(1);
        CHECK(g_game[id].get(all[3]) && !g_game[id].get(mine[id]));
    }
    // The host's flag of before we came, and a new one; our own world's is neither.
    g_game[1].script(all[4], true);
    settle();
    for (int id = 2; id <= kPlayers; ++id) {
        CHECK(g_game[id].before_us(all[3]) && g_game[id].get(all[4]) && !g_game[id].before_us(all[4]));
        CHECK(!g_game[id].before_us(mine[id]));
    }
    CHECK(!g_game[1].before_us(all[3]) && !g_game[1].before_us(all[4]));
    g_game[1].script(all[4], false);
    g_game[1].script(all[3], false);
    settle();

    int tried = 0;
    for (int id = 1; id <= kPlayers; ++id) {  // the host's own script first, then each guest's
        if (id == 2) {  // the host's alone: own_marks()
            all.erase(std::remove_if(all.begin(), all.end(), [](uint32_t f) { return flagtable::of(f).group == flagtable::kWorldHosts; }),
                      all.end());
        }
        for (const bool on : {true, false}) {
            for (uint32_t f : all) {
                script(id, f, on);
                ++tried;
            }
            settle();
            CHECK(wrong(all, on) == 0);
        }
        // One at a time, a frame each. (The others would soon be eight changes in two seconds, flagsync's sign of two
        // games that undo each other's change; those the game sends itself are not held back by it.)
        for (uint32_t f : sent) {
            script(id, f, true);
            settle();
            CHECK(wrong({f}, true) == 0);
            script(id, f, false);
            settle();
            CHECK(wrong({f}, false) == 0);
        }
        // Twenty turns within a moment: what the game sends each time must come each time, and the last one stands.
        for (int turn = 1; turn <= 20; ++turn) {
            for (uint32_t f : sent) script(id, f, turn % 2 != 0);
            settle();
            CHECK(wrong(sent, turn % 2 != 0) == 0);
        }
        for (int turn = 1; turn <= 21; ++turn) {
            for (uint32_t f : sent) script(id, f, turn % 2 != 0);
        }
        settle();
        CHECK(wrong(sent, true) == 0);
        for (uint32_t f : sent) script(id, f, false);
        settle();
        CHECK(wrong(sent, false) == 0);
    }

    // Home: the own world's flags are as they were, and the packet works as always.
    for (int id = 2; id <= kPlayers; ++id) {
        g_game[id].end();
        g_in[id] = false;
        g_game[id].load(0);
        CHECK(std::find(all.begin(), all.end(), mine[id]) != all.end());
        for (uint32_t f : all) CHECK(g_game[id].get(f) == (f == mine[id]));
        g_game[id].packet_1a(sent[1], true);
        CHECK(g_game[id].get(sent[1]));
    }
    taking();
    evergaols();
    of_the_moment();
    what_was_said();
    the_host_is_away();
    a_friend_goes_along();
    a_boss_throws();
    for (int id = 1; id <= kPlayers; ++id) CHECK(!g_game[id].alarm() && g_game[id].errors() == 21);  // the hooks, one by one
    std::printf("flagwire: %zu flags, %zu of them the game's own, from %d games on and off: %d changes\n", all.size(),
                sent.size(), kPlayers, tried);
    std::printf(g_failed ? "%d check(s) FAILED\n" : "flagwire: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
