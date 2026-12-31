// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The game's own summoned characters in a friend's list of them (summonlist.h), against a small model of the game's list: how
// an entry goes on from frame to frame, and what comes at its end (9FD460, 9FC6B0, 9FBAA0, read in 2.7.2.0).
#include "../src/er/coop/helpsigns.h"
#include "../src/er/coop/intruders.h"
#include "../src/er/coop/summonlist.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace summonlist_test {

using namespace coop::summonlist;

struct Game {
    struct Summoned {
        Entry entry;
        bool copy = false;  // a character of ours
        double left = 0;    // until it has faded, or died away
    };
    std::map<uint64_t, Summoned> list;
    Words<int> words;
    int banners = 0, falls = 0;

    void packet_joins(uint64_t h, bool copy) {
        const bool open = words.comes(h);
        if (old_one_goes(list.count(h) ? &list[h].entry : nullptr, open)) list.erase(h);
        if (list.count(h)) return;  // "it is in the list"
        list[h] = {{copy ? kComes : kWaits, copy ? 100 : 0}, copy, 0};
    }
    void packet_fell(uint64_t h) {
        if (list.count(h)) words.fell(h, 7);
    }
    void packet_left(uint64_t h) {  // 33, which the game takes itself
        if (list.count(h)) leave(h);
    }
    void host_loads() {
        for (const auto& [h, s] : list) words.left(h);
    }
    void our_load() { list.clear(); }
    void copy_goes(uint64_t h) { list[h].copy = false, list[h].entry.health = 0; }
    void leave(uint64_t h) {
        if (!list[h].copy) return void(list.erase(h));
        list[h].entry.state = kLeaves, list[h].left = 2;
    }
    void frame(double dt) {
        for (auto it = list.begin(); it != list.end();) {
            Summoned& s = it->second;
            bool gone = false;
            switch (s.entry.state) {
                case kWaits: if (s.copy) s.entry = {kComes, 100}; break;
                case kComes: s.entry.state = kShows; break;
                case kShows: s.entry.state = kHere; break;
                case kHere:
                    if (!s.copy) s.entry.state = kWaits;
                    else if (s.entry.health <= 0) s.entry.state = kFalls, s.left = 5;
                    break;
                case kFalls:
                    if (!s.copy) s.entry.state = kWaits;
                    else if ((s.left -= dt) <= 0) ++banners, gone = true;
                    break;
                case kLeaves: gone = (s.left -= dt) <= 0; break;
                default: break;
            }
            it = gone ? list.erase(it) : std::next(it);
        }
        words.tick(
            [&](uint64_t h) -> const Entry* {
                const auto it = list.find(h);
                return it == list.end() ? nullptr : &it->second.entry;
            },
            [&](uint64_t h, const Words<int>::One& one, Do what) {
                if (what == Do::Fall) list[h].entry.health = 0, ++falls;
                if (what == Do::Ended) banners += one.packet == 7, list.erase(h);
                if (what == Do::Leave) leave(h);
            });
    }
    void run(double seconds) {
        for (double t = 0; t < seconds; t += 0.1) frame(0.1);
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("FAILED: the list of the summoned: %s\n", what);
    };
    constexpr uint64_t kHenricus = 0x3C2A270017300000, kOther = 0x3C2A270017300001;
    {
        Game g;  // beside the host: our copy falls with his, and the game has done it all when the host's word comes
        g.packet_joins(kHenricus, true);
        g.run(1);
        g.list[kHenricus].entry.health = 0;
        g.run(4);
        g.packet_fell(kHenricus);
        g.run(3);
        check(g.list.empty() && g.words.empty() && g.banners == 1 && g.falls == 0, "one who falls beside us: once");
        g.packet_fell(kHenricus);
        check(g.words.empty(), "a word about nobody is not kept");
    }
    {
        Game g;  // 230 m off: our copy stands there, alive
        g.packet_joins(kHenricus, true);
        g.run(1);
        g.packet_fell(kHenricus);
        g.run(6);
        check(g.list.empty() && g.words.empty() && g.banners == 1 && g.falls == 1, "one who fell far away: here too, once");
    }
    {
        Game g;  // his place is not loaded here at all
        g.packet_joins(kHenricus, false);
        g.run(1);
        g.packet_fell(kHenricus);
        g.run(0.3);
        check(g.list.empty() && g.words.empty() && g.banners == 1 && g.falls == 0, "one whose place is not here: the end without him");
    }
    {
        Game g;  // our copy is taken away while it dies
        g.packet_joins(kHenricus, true);
        g.run(1);
        g.packet_fell(kHenricus);
        g.run(1);
        g.copy_goes(kHenricus);
        g.run(1);
        check(g.list.empty() && g.words.empty() && g.banners == 1, "his copy goes while it dies: the end all the same, once");
    }
    {
        Game g;  // the host's word comes in the moment he comes
        g.packet_joins(kHenricus, true);
        g.packet_fell(kHenricus);
        g.run(7);
        check(g.list.empty() && g.words.empty() && g.banners == 1, "fallen before he has come up");
    }
    for (const bool copy : {true, false}) {
        Game g;  // the host loads: his list is empty, and nobody says so
        g.packet_joins(kHenricus, copy);
        g.run(1);
        g.host_loads();
        g.run(3);
        check(g.list.empty() && g.words.empty() && g.banners == 0, "the host loads: he goes without a word");
        g.packet_joins(kHenricus, copy);
        g.run(5);
        check(g.list.count(kHenricus) == 1 && g.words.empty(), "and comes again");
    }
    {
        Game g;  // he falls, and the host loads right after it (11:57:07 and 11:57:12 of round 8b)
        g.packet_joins(kHenricus, true);
        g.run(1);
        g.packet_fell(kHenricus);
        g.host_loads();
        g.run(6);
        check(g.list.empty() && g.banners == 1, "the host loads after his fall: the banner comes");
        g.packet_joins(kOther, true);
        g.run(1);
        g.list[kOther].entry.health = 0;  // dying here, no word yet
        g.run(1);
        g.host_loads();
        g.run(2);
        check(g.list.count(kOther) == 1 && g.banners == 1, "the host loads while he dies here: the game sees it out");
        g.copy_goes(kOther);
        g.run(1);
        check(g.list.empty() && g.words.empty(), "and when his copy goes meanwhile, he goes");
    }
    {
        Game g;  // two, one after the other, the first one's word still open
        g.packet_joins(kHenricus, false);
        g.packet_joins(kOther, true);
        g.run(1);
        g.packet_fell(kHenricus);
        g.run(0.3);
        check(g.list.count(kOther) == 1 && g.list.size() == 1 && g.banners == 1, "two: only the one who fell goes");
        g.packet_left(kOther);
        g.run(3);
        check(g.list.empty() && g.words.empty() && g.banners == 1, "the second goes home: no banner");
        g.packet_joins(kHenricus, true);
        g.run(1);
        g.packet_fell(kHenricus);
        g.run(1);
        g.packet_joins(kHenricus, true);  // the same one again, while the last entry dies
        g.run(8);
        check(g.list.count(kHenricus) == 1 && g.list[kHenricus].entry.state == kHere && g.words.empty(), "the same one again stays");
    }
    {
        Game g;  // our own load meanwhile
        g.packet_joins(kHenricus, false);
        g.packet_fell(kHenricus);
        g.our_load();
        g.run(1);
        check(g.list.empty() && g.words.empty() && g.banners == 0, "a load of ours: nothing is left");
    }
    {
        Game g;  // a load of ours reads "he comes" before "he goes home", and then the host names him once more
        g.packet_joins(kHenricus, true);
        g.packet_left(kHenricus);
        g.run(0.3);
        g.packet_joins(kHenricus, true);
        g.run(5);
        check(g.list.count(kHenricus) == 1 && g.list[kHenricus].entry.state == kHere, "named again while he fades: he stays");
        const Entry stands{kHere, 1}, fades{kLeaves, 1};
        check(!old_one_goes(nullptr, true) && !old_one_goes(&stands, false) && old_one_goes(&stands, true) && old_one_goes(&fades, false),
              "an entry that stands is not touched");
    }
    {   // A rest while an invader is here, in the host's game and a friend's (Nerijus by the river, 30 December 2026: 22:12 to 22:13).
        // The flag "is here" comes on with the entry's third step; the script has him awake while it is on, and begins anew at a rest.
        struct Side {
            Game g;
            bool here = false, gone = false, seen = false;
            void told(uint64_t h) { g.packet_joins(h, true), seen = true; }
            void frame() {
                const auto was = g.list;
                g.frame(0.1);
                for (const auto& [h, s] : g.list) {
                    const auto it = was.find(h);
                    if (it != was.end() && it->second.entry.state == kShows && s.entry.state == kHere) here = true;
                }
            }
            void rest(bool mended) {
                if (mended && !g.list.empty()) g.list.clear(), gone = true;
                here = gone = seen = false;  // the flags of the moment go, and the script switches him off
            }
            void load(const Side& host) {
                g.our_load();
                here = host.here, gone = host.gone, seen = false;
                for (const auto& [h, s] : host.g.list) told(h);
            }
        };
        for (const bool mended : {false, true}) {
            Side host, guest;
            double called = -1;
            int came = 0;
            const auto run = [&](double seconds, bool in_his_place) {
                for (double t = 0; t < seconds; t += 0.1) {
                    if (called < 0 && in_his_place && !host.here && !host.gone && host.g.list.empty()) called = 0;
                    if (called >= 0 && (called += 0.1) >= 10) host.told(kHenricus), guest.told(kHenricus), called = -1, ++came;
                    host.frame(), guest.frame();
                }
            };
            run(12, true);
            check(came == 1 && host.seen && guest.seen && host.here && guest.here, "he comes for both");
            guest.load(host);
            run(3, false);
            check(host.seen && guest.seen, "a friend's load takes him from nobody");
            host.rest(mended), guest.rest(mended);
            run(3, false);
            check(!host.seen && !guest.seen && host.g.list.empty() == mended, "a rest: to be seen in no game, and in no list");
            guest.load(host);
            run(3, false);
            check(!host.seen && guest.seen == !mended, "a friend who loads after the rest has him alone, or not at all");
            run(12, true);
            check(came == (mended ? 2 : 1) && host.seen == mended && guest.seen, "somebody walks into his place: he comes again, for both");
        }
    }
    {   // A rest in the seconds of an invader's fall: beaten is beaten.
        check(fell_before_rest({kFalls, 0}, true, false) && fell_before_rest({kFalls, 0}, false, false), "he falls: his end comes first");
        check(fell_before_rest({kHere, 0}, true, false), "the blow has just hit");
        check(!fell_before_rest({kHere, 0}, false, false), "no character here says nothing of his health");
        check(!fell_before_rest({kHere, 100}, true, false) && !fell_before_rest({kWaits, 0}, false, false) &&
                  !fell_before_rest({kLeaves, 100}, true, false),
              "alive, far away, on his way home: he only goes");
        check(fell_before_rest({kWaits, 0}, false, true) && fell_before_rest({kHere, 100}, true, true), "another game saw him fall");
        Words<int> w;
        w.left(kHenricus);
        check(!w.fallen(kHenricus), "who goes home has not fallen");
        w.fell(kHenricus, 7);
        check(w.fallen(kHenricus) && *w.fallen(kHenricus) == 7 && w.comes(kHenricus) && !w.fallen(kHenricus), "the word, once");
        Heard<int> h;
        h.add(kHenricus, 5, 0);
        check(h.fallen(kHenricus) && *h.fallen(kHenricus) == 5, "a friend's word that still waits counts");
        h.forget(kHenricus);
        int carried = 0;
        h.tick(100, [&](uint64_t, int) { ++carried; });
        check(!h.fallen(kHenricus) && carried == 0, "... and is carried out once");
    }
    {   // ... and the world waits for that end: the game's list and the scripts have some frames for it.
        EndsFirst e;
        check(!e.waits(false) && !e.begun(), "nobody falls: the rest begins at once");
        int frames = 0;
        while (e.waits(frames < 2)) ++frames;  // (the list takes him out in the third frame)
        check(frames >= 5 && frames <= 8, "some frames more after he is out of the list");
        check(!e.begun() && !e.waits(false), "over, and nothing is left of it");
        for (frames = 0; e.waits(true) && frames < 1000;) ++frames;
        check(frames >= 20 && frames <= 60, "a fall that does not end does not hold the rest for long");
    }
    {   // A friend loads while the others rest: they hear of who is here in the new world, after their own reset.
        check(may_hear(true, 4, 4, 4), "both worlds are the same");
        check(!may_hear(false, 4, 4, 4), "they load");
        check(!may_hear(true, 3, 4, 4), "their reset is still to come: it would take him out again");
        check(!may_hear(true, 4, 3, 4) && !may_hear(true, 3, 3, 4), "ours is under way");
        check(!may_hear(true, 5, 4, 4), "theirs is done, ours has not begun: who is here goes in a moment");
    }
    {
        // Our look can come between the blow and the game's own frame: no health left, and the entry says "here" still.
        const Entry dying = {kHere, 0}, stands = {kHere, 1};
        check(next(Word::Left, &dying) == Do::Wait && next(Word::Left, &stands) == Do::Leave, "who is dying in this frame dies");
        check(next(Word::Fell, &dying) == Do::Wait && next(Word::Fell, &stands) == Do::Fall, "nobody falls twice");
    }
    {
        Loads l;
        check(l.tick(1, false) == Loads::Edge::None && l.tick(2, true) == Loads::Edge::Begins, "a load begins, for each their own");
        check(l.tick(1, true) == Loads::Edge::Begins && l.tick(1, true) == Loads::Edge::None && l.tick(1, false) == Loads::Edge::Ends,
              "a load ends");
        l.clear();
        check(l.tick(1, false) == Loads::Edge::None, "the next session begins anew");
    }
    {
        check(places_taken(0, 0) == 0 && places_taken(2, 0) == 2, "alone the places are the game's");
        check(places_taken(2, 2) == 0 && places_taken(63, 63) == 0, "friends take none of the helpers' places");
        check(places_taken(3, 2) == 1 && places_taken(5, 3) == 2, "with friends there, only the helpers count");
        check(places_taken(1, 2) == 0, "never less than none");
    }
    {   // a fall by a friend's hand, the host far away
        Falls falls;
        check(!falls.begins(7, kHere) && falls.begins(7, kFalls) && !falls.begins(7, kFalls), "a friend's game says it once");
        check(!falls.begins(7, kComes) && falls.begins(7, kFalls), "... and again when they have come again");
        for (const int state : {static_cast<int>(kHere), static_cast<int>(kWaits), static_cast<int>(kFalls), 0}) {
            Heard<int> heard;
            Words<int> words;
            Entry e{state, state == kHere ? 795 : 0};
            const Entry* entry = state ? &e : nullptr;
            int copies = 0, ends = 0;
            heard.add(7, 30, 100);
            heard.add(7, 30, 100.5);  // two friends saw it
            for (double t = 100; t < 104; t += 0.1) {
                heard.tick(t, [&](uint64_t h, int p) { if (entry) words.fell(h, p); });
                words.tick([&](uint64_t) { return entry; }, [&](uint64_t, const Words<int>::One& one, Do what) {
                    check(t >= 101.4 && one.packet == 30, "the game's own way has its moment first");
                    if (what == Do::Fall) ++copies, e = {kFalls, 0};
                    if (what == Do::Ended) ++ends, entry = nullptr;
                });
            }
            check(copies == (state == kHere) && ends == (state == kWaits), "the copy falls, or who has none gets the end; once");
        }
    }
    {   // the story's invaders, for a friend who walks alone
        namespace in = coop::intruders;
        check(in::invades(0x15) && in::invades(0x16) && in::invades(0x17) && !in::invades(0x14) && !in::invades(2) && !in::invades(0x18),
              "an invader's signs, no helper's and no duel's");
        const in::Call henricus{22, 1042390710, 1042392180, 1042392181, 1042392182, 0x3C2A2700, 0};
        check(in::sound(henricus), "Recusant Henricus");
        const auto with = [&henricus](auto change) {
            in::Call c = henricus;
            change(c);
            return in::sound(c);
        };
        check(!with([](in::Call& c) { c.type = 0x14; }) && !with([](in::Call& c) { c.entity = 10000; }) && !with([](in::Call& c) { c.region = 0; }) &&
                  !with([](in::Call& c) { c.off = c.on; }) && !with([](in::Call& c) { c.on = 0; }) && !with([](in::Call& c) { c.bounds = 2; }),
              "anything else is not taken");
        in::Asks asks;
        int heard = 0;
        for (double t = 100; t < 110; t += 1) heard += asks.due(1042390710, t);
        check(heard == 5 && asks.due(1043370740, 109) && !asks.due(1043370740, 110), "the host hears it every two seconds, of each");
        check(asks.due(1042390710, 5), "(the clock began anew)");

        in::Asked a;
        check(in::next(a) == in::Do::Nothing, "the host loads, or is in a person's world");
        a.standing = true;
        check(in::next(a) == in::Do::Far, "the invader is not loaded there");
        a.loaded = true;
        check(in::next(a) == in::Do::Call, "called");
        a.here = true;
        check(in::next(a) == in::Do::Nothing, "once: the host's own script was first, or he has gone home");
    }
    {   // a friend arrives while an invader is on the way. The game's two lists, as they are read: 6FD3A0, 6FC5A0, 6FF710
        namespace in = coop::intruders;
        namespace hs = coop::helpsigns;
        struct Game {
            bool sign = false, called = false, here = false, mended = true;
            double since = 0;
            void place(double now) {
                if (mended && hs::dead_sign({sign, called, false, true})) sign = false;
                if (sign) return;  // (the game leaves no second one)
                sign = called = true;
                since = now;
            }
            void arrives(uint32_t server_number) {  // the character's call has 0 as the number
                if (mended && !hs::arrival_ends_call(server_number)) return;
                if (server_number == 0) called = false;
            }
            void frame(double now) {
                if (called && now - since >= 10) sign = called = false, here = true;
            }
            in::Do asked() const { return in::next({true, called || here, true}); }
        };
        // A friend asks every two seconds; somebody's figure appears at `arrival`, and at `lost` the call goes for another reason.
        const auto comes_after = [](bool mended, double arrival, double lost) {
            Game g;
            g.mended = mended;
            for (double t = 0; t < 300; t += 0.5) {
                if (t == arrival) g.arrives(0);
                if (t == lost) g.called = false;
                if (std::fmod(t, 2) == 0 && g.asked() == in::Do::Call) g.place(t);
                g.frame(t);
                if (g.here) return t;
            }
            return -1.0;
        };
        check(comes_after(false, 0.5, -1) == -1, "as it was: a friend who arrives half a second after the call, and nobody ever comes");
        check(comes_after(true, 0.5, -1) == 10 && comes_after(true, 9.5, -1) == 10, "whoever arrives meanwhile, the invader comes in time");
        check(comes_after(true, -1, 3) == 14, "a call that went for another reason: the next request is a new one");
        check(hs::arrival_ends_call(1234567), "a player from the server came by a sign: their call ends as in the game");
        check(!hs::dead_sign({false, false, false, true}) && !hs::dead_sign({true, true, false, true}) &&
                  !hs::dead_sign({false, true, false, true}),
              "a sign with its call stays");
        check(!hs::dead_sign({true, false, true, true}) && !hs::dead_sign({true, false, false, false}),
              "none goes while somebody else is on the way, or while there is no room");
    }
    {   // two of the story's characters within ten seconds of each other (6FE9D0: a new call ends every older one with its text)
        namespace hs = coop::helpsigns;
        enum Kind { AsTheGame, OnlyCleaned, Mended };  // OnlyCleaned: each try took the other's sign for a dead one
        struct Game {
            struct Call {
                uint32_t who;
                hs::CallText text;
                double since;
            };
            Kind kind = Mended;
            size_t places = 1;  // for invaders: one, and a second one with the Taunter's Tongue (6F3D70, 6F38C0)
            std::vector<uint32_t> signs;
            std::vector<Call> calls;
            std::map<uint32_t, double> came;
            std::vector<uint32_t> here;
            static bool in(const std::vector<uint32_t>& list, uint32_t who) { return std::find(list.begin(), list.end(), who) != list.end(); }
            bool called(uint32_t who) const {
                return std::any_of(calls.begin(), calls.end(), [who](const Call& c) { return c.who == who; });
            }
            void call(uint32_t who, double now) {
                for (Call& c : calls) {
                    if (kind == Mended) c.text = hs::text_of_call(c.who, who);
                }
                calls.erase(std::remove_if(calls.begin(), calls.end(), [](const Call& c) { return c.text == hs::CallText{}; }), calls.end());
                calls.push_back({who, {}, now});
            }
            void script(uint32_t who, double now) {  // an invader's: once a second until they are here
                if (came.count(who)) return;
                const bool stands = in(signs, who);
                const hs::Sign s{stands, called(who), calls.size() > (called(who) ? 1u : 0u), true};
                if (kind == Mended ? hs::dead_sign(s) : kind == OnlyCleaned && s.stands && !s.called) {
                    signs.erase(std::find(signs.begin(), signs.end(), who));
                }
                if (in(signs, who) || calls.size() + here.size() >= places) return;
                signs.push_back(who);
                call(who, now);
            }
            void frame(double now) {
                for (size_t i = 0; i < calls.size();) {
                    const Call c = calls[i];
                    if (now - c.since < 10 && ++i) continue;
                    came[c.who] = now;
                    here.push_back(c.who);
                    signs.erase(std::remove(signs.begin(), signs.end(), c.who), signs.end());
                    calls.erase(calls.begin() + static_cast<std::ptrdiff_t>(i));
                }
            }
        };
        const auto two_at_one_place = [](Kind kind, size_t places) {
            Game g;
            g.kind = kind;
            g.places = places;
            for (double t = 0; t < 120; t += 0.5) {
                if (std::fmod(t, 1) == 0) g.script(12050410, t);
                if (std::fmod(t, 1) == 0.5) g.script(12050412, t);
                if (t == 40) g.here.clear();  // whoever was here is dead
                g.frame(t);
            }
            return g.came;
        };
        check(two_at_one_place(AsTheGame, 2) == std::map<uint32_t, double>{{12050412, 10.5}}, "the game: only the last one who was called");
        check(two_at_one_place(OnlyCleaned, 2).empty(), "with the clean-up alone they called each other off for ever");
        check(two_at_one_place(Mended, 2) == (std::map<uint32_t, double>{{12050410, 10}, {12050412, 10.5}}), "two at one place: both come");
        check(two_at_one_place(Mended, 1) == (std::map<uint32_t, double>{{12050410, 10}, {12050412, 50.5}}),
              "one place: the second comes once the first is dead");
        for (const Kind kind : {AsTheGame, Mended}) {  // a friend is where an invader comes in, the host at a helper's sign; and the other way
            for (const bool helper_first : {false, true}) {
                Game g;
                g.kind = kind;
                g.places = 9;  // (a helper takes no invader's place)
                for (double t = 0; t < 60; t += 0.5) {
                    if (t == (helper_first ? 0 : 4)) g.call(10000716, t);
                    if (std::fmod(t, 1) == 0 && t >= (helper_first ? 4 : 0)) g.script(1042390710, t);
                    g.frame(t);
                }
                const bool both = g.came.size() == 2;
                check(both == (kind == Mended), "a helper and an invader on the way at once: both come");
            }
        }
        const hs::CallText text = hs::text_of_call(1042390710, 1);
        check(std::wstring(text.data()) == L"~1042390710" && std::wstring(hs::text_of_call(4294967295u, 1).data()) == L"~4294967295",
              "their text, which is nobody's Steam id");
        check(text != hs::text_of_call(1042390711, 1) && hs::text_of_call(7, 7) == hs::CallText{}, "one each; a second call for the same one ends the first");
    }
    {
        using namespace coop::helpsigns;
        Seen s;
        s.friend_here = s.host_calls = s.storys = s.white_may_come = true;
        s.type = kHelperSign;
        check(opens(s), "a friend may call a helper");
        const auto without = [&s](bool Seen::*what, bool value) {
            Seen one = s;
            one.*what = value;
            return opens(one);
        };
        check(!without(&Seen::friend_here, false) && !without(&Seen::host_calls, false) && !without(&Seen::storys, false),
              "not alone, not with an older host, not a player's sign");
        check(!without(&Seen::white_may_come, false) && !without(&Seen::shut, true), "the region and a boss fight still say no");
        s.helpers = 1;
        check(opens(s), "a second helper");
        s.helpers = 2;
        check(!opens(s), "no third one");
        s.helpers = 1;
        s.taken = true;
        check(!opens(s), "the host says that this helper is called");
        s.taken = false;
        {
            Taken t;
            int freed = 0;
            bool on = false;
            const auto called = [&](const Taken::One&) { return on; };
            const auto free = [&](const Taken::One& o) { freed += o.entity == 10000716; };
            check(t.add(10000716, 10002164, 10002165, 10) && !t.add(10000716, 10002164, 10002165, 10) && !t.add(0, 1, 2, 10), "told once");
            t.tick(11, true, called, free);
            check(t.has(10000716) && !freed, "the call is done, the flag is not on yet");
            on = true;
            t.tick(60, true, called, free);
            t.tick(600, true, called, free);
            check(t.has(10000716), "out for ten minutes");
            on = false;
            t.tick(630, false, called, free);
            t.tick(631, true, called, free);
            check(t.has(10000716), "the host loads: nothing is said");
            t.tick(633, true, called, free);
            check(!t.has(10000716) && freed == 1, "the host's load has cleared the flag: free again, told once");
            check(t.add(10000716, 10002164, 10002165, 700), "and may be called again");
        }
        s.helpers = 0;
        s.type = 2;
        check(!opens(s), "red signs stay the host's");
        s.type = kPlayersSign;
        check(!opens(s) && !plain_helper(kPlayersSign, 0), "a real player's white sign stays shut, and stays what it is");
        for (const uint32_t who : {2048440720u, 2044460730u, 2044480700u}) {
            check(plain_helper(kPlayersSign, who), "a helper with a player's sign gets one like the others'");
        }
        check(!plain_helper(kHelperSign, 10000716) && !plain_helper(2, 1047410701) && !plain_helper(0x15, 1042390710), "nobody else does");

        Asked a;
        check(coop::helpsigns::next(a) == coop::helpsigns::Do::Wait, "the host loads: the call waits");
        a.waited = 16;
        check(coop::helpsigns::next(a) == coop::helpsigns::Do::Far, "... and not for good");
        a.standing = true;
        check(coop::helpsigns::next(a) == coop::helpsigns::Do::Far, "the helper is not loaded there");
        a.loaded = true;
        check(coop::helpsigns::next(a) == coop::helpsigns::Do::Call, "called");
        a.helpers = 2;
        check(coop::helpsigns::next(a) == coop::helpsigns::Do::Forget, "two are there");
        a.helpers = 0;
        a.out = true;
        check(coop::helpsigns::next(a) == coop::helpsigns::Do::Forget, "a second yes to the same sign");

        const float good[3] = {22.4f, -7.6f, -8.7f}, bad[3] = {22.4f, NAN, 0};
        check(sound(10000716, 10002164, 10002165, good, 1.0f), "Rogier's sign");
        check(!sound(10000716, 10002164, 10002165, bad, 1.0f) && !sound(0, 10002164, 10002165, good, 1.0f) &&
                  !sound(10000716, 10002164, 10002164, good, 1.0f) && !sound(10000716, 50, 10002165, good, 1.0f),
              "nonsense is not handed to the game");
    }
    return failed;
}

}  // namespace summonlist_test
