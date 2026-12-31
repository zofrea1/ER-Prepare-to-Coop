// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: a friend's character and horse on their way into our world (src/er/coop/late.h), and what they wait for
// there: who runs the horse, the queue, the saddle (src/er/coop/mountlogic.h).
#include "../src/er/coop/late.h"
#include "../src/er/coop/mountlogic.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>

namespace late_test {

using namespace coop::late;

// ---------------------------------------------------------------- the orders of arrival
// After review 8's unseen.py: Follower and OnNothing against a small game after 4752F0 (a rider and a horse that wait for each
// other are not drawn), packet 12 and B091A0 (the old data of our load's end), and 3F3420 (a horse sleeps beyond 220 m, and that
// takes its rider off). Our load ends at 0.
struct Story {
    coop::mounts::Word start;
    std::vector<std::pair<double, coop::mounts::Word>> then;
    bool old_out = false, old_ridden = false;  // the game's data at our load's end
};
struct Line {
    double word = 0.03, packet = 0.03, lost = 0;  // the last word is lost once, and so much later
    double files = 0, dt = 1.0 / 60, end = 14;
    double rider = 0;  // the teammate's character is in our world only then
    std::function<double(double)> metres = [](double) { return 10.0; };
};
struct Seen {
    double unseen = 0, on_nothing = 0, on_foot = 0, saddle = 0;  // seconds
    double last = 0;                                            // the last wrong moment
    double air = 0;                                             // in the riding pose with no horse under them
    int let_go = 0;
};
inline Seen play(const Story& s, const Line& l) {
    using namespace coop::mounts;
    const auto at = [&](double t, double late, bool last_late) {
        Word w = s.start;
        for (size_t i = 0; i < s.then.size(); ++i) {
            if (s.then[i].first + late + (last_late && i + 1 == s.then.size() ? l.lost : 0) <= t) w = s.then[i].second;
        }
        return w;
    };
    enum class P { On, Off, Gone, Dead };
    std::vector<std::pair<double, P>> packets;
    Word before = s.start;
    for (const auto& [t, w] : s.then) {
        if (w.ridden != before.ridden) packets.push_back({t + l.packet, w.ridden ? P::On : P::Off});
        if (w.horse == Horse::None && before.horse == Horse::Out) packets.push_back({t + l.packet, P::Gone});
        if (w.horse == Horse::Dead && before.horse != Horse::Dead) packets.push_back({t + l.packet, P::Dead});
        before = w;
    }
    Follower f;
    OnNothing n;
    Seen seen;
    bool shown = s.old_out, dead = false, waits = s.old_ridden, sits = false, held = false, pose = s.old_ridden, asleep = false;
    double ready = l.files, awake = -1;
    float reach = -1;
    size_t next = 0;
    while (next < packets.size() && packets[next].first < 0) ++next;  // (lost in our load)
    for (double t = 0; t < l.end; t += l.dt) {
        for (; next < packets.size() && packets[next].first <= t; ++next) {
            switch (packets[next].second) {
                case P::On: waits = pose = true; break;
                case P::Off: waits = sits = pose = false; break;
                case P::Gone: shown = false; break;
                case P::Dead: dead = true; break;
            }
        }
        const double m = l.metres(t), far2 = reach < 0 ? (asleep ? 210.4 * 210.4 : 220.4 * 220.4) : reach;
        if (asleep != (m * m >= far2)) {
            asleep = !asleep;
            awake = t + 0.1;
            if (asleep) sits = false;  // (474430)
        }
        const bool there = shown && !dead && t >= ready && !asleep && t >= awake && t >= l.rider;
        if (waits && dead) waits = held = false;
        if (waits && there) {
            waits = held = false;
            sits = pose = true;
        }
        if (waits) held = true;
        if (!shown || dead) sits = false;
        // our frame
        const Word said = at(t, l.word, true);
        const Copy c{true, shown, dead, waits || sits, waits, there};
        reach = reach2(said, c);
        if (!waits) held = false;
        if (n.next((!said.ridden || f.let_go()) && !c.ridden, pose && !sits, t)) pose = false;
        const Step step = f.next(said, c, t);
        n.after(step, t);
        if (step == Step::Show || step == Step::Seat) {
            if (!shown || dead) ready = t + l.files;
            shown = true;
            dead = false;
            if (step == Step::Seat) (there ? sits : waits) = pose = true;
        }
        if (step == Step::Unseat || step == Step::LetGo) {
            waits = sits = false;
            seen.let_go += step == Step::LetGo ? 1 : 0;
        }
        if (step == Step::Hide) shown = false;
        if (pose && !sits && t >= l.rider) seen.air += l.dt;
        const Word truth = at(t, 0, false);
        double* const wrong = held                  ? &seen.unseen
                              : truth.ridden && !sits ? &seen.on_foot
                              : !truth.ridden && sits ? &seen.saddle
                              : !truth.ridden && pose ? &seen.on_nothing
                                                      : nullptr;
        if (!wrong) continue;
        *wrong += l.dt;
        seen.last = t;
    }
    return seen;
}

inline int run_orders() {
    using namespace coop::mounts;
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++failed;
            std::printf("  FAIL (orders of arrival): %s\n", what);
        }
    };
    const Word none{Horse::None, false}, out{Horse::Out, false}, rides{Horse::Out, true}, gone{Horse::Dead, false};
    {   // a real rider is not taken out of the saddle because our word is late (review 8, 2)
        for (const double late : {0.4, 0.6, 1.0, 1.5, 1.9}) {
            Line l;
            l.word = late;
            const Seen s = play({none, {{5, rides}}}, l);
            check(s.unseen < 0.4 && s.last < 5 + late + 0.1, "whistles and mounts, the word late: seen meanwhile, and in the saddle with it");
        }
        for (const double late : {0.6, 1.0, 2.5, 3.5}) {
            for (const double when : {0.2, 5.0}) {
                Line l;
                l.word = late;
                const Seen s = play({none, {{when, rides}}}, l);
                check(s.last < when + late + 0.1, "taken off after all: back in the saddle with the word");
            }
        }
    }
    {   // who got off while we loaded is seen, stands, and stands at once (review 8, 3)
        for (const double files : {0.0, 0.1, 1.0, 5.0}) {
            Line l;
            l.files = files;
            const Seen s = play({none, {}, true, true}, l);
            check(s.last < 0.2, "old data of a rider: right in the first frames, the horse's files read or not");
            for (const double late : {0.15, 0.6, 0.95}) {
                l.word = late;
                for (const Word& now : {out, none, gone}) {
                    check(play({rides, {{-0.05, now}}, true, true}, l).last < late + 0.7, "got off in our load's last moment, the packet lost");
                }
            }
        }
    }
    {   // what a horse wears: two bits of the packet
        uint8_t clothes[0xC0] = {};
        for (int look = 0; look < 4; ++look) {
            const uint16_t word = static_cast<uint16_t>(look << 14 | 0x2ABD);  // (as 25F810 puts it in)
            std::memcpy(clothes + 0xB4, &word, 2);
            check(look_in(clothes) == look, "a horse's look out of its player's clothes");
        }
    }
    {   // the last net
        Line l;
        l.end = 40;
        l.files = 1e9;
        Seen s = play({none, {{5, rides}}}, l);
        check(s.let_go == 1 && s.unseen < 0.4 && s.air < 0.4, "a horse that never comes: they stand on foot, seen, at once and for good");
        for (const double files : {9.0, 12.0, 20.0}) {
            l.files = files;
            s = play({none, {{5, rides}}}, l);
            check(s.let_go == 1 && s.unseen < 0.4 && s.last < 5 + files + 0.2, "it comes after all: they sit down with it");
            s = play({none, {{5, rides}, {15, none}}}, l);
            check(s.unseen < 0.4 && s.last < 15.3, "got off meanwhile: nobody is put into a saddle");
        }
        l.files = 0.1;
        s = play({none, {{5, rides}}}, l);
        check(s.let_go == 0 && s.unseen < 0.25, "a horse that is there in a few frames: straight into the saddle");
    }
    {   // they whistle while we load (round 8a: 2.51 s in the air, 7.75 s unseen)
        for (const bool old : {false, true}) {
            for (const double files : {0.0, 0.05, 1.87, 2.51, 7.75}) {
                for (const double rider : {0.0, 1.95}) {
                    Line l;
                    l.files = files;
                    l.rider = rider;
                    const Seen s = play({none, {{-2, rides}}, old, old}, l);
                    check(s.air < 0.45 && s.unseen < 0.45, "neither in the air nor unseen for longer than a moment");
                    check(s.last < std::max(files, rider) + 0.2, "in the saddle as soon as both are there");
                    if (files < 0.1 && rider == 0) check(s.unseen + s.on_foot + s.air < 0.25 && s.let_go == 0, "the horse there at once: in the saddle at once");
                }
            }
        }
        Curtain c;
        check(c.open(false, false) && !c.open(true, false) && !c.open(true, true), "nothing is looked at from the load's beginning on");
        check(c.open(true, false), "the screen has opened: the first look, though the load goes on");
        check(c.open(false, false) && !c.open(true, false), "the next load begins anew");
    }
    {   // got off while we loaded, whistles again and gets off within 4 s: not back into the saddle (review 10, 4)
        for (const double off : {2.0, 3.0, 3.8}) {
            for (const double word : {0.05, 0.1, 0.3}) {
                Line l;
                l.word = word;
                l.packet = 0.03;
                l.files = 0.1;
                const Seen s = play({out, {{1, rides}, {off, out}}, true, true}, l);
                check(s.saddle < 0.2 && s.last < off + word + 0.2, "a word a few frames behind the packet puts nobody back into the saddle");
            }
        }
    }
    {   // a slow game: the horse's frames, not only seconds
        for (const double fps : {11.0, 16.0, 30.0, 60.0}) {
            for (const int frames : {3, 7}) {
                Line l;
                l.dt = 1 / fps;
                l.files = (frames - 0.5) / fps;
                const Seen s = play({none, {{5, rides}}}, l);
                check(s.let_go == 0 && s.on_foot < 0.3, "a horse that is there in 3 to 7 frames: nobody is let go");
            }
        }
    }
    {   // far away: a horse sleeps beyond 220 m
        Line l;
        l.end = 60;
        const auto trip = [](double t) { return t < 25 ? 10 + 15 * t : std::max(10.0, 385 - 15 * (t - 25)); };
        l.metres = trip;
        Seen s = play({rides, {}, true, true}, l);
        check(s.unseen + s.on_foot < 0.2, "rides 385 m away and back, in the saddle all the way");
        l.metres = [](double t) { return std::max(5.0, 300 - 12 * std::max(0.0, t - 5)); };
        s = play({none, {{4, rides}}}, l);
        check(s.unseen + s.on_foot < 0.4, "whistles 300 m away and rides up");
        s = play({none, {{1, out}, {4, rides}, {8, out}, {12, rides}}}, l);
        check(s.unseen + s.on_foot < 0.6 && s.saddle + s.on_nothing < 0.2, "gets off and on there");
    }
    // every order, moment, delay, loss and frame rate: nobody is unseen for longer than the files and our patience, and it ends
    const auto stories = [&](double e) {
        return std::vector<Story>{{none, {}, true, true},
                                  {none, {{e, rides}}},
                                  {none, {{e, rides}}, true, true},
                                  {none, {{e, out}, {e + 1, rides}}},
                                  {rides, {{e, out}}, true, true},
                                  {rides, {{e, out}}},
                                  {rides, {{e, out}, {e + 1, none}}, true, true},
                                  {rides, {{e, gone}}, true, true}};
    };
    int runs = 0, unseen = 0, end = 0;
    for (const double e : {-1.0, -0.4, -0.2, -0.05, 0.0, 0.05, 0.2, 0.4, 0.6, 1.0, 3.0, 4.0}) {
        for (const Story& s : stories(e)) {
            for (const double word : {0.03, 0.15, 0.3, 0.6}) {
                for (const double packet : {0.03, 0.15, 0.3, 0.6}) {
                    for (const double files : {0.0, 0.1, 3.0, 1e9}) {
                        for (const double lost : {0.0, 0.8}) {
                            Line l{word, packet, lost, files, (runs & 1) ? 1.0 / 11 : 1.0 / 60, 24};
                            const Seen r = play(s, l);
                            ++runs;
                            unseen += r.unseen > std::min(files, std::max(kHeldMost, kHeldFrames * l.dt)) + word + lost + kPatienceFresh + 0.6;
                            // (who rides without a horse that ever comes stays on foot, seen)
                            end += r.last > 14 && files < 1e8;
                        }
                    }
                }
            }
        }
    }
    check(runs > 10000 && unseen == 0, "no order keeps anybody unseen for longer than the horse's files");
    check(end == 0, "every order ends right");
    return failed;
}

// ---------------------------------------------------------------- who runs a horse
// Three games: 0 hosts, 1 has the horse, 2 watches and stands nearest. The sharing-out as it was read (4E3120, 4E1BA0, 4DADA0):
// each game bids every 5 s for what it wants in the world, the host gives each to the highest bid every 3 s; a game hears about
// its own bids only and forgets the rest. At 20 s the rider leaves; at 25 s somebody else has the slot, and calls at 30 s.
struct Shared {
    double wait = 0, wait_next = 0;  // the longest of the two others, from the whistle until the horse is in their world
    int two = 0, none = 0;           // frames in which two games ran it, or nobody did, while its rider was there
    int stands = 0;                  // frames in which it was still said to be run after its rider had gone
};
inline Shared share(double phase, bool rule) {
    using namespace coop::mounts;
    constexpr double dt = 1.0 / 60, late = 0.05;
    constexpr int kSlot = 1, kNear[3] = {100, 50, 200};
    Shared r;
    bool bid[3] = {}, some[3] = {}, ours[3] = {}, in[3] = {};
    double next_bid[3] = {phase, phase * 0.3, phase * 0.6}, next_result = phase * 0.55;
    const auto out = [](double at) { return (at >= 5 && at < 20) || at >= 30; };
    const auto here = [](double at) { return at < 20 || at >= 25; };
    for (int f = 0; f < 45 * 60; ++f) {
        const double t = f * dt;
        const bool wants[3] = {out(t - late), out(t), out(t - late)};
        for (int g = 0; g < 3; ++g) {
            if (t >= next_bid[g]) bid[g] = wants[g], next_bid[g] += 5;
        }
        if (t >= next_result) {
            int best = -1;
            for (int g = 0; g < 3; ++g) best = bid[g] && (best < 0 || kNear[g] > kNear[best]) ? g : best;
            for (int g = 0; g < 3; ++g) some[g] = bid[g], ours[g] = best == g;
            next_result += 3;
        }
        int runs = 0;
        for (int g = 0; g < 3; ++g) {
            // what this game has heard of the rider; nothing of one who has left
            const uint64_t slots = here(t - late) ? with_rider(0, kSlot, {out(t - late) ? Horse::Out : Horse::None, false}) : 0;
            const bool own = g == kSlot && here(t);
            const int own_slot = g != kSlot ? g : own ? kSlot : -1;
            const bool we = rule ? horse_is_ours(kSlot, own_slot) : own || ours[g];
            const bool anybody = rule ? has_runner(slots, kSlot, own_slot) : own || some[g];
            if (!wants[g]) in[g] = false;
            if (wants[g] && !in[g]) {  // (one that never comes waits on)
                in[g] = we || anybody;
                double& wait = t < 25 ? r.wait : r.wait_next;
                wait = std::max(wait, t - (t < 25 ? 5 : 30));
            }
            runs += we && in[g] ? 1 : 0;
            r.stands += t > 20 + 2 * late && t < 30 && anybody && !(own && t >= 25) ? 1 : 0;
        }
        if (out(t)) r.two += runs > 1 ? 1 : 0, r.none += runs < 1 ? 1 : 0;
    }
    return r;
}
inline int run_sharing() {
    using namespace coop::mounts;
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++failed;
            std::printf("  FAIL (who runs a horse): %s\n", what);
        }
    };
    double longest = 0;
    int two = 0, wrong = 0, stands = 0, slow = 0;
    for (int i = 0; i < 50; ++i) {
        const Shared game = share(i * 0.1, false), rule = share(i * 0.1, true);
        longest = std::max(longest, game.wait);
        two += game.two;
        slow += rule.wait > 0.1 || rule.wait_next > 0.1 ? 1 : 0;
        wrong += rule.none + rule.two;
        stands += rule.stands;
    }
    check(longest > 6 && longest < 8.2, "the game's way takes up to 8 s, as measured");
    check(two > 0, "the game's way lets somebody nearer run it as well");
    check(slow == 0, "by the rule it is there at once, for the next one in the slot too");
    check(wrong == 0, "one game runs it, always");
    check(stands == 0, "none does when its rider has gone");
    check(!has_runner(with_rider(0, 2, {Horse::None, false}), 2, 0) && !has_runner(with_rider(0, 2, {Horse::Dead, false}), 2, 0), "one that is not out has nobody");
    check(has_runner(0, 3, 3) && !has_runner(0, 3, -1), "our own is ours without a word");
    check(with_rider(1, -1, {Horse::Out, true}) == 1 && with_rider(1, kHorseSlots, {Horse::Out, true}) == 1, "no horse, no bit");
    check(has_runner(with_rider(0, 63, {Horse::Out, true}), 63, 0) && !has_runner(with_rider(0, 63, {Horse::Out, true}), 31, 0), "the last of 64 has a bit of its own");
    check(has_runner(with_rider(with_rider(0, 0, {Horse::Out, true}), 5, {Horse::Out, false}), 0, 3), "each keeps its own");
    return failed;
}

// ---------------------------------------------------------------- the queue into the world
// As the game's 3E8870 and 3F8030 do it, over 160 enemies, a friend and their horse, in the order of their sets.
inline int run_queue() {
    using namespace coop::mounts;
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++failed;
            std::printf("  FAIL (the queue): %s\n", what);
        }
    };
    constexpr int kPlayers = 111;
    const auto goes_in = [](Limit& l) {
        if (l.left >= 1 || (l.most >= 0 && l.count >= l.most)) return false;
        if (l.most <= ++l.count && l.rest > 0) l.left = l.rest;
        return true;
    };
    const auto frames = [&](bool past, int rest) {
        std::vector<uint32_t> chrs;
        for (uint32_t i = 0; i < 160; ++i) chrs.push_back((i / 20) << 11 | i % 20);
        chrs.push_back(kPlayers << 11 | 1);
        chrs.push_back((kPlayers + 2) << 11 | 1);
        std::vector<bool> in(chrs.size());
        Limit game{1, 0, rest, 0};
        for (int f = 1; f < 2000; ++f) {
            game.count = 0;
            if (game.left > 0) --game.left;
            for (size_t i = 0; i < chrs.size(); ++i) {
                Limit none;
                if (!in[i]) in[i] = goes_in(past && no_queue(chrs[i], kPlayers) ? none : game);
            }
            if (in[160] && in[161]) return f;
        }
        return -1;
    };
    check(frames(false, 0) == 162, "the game's way: behind every enemy, 1.9 s at 85 frames a second");
    check(frames(true, 0) == 1 && frames(true, 3) == 1, "past them: in the first frame");
    int n = 0;
    for (uint32_t set = 0; set < 256; ++set) {
        for (uint32_t slot = 0; slot < 0x7FF; ++slot) n += no_queue(set << 11 | slot, kPlayers) && set != kPlayers ? 1 : 0;
    }
    check(n == 64 && no_queue(kPlayers << 11 | 5, kPlayers) && !no_queue((kPlayers + 2) << 11 | 6, kPlayers), "the players, their horses, and nobody else");
    check(no_queue((kPlayers + 2) << 11 | static_cast<uint32_t>(coop::players::horse_place(63)), kPlayers), "the horse of the last of 64");
    check(!no_queue(0xFFFFFFFF, kPlayers) && !no_queue(0, -1) && !no_queue(1u << 11, -1), "no character, no session: nobody");
    return failed;
}

// ---------------------------------------------------------------- who is drawn
// The game: a guest's character is made with its drawing off. `load_end` switches on whoever is here then, and `event` (once,
// when they arrive) whoever is here then. The rule runs each frame once our load is over.
struct Showing {
    double made = 0, event = -1;  // seconds from our load's end; -1 no event reaches us
    bool came = false;            // we have seen them arrive
    double stands = 0, look = 0;  // their word, their parts (seconds after they were made)
};
struct Shown {
    double at = -1;  // drawn from here on
    int by_us = 0;
};
inline Shown play(const Showing& s) {
    Drawn d;
    Shown r;
    bool drawn = s.made <= 0;  // (502A10)
    for (double t = 0; t < 20; t += 1.0 / 60) {
        const bool here = t >= s.made;
        if (here && s.event >= 0 && t >= s.event && t < s.event + 0.02) drawn = true;  // (59D2C0; before it was made it is lost)
        if (d.next({here ? 7u : 0u, here && t >= s.made + 0.1, drawn, t >= s.stands, s.came, t >= s.made + s.look}, t)) {
            drawn = true;
            ++r.by_us;
        }
        if (here && drawn && r.at < 0) r.at = t;
    }
    return r;
}
inline int run_drawn() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++failed;
            std::printf("  FAIL (who is drawn): %s\n", what);
        }
    };
    Shown r = play({-0.2});
    check(r.at == 0 && !r.by_us, "made before our load's end: the game's own work");
    r = play({1.0});
    check(r.by_us == 1 && r.at < 1.15, "made one second after it, and here before us: at once (the report of 12-31)");
    r = play({1.0, 0.5});
    check(r.by_us == 1 && r.at < 1.15, "their event came before their character: it is lost");
    r = play({5.0, 5.4, true, 5.1});
    check(!r.by_us && r.at > 5.39 && r.at < 5.45, "somebody new: their own event, not we");
    r = play({5.0, -1, true, 5.1});
    check(r.by_us == 1 && r.at > 7.0 && r.at < 7.3, "somebody new whose event is lost: after the patience");
    r = play({1.0, -1, false, 0, 0.6});
    check(r.by_us == 1 && r.at > 1.59 && r.at < 1.75, "not before their look is read");
    r = play({1.0, -1, false, 0, 90});
    check(r.by_us == 1 && r.at < 3.3, "a look that is never read keeps nobody unseen");
    r = play({1.0, -1, false, 4});
    check(r.by_us == 1 && r.at > 3.99 && r.at < 4.1, "not while they are still loading");
    r = play({1.0, -1, false, 90});
    check(!r.by_us && r.at < 0, "somebody who never stands is left alone");
    {   // what the game hides later stays hidden, and another character begins anew
        Drawn d;
        check(!d.next({7, true, true, true, false, true}, 1) && d.done(), "drawn");
        for (double t = 1; t < 9; t += 0.1) check(!d.next({7, true, false, true, false, true}, t), "hidden by the game: not ours");
        check(!d.next({}, 9) && !d.done(), "gone");
        check(d.next({7, true, false, true, false, true}, 9.1), "the same place in memory, another character");
        check(!d.next({7, true, false, true, false, true}, 9.2), "once");
        check(d.next({8, true, false, true, false, true}, 9.3), "at once another one");
        check(!d.next({8, false, false, true, false, true}, 9.4) && !d.done(), "made anew without a frame between");
        check(d.next({8, true, false, true, false, true}, 9.5), "... and seen again");
    }
    return failed;
}

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++failed;
            std::printf("  FAIL (on the way): %s\n", what);
        }
    };
    constexpr double dt = 1.0 / 60;
    {   // the words of one way, each once
        Way w;
        check(w.next({0, true, 0, 4}, 1) == News::None && !w.hurry(1), "nobody there");
        check(w.next({7, false, 0, 0}, 1) == News::None && !w.hurry(1), "a horse that is sent away is not on the way");
        check(w.next({7, true, 0, 0}, 2) == News::Step && !w.hurry(2), "called; the game does not want it yet");
        check(w.next({7, true, 3, 4}, 2.1) == News::Step && w.hurry(2.1), "it is read");
        check(w.next({7, true, 3, 4}, 3) == News::None && w.hurry(3), "nothing new");
        check(w.next({7, true, 4, 4}, 4.5) == News::There && !w.hurry(4.5) && w.took(4.5) == 2.5, "it is there");
        check(w.next({7, true, 4, 4}, 5) == News::None, "that is said once");
        check(w.next({7, true, 2, 2}, 6) == News::None && !w.hurry(6), "too far away is not on the way");
        check(w.next({7, true, 2, 4}, 9) == News::Step && w.hurry(9), "it comes back");
        check(w.next({7, true, 4, 4}, 9.5) == News::There && w.took(9.5) == 0.5, "counted from then");
        check(w.next({8, true, 1, 4}, 10) == News::Step && w.took(10) == 0, "another character is another way");
        w.next({8, false, 1, 0}, 11);
        check(!w.hurry(11), "sent away before it came");
    }
    {   // the threads do not stay up for one that never comes, nor for one that is only held loaded
        Way w;
        double up = 0;
        for (double t = 0; t < 60; t += dt) {
            w.next({7, true, 3, 4}, t);
            if (w.hurry(t)) up += dt;
        }
        check(up > Way::kHurry - 0.1 && up < Way::kHurry + 0.1, "ten seconds at most");
        w = {};
        for (double t = 0; t < 5; t += dt) {
            w.next({7, true, 1, 2}, t);
            check(!w.hurry(t), "who is only held loaded hurries nobody");
        }
    }
    return failed + run_orders() + run_sharing() + run_queue() + run_drawn();
}

}  // namespace late_test
