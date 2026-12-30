// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The rules of a fight that begins at a sign (src/er/coop/signway.h), without the game.
#include "../../src/er/coop/signway.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace coop::signway;

int g_failed = 0;
#define CHECK(c) ((c) ? (void)0 : (void)(++g_failed, std::printf("FAILED line %d: %s\n", __LINE__, #c)))

void the_wait() {
    for (const Way way : {Way::In, Way::Back}) {
        for (const bool awaited : {false, true}) {
            CHECK(goes_on(true, true, way, awaited) && goes_on(true, false, way, awaited));  // the game's yes is one
            CHECK(!goes_on(false, false, way, awaited));  // another session, or none: the game's own rule
        }
        CHECK(goes_on(false, true, way, false));  // nobody goes with us: thirty seconds before a black screen for nothing
    }
    CHECK(!goes_on(false, true, Way::In, true));   // together in, as the game does it
    CHECK(goes_on(false, true, Way::Back, true));  // a fallen guest comes back while the host still fights
}

void who_comes() {
    Moment m;
    CHECK(hindrance(m) != nullptr);
    m.standing = m.alive = m.beside = true;
    CHECK(hindrance(m) == nullptr);
    for (bool Moment::*const must : {&Moment::standing, &Moment::alive, &Moment::beside}) {
        Moment no = m;
        no.*must = false;
        CHECK(hindrance(no) != nullptr);
    }
    for (bool Moment::*const busy : {&Moment::seated, &Moment::menu, &Moment::talk, &Moment::scene, &Moment::fights}) {
        Moment no = m;
        no.*busy = true;
        CHECK(hindrance(no) != nullptr);
    }
    m.beside = false, m.fights = true;
    CHECK(!std::strcmp(hindrance(m), "we are not beside them"));  // the first reason is the one that is told
    CHECK(stays_for(m) == Stays::Far);  // and what the players read says the same
    m.beside = true;
    CHECK(stays_for(m) == Stays::Busy);
    m.beside = m.alive = false;  // (one who lies dead somewhere else is not "too far away")
    CHECK(stays_for(m) == Stays::Busy);
}

// A friend who cannot come at once. `free_at`: when nothing holds them any more. Returns when they are along, -1: never.
double along_at(double free_at, Stays why, double frame) {
    Tries t;
    t.begins(100);
    if (free_at <= 0) return 0;  // the first try, at the host's word
    if (t.give_up(why, 100)) return -1;
    int tries = 0;
    for (double now = 100 + frame; now < 200; now += frame) {
        if (!t.due(now)) continue;
        CHECK(++tries < 40);  // (not every frame, at whatever rate)
        if (now - 100 >= free_at) return now - 100;
        if (t.give_up(why, now)) return -1;
    }
    CHECK(!"it ends");
    return -1;
}
void asked_again() {
    for (const double frame : {1 / 20.0, 1 / 60.0, 1 / 240.0}) {
        for (const Stays why : {Stays::Busy, Stays::Game}) {
            CHECK(along_at(0, why, frame) == 0);
            for (const double free_at : {0.3, 1.0, 2.3}) {
                const double at = along_at(free_at, why, frame);
                CHECK(at >= free_at && at < free_at + 0.2);
            }
            CHECK(along_at(60, why, frame) == -1);
        }
        CHECK(along_at(1, Stays::Far, frame) == -1);  // the host need not wait for them
    }
    // The last answer is there while the host still waits.
    Party p;
    p.begins(0);
    p.ask(7);
    Tries t;
    t.begins(0.2);
    double at = 0.2;
    while (!t.give_up(Stays::Game, at)) at += 0.01;
    CHECK(p.awaited(at + 0.2) && at > 2.5);
}

void the_party() {
    Party p;
    CHECK(p.helpers() == 0 && !p.awaited(0));  // alone, or nobody is asked
    p.begins(100);
    for (const uint64_t id : {2, 3, 4}) p.ask(id);
    CHECK(p.helpers() == 0 && p.awaited(100) && p.awaited(102.9));
    CHECK(!p.awaited(103));  // no answer is none
    p.answered(2, true);
    CHECK(p.helpers() == 1 && p.awaited(103) && p.awaited(200));  // (the game itself gives up after thirty seconds)
    p.answered(3, false);
    p.as_far(3);  // late, from one who stays
    CHECK(p.helpers() == 1);
    p.as_far(2);
    CHECK(p.helpers() == 1 && p.awaited(101) && !p.awaited(103));  // the fourth has not said anything yet
    p.answered(4, true);
    CHECK(p.helpers() == 2 && p.awaited(110));
    p.as_far(4);
    CHECK(p.helpers() == 2 && !p.awaited(110));
    p.answered(4, false);  // the way in did not begin after all
    CHECK(p.helpers() == 1 && !p.awaited(110));
    p.left(2);
    CHECK(p.helpers() == 0 && !p.awaited(110));
    p.answered(9, true);  // not asked: one who came into the session since
    p.as_far(9);
    CHECK(p.helpers() == 0 && !p.awaited(110));
    p.begins(300);
    for (const uint64_t id : {2, 3, 4}) p.ask(id), p.answered(id, true);
    CHECK(p.helpers() == 2);  // three: the scripts know no third
    p.begins(400);
    CHECK(p.helpers() == 0 && !p.awaited(400));  // the next try begins anew
}

void left_behind() {
    LeftBehind l;
    CHECK(!l.tick(true, true, 0) && !l.tick(true, true, 1000));    // both are in there
    CHECK(!l.tick(true, false, 1001) && !l.tick(true, false, 1010.9));  // the game's own way home takes five seconds
    CHECK(l.tick(true, false, 1011));
    CHECK(!l.tick(true, false, 1012) && l.tick(true, false, 1021));  // it did not work: again
    CHECK(!l.tick(true, false, 1022) && !l.tick(false, false, 1030) && !l.tick(true, false, 1032));  // a way back has begun
    CHECK(!l.tick(true, true, 1041) && !l.tick(true, false, 1043) && !l.tick(true, false, 1052));  // the host came later than we
}

// Every sign of the game: its numbers belong together, and friends go along to all but the two where one person is met alone.
void the_places() {
    int sides[4] = {}, alone = 0;
    for (const Place& p : kPlaces) {
        ++sides[static_cast<int>(p.side)];
        CHECK(place_of(p.fight) == &p && (p.mark ? won_with(p.mark) == &p : p.side == Side::Alone));
        CHECK(for_friends(p.fight) == (p.side != Side::Alone));
        alone += !p.mark;
        if (!p.mark) continue;
        CHECK(p.mark >= 7601 && p.mark <= 7624 && p.story > 1000000);  // the player's own; the world's
        CHECK(way_back(p.fight) == p.back && map_of_region(p.back) == map_of_region(p.fight));
        const Place* const o = p.other ? won_with(p.other) : nullptr;
        CHECK(!p.other || (o && o != &p && o->other == p.mark && o->side != p.side));
    }
    CHECK(sides[0] == 4 && sides[1] == 2 && sides[2] == 2 && sides[3] == 10 && alone == 2);
    CHECK(way_back(kLedasFight) == 20012777 && map_of_region(20012777) == map_of_region(kLedasFight) && !way_back(0));
    CHECK(for_friends(kLedasFight) && !place_of(kLedasFight) && !for_friends(0) && !won_with(0) && !won_with(7630));
}

void the_way_to_ensha() {
    CHECK(place_of(11109655) && !for_friends(11109655) && kEnshaComes != kEnshaFell);
    CHECK(leads_to_ensha(true, false, false));
    CHECK(!leads_to_ensha(true, true, false));  // beaten already: nobody would be there, and nothing would end it
    for (const bool fell : {false, true}) CHECK(!leads_to_ensha(true, fell, true) && !leads_to_ensha(false, fell, false));
}

void the_sides() {
    CHECK(as_who(Side::Help).join == -24 && as_who(Side::Help).number == 25 && as_who(Side::Alone).join == -27);
    for (const int side : {1, 3, 77}) CHECK(as_who(static_cast<Side>(side)).join == 0);
    for (int join = -35; join < 5; ++join) {
        const bool one = join >= -27 && join <= -24;
        CHECK(ends_as(join, false, false) == join && ends_as(join, false, true) == join);
        CHECK(ends_as(join, true, false) == (one ? -29 : join) && ends_as(join, true, true) == (one ? -30 : join));
    }
}

void beside_the_host() {
    constexpr uint32_t kManor = 0x10000000, kAcademy = 0x0E000000, kTile = 0x3C2A2700, kNext = 0x3C2A2800, kShadow = 0x3D2A2700;
    CHECK(beside(kManor, kManor, -1) && beside(kManor, kManor, 900) && !beside(kManor, kAcademy, 10));
    for (const uint32_t host : {kTile, kShadow}) {
        CHECK(beside(host, kTile, 0) && beside(host, kNext, 250) && !beside(host, kTile, 251) && !beside(host, host, -1));
    }
}

void what_goes_home() {
    for (const Place& p : kPlaces) {
        CHECK(stays_out(p, true, false) == nullptr);
        CHECK((stays_out(p, false, false) == nullptr) == (p.dead != 0));  // the dead are dead at home too, however far it is
        CHECK(stays_out(p, true, true) && stays_out(p, false, true));
    }
    int n = 0;
    for (uint32_t f = 21002000; f < 21013000; ++f) n += says_we_fell(f);
    CHECK(n == 8 && says_we_fell(21002728) && says_we_fell(21012778) && !says_we_fell(21002729) && !says_we_fell(0));
}

// The fight from the landing to the way back. Each step: there, loads, mark, way home.
void how_it_stands() {
    const Stand none = Stand::None, open = Stand::Open, decided = Stand::Decided;
    Outcome o;
    o.begins(false);
    CHECK(o.tick(false, false, false, false) == none && o.tick(false, true, false, false) == none);
    CHECK(o.tick(true, true, false, false) == none && o.tick(true, false, false, false) == open);
    CHECK(o.tick(true, false, false, false) == open);
    CHECK(o.tick(true, false, true, false) == decided && o.tick(true, false, false, false) == decided);  // won
    CHECK(o.tick(true, true, false, true) == decided && o.tick(true, true, false, false) == decided);    // the load back
    CHECK(o.tick(false, false, true, false) == none);
    o.begins(true);  // once more, the mark on already: it says nothing, the host's word does
    CHECK(o.tick(true, false, true, false) == open && o.tick(true, false, true, false) == open);
    o.decided();
    CHECK(o.tick(true, false, true, false) == decided);
    o.begins(false);  // lost: the way back begins, and is not taken back
    CHECK(o.tick(true, false, false, false) == open && o.tick(true, false, false, true) == decided);
    CHECK(o.tick(true, true, false, false) == decided);
    o.begins(false);  // the bit of an earlier way home, still on as we land
    CHECK(o.tick(true, false, false, true) == decided && o.tick(true, false, false, false) == open);
    o.begins(false);  // the host's word comes during our load
    o.decided();
    CHECK(o.tick(true, true, false, false) == decided && o.tick(true, false, false, false) == decided);
    o.begins(false);
    CHECK(o.tick(true, false, false, false) == open);
    // The last of them has no health left: from there on no friend's blow counts, though the mark takes seven seconds more.
    CHECK(o.tick(true, false, false, false, false) == open && o.tick(true, false, false, false, true) == decided);
    CHECK(o.tick(true, false, false, false, false) == decided && o.tick(true, false, true, false, false) == decided);
    o.begins(true);  // once more: the mark says nothing, their fall does
    CHECK(o.tick(true, false, true, false, false) == open && o.tick(true, false, true, false, true) == decided);
    o.begins(false);  // before we stand there nothing is decided
    CHECK(o.tick(false, false, false, false, true) == none && o.tick(true, false, false, false, false) == open);
    for (const Place& p : kPlaces) CHECK((p.mark != 0) == (p.foes[0] != 0));  // each fight that gives a mark says for whom
    CHECK(place_of(11002140)->foes[1] == 11000745);  // the one with two
}

// From the yes until the load back begins. Each step: there, loads, the time.
// A friend has said yes at a sign: what the host's game makes of it.
void a_friend_at_the_sign() {
    using What = Reply::What;
    Called c;
    CHECK(reply_to(c).what == What::No && reply_to(c).why == Stays::Game);  // a fight that is not known here
    c.known = true;
    c.moment.standing = c.moment.alive = c.moment.beside = true;
    CHECK(reply_to(c).what == What::Begins);
    for (bool Called::*no : {&Called::won, &Called::invader, &Called::apart}) {
        Called one = c;
        one.*no = true;
        CHECK(reply_to(one).what == What::No && reply_to(one).why == Stays::Game);
    }
    for (bool Moment::*busy : {&Moment::seated, &Moment::menu, &Moment::talk, &Moment::scene, &Moment::fights}) {
        Called one = c;
        one.moment.*busy = true;
        CHECK(reply_to(one).what == What::Waits);
        one.waited = kHostTriesFor;
        CHECK(reply_to(one).what == What::No && reply_to(one).why == Stays::Busy);
    }
    c.moment.beside = false;  // at once
    CHECK(reply_to(c).what == What::No && reply_to(c).why == Stays::Far);
    c.moment.standing = false;  // a load of the host's: where they are says nothing
    CHECK(reply_to(c).what == What::Waits);
    CHECK(kHostTriesFor < kAnswerWait);

    CHECK(place_of(kVarresFight) && place_of(kVarresFight)->mark == 7612);
    CHECK(gives_back(kVarresFight, 0) && !gives_back(kVarresFight, 1) && !gives_back(12052140, 0));
}

void the_visit() {
    Visit v;
    CHECK(!v.in() && !v.tick(false, false, 0) && !v.tick(true, false, 1) && !v.in());  // (alone, without a session of ours)
    v.begins(10);
    CHECK(v.in() && !v.tick(false, false, 10.1) && v.in() && !v.tick(false, true, 12) && !v.tick(true, true, 40) && v.in());
    CHECK(v.tick(true, false, 41) && v.in() && !v.tick(true, false, 42) && !v.tick(true, false, 4000) && v.in());
    CHECK(!v.tick(true, true, 4001) && !v.in() && !v.tick(true, false, 4002) && !v.in());
    v.begins(5000);  // the next try
    CHECK(!v.tick(false, true, 5001) && v.tick(true, false, 5020) && v.in() && !v.tick(false, false, 5021) && !v.in());
    v.begins(6000);
    v.stays();
    CHECK(!v.in() && !v.tick(true, false, 6001));
    v.begins(7000);  // no load comes
    CHECK(!v.tick(false, false, 7009) && v.in() && !v.tick(false, false, 7010) && !v.in());
}

// Between the friends, in both kinds of places: foes by the game's table where they came as invaders, friends as helpers.
void friendly_fire() {
    for (const bool foes_by_table : {true, false}) {
        const auto game = [&](int foes, int friends) { return foes_by_table ? foes : friends; };
        const auto touches = [&](Stand s, bool ours, int foes, int friends) { return may_touch(blow(ours, s), foes, friends, game); };
        for (const Stand s : {Stand::None, Stand::Open, Stand::Decided}) {
            for (int foes = 0; foes < 2; ++foes) {
                for (int friends = 0; friends < 2; ++friends) {
                    CHECK(touches(s, false, foes, friends) == game(foes, friends));  // the people of the story: the game's
                }
            }
            CHECK(touches(s, true, 0, 1) == (foes_by_table ? 0 : 1));  // a heal for friends only: the table's, always
            CHECK(touches(s, true, 0, 0) == 0);
        }
        CHECK(touches(Stand::Open, true, 1, 0) == 1 && touches(Stand::Open, true, 1, 1) == 1);
        CHECK(touches(Stand::Decided, true, 1, 0) == 0);
        CHECK(touches(Stand::None, true, 1, 0) == (foes_by_table ? 1 : 0));  // no fight at a sign: nothing of ours
    }
}

// The end of a fight in the Land of Shadow, in the host's game, as its scripts have it (events 21000714 / 21010729, 90005769,
// 90005798 / 90005799, and the talk): the foe's death gives the mark, and the way back waits for the last words.
struct ShadowEnd {
    uint32_t fight;
    bool waits = true, foe_fell = false, words = false, ends = false, mark = false;
    // `friends`: the game of a friend who stands says it, to everybody. `ours`: what this mod does.
    void frame(bool host_dead, bool foe_dead, bool friends, bool ours) {
        mark = mark || foe_dead;
        if (waits && (host_dead || foe_dead)) waits = false, foe_fell = foe_fell || foe_dead;
        if (friends && foe_dead) foe_fell = true;
        const uint32_t says = says_foe_fell(fight, true, mark, host_dead);
        if (ours && says && says == place_of(fight)->foe_fell) foe_fell = true;
        words = words || foe_fell;
        ends = ends || (mark && words);
    }
};
void the_last_words() {
    int n = 0;
    for (const Place& p : kPlaces) {
        CHECK(!says_foe_fell(p.fight, false, true, true) && !says_foe_fell(p.fight, true, false, true) &&
              !says_foe_fell(p.fight, true, true, false));  // a friend, no win, a host who stands: the scripts' alone
        CHECK(!says_we_fell(p.foe_fell));
        if (!p.foe_fell) continue;
        ++n;
        CHECK(p.mark >= 7621 && p.mark <= 7624 && p.foe_fell / 1000 == p.fight / 1000);
        for (const bool friend_stands : {false, true}) {
            for (const bool ours : {false, true}) {
                ShadowEnd e{p.fight};
                e.frame(false, false, false, ours);
                e.frame(true, false, false, ours);  // the host falls first
                CHECK(!e.ends);
                e.frame(true, true, friend_stands, ours);
                e.frame(true, true, friend_stands, ours);
                CHECK(e.ends == (friend_stands || ours));  // (without us: 60 seconds, watch_sign)
            }
        }
    }
    CHECK(n == 4 && place_of(21012140)->foe_fell == 21012766);
}

void leda_pays_once() {
    CHECK(!sword_was_had(kLedasFight, false, false) && !sword_was_had(kLedasFight, false, true));  // not won yet: it is to come
    CHECK(sword_was_had(kLedasFight, true, false) && !sword_was_had(kLedasFight, true, true));
    for (const Place& p : kPlaces) CHECK(!sword_was_had(p.fight, true, false));
}

int main() {
    leda_pays_once();
    the_places();
    the_way_to_ensha();
    the_sides();
    beside_the_host();
    what_goes_home();
    the_wait();
    who_comes();
    asked_again();
    the_party();
    left_behind();
    how_it_stands();
    a_friend_at_the_sign();
    the_visit();
    friendly_fire();
    the_last_words();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "signfight: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
