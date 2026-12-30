// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of what goes into a guest's own world, with the hooks as they are in the game and three games that talk to
// each other (flagwire_player.cpp): that the right thing is told apart at the hook (a script and its map, a talk, a door,
// another thread, a packet), that it happens in the visit alone, that nobody else hears of it, and that no other flag of the
// own world moves. The rules themselves: home_test.cpp. Built by build_flag_test.bat.
#include "../../src/er/coop/flagtable.h"
#include "../../src/er/coop/homerules.h"
#include "flagwire.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <thread>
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

constexpr int kPlayers = 3, kHost = 1, kGuest = 2, kFriend = 3;
constexpr uint32_t kWorld = 7;
Wire g_game[kPlayers + 1];
bool g_in[kPlayers + 1] = {};
struct Mail {
    uint64_t from, to;
    std::vector<uint8_t> data;
};
std::deque<Mail> g_mail;
double g_clock = 1000;

void send(uint64_t from, uint64_t to, const void* data, uint32_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (uint64_t id = 1; id <= kPlayers; ++id) {
        if (id != from && g_in[id] && (!to || to == id)) g_mail.push_back({from, id, {p, p + size}});
    }
}
void later(double seconds) {
    g_clock += seconds;
    for (int id = 1; id <= kPlayers; ++id) g_game[id].clock(g_clock);
}
void settle() {
    for (int i = 0; i < 4; ++i) {
        for (int id = 1; id <= kPlayers; ++id) g_game[id].tick();
        while (!g_mail.empty()) {
            const Mail m = g_mail.front();
            g_mail.pop_front();
            g_game[m.to].message(m.from, m.data.data(), static_cast<uint32_t>(m.data.size()));
        }
    }
}
constexpr uint32_t map4(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a << 24 | b << 16 | c << 8 | d; }
constexpr uint32_t kStormveil = map4(10, 0, 0, 0), kElsewhere = map4(35, 0, 0, 0);

// A script of this player's game sets a flag.
void script(int id, uint32_t event, uint32_t map, uint32_t flag, bool on) {
    g_game[id].event_in(event, map);
    g_game[id].script(flag, on);
    g_game[id].event_in(0, 0);
}
void arrive(int id, uint32_t stands) {
    g_in[id] = true;
    g_game[id].begin(kWorld);
    g_game[kHost].joined(id);
    settle();
    CHECK(g_game[id].ready());
    g_game[id].stands_at(stands);
    g_game[id].load(1);
    settle();
}
void go(int id) {
    g_game[id].going_home();
    g_game[id].end();
    g_in[id] = false;
    g_game[id].load(0);
    settle();
}
// In their own world, before and after: what of it is on.
void at_home(int id, uint32_t flag, bool on) { g_game[id].script(flag, on); }
bool own(int id, uint32_t flag) { return g_game[id].own(flag); }

// What each kind of deed leaves at home, and who else has it.
void deeds() {
    const uint32_t kFoe = 10000280, kBoss = 10000850, kDoor = 10008250, kAfterBoss = 10000851, kTalkDeed = 10009351,
                   kMemory = 10009352, kTalk = 302001000;
    for (int id : {kGuest, kFriend}) at_home(id, 3260, true);
    script(kHost, 0, 0, 3260, true);
    arrive(kGuest, kStormveil);
    arrive(kFriend, kElsewhere);
    const uint64_t before = g_game[kFriend].own_flags();
    script(kGuest, 90005300, kStormveil, kFoe, true);
    CHECK(own(kGuest, kFoe) && g_game[kGuest].get(kFoe));
    settle();
    CHECK(g_game[kHost].get(kFoe) && g_game[kFriend].get(kFoe) && !own(kFriend, kFoe));
    CHECK(g_game[kFriend].own_flags() == before);
    // The friend comes to stand beside: its game's script says the same, a moment later and long after.
    g_game[kFriend].stands_at(kStormveil);
    later(11);
    script(kFriend, 90005300, kStormveil, kFoe, true);
    CHECK(!own(kFriend, kFoe));
    // One that leaves something: at home when this player has it, by world's call at once, else within a second.
    const uint32_t kLast = 10000498, kItsMark = 10007295;
    const uint32_t kLion = 10000289, kItsHide = 10007085;
    script(kGuest, 90005300, kStormveil, kLion, true);
    settle();
    later(2);
    script(kFriend, 90005300, kStormveil, kLion, true);
    settle();
    CHECK(!own(kGuest, kLion) && !own(kFriend, kLion));
    CHECK(g_game[kGuest].reward(kItsHide) && own(kGuest, kItsHide) && !own(kGuest, kLion));
    g_game[kGuest].paid(kItsHide);
    CHECK(own(kGuest, kLion) && !own(kFriend, kLion));
    CHECK(g_game[kFriend].reward(kItsHide));
    settle();
    CHECK(!own(kFriend, kLion));
    later(1.1);
    settle();
    CHECK(own(kFriend, kLion));
    // A script that is not known to set it; one of another map. (What they leave is ours: it is not for that.)
    CHECK(g_game[kGuest].reward(10007195) && g_game[kGuest].reward(540170));
    script(kGuest, 90005999, kStormveil, 10000291, true);
    script(kGuest, 90005300, kElsewhere, 10000495, true);
    CHECK(!own(kGuest, 10000291) && !own(kGuest, 10000495));
    // The boss: the host's victory is everybody's. What a script opens behind it: only where the boss is dead at home too.
    script(kGuest, 10002860, kStormveil, kAfterBoss, true);
    CHECK(own(kGuest, kAfterBoss));
    script(kHost, 10002800, kStormveil, kBoss, true);
    settle();
    CHECK(own(kGuest, kBoss) && own(kFriend, kBoss));
    // A door, by its call; the same flag by nobody known: not.
    g_game[kGuest].by_object(kDoor, true);
    CHECK(own(kGuest, kDoor));
    g_game[kGuest].script(kDoor + 1, true);
    settle();
    CHECK(!own(kGuest, kDoor + 1) && g_game[kHost].get(kDoor + 1));
    // A talk, by its call and its number, with 3260 alike: everybody's. Of a talk that is not known: nobody's.
    g_game[kGuest].talks(999000);
    g_game[kGuest].by_talk(kTalkDeed, true);
    settle();
    CHECK(g_game[kHost].get(kTalkDeed) && !own(kGuest, kTalkDeed) && !own(kFriend, kTalkDeed));
    g_game[kGuest].by_talk(kTalkDeed, false);
    settle();
    later(11);
    g_game[kGuest].talks(kTalk);
    g_game[kGuest].by_talk(kTalkDeed, true);
    g_game[kGuest].by_talk(kMemory, true);
    CHECK(!own(kGuest, kMemory));  // decided when the frame is over
    settle();
    CHECK(own(kGuest, kTalkDeed) && own(kFriend, kTalkDeed) && own(kGuest, kMemory) && own(kFriend, kMemory));
    // A person's step, the host's and a guest's.
    script(kHost, 3279, kStormveil, 3265, true);
    settle();
    script(kGuest, 3279, kStormveil, 3265, false);
    script(kGuest, 3279, kStormveil, 3266, true);
    settle();
    CHECK(g_game[kHost].get(3266) && !own(kGuest, 3265) && own(kGuest, 3266) && !own(kFriend, 3265) && own(kFriend, 3266));
    // The person dies, by the guest's hand, and the friend stands elsewhere at home by now. It goes home when nothing has taken it
    // back for a moment; then what lies there. And the host's game tells of what the host had from them long ago.
    go(kFriend);
    at_home(kFriend, 3266, false);
    at_home(kFriend, 3265, true);
    arrive(kFriend, kElsewhere);
    g_game[kHost].has_lot(100500);
    CHECK(g_game[kHost].lot(1) == 0);
    script(kGuest, 90005702, kStormveil, 3260, false);
    script(kGuest, 90005702, kStormveil, 3263, true);
    settle();
    CHECK(own(kGuest, 3263) && !own(kGuest, 3260) && !own(kFriend, 3263) && own(kFriend, 3260));
    later(3.1);
    settle();
    CHECK(own(kFriend, 3263) && !own(kFriend, 3260) && own(kFriend, 3266) && !own(kFriend, 3265));
    CHECK(g_game[kHost].lot(1) == 100500 && g_game[kHost].lot(1) == 0 && g_game[kGuest].lot(1) == 0);
    for (const bool on : {false, true}) script(kHost, 90005702, kStormveil, 3263, on), settle();
    CHECK(g_game[kHost].lot(1) == 0);  // once
    CHECK(g_game[kGuest].lot(0) == 0 && g_game[kFriend].lot(0) == 0);
    // A lift, and a victory of the host's: Maliketh, with all that only Melina gives.
    CHECK(flagtable::of(10000520).group == flagtable::kWorldDeed);
    script(kGuest, 90005500, kStormveil, 10000520, true);
    CHECK(!own(kGuest, 10000520));
    go(kFriend);
    CHECK(g_game[kFriend].lot(0) == 110500 && g_game[kFriend].lot(0) == 0);  // what the dead have left
    CHECK(g_game[kFriend].heard(110500, 0, 3263) == 1);                      // unless it lies there for them; by the death at home
    arrive(kFriend, kElsewhere);
    for (uint32_t f : {13000800u, 9116u}) script(kHost, 13002800, map4(13, 0, 0, 0), f, true);
    settle();
    later(1.1);
    settle();
    for (int id : {kGuest, kFriend}) {
        for (uint32_t f : {9116u, 13000800u, 4680u, 4681u, 105u, 71190u}) CHECK(own(id, f));
        CHECK(!own(id, 110) && g_game[id].lot(0) == 100000 && g_game[id].lot(0) == 100010 && g_game[id].lot(0) == 0);
    }
    CHECK(!own(kHost, 4680) && g_game[kHost].lot(0) == 0);
    // What the host alone decides, and an ending.
    for (uint32_t f : {118u, 300u, 9400u, 20u}) script(kHost, 0, 0, f, true);
    settle();
    for (uint32_t f : {118u, 300u, 9400u, 20u}) CHECK(!own(kGuest, f) && !own(kFriend, f));
    for (uint32_t f : {118u, 300u, 9400u, 20u}) script(kHost, 0, 0, f, false);
    settle();
    // Nobody hears of a write home, neither from us nor from the game.
    CHECK(g_mail.empty() && g_game[kGuest].packets() == 0 && g_game[kFriend].packets() == 0);
    // Paid in the last moment: asked once more on the way home.
    script(kGuest, 90005300, kStormveil, kLast, true);
    CHECK(!own(kGuest, kLast) && g_game[kGuest].reward(kItsMark));
    const bool foe = own(kGuest, kFoe), there = g_game[kHost].get(10000291);
    g_game[kGuest].shuts();
    go(kGuest);
    CHECK(own(kGuest, kLast) && g_game[kGuest].shuts() == 1 && g_game[kHost].shuts() == 0);
    CHECK(foe && g_game[kGuest].get(kFoe) && g_game[kGuest].get(3266) && !g_game[kGuest].get(3265) && there &&
          !g_game[kGuest].get(10000291));
    go(kFriend);
    CHECK(g_game[kGuest].lot(0) == 110500 && g_game[kGuest].lot(0) == 0 && g_game[kFriend].lot(0) == 0);  // (nobody died in the friend's last visit)
    g_game[kGuest].talks(0);
}

// Only in the visit, only for a co-op guest, only on the main thread, only from the game's own code.
void when() {
    const uint32_t kBoss = 10000800, kBefore = 1042360800, kFoe = 10000496, kEarly = 10008251, kLater = 14000850;
    CHECK(g_game[kGuest].reward(540172));  // what it leaves is ours: nothing waits for that
    script(kHost, 90005860, kStormveil, kBefore, true);
    // On the way in: the host's news come before the load.
    g_in[kGuest] = true;
    g_game[kGuest].begin(kWorld);
    g_game[kHost].joined(kGuest);
    settle();
    script(kHost, 10002800, kStormveil, kBoss, true);
    script(kHost, 13002800, kStormveil, 13000830, true);
    script(kHost, 90005300, kStormveil, kEarly, true);
    settle();
    CHECK(!own(kGuest, kBoss) && !own(kGuest, kBefore));
    const uint64_t untouched = g_game[kGuest].own_flags();
    g_game[kGuest].load(0);  // a load that ends in our own world, with the host's copy here already: nothing is taken
    settle();
    CHECK(g_game[kGuest].own_flags() == untouched);
    g_game[kGuest].stands_at(kStormveil);
    g_game[kGuest].load(1);
    // The boss fell while we came: ours too, whether our own world has come to it or not. What was beaten before: not, nor a deed.
    CHECK(own(kGuest, kBoss) && !own(kGuest, kBefore) && g_game[kGuest].get(kBefore) && g_game[kGuest].before_us(kBefore));
    CHECK(own(kGuest, 13000830) && g_game[kGuest].get(13000830) && !own(kGuest, kEarly) && g_game[kGuest].get(kEarly));
    settle();
    CHECK(!own(kGuest, kBefore));
    // Another thread's; a packet's.
    g_game[kGuest].event_in(90005300, kStormveil);
    g_game[kGuest].other_thread(kFoe, true);
    CHECK(!own(kGuest, kFoe) && g_game[kGuest].get(kFoe));
    g_game[kGuest].script(kFoe, false);
    g_game[kGuest].packet_1a(1052380800, true);
    CHECK(!own(kGuest, 1052380800));
    g_game[kGuest].event_in(0, 0);
    // A load runs, or the player stands nowhere, and the world's flags are not in use: a deed counts nowhere, what is seen
    // waits.
    settle();
    g_game[kGuest].loads(true);
    script(kGuest, 90005300, kStormveil, kFoe, true);
    CHECK(!own(kGuest, kFoe));
    g_game[kGuest].script(kFoe, false);
    g_game[kGuest].loads(false);
    g_game[kGuest].stands_at(0);
    script(kGuest, 90005300, kStormveil, kFoe, true);
    CHECK(!own(kGuest, kFoe));
    g_game[kGuest].own_flags_in_use();
    script(kHost, 14002850, map4(14, 0, 0, 0), kLater, true);
    settle();
    CHECK(!own(kGuest, kLater));
    g_game[kGuest].load(1);
    settle();
    CHECK(own(kGuest, kLater) && !own(kGuest, kBefore));
    // The link is lost: the session's end alone comes, and the player still stands in the host's world.
    g_game[kGuest].stands_at(kStormveil);
    CHECK(g_game[kGuest].home_counts());
    g_game[kGuest].end();
    CHECK(!g_game[kGuest].home_counts());  // the next visit begins with nothing of this one
    g_in[kGuest] = false;
    const uint64_t before = g_game[kGuest].own_flags();
    script(kGuest, 90005300, kStormveil, 10000495, true);
    script(kGuest, 10002800, kStormveil, 9101, true);
    CHECK(g_game[kGuest].own_flags() == before);
    g_game[kGuest].load(0);
    // An invader: nothing.
    g_game[kGuest].begin_as(3, 9);
    g_game[kGuest].load(1);
    script(kGuest, 90005300, kStormveil, 10000495, true);
    script(kGuest, 10002800, kStormveil, 9101, true);
    CHECK(!own(kGuest, 10000495) && !own(kGuest, 9101));
    g_game[kGuest].end();
    g_game[kGuest].load(0);
    CHECK(g_game[kGuest].own_flags() == before);
}

// A boss that falls between the first copy and the end of the first load: no message tells of it later.
void on_the_way() {
    constexpr uint32_t kFell = 1035420800, kStood = 1036480800;  // the second one had fallen before
    script(kHost, 90005860, kStormveil, kStood, true);
    settle();
    g_in[kGuest] = true;
    g_game[kGuest].begin(kWorld);
    g_game[kHost].joined(kGuest);
    settle();
    script(kHost, 90005860, kStormveil, kFell, true);
    settle();
    CHECK(!own(kGuest, kFell));
    g_game[kGuest].stands_at(kElsewhere);
    g_game[kGuest].load(1);
    CHECK(own(kGuest, kFell) && !own(kGuest, kStood) && g_game[kGuest].get(kStood));
    go(kGuest);
}

// A friend in a fight that began at a sign: the flags there are that person's, and go nowhere. The host is back first, and
// what its game has held back until then goes home when the friend is back as well.
void in_a_persons_world() {
    std::vector<uint32_t> free;
    for (const uint32_t f : homerules::always()) {
        if (f > 1000000000 && f % 1000 == 800 && !own(kGuest, f) && !g_game[kHost].get(f)) free.push_back(f);
    }
    CHECK(free.size() > 2);
    const uint32_t fell = free[free.size() - 1], theirs = free[free.size() - 2];
    // And a talk's deed and a person's step, alike in both worlds before them (deeds() above): in that empty store nothing is.
    constexpr uint32_t kPerson = 3260, kStep = 3265, kTalkDeed = 10009351;
    std::vector<uint32_t> of_person{kTalkDeed};
    for (uint32_t f = kPerson; f < kPerson + 11; ++f) of_person.push_back(f);
    std::map<int, std::vector<bool>> was;
    for (int id : {kHost, kGuest}) {
        for (const uint32_t f : of_person) was[id].push_back(own(id, f)), at_home(id, f, f == kPerson);
    }
    settle();
    arrive(kGuest, kStormveil);
    g_game[kGuest].load(2);
    const uint64_t before = g_game[kGuest].own_flags();
    script(kGuest, 90005860, kStormveil, theirs, true);
    script(kHost, 90005860, kStormveil, fell, true);
    g_game[kHost].talks(302001000);
    g_game[kHost].by_talk(kTalkDeed, true);
    settle();
    script(kHost, 3279, kStormveil, kStep, true);
    settle();
    later(2);
    settle();
    CHECK(g_game[kGuest].get(theirs) && !g_game[kGuest].get(fell));
    CHECK(g_game[kGuest].own_flags() == before && !g_game[kHost].get(theirs));
    g_game[kGuest].load(1);
    settle();
    CHECK(own(kGuest, fell) && !own(kGuest, theirs) && g_game[kGuest].get(fell) && !g_game[kGuest].get(theirs));
    CHECK(own(kGuest, kTalkDeed) && own(kGuest, kStep));
    go(kGuest);
    for (int id : {kHost, kGuest}) {
        for (size_t i = 0; i < of_person.size(); ++i) at_home(id, of_person[i], was[id][i]);
    }
    script(kHost, 90005860, kStormveil, fell, false);
    at_home(kGuest, fell, false);
    settle();
}

// A fight at another sign is won in the host's world: the mark is each player's own. It goes home where the story has come to
// that sign too, or where somebody is dead with it; not where the other side was taken. "The player has fallen", said of a
// friend, is told to nobody, and of the host neither while a friend is in there. All of it only in the host's fight: at home the same scripts write what they like.
void won_at_a_sign() {
    constexpr uint32_t kMillicent = 7610, kHerSisters = 7611, kHerSign = 15009208, kJerren = 7609, kSellen = 7608, kHisSign = 1034509269,
                       kHaligtree = map4(15, 0, 0, 0), kRaya = map4(14, 0, 0, 0), kFell = 21002728, kLastWords = 21002732;
    for (const uint32_t f : {kMillicent, kHerSisters, kJerren, kSellen}) CHECK(flagtable::of(f).group == flagtable::kOwn && !own(kGuest, f));
    const auto fight = [](uint32_t event, uint32_t map, uint32_t flag, bool nothing_written = false) {
        const std::string line = "[home] " + std::to_string(flag) + " on";
        arrive(kGuest, map);
        g_game[kGuest].load(2);
        settle();
        if (nothing_written) g_game[kGuest].no_home(true);
        const int said = g_game[kGuest].lines(line.c_str());
        script(kGuest, event, map, flag, true);
        const bool went = own(kGuest, flag);
        CHECK(g_game[kGuest].lines(line.c_str()) == said + 1);
        if (nothing_written) g_game[kGuest].no_home(false);
        settle();
        CHECK(!g_game[kHost].get(flag) && !own(kHost, flag));
        g_game[kGuest].load(1);
        settle();
        go(kGuest);
        CHECK(own(kGuest, flag) == went);
        at_home(kGuest, flag, false);
        return went;
    };
    const bool was = own(kGuest, kHerSign), was_his = own(kGuest, kHisSign);
    at_home(kGuest, kHerSign, false);
    CHECK(!fight(90005797, kHaligtree, kMillicent));
    at_home(kGuest, kHerSign, true);
    CHECK(fight(90005797, kHaligtree, kMillicent) && !fight(90005797, kHaligtree, kMillicent, true));
    at_home(kGuest, kHerSisters, true);
    CHECK(!fight(90005797, kHaligtree, kMillicent));
    at_home(kGuest, kHerSisters, false);
    at_home(kGuest, kHisSign, false);
    CHECK(!fight(14002165, kRaya, kJerren));  // dead at home, Jerren would begin no festival there, and nobody would meet Radahn
    at_home(kGuest, 9130, true);
    CHECK(fight(14002165, kRaya, kJerren));
    at_home(kGuest, kSellen, true);
    CHECK(!fight(14002165, kRaya, kJerren));
    at_home(kGuest, kSellen, false);
    at_home(kGuest, 9130, false);
    at_home(kGuest, kHerSign, was), at_home(kGuest, kHisSign, was_his);

    constexpr uint32_t kShadowKeep = map4(21, 0, 0, 0);
    arrive(kGuest, kShadowKeep);
    g_game[kGuest].load(2);
    for (int id : {kHost, kGuest}) g_game[id].packet_43(kFell, false);  // (the map's own block, there while it is loaded)
    for (int id : {kHost, kGuest}) script(id, 21000714, kShadowKeep, kFell, true), script(id, 21000712, kShadowKeep, kLastWords, true);
    CHECK(!g_game[kGuest].get(kFell) && g_game[kGuest].get(kLastWords) && g_game[kHost].get(kFell) && g_game[kHost].get(kLastWords));
    for (const bool with_a_friend : {true, false}) {
        g_game[kHost].packet_43(kFell, false);
        g_game[kHost].friend_in_there(with_a_friend);
        script(kHost, 21000714, kShadowKeep, kFell, true);
        CHECK(g_game[kHost].get(kFell) != with_a_friend);
    }
    g_game[kGuest].load(1);
    settle();
    go(kGuest);
    for (int id : {kHost, kGuest}) g_game[id].block_away(kFell / 1000);
}

// Leda's people are beaten in the host's fight, inside a store of flags of its own. The script says so in the friend's own flags,
// which go straight into the save: that is stopped, and once the friend is back in the host's world all of it goes home in one
// go, wherever the stories stand there. Whoever stood in the fight is dead at home, whoever did not lives on.
void beaten_with_them() {
    constexpr uint32_t kWon = homerules::kLedaIsBeaten, kOpen = 20019257, kEnirIlim = 0x14010000, kEvent = 20012146;
    CHECK(flagtable::of(kWon).group == flagtable::kOwn);
    const std::vector<uint32_t> there{4360, 4365, 4380, 4385, 4440, 4447, 4560, 4565, 4890, 4892, 4893, 4908, 4928, kOpen};
    const std::vector<uint32_t> behind{4360, 4366, 4380, 4385, 4440, 4445, 4560, 4565, 4890, 4893, 4895};
    const std::vector<uint32_t> over{4370, 4448, 4566, 4896, 4898, 4909, 4902, 4924, kWon};
    const std::vector<uint32_t> away{4366, 4445, 4565, 4895};  // the steps before, and Moore, who was not in the fight
    std::vector<uint32_t> all(there);
    for (const auto* v : {&behind, &over}) all.insert(all.end(), v->begin(), v->end());
    all.push_back(20019256), all.push_back(4897), all.push_back(4900);
    const auto set = [&](int id, const std::vector<uint32_t>& on) {
        for (const uint32_t f : all) at_home(id, f, std::count(on.begin(), on.end(), f) != 0);
    };
    const auto is_over = [&] {
        for (const uint32_t f : over) CHECK(own(kGuest, f));
        for (const uint32_t f : away) CHECK(!own(kGuest, f));
        CHECK(own(kGuest, 4360) && own(kGuest, 4385) && !own(kGuest, 4928) && !own(kGuest, kOpen));
    };
    const auto lots = [&](uint32_t which) {
        int n = 0;
        while (const uint32_t lot = g_game[kGuest].lot(0)) n += lot == which;
        return n;
    };
    enum { kFights, kNothingWritten, kSessionEnds, kOtherThread };
    for (const int how : {kFights, kNothingWritten, kSessionEnds, kOtherThread}) {
        set(kHost, there), set(kGuest, behind);
        settle();
        lots(0);
        arrive(kGuest, kEnirIlim);
        g_game[kGuest].load(2);
        settle();
        g_game[kGuest].no_home(how == kNothingWritten);
        if (how == kSessionEnds) g_game[kGuest].end();
        const uint64_t before = g_game[kGuest].own_flags();
        const int said = g_game[kGuest].lines("[home] Leda's people are beaten");
        g_game[kGuest].event_in(kEvent, kEnirIlim);
        if (how == kOtherThread) g_game[kGuest].other_thread(kWon, true); else g_game[kGuest].script(kWon, true);
        g_game[kGuest].event_in(0, 0);
        CHECK(!g_game[kGuest].get(kWon) && g_game[kGuest].own_flags() == before);  // nothing yet, and never by the script
        CHECK(g_game[kGuest].lines("[home] Leda's people are beaten") == said + 1);
        if (how != kSessionEnds) {
            g_game[kGuest].load(1);
            settle(), later(1.1), settle();
        }
        if (how == kFights) is_over(); else CHECK(g_game[kGuest].own_flags() == before);
        CHECK(g_game[kGuest].lines("[home] 7625 on would go home") == (how >= kNothingWritten ? 1 : 0));
        go(kGuest);
        g_game[kGuest].no_home(false);
        CHECK(own(kGuest, kWon) == (how == kFights));
        CHECK(lots(10420) == 0);  // the script itself gives the sword in the fight
        g_game[kHost].end();
        g_game[kHost].begin(kWorld);
    }
    // In the session, but not in the fight: the host's own script ends Leda's story, and that comes to everybody.
    set(kHost, there), set(kGuest, behind);
    settle();
    arrive(kGuest, kElsewhere);
    script(kHost, 4843, 0, 20019256, true);
    script(kHost, 4459, 0, 4447, false), script(kHost, 4459, 0, 4448, true);
    settle();
    CHECK(!own(kGuest, kWon) && !own(kGuest, 4448));
    later(3.5), settle();
    is_over();
    CHECK(lots(10420) == 1);
    go(kGuest);
    CHECK(lots(10420) == 0);
    // What Leda and those who fell with her have given to the host goes to the friends.
    g_game[kHost].end();
    set(kHost, there), set(kGuest, behind);
    g_game[kHost].begin(kWorld);
    settle();
    for (const uint32_t lot : {105900u, 107300u, 106410u}) g_game[kHost].has_lot(lot);  // Leda's, Dane's, Moore's
    while (g_game[kHost].lot(1)) {}
    script(kHost, 4459, 0, 4447, false), script(kHost, 4459, 0, 4448, true);
    g_game[kHost].tick();
    std::vector<uint32_t> told;
    while (const uint32_t lot = g_game[kHost].lot(1)) told.push_back(lot);
    std::sort(told.begin(), told.end());
    CHECK(told == std::vector<uint32_t>({105900, 107300}));
    // A mark that would kill somebody at home, where that would shut a way.
    // (the visit is over, and they still stand in the host's fight)
    CHECK(g_game[kGuest].shuts_a_way(7609) && !g_game[kGuest].shuts_a_way(7601));
    at_home(kGuest, 9130, true);
    CHECK(!g_game[kGuest].shuts_a_way(7609));
    at_home(kGuest, 9130, false);
    arrive(kGuest, kEnirIlim);
    for (const bool in_a_fight : {false, true}) {
        if (in_a_fight) g_game[kGuest].load(2);
        for (const uint32_t mark : {7601u, 7608u, 7610u, 7621u, 7623u, 7625u}) CHECK(!g_game[kGuest].shuts_a_way(mark));
        CHECK(g_game[kGuest].shuts_a_way(7609));
        bool so = false;
        std::thread([&so] { so = g_game[kGuest].shuts_a_way(7609) && !g_game[kGuest].shuts_a_way(7601); }).join();
        CHECK(so);
    }
    g_game[kGuest].load(1);
    go(kGuest);
    at_home(kGuest, 9130, true);
    arrive(kGuest, kEnirIlim);
    CHECK(!g_game[kGuest].shuts_a_way(7609));
    go(kGuest);
    at_home(kGuest, 9130, false);
    // Alone in a fight of our own the flag is ours, and a host has it from their own.
    at_home(kGuest, kWon, false);
    script(kGuest, kEvent, kEnirIlim, kWon, true);
    script(kHost, kEvent, kEnirIlim, kWon, true);
    CHECK(own(kGuest, kWon) && own(kHost, kWon));
    set(kHost, {}), set(kGuest, {});
    settle();
}

// A person who stands at the same step in both worlds, and the host goes on by two steps in one frame: ours is there too. And a
// second full copy in the middle of a visit: that is the world as it is, and nobody's deed.
void moments() {
    constexpr uint32_t kBoss = 1034450800, kPerson = 3360, kSteps[] = {3365, 3366, 3367};
    for (uint32_t f : kSteps) CHECK(flagtable::of(f).group == flagtable::kWorldNpcStep && homerules::person_of(f) == kPerson);
    for (int id : {kHost, kGuest}) {
        at_home(id, kPerson, true);
        at_home(id, kSteps[0], true);
    }
    settle();
    arrive(kGuest, kStormveil);
    for (int i = 0; i < 2; ++i) {
        script(kHost, kPerson + 19, kStormveil, kSteps[i], false);
        script(kHost, kPerson + 19, kStormveil, kSteps[i + 1], true);
        g_game[kHost].tick();
    }
    CHECK(g_mail.size() == 2);
    settle();
    CHECK(g_game[kGuest].get(kSteps[2]) && !g_game[kGuest].get(kSteps[0]));
    CHECK(!own(kGuest, kSteps[0]) && !own(kGuest, kSteps[1]) && own(kGuest, kSteps[2]));

    g_in[kGuest] = false;  // the host's news of this are lost
    script(kHost, 14002800, kStormveil, kBoss, true);
    settle();
    g_in[kGuest] = true;
    CHECK(!g_game[kGuest].get(kBoss));
    const uint64_t before = g_game[kGuest].own_flags();
    g_game[kHost].joined(kGuest);
    settle();
    CHECK(g_game[kGuest].get(kBoss) && !own(kGuest, kBoss) && g_game[kGuest].own_flags() == before);
    g_game[kGuest].load(1);  // the next trip: it was not there when we came
    CHECK(own(kGuest, kBoss));
    go(kGuest);
}

// A map loads in one of the games, and its scripts put the host's old state on again, off first: nobody has done anything.
void old_state() {
    // For each of the three their own: one that three games turn on and off in a second would be left alone (flagsync.h).
    constexpr uint32_t kFell[] = {0, 1043300800, 1043370800, 1045390800}, kFoes[] = {35000494, 35000491, 35000492, 35000493};
    for (int i = 1; i <= kPlayers; ++i) {
        size_t n = 0;
        CHECK(flagtable::of(kFell[i]).group == flagtable::kWorldWitnessed && !homerules::asks(kFell[i], 0, &n) && homerules::leaves(kFell[i]).empty());
        CHECK(!own(kGuest, kFell[i]) && !own(kFriend, kFell[i]));
        script(kHost, 90005860, kElsewhere, kFell[i], true);
        script(kHost, 90005300, kElsewhere, kFoes[i], true);
    }
    settle();
    arrive(kGuest, kElsewhere);
    arrive(kFriend, kElsewhere);
    const uint64_t mine = g_game[kGuest].own_flags(), friends = g_game[kFriend].own_flags();
    // The game's own copies come late, for a map or with a load, and know less than ours: a script that runs then sees the
    // host's state as our messages have it, and what it says is no news.
    for (const bool load : {false, true}) {
        for (uint32_t f : {kFell[1], kFoes[1]}) {
            if (load) g_game[kGuest].packet_10(f, false), g_game[kGuest].load(1);
            else g_game[kGuest].packet_43(f, false);
            CHECK(g_game[kGuest].get(f));
            script(kGuest, f == kFell[1] ? 90005860 : 90005300, kElsewhere, f, true);
            CHECK(g_game[kGuest].own_flags() == mine);
        }
    }
    for (const int who : {kHost, kFriend, kGuest}) {
        for (const double after : {0.0, 0.1, 12.0}) {  // in one frame; in the next, as a script that ends; after a slow load
            for (uint32_t f : {kFell[who], kFoes[who]}) {
                for (const bool on : {false, true}) {
                    script(who, f == kFell[who] ? 90005860 : 90005300, kElsewhere, f, on);
                    if (after == 0) continue;
                    settle();
                    later(after);
                }
                script(kGuest, 90005300, kElsewhere, f, true);  // ours, which stands beside, says what is so already
            }
            settle();
            CHECK(g_game[kGuest].own_flags() == mine && g_game[kFriend].own_flags() == friends);
            for (uint32_t f : {kFell[who], kFoes[who]}) CHECK(g_game[kHost].get(f) && g_game[kGuest].get(f) && g_game[kFriend].get(f));
            later(12);
        }
    }
    // Done for real, it does.
    script(kGuest, 90005300, kElsewhere, kFoes[0], true);
    CHECK(own(kGuest, kFoes[0]) && !own(kFriend, kFoes[0]));
    go(kFriend);
    go(kGuest);
    Sleep(2100);  // `every_flag` turns them on and off again, and flagsync.h counts on the real clock
}

// What a player gives to a script of the host's world is gone from them: what they have for it is at home at once, and only
// theirs. Also in the seconds between the visit's end and the load, in which the script may still be running.
void payments() {
    constexpr uint32_t kHall = 370, kTurns = 34112150, kStatue = 90005620, kKeyed[] = {10000570, 10000575, 11100570, 11100575}, kFoe = 35000490;
    for (uint32_t f : kKeyed) CHECK(!own(kGuest, f) && !g_game[kHost].get(f));
    arrive(kGuest, kElsewhere);
    arrive(kFriend, map4(34, 11, 0, 0));
    for (const bool on : {true, false}) {
        script(kGuest, kTurns, map4(34, 11, 0, 0), kHall, on);
        CHECK(own(kGuest, kHall) == on);
        settle();
        CHECK(g_game[kHost].get(kHall) == on && g_game[kFriend].get(kHall) == on && !own(kFriend, kHall));
    }
    script(kHost, kStatue, kStormveil, kKeyed[3], true);
    settle();
    CHECK(!own(kGuest, kKeyed[3]) && !own(kFriend, kKeyed[3]));
    g_game[kFriend].no_home(true);
    script(kFriend, kStatue, kStormveil, kKeyed[3], true);
    CHECK(!own(kFriend, kKeyed[3]));
    g_game[kFriend].no_home(false);
    go(kFriend);
    g_game[kGuest].going_home();
    script(kGuest, kStatue, kStormveil, kKeyed[0], true);
    script(kGuest, 90005300, kElsewhere, kFoe, true);
    CHECK(own(kGuest, kKeyed[0]) && !own(kGuest, kFoe));
    settle();
    g_game[kGuest].end();
    g_in[kGuest] = false;
    script(kGuest, kStatue, kStormveil, kKeyed[1], true);
    script(kGuest, 90005300, kElsewhere, kFoe, true);
    CHECK(own(kGuest, kKeyed[1]) && !own(kGuest, kFoe));
    g_game[kGuest].load(0);
    settle();
    CHECK(own(kGuest, kKeyed[0]) && own(kGuest, kKeyed[1]) && !own(kGuest, kFoe));
    g_game[kGuest].begin_as(3, 9);  // an invader: the game's own bans hold, and nothing goes home
    g_game[kGuest].load(1);
    script(kGuest, kStatue, kStormveil, kKeyed[2], true);
    CHECK(!own(kGuest, kKeyed[2]));
    g_game[kGuest].end();
    g_game[kGuest].load(0);
}

// What a talk takes out of a guest's bag, and what comes of it.
void a_talk_takes() {
    constexpr uint32_t kTalk = 302001000, kTwins = 600001110, kGoods = 0x40000000, kSomething = kGoods | 8193, kBell = kGoods | 8910,
                       kBasin = 330016000, kReborn = 200001400, kWares = 11109710, kPerson = 3260, kPoint = 3269;
    constexpr uint32_t kWrites[] = {10009353, 10009354, 10009355, 10009356};
    Wire& me = g_game[kGuest];
    for (uint32_t f : kWrites) CHECK(!own(kGuest, f) && !g_game[kHost].get(f));
    CHECK(!own(kGuest, kWares) && !own(kGuest, kWares + 1));
    CHECK(!me.pays(kTalk, kSomething) && !me.pays(kTwins, kBell) && me.pays(kReborn, kGoods | 8185) && !own(kGuest, kWares));  // at home
    std::set<uint32_t> steps;  // the person stands at the same point in both worlds
    for (uint32_t f = kPerson; f < kPerson + 20; ++f) {
        if (own(kGuest, f)) steps.insert(f);
        at_home(kGuest, f, g_game[kHost].get(f));
    }
    const bool alike = own(kGuest, kPoint);
    for (const bool same : {false, true}) {
        at_home(kGuest, kPoint, same ? alike : !alike);
        arrive(kGuest, kStormveil);
        me.talks(kTalk);
        // Wares: at home in the same moment, wherever anybody stands. A bath, a basin.
        const uint32_t bell = same;
        CHECK(me.pays(kTwins, kBell + bell) && own(kGuest, kWares + bell) && me.pays(kTwins, kBell + bell));
        CHECK(me.pays(kReborn, kGoods | 8185) && !me.pays(kBasin, kGoods | 130));
        // What a story waits for: only where it stands alike.
        CHECK(me.pays(kTalk, kSomething) == same);
        me.by_talk(kWrites[0], true);
        settle();
        CHECK(own(kGuest, kWrites[0]) == same && g_game[kHost].get(kWrites[0]));
        if (same) {
            me.another();
            // From the payment on all that this talk says goes home, whatever the others do to the story in the meantime.
            script(kHost, 0, 0, kWrites[1], true);
            settle();
            CHECK(!own(kGuest, kWrites[1]));
            me.by_talk(kWrites[2], true);
            settle();
            CHECK(own(kGuest, kWrites[2]) && me.another() == 0);
            // Not for ever: the next time it is asked again.
            later(61);
            me.by_talk(kWrites[3], true);
            settle();
            CHECK(!own(kGuest, kWrites[3]) && !me.pays(kTalk, kSomething));
            later(61);
            CHECK(!me.pays(kTalk, kSomething));
            // A friend's talk is a friend's: both others hear whose talk has moved something.
            arrive(kFriend, kStormveil);
            for (int id : {kHost, kGuest, kFriend}) g_game[id].another();
            g_game[kFriend].talks(kTalk);
            g_game[kFriend].by_talk(kWrites[3], false);
            settle();
            CHECK(me.another() == kTalk && g_game[kHost].another() == kTalk && g_game[kFriend].another() == 0);
            // What it does for a moment, for the scripts of who stands beside; and the host's, wherever the host is.
            constexpr uint32_t kMoment = 10002705;
            g_game[kHost].stands_at(kElsewhere);
            for (const uint32_t place : {kStormveil, kElsewhere}) {
                me.stands_at(place);
                g_game[kFriend].by_talk(kMoment, true);
                settle();
                g_game[kFriend].by_talk(kMoment, false);
                settle();
                CHECK(g_game[kHost].get(kMoment) && me.get(kMoment) == (place == kStormveil) && !own(kGuest, kMoment));
                Sleep(300);
                settle();
                CHECK(!g_game[kHost].get(kMoment) && !me.get(kMoment));
            }
            g_game[kFriend].talks(0);
            // What is handed over by the piece is a number over five flags, the first its lowest bit: it goes home whole.
            constexpr uint32_t kGurranq = 202006000, kGiven = 1051439230;
            const auto at_home_is = [&](uint32_t n) {
                bool all = true;
                for (uint32_t i = 0; i < 5; ++i) all = all && own(kGuest, kGiven + i) == ((n >> i & 1) != 0);
                return all;
            };
            me.talks(kGurranq);
            for (const uint32_t n : {3u, 4u}) {
                CHECK(me.pays(kGurranq, kGoods | 2090));
                me.talk_counts(kGiven, 5, n);
                settle();
                CHECK(at_home_is(n) && g_game[kHost].get(kGiven + 2) == (n == 4) && own(kFriend, kGiven + 2) == (n == 4));
            }
            later(61);
            g_game[kHost].talks(kGurranq);
            g_game[kHost].talk_counts(kGiven, 5, 9);
            settle();
            CHECK(at_home_is(9));
            g_game[kHost].script_counts(kGiven, 5, 2);  // (no script does it: now the two worlds do not count alike)
            for (int id : {kGuest, kFriend}) g_game[id].script_counts(kGiven, 5, 2);
            later(61);
            CHECK(!me.pays(kGurranq, kGoods | 2090));
            me.talk_counts(kGiven, 5, 5);
            settle();
            CHECK(at_home_is(9) && g_game[kHost].get(kGiven + 2));
            g_game[kHost].talks(0);
            go(kFriend);
        }
        // Nothing can go home: nothing is taken but for the player's own use.
        me.no_home(true);
        CHECK(!me.pays(kTwins, kBell + 5) && !me.pays(kTalk, kSomething) && !own(kGuest, kWares + 5));
        me.no_home(false);
        me.going_home();
        CHECK(!me.pays(kTwins, kBell + 5) && !me.pays(kTalk, kSomething) && !own(kGuest, kWares + 5) && me.pays(kReborn, kGoods | 8185));
        me.talks(0);
        go(kGuest);
        for (uint32_t f : kWrites) {
            script(kHost, 0, 0, f, false);
            for (int id : {kGuest, kFriend}) at_home(id, f, false);
        }
        settle();
        later(12);  // (else the same deed again is a map's load)
    }
    CHECK(own(kGuest, kWares) && own(kGuest, kWares + 1));
    for (uint32_t f = kPerson; f < kPerson + 20; ++f) at_home(kGuest, f, steps.count(f) != 0);
    for (uint32_t f : {kWares, kWares + 1}) at_home(kGuest, f, false);
    for (int id : {kHost, kGuest, kFriend}) g_game[id].script_counts(1051439230, 5, 0);
}

// Queelign, beaten first by a guest while the others were elsewhere: every game's count says so a little later (counts.h), and
// so do the guests' own worlds, where that victory came home and the count did not.
void a_count() {
    constexpr uint32_t kBelurat = 4875, kChurch = 4876, kOnce = 4861, kTwice = 4862, kBoth = 4860, kInsignia = 106920, kKey = 106930;
    const auto wait = [](int seconds) {
        for (int i = 0; i < seconds; ++i) {
            later(1);
            settle();
        }
    };
    arrive(kGuest, kStormveil);
    arrive(kFriend, kElsewhere);
    for (int id : {kHost, kGuest, kFriend}) {
        while (g_game[id].lot(0)) {}
    }
    script(kGuest, 90005754, kStormveil, kBelurat, true);
    settle();
    wait(8);  // once: that is the script's business
    for (int id : {kHost, kGuest, kFriend}) CHECK(g_game[id].get(kBelurat) && !g_game[id].get(kOnce) && !g_game[id].lot(0));
    g_game[kFriend].has_lot(kInsignia);
    script(kGuest, 90005754, kStormveil, kChurch, true);
    settle();
    wait(3);
    for (int id : {kHost, kGuest, kFriend}) CHECK(g_game[id].get(kChurch) && !g_game[id].get(kTwice) && !g_game[id].get(kBoth));
    wait(5);
    for (int id : {kHost, kGuest, kFriend}) CHECK(!g_game[id].get(kOnce) && g_game[id].get(kTwice) && g_game[id].get(kBoth));
    CHECK(g_game[kHost].lot(0) == kInsignia && g_game[kHost].lot(0) == kKey && !g_game[kHost].lot(0));  // in their own world
    for (int id : {kGuest, kFriend}) {
        CHECK(!own(id, kTwice) && !own(id, kBoth) && !g_game[id].lot(0));
        CHECK(own(id, kBelurat) && own(id, kChurch));  // the victories are everybody's
        go(id);
    }
    wait(3);
    for (int id : {kGuest, kFriend}) CHECK(!own(id, kTwice) && !g_game[id].lot(0));
    wait(5);
    for (int id : {kGuest, kFriend}) CHECK(!own(id, kOnce) && own(id, kTwice) && own(id, kBoth));
    CHECK(g_game[kGuest].lot(0) == kInsignia && g_game[kGuest].lot(0) == kKey && !g_game[kGuest].lot(0));
    CHECK(g_game[kFriend].lot(0) == kKey && !g_game[kFriend].lot(0));
    for (const uint32_t f : {kBelurat, kChurch, kTwice, kBoth}) {
        for (int id : {kHost, kGuest, kFriend}) at_home(id, f, false);
    }
    settle();
}

// What the host's game tells of the dead: what it has had of them.
void the_dead() {
    arrive(kGuest, kStormveil);
    arrive(kFriend, kElsewhere);
    // Only what the host has had; and with Gowry how the last fight went.
    for (const uint32_t lot : {100310u, 103100u, 103110u}) g_game[kHost].has_lot(lot);
    CHECK(g_game[kHost].reward(7611));
    for (const uint32_t dead : {3183u, 4163u}) script(kHost, 90005702, kStormveil, dead, true);
    settle();
    for (const uint32_t told : {100310u, 103100u, 103110u, 7611u, 0u}) CHECK(g_game[kHost].lot(1) == told);
    CHECK(g_game[kGuest].lot(1) == 0 && g_game[kFriend].lot(1) == 0);
    // Written with the message itself: a link that breaks in the same frame takes nothing back.
    script(kHost, 3239, 0, 3226, true);
    g_game[kHost].tick();
    for (; !g_mail.empty(); g_mail.pop_front()) {
        const Mail& m = g_mail.front();
        g_game[m.to].message(m.from, m.data.data(), static_cast<uint32_t>(m.data.size()));
    }
    CHECK(own(kGuest, 3226) && own(kFriend, 3226));
    for (int id : {kGuest, kFriend}) {
        go(id);
        while (g_game[id].lot(0)) {}
    }
}

// The gift first, then the step it belongs to; but the visit's end waits for nothing, and nor does what is paid for after it.
void gifts_first() {
    std::vector<uint32_t> fell;  // victories that nobody has yet, and that nothing goes along with
    for (const uint32_t f : homerules::always()) {
        if (homerules::a_death(f) || homerules::stays(f) || !homerules::leaves(f).empty() || f == 110 || f == 9116 || f == 13000800) continue;
        if (!g_game[kHost].get(f) && !own(kGuest, f) && !own(kFriend, f)) fell.push_back(f);
    }
    CHECK(fell.size() >= 3);
    if (fell.size() < 3) return;
    arrive(kGuest, kElsewhere);
    arrive(kFriend, kElsewhere);
    const auto falls = [](uint32_t f) {
        script(kHost, 90005860, kElsewhere, f, true);
        settle();
        later(1.1);
        settle();
    };
    g_game[kGuest].waits(true);
    falls(fell[0]);
    CHECK(!own(kGuest, fell[0]) && own(kFriend, fell[0]));
    g_game[kGuest].paid(100500);  // one has come, and another is still to come
    CHECK(!own(kGuest, fell[0]));
    g_game[kGuest].waits(false);
    g_game[kGuest].paid(100500);
    CHECK(own(kGuest, fell[0]));
    // The last one was no gift after all (we had it): nobody says a word, and it goes home all the same.
    g_game[kGuest].waits(true);
    falls(fell[1]);
    CHECK(!own(kGuest, fell[1]));
    g_game[kGuest].waits(false);
    later(1.1);
    settle();
    CHECK(own(kGuest, fell[1]));
    g_game[kGuest].waits(true);
    falls(fell[2]);
    CHECK(!own(kGuest, fell[2]));
    g_game[kGuest].going_home();
    g_game[kGuest].end();
    CHECK(own(kGuest, fell[2]));
    constexpr uint32_t kPaid = 11100575;
    CHECK(!own(kGuest, kPaid));
    script(kGuest, 90005620, kStormveil, kPaid, true);
    CHECK(own(kGuest, kPaid));
    g_in[kGuest] = false;
    g_game[kGuest].load(0);
    g_game[kGuest].waits(false);
    settle();
    go(kFriend);
    for (int id : {kGuest, kFriend}) {
        while (g_game[id].lot(0)) {}
    }
}

// Whoever stands in their own world, and the tree has burned there, has the whistle and the medallion, or gets them now: at a
// game's start, after a visit, with their world open to others or not.
void melinas_two() {
    constexpr uint32_t kBurned = 110;
    Wire& me = g_game[kFriend];
    const auto next = [&me] {
        std::vector<uint32_t> lots;
        later(1.1);
        settle();
        while (const uint32_t lot = me.lot(0)) lots.push_back(lot);
        return lots;
    };
    const std::vector<uint32_t> none, both{100000, 100010};
    const auto again = [&] {  // a load, or a death
        me.can_take(false);
        CHECK(next() == none);
        me.can_take(true);
    };
    CHECK(!own(kFriend, kBurned));
    me.can_take(true);
    CHECK(next() == none);
    at_home(kFriend, kBurned, true);
    CHECK(next() == none);  // it burns while we stand there: she gives them herself
    again();
    CHECK(next() == both && next() == none);  // asked once
    again();
    me.no_home(true);
    CHECK(next() == none);
    me.no_home(false);
    me.begin_as(1, 5);
    again();
    CHECK(next() == both);
    me.end();
    // In another's world nobody asks; at home again, yes.
    again();
    CHECK(next() == both);
    arrive(kFriend, kElsewhere);
    CHECK(next() == none);
    again();
    CHECK(next() == none);
    go(kFriend);
    CHECK(next() == both);
    me.has_lot(100000);
    again();
    CHECK(next() == std::vector<uint32_t>{100010});
    me.has_lot(100010);
    again();
    CHECK(next() == none);
    at_home(kFriend, kBurned, false);
    me.can_take(false);
    settle();
}

// Whose own world was open before, and who is another's guest now: who dies there is not theirs to tell of.
void hosted_before() {
    constexpr uint32_t kPerson = 3700, kDead = kPerson + 3;
    CHECK(homerules::a_death(kDead) && homerules::person_of(kDead) == kPerson);
    const std::vector<uint32_t> lots = homerules::gives(kPerson);
    CHECK(!lots.empty() && !g_game[kHost].get(kDead) && !own(kFriend, kDead));
    for (const uint32_t lot : lots) g_game[kFriend].has_lot(lot), g_game[kHost].has_lot(lot);
    g_game[kFriend].begin_as(1, 5);
    g_game[kFriend].end();
    settle();
    arrive(kFriend, kElsewhere);
    while (g_game[kHost].lot(1)) {}
    script(kHost, 90005702, kStormveil, kDead, true);
    settle();
    CHECK(g_game[kFriend].get(kDead) && g_game[kFriend].lot(1) == 0 && g_game[kHost].lot(1) == lots[0]);
    while (g_game[kHost].lot(1)) {}
    go(kFriend);
    while (g_game[kFriend].lot(0)) {}
}

// Every lasting flag of the data, set by the host and by a guest's script that nobody knows: only what may go home does, the
// victories with what goes along, and after a moment the dead; and with the test key nothing at all.
void every_flag() {
    size_t n = 0;
    const uint32_t* blocks = flagtable::world_blocks(&n);
    std::vector<uint32_t> all;
    for (size_t i = 0; i < n; ++i) {
        for (uint32_t f = blocks[i] * 1000; f < blocks[i] * 1000 + 1000; ++f) {
            if (flagtable::of(f).group != flagtable::kUnknown && flagtable::lasting_world(f)) all.push_back(f);
        }
    }
    int home = 0;
    for (const bool key : {true, false}) {
        for (const int who : {kHost, kGuest}) {
            g_game[kGuest].no_home(key);
            g_game[kHost].end();  // each time a new evening: what several games change eight times in two seconds is passed
            g_game[kHost].begin(kWorld);  // on no more, and those two seconds are not this test's clock
            for (uint32_t f : all) {
                g_game[kHost].script(f, false);
                g_game[kGuest].script(f, false);
            }
            arrive(kGuest, kStormveil);
            const uint64_t before = g_game[kGuest].own_flags();
            for (uint32_t f : all) script(who, 90005999, kStormveil, f, true);
            settle();
            if (key) CHECK(g_game[kGuest].own_flags() == before);
            const std::vector<uint32_t>& always = homerules::always();
            const auto is_always = [&always](uint32_t f) { return std::binary_search(always.begin(), always.end(), f); };
            constexpr uint32_t kAlong[] = {4680, 4681, 4925, 11000500, 11000501, 20010196};
            for (uint32_t f : all) {
                if (own(kGuest, f)) ++home;
                if (key || !is_always(f) || homerules::a_death(f)) {
                    CHECK(!own(kGuest, f) || (!key && (flagtable::goes_along(f) || std::count(std::begin(kAlong), std::end(kAlong), f))));
                } else if (!g_game[kHost].get(f)) {
                    CHECK(who == kGuest && f == 110);  // a guest burns nothing: the host's world never had it
                } else {
                    CHECK(own(kGuest, f) || !homerules::leaves(f).empty() || homerules::stays(f));  // (or it is not paid yet)
                }
            }
            CHECK(!g_game[kGuest].alarm());
            const bool gives = g_game[kGuest].lot(0) != 0;
            CHECK(gives == !key);
            g_game[kGuest].shuts();
            go(kGuest);
            CHECK(g_game[kGuest].shuts() == (key ? 0 : 1));
            // (Ranni's meeting is over by no victory, and Leda was killed in no fight of hers: those deaths wait)
            const auto waits = [](uint32_t f) { return f == 3563 || f == 3569 || f == 3763 || f == 4443 || f == 4448; };
            for (uint32_t f : always) CHECK(!homerules::a_death(f) || own(kGuest, f) == (!key && !waits(f)));
            while (g_game[kGuest].lot(0)) CHECK(!key);
        }
    }
    g_game[kGuest].no_home(false);
    std::printf("homewire: %zu flags, %d went home\n", all.size(), home);
    CHECK(home > 400);
}
// The graces: lit for the guest who is at one, here and at home, and for nobody else; at the end those go off again that stand
// where the own world has not come to, and no others.
void graces() {
    // 71000: Godrick's room, 71001: Margit's, 71300 / 71301: Farum Azula, 76501: the Mountaintops; the others are anybody's.
    const uint32_t kPlain = 76100, kGodrick = 71000, kMargit = 71001, kFarum = 71300, kInFarum = 71301, kSnow = 76501, kOther = 71002;
    const uint32_t kHisGrace = 10001950, kField = 76120, kFieldBoss = 1044360800, kLate = 76101, kAshes = 71125, kPays = 1049390800, kPaysGrace = 76415;
    Wire& me = g_game[kGuest];
    const uint32_t kAll[] = {10000800, 10000850, 110,       13000830, 400001, kPlain, kGodrick,
                             kMargit,  kFarum,   kInFarum,  kSnow,    kOther, kAshes, kField, kLate, kPays, kPaysGrace};
    std::vector<std::pair<int, uint32_t>> were_on;
    for (int id : {kGuest, kFriend}) {
        for (uint32_t f : kAll) {
            if (own(id, f)) were_on.push_back({id, f});
            at_home(id, f, false);
        }
    }
    at_home(kGuest, kMargit, true);  // lit at home, by whatever way: none of the visit's
    settle();
    me.at_grace(kLate);  // no visit
    settle();
    arrive(kGuest, kStormveil);
    arrive(kFriend, kStormveil);
    const uint64_t hosts = g_game[kHost].own_flags(), friends = g_game[kFriend].own_flags();
    const int packets = me.packets();
    CHECK(!own(kGuest, kLate));
    script(kHost, 0, 0, kOther, true);  // a grace the host lights is the host's
    settle();
    CHECK(!own(kGuest, kOther) && !me.get(kOther));
    script(kHost, 0, 0, kOther, false);
    for (uint32_t f : {kPlain, kGodrick, kFarum, kSnow, kMargit}) me.at_grace(f);
    me.at_grace(kPlain);
    me.at_grace(10000291);  // no grace
    settle();
    for (uint32_t f : {kPlain, kGodrick, kFarum, kSnow, kMargit}) CHECK(own(kGuest, f) && me.get(f));
    CHECK(!own(kGuest, 10000291));
    CHECK(g_mail.empty() && me.packets() == packets);
    CHECK(g_game[kHost].own_flags() == hosts && g_game[kFriend].own_flags() == friends);
    script(kGuest, 13002835, map4(13, 0, 0, 0), kInFarum, true);  // the game's own script lights this one
    settle();
    CHECK(own(kGuest, kInFarum));
    script(kGuest, 0, 0, kMargit, false);  // off and on again: it was lit before we came
    script(kGuest, 0, 0, kMargit, true);
    // A save in the middle of the visit, or the one of Quit Game, which the game makes before the visit is over: those that would go
    // off at its end are dark in it, and in the game they stay lit. Nobody hears of it.
    const uint32_t kSide = 400692;
    CHECK(!own(kGuest, kSide));
    me.side(kSide, true);
    const uint64_t mine = me.own_flags();
    me.here(kGodrick), me.here(kSide);
    for (uint32_t f : {kPlain, kMargit, kSide}) CHECK(me.saved(f));
    for (uint32_t f : {kGodrick, kFarum, kSnow, kInFarum, kLate, kOther}) CHECK(!me.saved(f));
    CHECK(me.own_flags() == mine && me.get(kGodrick) && me.get(kInFarum) && !own(kGuest, kSide));
    CHECK(g_mail.empty() && me.packets() == packets && me.here(kGodrick) == 0 && me.here(kSide) == 0 && !me.alarm());
    CHECK(g_game[kHost].own_flags() == hosts);
    go(kFriend);
    me.going_home();
    CHECK(own(kGuest, kPlain) && own(kGuest, kMargit));
    for (uint32_t f : {kGodrick, kFarum, kSnow, kInFarum}) CHECK(!own(kGuest, f) && !me.get(f));
    CHECK(!me.saved(kSide) && me.saved(kPlain));  // the end itself has shut the other side, in the giver's own way
    me.side(0, false);
    me.at_grace(kGodrick);  // the seconds before the load
    settle();
    CHECK(!own(kGuest, kGodrick));
    script(kGuest, 13002835, map4(13, 0, 0, 0), kInFarum, true);
    go(kGuest);
    CHECK(!own(kGuest, kInFarum) && own(kGuest, kPlain));

    // The boss is beaten in the visit, by whomever: the grace stays. So it does where the own world has come to.
    for (uint32_t f : {110u, 13000830u}) at_home(kGuest, f, true);
    arrive(kGuest, kStormveil);
    CHECK(!own(kGuest, kFieldBoss) && !g_game[kHost].get(kFieldBoss));
    for (uint32_t f : {kGodrick, kField, kFarum, kSnow}) me.at_grace(f);
    script(kGuest, 13002835, map4(13, 0, 0, 0), kInFarum, true);
    script(kHost, 90005860, kStormveil, kFieldBoss, true);
    settle();
    CHECK(me.saved(kFieldBoss) == me.saved(kField) && !me.saved(kGodrick) && me.saved(kFarum));
    go(kGuest);
    CHECK(own(kGuest, kFieldBoss) && !own(kGuest, kGodrick));
    for (uint32_t f : {kField, kFarum, kInFarum}) CHECK(own(kGuest, f));
    CHECK(!own(kGuest, kSnow));

    // A boss who is beaten, and pays, in the last moment: the victory goes home first.
    const std::vector<uint32_t> pay = homerules::leaves(kPays);
    CHECK(!pay.empty() && !g_game[kHost].get(kPays));
    arrive(kGuest, kStormveil);
    me.at_grace(kPaysGrace);
    script(kHost, kPays, kStormveil, kPays, true);
    settle();
    CHECK(own(kGuest, kPaysGrace) && !own(kGuest, kPays));
    CHECK(!me.saved(kPaysGrace) && !me.saved(kPays) && own(kGuest, kPaysGrace));  // a save now: he lives, and his grace is dark
    for (uint32_t f : pay) CHECK(me.reward(f));
    go(kGuest);
    CHECK(own(kGuest, kPays) && own(kGuest, kPaysGrace));

    // The last grace of the own world never goes off.
    me.last_grace(kHisGrace);
    arrive(kGuest, kStormveil);
    for (uint32_t f : {kGodrick, kSnow}) me.at_grace(f);
    settle();
    CHECK(me.saved(kGodrick) && !me.saved(kSnow));
    go(kGuest);
    CHECK(own(kGuest, kGodrick) && !own(kGuest, kSnow));
    me.last_grace(0);
    at_home(kGuest, kGodrick, false);

    // The link is lost: nobody calls going_home, and it is asked in the next frame, not after the load. Nor do deeds count then.
    arrive(kGuest, kStormveil);
    me.at_grace(kSnow);
    settle();
    me.leaving(true);
    for (uint32_t f : {kGodrick, kLate}) me.at_grace(f);  // in the last frame
    CHECK(own(kGuest, kSnow) && me.home_counts());
    settle();
    CHECK(!own(kGuest, kSnow) && !own(kGuest, kGodrick) && own(kGuest, kLate) && !me.home_counts());
    script(kGuest, 0, 0, kInFarum, true);
    script(kGuest, 0, 0, kAshes, true);
    me.own_flags_in_use();  // home, and only now the session's last word
    me.end();
    CHECK(own(kGuest, kInFarum) && !own(kGuest, kAshes));
    g_in[kGuest] = false;
    me.load(0);
    me.leaving(false);

    // The test key: nothing is lit, nothing goes off.
    me.no_home(true);
    arrive(kGuest, kStormveil);
    me.at_grace(kSnow);
    script(kGuest, 13002835, map4(13, 0, 0, 0), kAshes, true);
    settle();
    CHECK(!own(kGuest, kSnow) && me.saved(kAshes));
    go(kGuest);
    CHECK(own(kGuest, kAshes) && !own(kGuest, kSnow));
    me.no_home(false);

    // An invader lights nothing.
    me.begin_as(3, 9);
    me.load(1);
    me.at_grace(kSnow);
    settle();
    CHECK(!own(kGuest, kSnow));
    me.end();
    me.load(0);
    for (int id : {kGuest, kFriend}) {
        for (uint32_t f : kAll) at_home(id, f, false);
    }
    for (const auto& [id, f] : were_on) at_home(id, f, true);
}

// A grace that another player lights is lit for the host and for every guest, at home too, by the rules for the ones they touch.
// Nobody says it on, or each would be told of it by everybody.
void graces_of_others() {
    const uint32_t kPlain = 76100, kSecond = 76111, kThird = 76113, kGodrick = 71000, kCome = 951, kCount = 955;
    const uint32_t kAll[] = {kPlain, kSecond, kThird, kGodrick, kCome, kCount, kCount + 1, kCount + 2, 10000800};
    Wire &me = g_game[kGuest], &host = g_game[kHost];
    std::vector<std::pair<int, uint32_t>> were_on;
    for (int id : {kHost, kGuest}) {
        for (uint32_t f : kAll) {
            if (own(id, f)) were_on.push_back({id, f});
            at_home(id, f, false);
        }
    }
    const auto counted = [&] { return me.own(kCount) + 2 * me.own(kCount + 1) + 4 * me.own(kCount + 2); };
    settle();
    CHECK(!me.lit_by_another(kPlain) && !own(kGuest, kPlain));  // in no session
    arrive(kGuest, kStormveil);
    for (int id : {kHost, kGuest}) g_game[id].tells_of_graces();
    const int packets = me.packets(), hosts_packets = host.packets();

    CHECK(host.lit_by_another(kPlain) && own(kHost, kPlain) && !own(kGuest, kPlain));
    CHECK(me.lit_by_another(kPlain) && own(kGuest, kPlain) && me.get(kPlain));
    CHECK(me.lit_by_another(kPlain) && host.lit_by_another(kPlain));  // lit already: done with
    CHECK(!me.lit_by_another(10000291));                              // no grace
    me.loads(true);
    CHECK(!me.lit_by_another(kSecond) && !own(kGuest, kSecond));  // later
    me.loads(false);
    CHECK(me.lit_by_another(kSecond) && own(kGuest, kSecond));
    CHECK(me.lit_by_another(kGodrick) && own(kGuest, kGodrick) && !me.saved(kGodrick) && me.saved(kPlain));
    settle();
    CHECK(g_mail.empty() && me.packets() == packets && host.packets() == hosts_packets);
    CHECK(host.tells_of_graces() == 0 && me.tells_of_graces() == 0);
    CHECK(!own(kHost, kSecond) && !me.alarm() && !host.alarm());
    // Who lights one themselves says so, as ever.
    script(kHost, 0, 0, kThird, true);
    me.at_grace(kThird);
    settle();
    CHECK(host.tells_of_graces() == 1 && me.tells_of_graces() == 1);
    CHECK(counted() == 0);

    // At home: Godrick lives, so his is off again. Melina's script counted none of the three, for they were on when it began.
    me.can_take(false);
    go(kGuest);
    CHECK(own(kGuest, kPlain) && own(kGuest, kSecond) && !own(kGuest, kGodrick) && counted() == 0);
    const auto stands_anew = [&me] {
        me.can_take(false), later(1.1), settle();
        me.can_take(true), later(1.1), settle();
    };
    stands_anew();
    CHECK(counted() == 3 && !me.alarm());
    at_home(kGuest, kPlain, false);  // never less than was counted
    stands_anew();
    CHECK(counted() == 3);
    for (uint32_t f : {kCount, kCount + 1}) at_home(kGuest, f, false);
    at_home(kGuest, kCome, true);  // she has come: nobody counts any more
    stands_anew();
    CHECK(counted() == 0);

    // The test key: nothing is written.
    at_home(kGuest, kSecond, false);
    me.no_home(true);
    arrive(kGuest, kStormveil);
    CHECK(me.lit_by_another(kSecond) && !own(kGuest, kSecond));
    go(kGuest);
    me.no_home(false);
    CHECK(!own(kGuest, kSecond));
    me.can_take(false);
    for (int id : {kHost, kGuest}) {
        for (uint32_t f : kAll) at_home(id, f, false);
    }
    for (const auto& [id, f] : were_on) at_home(id, f, true);
    settle();
}
}  // namespace

// Whoever is in the session hears of a death by somebody's hand, once, with the script and the map that wrote it, wherever they
// are and whoever's game it was: leavings.cpp has the rest. An invader does not, nor does anybody of a fight at a sign.
void who_hears_of_a_death() {
    const uint32_t kPatches = 3680, kDead = kPatches + 3, kThere = map4(31, 0, 0, 0);
    const auto everybody_forgets = [] {
        for (int id = 1; id <= kPlayers; ++id) g_game[id].heard(0, 0, 0);
    };
    const auto falls = [&](int in, uint32_t event) {
        g_game[kHost].script(kDead, false);
        settle();
        everybody_forgets();
        script(in, event, kThere, kDead, true);
        settle();
    };
    for (int id : {kGuest, kFriend}) if (g_in[id]) go(id);
    arrive(kGuest, kStormveil);
    arrive(kFriend, kStormveil);
    for (const int in : {kHost, kGuest}) {
        falls(in, 31003706);
        for (int id : {kHost, kGuest, kFriend}) CHECK(g_game[id].heard(kDead, 31003706, kThere) == 1);
    }
    // In a fight at a sign the flags are that person's world's: the host's own is not in use there, a guest's is another store.
    everybody_forgets();
    g_game[kGuest].load(2);
    script(kGuest, 90005702, kThere, 3603, true);
    settle();
    for (int id : {kHost, kGuest, kFriend}) CHECK(g_game[id].heard(3603, 90005702, kThere) == 0);
    g_game[kGuest].load(1);
    settle();
    // What the guest's own world does in the visit is not this world's.
    for (int id : {kGuest, kFriend}) go(id);
    everybody_forgets();
    script(kGuest, 90005702, kThere, 3603, false);
    script(kGuest, 90005702, kThere, 3603, true);  // at home, alone
    CHECK(own(kGuest, 3603) && g_game[kGuest].heard(3603, 90005702, kThere) == 0);
    at_home(kGuest, 3603, false);
    Wire& me = g_game[kGuest];
    me.begin_as(3, 9);
    me.load(1);
    script(kGuest, 90005702, kThere, 3603, false);
    script(kGuest, 90005702, kThere, 3603, true);
    CHECK(me.get(3603) && me.heard(3603, 90005702, kThere) == 0);
    me.end();
    me.load(0);
    g_game[kHost].script(3603, false);
    g_in[kGuest] = true;
    me.begin_as(3, kWorld);  // and with the host's word of it
    g_game[kHost].joined(kGuest);
    settle();
    me.load(1);
    settle();
    everybody_forgets();
    CHECK(!me.get(3603));
    script(kHost, 90005702, kThere, 3603, true);
    settle();
    CHECK(me.get(3603));
    CHECK(me.heard(3603, 90005702, kThere) == 0);
    CHECK(g_game[kHost].heard(3603, 90005702, kThere) == 1);
    me.end();
    g_in[kGuest] = false;
    me.load(0);
    g_game[kHost].script(3603, false);
    settle();
    for (int id : {kHost, kGuest, kFriend}) {
        for (int which : {0, 1}) while (g_game[id].lot(which)) {}
    }
}

// A save in the middle of the visit has whoever died in it alive as long as what they have left is not had: the person and all that
// followed from the death, together. In the game nothing changes, and nobody hears of it. The visit's end is as it was.
void the_things_of_the_dead() {
    Wire &me = g_game[kGuest], &he = g_game[kFriend];
    const std::vector<uint32_t> all{4220, 4223, 3260, 3263, 3265, 3266, 3267, 10000280};
    const auto stand = [&](int id, uint32_t step) {
        for (uint32_t f : all) at_home(id, f, f == 4220 || f == 3260 || f == step);
    };
    for (int id : {kGuest, kFriend}) if (g_in[id]) go(id);
    stand(kHost, 3265), stand(kGuest, 3265), stand(kFriend, 3266);
    arrive(kGuest, kStormveil);
    arrive(kFriend, kElsewhere);
    me.unhad(4223, true), he.unhad(4223, true);
    script(kGuest, 90005702, kStormveil, 4220, false);
    script(kGuest, 90005702, kStormveil, 4223, true);
    settle();
    CHECK(own(kGuest, 4223) && !own(kGuest, 4220) && me.saved(4220) && !me.saved(4223));
    // A script that asks for the dead person takes another's step because of it. A foe beside it has nothing to do with it.
    script(kHost, 3279, kStormveil, 3265, false);
    script(kHost, 3279, kStormveil, 3266, true);
    script(kGuest, 90005300, kStormveil, 10000280, true);
    settle();
    CHECK(own(kGuest, 3266) && !own(kGuest, 3265) && me.saved(3265) && !me.saved(3266));
    CHECK(own(kGuest, 10000280) && me.saved(10000280));
    // The other's death goes home a while later, and this holds for them too.
    later(3.1);
    settle();
    CHECK(own(kFriend, 4223) && !own(kFriend, 4220) && he.saved(4220) && !he.saved(4223));
    const uint64_t mine = me.own_flags(), theirs = he.own_flags();
    const int packets = me.packets();
    me.here(4223);
    CHECK(me.saved(4220) && he.saved(4220));
    CHECK(me.own_flags() == mine && he.own_flags() == theirs && me.get(4223) && me.here(4223) == 0 && g_mail.empty() && me.packets() == packets);
    // Picked up: a save that follows at once has the death, and all of it.
    me.unhad(4223, false);
    CHECK(!me.saved(4220) && me.saved(4223) && me.saved(3266) && !me.saved(3265) && he.saved(4220));
    settle();
    CHECK(me.own_flags() == mine);
    // The way home with the things not had: they are given at its end, so the death is there.
    he.going_home();
    CHECK(own(kFriend, 4223) && !own(kFriend, 4220) && he.saved(4223) && !he.saved(4220));
    go(kFriend);
    go(kGuest);
    CHECK(own(kGuest, 4223) && own(kFriend, 4223));
    he.unhad(4223, false);
    for (int id : {kGuest, kFriend}) for (uint32_t f : all) at_home(id, f, false);
    for (uint32_t f : all) g_game[kHost].script(f, false);
    settle();
    for (int id : {kHost, kGuest, kFriend}) {
        g_game[id].heard(0, 0, 0);
        for (int which : {0, 1}) while (g_game[id].lot(which)) {}
    }
}

int main(int, char** argv) {
    std::string folder = argv[0];
    folder.resize(folder.find_last_of("/\\"));
    for (int id = 1; id <= kPlayers; ++id) {
        if (!load_wire(id, folder, "home", &g_game[id]) || !g_game[id].start(id, &send)) {
            std::printf("FAILED: game %d did not start\n", id);
            return 1;
        }
    }
    g_in[kHost] = true;
    later(0);
    g_game[kHost].begin(kWorld);
    deeds();
    when();
    on_the_way();
    moments();
    in_a_persons_world();
    won_at_a_sign();
    beaten_with_them();
    graces();
    graces_of_others();
    payments();
    a_talk_takes();
    old_state();
    the_dead();
    a_count();
    gifts_first();
    melinas_two();
    hosted_before();
    who_hears_of_a_death();
    the_things_of_the_dead();
    every_flag();
    // The evening is over: who dies here now is told to nobody.
    g_game[kHost].script(3223, false);
    g_game[kHost].end();
    g_game[kHost].begin(kWorld);
    g_game[kHost].end();
    g_game[kHost].has_lot(112000);
    while (g_game[kHost].lot(1)) {}
    g_game[kHost].script(3223, true);
    settle();
    CHECK(g_game[kHost].get(3223) && g_game[kHost].lot(1) == 0);
    for (int id = 1; id <= kPlayers; ++id) CHECK(!g_game[id].alarm() && g_game[id].errors() == 21);  // the hooks, one by one
    std::printf(g_failed ? "%d check(s) FAILED\n" : "homewire: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
