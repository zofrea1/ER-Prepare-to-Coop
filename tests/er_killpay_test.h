// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/killpay.h: an enemy falls while a player loads, right before it or right after, with either of them
// as the owner of its block, near or far away, with a rest close behind, or while the player lies dead. The game here is a model
// of what was read in 2.7.2.0: a death in one's own game (3EDA70: the drop 3FEFD0, the runes 3FE030, packet 45 from the
// block's owner), the health that kills it in the others' (50DCF0), packet 45 (50B080: skipped when the block is one's own or
// loaded, paid when it is kept, else ignored), and a block's state at a load (packet 43 -> 5161C0 -> 3F5200).
#include "../src/er/coop/killpay.h"

#include "er_leaving_test.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <utility>
#include <vector>

namespace killpay_test {

namespace kp = coop::killpay;

constexpr kp::Enemy kSoldier{0x3C2A2500, 0x10000024};
constexpr int kRunes = 64, kLag = 60, kFrame = 40;  // times in milliseconds
enum class Where { Here, Kept, Lost };              // the enemy's block: loaded here; not, but kept; neither

struct Packet {
    enum class Kind { Death, Health } kind;
    int at, world;
    uint32_t runes;
};
struct Player {
    // what happens to them
    int load_from = -1, load_to = -1, dies_at = -1, walks_at = -1, joins_at = 0;
    Where where = Where::Here, then = Where::Here;
    // their game
    bool in = false, loading = false, dead = false, here = false;
    int health = 1, falls_at = -1, world = 0;
    bool died = false, runes_done = false, drop_done = false;  // of the enemy's body
    bool taken = false;                                         // in their own store: its drop has been rolled
    std::deque<Packet> mail;
    kp::Ledger ledger;
    // what they got
    int runes = 0, drops = 0;
};

struct World {
    std::vector<Player> p;
    int now = 0, owner = 0, owner_free_at = -1, slow = 0;  // slow: how long the enemy takes to fall
    int world = 0;
    bool lies = false;      // the enemy lies dead in the shared world
    enum class Word { Once, Twice, Late } word = Word::Once;  // the owner's: both owners tell of the death; or it comes late
    bool poor = false;      // the enemy has no runes to give
    bool script = false;    // no state makes it lie dead: a script kills it again, without pay, wherever it is loaded
    bool native = false;    // without our part
    bool fresh = false;     // a block that nobody has comes back with everybody in it standing

    void send(int from, Packet m) {
        for (size_t i = 0; i < p.size(); ++i) {
            if (static_cast<int>(i) != from && p[i].in) p[i].mail.push_back(m);
        }
    }
    void body(Player& a, bool dead) {
        a.here = true;
        a.falls_at = -1;
        a.died = a.runes_done = a.drop_done = false;
        a.health = dead ? 0 : 1;
        if (!dead) return;
        a.died = a.runes_done = true;
        a.drop_done = a.taken || script;
        if (a.ledger.lies_dead(kSoldier, a.drop_done) && !native) a.drop_done = false;
        if (script) send(static_cast<int>(&a - p.data()), {Packet::Kind::Death, now + kLag, a.world, 0});
        if (!a.drop_done) ++a.drops;
        a.drop_done = a.taken = true;
    }
    void hit() {  // whoever is there strikes it down in the owner's game
        if (owner < 0 || !p[owner].here || p[owner].loading) return;
        if (p[owner].health <= 0) return;
        p[owner].health = 0;
        p[owner].falls_at = now + slow;
        send(owner, {Packet::Kind::Health, now + kLag, p[owner].world, 0});
    }
    uint32_t worth() const { return !poor ? static_cast<uint32_t>(kRunes) : native ? 0 : kp::kNoRunes; }
    void dies(int i) {
        Player& a = p[i];
        a.died = true;
        const bool paid = !native && a.ledger.paid(kSoldier, now / 1000.0);
        if (!a.dead) {
            if (!poor && !paid) a.runes += kRunes;
            ++a.drops;
        }
        a.runes_done = a.drop_done = a.taken = true;
        a.ledger.settled(kSoldier, owner == i, now / 1000.0);
        if (owner == i) {
            lies = true;
            const Packet m{Packet::Kind::Death, now + (word == Word::Late ? 800 : kLag), a.world, paid ? 0 : worth()};
            send(i, m);
            if (word == Word::Twice) send(i, {m.kind, m.at + 300, m.world, m.runes});
        }
    }
    void read(int i) {
        Player& a = p[i];
        std::deque<Packet> later;
        while (!a.mail.empty() && a.mail.front().at <= now) {
            const Packet m = a.mail.front();
            a.mail.pop_front();
            if (m.world > a.world) {
                if (m.kind == Packet::Kind::Death) later.push_back(m);
                continue;
            }
            if (m.world < a.world) {
                if (m.kind == Packet::Kind::Death && !native) a.ledger.told_of_before(kSoldier, m.runes, a.dead, now / 1000.0);
                continue;
            }
            if (m.kind == Packet::Kind::Health) {
                if (a.here && owner != i && a.health > 0) {
                    a.health = 0;
                    a.falls_at = now + slow;
                }
                continue;
            }
            if (!native) a.ledger.told(kSoldier, m.runes, a.dead, now / 1000.0);
            if (owner == i || a.here || a.where != Where::Kept) continue;
            if (native || (a.ledger.far_away(now / 1000.0) && m.runes > kp::kNoRunes)) a.runes += static_cast<int>(m.runes);
        }
        a.mail.insert(a.mail.begin(), later.begin(), later.end());
    }
    void pay(Player& a) {
        kp::Pay out{};
        const auto body = [&](const kp::Enemy&) {
            return !a.here ? kp::Body::None : a.died || a.runes_done ? kp::Body::Paid : a.health > 0 ? kp::Body::Lives : kp::Body::Dies;
        };
        const auto mine = [&](uint32_t) { return owner >= 0 && &p[owner] == &a; };
        while (a.ledger.next(!a.dead, body, mine, now / 1000.0, &out)) {
            a.runes += static_cast<int>(out.runes);
            a.drops += out.drop + out.draw;
        }
    }
    void put_back(Player& a) {
        a.world = world;
        a.ledger.reset();
        a.taken = false;
        if (a.here) body(a, false);
    }
    void frame() {
        for (size_t i = 0; i < p.size(); ++i) {
            Player& a = p[i];
            const int me = static_cast<int>(i);
            if (now == a.joins_at) {
                a.in = true;
                a.world = world;
                a.ledger.begin();
                if (a.where == Where::Here && a.load_from != now) body(a, lies);
            }
            if (!a.in) continue;
            if (now == a.dies_at) a.dead = true;
            if (now == a.load_from) {
                if (!native && a.here && owner == me && !a.died && a.falls_at >= 0) {
                    a.ledger.dying(kSoldier, worth(), a.dead, now / 1000.0);
                    send(me, {Packet::Kind::Death, now + kLag, a.world, worth()});
                }
                a.loading = true;
                a.here = false;
                if (!native) a.ledger.load(now / 1000.0);
                if (owner == me) owner_free_at = now + 900;
            }
            if (a.loading && now == a.load_to - 3000) {  // the states of the blocks come
                a.taken |= lies && a.then != Where::Lost;  // (in a load the game holds each drop for taken)
                if (a.then == Where::Here) body(a, lies);
            }
            if (now == a.load_to) {
                a.loading = a.dead = false;
                a.where = a.then;
                a.ledger.load_ended(now / 1000.0);
            }
            if (a.loading) continue;
            if (now == a.walks_at && !a.here) {
                a.where = Where::Here;
                body(a, lies);
            }
            if (a.world < world) put_back(a);
            if (a.here && !a.died && a.falls_at >= 0 && now >= a.falls_at) dies(me);
            read(me);
            if (!native && now % (3 * kFrame) == 0) pay(a);
        }
        if (owner_free_at >= 0 && now >= owner_free_at) {  // the block goes to somebody else who has it
            owner_free_at = -1;
            owner = -1;
        }
        if (owner < 0) {
            for (size_t i = 0; i < p.size(); ++i) {
                if (p[i].in && p[i].here && !p[i].loading) {
                    owner = static_cast<int>(i);
                    lies |= p[i].died;  // what lies dead there lies dead for all from now on
                    if (p[i].died && word == Word::Twice) send(owner, {Packet::Kind::Death, now + kLag, p[i].world, worth()});
                    break;
                }
            }
        }
        if (fresh && owner < 0) lies = false;
    }
};

inline int run() {
    int failed = 0;
    long scenes = 0, lost_before = 0;
    const auto check = [&](bool ok, const char* what, const char* scene, int kill, int got, int want) {
        if (ok) return;
        if (++failed > 6) return;
        std::printf("    %s, the kill %+.1f s from the load's begin: %s: %d instead of %d\n", scene, kill / 1000.0, what, got, want);
    };
    constexpr int kFrom = 6000, kLong = 8000, kWalks = 24000, kEnd = 36000;
    // Players 0 (the owner at first) and 1, and in the first part a third one who stands there all the time.
    const auto play = [&](World& w, int kill, int rest) {
        ++scenes;
        int end = std::max({kFrom + kLong, kFrom + kill + rest + 2500, w.p[0].walks_at, w.p[1].walks_at}) + 2500;
        for (w.now = 0; w.now <= end; w.now += kFrame) {
            if (w.now == kFrom + kill) w.hit();
            if (rest && w.now == kFrom + kill + rest) {
                ++w.world;
                w.lies = false;
            }
            w.frame();
        }
    };

    struct Place {
        const char* name;
        Where from, to;
        bool visits;  // and later on they walk there
    };
    const Place places[] = {{"loads in place", Where::Here, Where::Here, false},
                            {"travels away, and comes back", Where::Here, Where::Kept, true},
                            {"goes to a cave", Where::Here, Where::Lost, true}, {"comes from far away", Where::Kept, Where::Here, false},
                            {"comes from a cave", Where::Lost, Where::Here, false}, {"travels far away", Where::Kept, Where::Kept, true},
                            {"from cave to cave", Where::Lost, Where::Lost, true}};
    for (const bool native : {true, false}) {
        for (const Place& place : places) {
            for (const int loads : {0, 1}) {  // the owner, or the other one
                for (const int slow : {0, 1500}) {
                    for (const World::Word word : {World::Word::Once, World::Word::Twice, World::Word::Late}) {
                        if (native && word != World::Word::Once) continue;
                        for (const int rest : {0, 1000, 4000, 15000}) {
                            for (int kill = -4000; kill <= 12000; kill += native ? 480 : 120) {
                                World w;
                                w.native = native;
                                w.slow = slow;
                                w.word = word;
                                w.p.resize(3);
                                Player& l = w.p[loads];
                                l.load_from = kFrom;
                                l.load_to = kFrom + kLong;
                                l.where = place.from;
                                l.then = place.to;
                                if (place.visits) l.walks_at = kWalks;
                                if (place.from != Where::Here) w.owner = loads ? 0 : 1;
                                // (Struck with nobody's game to decide it, or while the block changes hands: no kill.)
                                play(w, kill, rest);
                                const Player& k = w.p[loads ? 0 : 1];
                                const int deaths = k.runes / kRunes;
                                if (native) {
                                    lost_before += l.runes != k.runes;
                                    continue;
                                }
                                check(deaths <= 1, "who stands there is paid", place.name, kill, k.runes, kRunes);
                                for (const Player& a : w.p) {
                                    check(a.runes == k.runes, &a == &l ? "the runes of who loads" : "the runes of the others", place.name,
                                          kill, a.runes, k.runes);
                                    check(a.drops <= deaths, "one drop", place.name, kill, a.drops, deaths);
                                    // (Whoever was far away as it fell has only its body to go to, and a rest takes that.)
                                    if (!rest || &a != &l || (place.from == Where::Here && place.to == Where::Here)) {
                                        check(a.drops == deaths, "the drop", place.name, kill, a.drops, deaths);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    std::printf("        without this part %ld of the scenes end with a player paid more or less than the other\n", lost_before);
    check(lost_before > 0, "the model shows the fault", "the game alone", 0, 0, 1);

    // Who lies dead gets nothing for what falls until their load begins, and all that falls in it.
    for (const int lies : {0, 1, 2}) {  // 2: the other one, and far from it
        for (const int slow : {0, 1500}) {
            for (int kill = -4000; kill <= 7000; kill += 40) {
                if (kill > -400 - slow && kill < 1000) continue;  // (which of the two it was is a matter of frames)
                World w;
                w.slow = slow;
                w.p.resize(2);
                Player& l = w.p[lies ? 1 : 0];
                if (lies == 2) l.where = l.then = Where::Lost;
                l.dies_at = kFrom - 6000;
                l.load_from = kFrom;
                l.load_to = kFrom + kLong;
                play(w, kill, 0);
                const int want = kill < 0 ? 0 : kRunes;
                const int stands = w.p[lies ? 0 : 1].runes;
                check(stands == kRunes, "who stands is paid", "one lies dead", kill, stands, kRunes);
                check(l.runes == want, "who lay dead", "one lies dead", kill, l.runes, want);
            }
        }
    }
    // Who joins is paid for what falls from then on, and not for what lay there.
    for (int kill = -4000; kill <= 12000; kill += 40) {
        if (kill > -200 && kill < 0) continue;
        World w;
        w.p.resize(2);
        w.p[1].joins_at = w.p[1].load_from = kFrom;
        w.p[1].load_to = kFrom + kLong;
        play(w, kill, 0);
        const int deaths = kill > 0;  // (struck in the frame of the join: before it)
        check(w.p[1].runes == deaths * kRunes, "who joins", "a join", kill, w.p[1].runes, deaths * kRunes);
        check(w.p[1].drops == deaths, "the drop for who joins", "a join", kill, w.p[1].drops, deaths);
    }
    // One without runes to give, and one that a script lays down again in every load: one drop, whoever loads.
    for (const bool poor : {false, true}) {
        for (const bool script : {false, true}) {
            for (const int loads : {0, 1}) {
                for (int kill = -4000; kill <= 12000; kill += 40) {
                    World w;
                    w.poor = poor;
                    w.script = script;
                    w.p.resize(2);
                    w.p[loads].load_from = kFrom;
                    w.p[loads].load_to = kFrom + kLong;
                    play(w, kill, 0);
                    const int deaths = w.p[1 - loads].drops;
                    const char* const scene = script ? "a script's corpse" : poor ? "one without runes" : "one with runes";
                    for (const Player& a : w.p) {
                        check(a.drops == deaths && deaths <= 1, "the drop", scene, kill, a.drops, deaths);
                        check(a.runes == (poor ? 0 : deaths * kRunes), "the runes", scene, kill, a.runes, poor ? 0 : deaths * kRunes);
                    }
                }
            }
        }
    }
    // The session ends before our player could take it: at home, once, whether the enemy stands there or lies there, and also
    // when the next session has begun.
    for (const kp::Body at_home : {kp::Body::Lives, kp::Body::Paid}) {
        for (const bool next_session : {false, true}) {
            kp::Ledger l;
            kp::Pay out{};
            kp::Body body = kp::Body::Paid;
            const auto here = [&](const kp::Enemy&) { return body; };
            const auto mine = [](uint32_t) { return true; };
            l.begin();
            l.lies_dead(kSoldier, true);
            l.told(kSoldier, kRunes, false, 1);
            check(!l.next(false, here, mine, 1, &out), "nothing yet", "the end", 0, 1, 0);
            l.end();
            l.load(3);
            body = at_home;
            if (next_session) l.begin();
            check(l.next(true, here, mine, 4, &out) && out.runes == kRunes && out.draw && !out.drop, "at home", "the end", 0, 0, 1);
            check(!l.next(true, here, mine, 4, &out), "once", "the end", 0, 1, 0);
        }
    }
    {   // Paid by the packet, and then its body dies here all the same: not again.
        kp::Ledger l;
        l.begin();
        l.told(kSoldier, kRunes, false, 1);
        check(l.far_away(1) && l.paid(kSoldier, 2), "paid far away", "one by one", 0, 0, 1);
        l.settled(kSoldier, false, 2);
        check(!l.paid(kSoldier, 2), "that is settled", "one by one", 0, 1, 0);
        l.told(kSoldier, kRunes, false, 20);
        check(l.far_away(20), "the next death is another", "one by one", 0, 0, 1);
        check(l.paid(kSoldier, 29) && !l.paid(kSoldier, 31), "long after it is another death", "one by one", 0, 0, 1);
        check(l.lies_dead(kSoldier, true), "and what it left still comes", "one by one", 0, 0, 1);
        l.told(kSoldier, 0, false, 40);
        check(l.far_away(40) && !l.paid(kSoldier, 41), "an old corpse is no pay", "one by one", 0, 0, 1);
        l.told(kSoldier, kRunes, false, 50);
        check(l.far_away(50), "far away once more", "one by one", 0, 0, 1);
        l.settled(kSoldier, false, 70);  // it stood here again, and our game has paid for its next death
        l.told(kSoldier, kRunes, false, 70.1);
        check(l.owed().empty(), "the word of that next death", "one by one", 0, static_cast<int>(l.owed().size()), 0);
    }
    // It falls just as somebody walks up to its block, and the word of it comes before the body or after it.
    for (const World::Word word : {World::Word::Once, World::Word::Twice, World::Word::Late}) {
        for (int kill = -2000; kill <= 1000; kill += kFrame) {
            World w;
            w.word = word;
            w.p.resize(2);
            w.p[1].where = Where::Lost;
            w.p[1].walks_at = kWalks;
            play(w, kWalks - kFrom + kill, 0);
            check(w.p[1].runes == kRunes, "the runes", "walks up to it", kill, w.p[1].runes, kRunes);
            check(w.p[1].drops == 1, "the drop", "walks up to it", kill, w.p[1].drops, 1);
        }
    }
    {   // Killed before the guest came. Its owner loads, and a script lays the corpse down again: nothing for anybody.
        World w;
        w.script = true;
        w.p.resize(2);
        w.p[0].load_from = 20000;
        w.p[0].load_to = 28000;
        w.p[1].joins_at = w.p[1].load_from = kFrom;
        w.p[1].load_to = kFrom + kLong;
        for (w.now = 0; w.now <= kEnd; w.now += kFrame) {
            if (w.now == 1000) w.hit();
            w.frame();
        }
        check(w.p[0].runes == kRunes && w.p[0].drops == 1, "who killed it", "an old corpse", 0, w.p[0].runes, kRunes);
        check(w.p[1].runes == 0 && w.p[1].drops == 0, "who came after it", "an old corpse", 0, w.p[1].runes + w.p[1].drops, 0);
    }
    {   // Our own game has paid, and somebody tells us of it much later: nothing more.
        kp::Ledger l;
        kp::Pay out{};
        l.begin();
        l.settled(kSoldier, true, 1);
        l.told(kSoldier, kRunes, false, 20);
        const bool more = l.next(true, [](const kp::Enemy&) { return kp::Body::Paid; }, [](uint32_t) { return true; }, 20, &out);
        check(!more, "a late word", "one by one", 0, more, 0);
    }
    {   // Told of a death, a load, and the enemy stands there alive in our game: nothing more to wait for. And the time of the
        // load does not count between two words of one death, the time after it does.
        kp::Ledger l;
        kp::Pay out{};
        const auto lives = [](const kp::Enemy&) { return kp::Body::Lives; };
        const auto theirs = [](uint32_t) { return false; };
        l.begin();
        l.told(kSoldier, kRunes, false, 1);
        check(!l.next(true, lives, theirs, 1, &out), "its death is on the way", "one by one", 0, 1, 0);
        l.load(2);
        l.load_ended(30);
        check(l.next(true, lives, theirs, 30, &out) && out.runes == kRunes, "after the load", "one by one", 0, 0, 1);
        l.told(kSoldier, kRunes, false, 32);
        check(!l.far_away(32), "the same death", "one by one", 0, 1, 0);
        l.told(kSoldier, kRunes, false, 40);
        check(l.far_away(40), "another death", "one by one", 0, 0, 1);
        l.load(42);
        l.load_ended(60);
        l.told(kSoldier, kRunes, false, 70);
        check(l.far_away(70), "another death, long after a load", "one by one", 0, 0, 1);
    }
    // A friend clears a place while the others are far away, and goes on. Nobody has the block any more, so the enemy stands there
    // again without a rest when somebody comes, by a load or on foot, and falls a second time: that pays everybody once more.
    for (const bool by_load : {false, true}) {
        for (const int again : {600, 3000, 8000}) {  // after the second one has come
            World w;
            w.fresh = true;
            w.p.resize(3);
            w.p[0].load_from = 3000;
            w.p[0].load_to = 9000;
            w.p[0].then = Where::Kept;
            for (const int i : {1, 2}) w.p[i].where = w.p[i].then = Where::Kept;
            if (by_load) {
                w.p[1].load_from = kWalks - kLong;
                w.p[1].load_to = kWalks;
                w.p[1].then = Where::Here;
            } else {
                w.p[1].walks_at = kWalks;
            }
            for (w.now = 0; w.now <= kEnd; w.now += kFrame) {
                if (w.now == 1000 || w.now == kWalks + again) w.hit();
                w.frame();
            }
            for (const Player& a : w.p) check(a.runes == 2 * kRunes, "the second death pays all", "it stands again", again, a.runes, 2 * kRunes);
            check(w.p[1].drops == 1, "and leaves its drop where it fell", "it stands again", again, w.p[1].drops, 1);
        }
    }
    {   // It is dying as our load begins, and we lie dead: nothing for us.
        kp::Ledger l;
        l.begin();
        l.dying(kSoldier, kRunes, true, 1);
        check(l.owed().empty(), "who lies dead", "dying as we load", 0, 1, 0);
    }
    {   // Killed, a rest, killed again, all of it in one load: twice.
        World w;
        w.p.resize(2);
        w.p[1].load_from = kFrom;
        w.p[1].load_to = kFrom + kLong;
        for (w.now = 0; w.now <= kEnd; w.now += kFrame) {
            if (w.now == kFrom + 1000 || w.now == kFrom + 5000) w.hit();
            if (w.now == kFrom + 3000) {
                ++w.world;
                w.lies = false;
            }
            w.frame();
        }
        for (const Player& a : w.p) {
            check(a.runes == 2 * kRunes, "two kills in one load", "a rest between", 1000, a.runes, 2 * kRunes);
            check(a.drops == 2, "two drops in one load", "a rest between", 1000, a.drops, 2);
        }
    }
    // Its owner lies dead at the box "stake or last grace" for five seconds, and it dies at some moment around that; two seconds
    // take it from its last blow to the end of its death, and the world stands still at the box when it is to begin anew. The
    // others are told of it once, by that end or, when the world goes before it, by us.
    for (const bool anew : {false, true}) {
        for (int blow = -200; blow <= 480; blow += 4) {  // frames from the load's order
            leaving_test::Game g;
            g.anew = anew;
            kp::Going going;
            int told = 0, dying = 0, back = 0;
            bool began = false;
            for (int frame = -260; frame < 700; ++frame) {
                if (frame == 0) g.order(true);
                if (frame == 330) g.box = false;
                const int before = g.kills;
                g.frame();
                const bool runs = g.kills != before && (frame < 0 || g.asked);  // the old world
                if (runs && !began && frame >= blow) began = true, dying = 120;
                if (runs && dying && !--dying) ++told;
                const bool loading = g.asked || (g.protocol == leaving_test::kTrip && frame < 600);
                const kp::Going::Now now = going.frame(loading, loading && !g.choice.goes_on());
                if (now == kp::Going::Now::Goes && dying) dying = 0, ++told;
                back += now == kp::Going::Now::Back;
            }
            check(told == int{began}, "told of once", anew ? "at the box, the world begins anew" : "at the box", blow, told, began);
            check(back == 1 && !going.gone(), "the load ends once", "at the box", blow, back, 1);
        }
    }
    {   // A load that is asked for twice (into a session, and then into its world) goes once.
        kp::Going going;
        int goes = 0, back = 0;
        for (const auto [loading, gone] : {std::pair{true, true}, {true, false}, {true, true}, {true, true}, {false, false}, {false, false}}) {
            const kp::Going::Now now = going.frame(loading, gone);
            goes += now == kp::Going::Now::Goes, back += now == kp::Going::Now::Back;
        }
        check(goes == 1 && back == 1, "one load", "asked for twice", 0, goes * 10 + back, 11);
    }
    std::printf("        %ld scenes\n", scenes);
    return failed;
}

}  // namespace killpay_test
