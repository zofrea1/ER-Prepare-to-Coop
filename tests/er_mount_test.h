// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: Torrent as a teammate's game sees it (src/er/coop/mountlogic.h). A rider calls it, mounts, gets off,
// sends it away, loses it and calls it back with a flask, and loads; the other game gets the game's own packets late, or not
// at all while it loads, and our word later or earlier than they are.
#include "../src/er/coop/mountlogic.h"

#include <utility>
#include <algorithm>
#include <cstdio>
#include <deque>
#include <random>

namespace mount_test {

using namespace coop::mounts;

struct Other {  // the game that looks on
    enum Packet { Mounts, Off, Away, Health0 };
    struct Late {
        double at;
        bool word;
        Packet packet;
        Word said;
    };
    std::deque<Late> game, ours;  // each channel keeps its order
    Copy copy;
    Word said;
    bool told = false;
    Follower follower;
    int shows = 0, wakes = 0, seats = 0, unseats = 0, hides = 0, wrong_wakes = 0;

    void packet(Packet p) {
        if (!copy.here) return;  // (a load: lost)
        if (p == Mounts) copy.ridden = true;
        if (p == Off) copy.ridden = false;
        if (p == Away) copy.shown = false;
        if (p == Health0) copy.dead = true;
    }
    void tick(double now, const Word& truth) {
        while (!game.empty() && game.front().at <= now) {
            packet(game.front().packet);
            game.pop_front();
        }
        while (!ours.empty() && ours.front().at <= now) {
            said = ours.front().said;
            told = true;
            ours.pop_front();
        }
        if (!told) return;
        const bool was_dead = copy.dead;
        const Step step = follower.next(said, copy, now);
        switch (step) {
            case Step::Show:
            case Step::Seat:
                ++shows;
                if (was_dead) ++wakes;
                if (was_dead && truth.horse == Horse::Dead) ++wrong_wakes;
                if (step == Step::Seat) ++seats;
                copy.shown = true;
                copy.dead = false;
                copy.ridden = copy.ridden || step == Step::Seat;
                break;
            case Step::Unseat: ++unseats; copy.ridden = false; break;
            case Step::Hide: ++hides; copy.shown = false; break;
            default: break;
        }
    }
};

struct World {
    double now = 0, tell_at = 0, stable = 0;
    double game_delay = 0.1, our_delay = 0.1;
    Word truth, sent;
    Other other;
    std::mt19937 rng{1};

    void send(Other::Packet p) { other.game.push_back({now + game_delay, false, p, {}}); }
    void call(bool saddle) {
        truth = {Horse::Out, false};
        if (saddle) mount();
    }
    void mount() { truth.ridden = true; send(Other::Mounts); }
    void off() { truth.ridden = false; send(Other::Off); }
    void away() {
        if (truth.ridden) send(Other::Off);  // (one gets off first)
        truth = {};
        send(Other::Away);
    }
    void dies() {
        if (truth.ridden) send(Other::Off);
        truth = {Horse::Dead, false};
        send(Other::Health0);
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) {
            now += 1.0 / 60;
            if (!(truth == sent) || now >= tell_at) {
                other.ours.push_back({now + our_delay, true, {}, truth});
                sent = truth;
                tell_at = now + 2.0;
            }
            other.tick(now, truth);
        }
    }
    bool same() const {
        const Copy& c = other.copy;
        if (!c.here) return true;
        if (truth.horse == Horse::Out) return c.shown && !c.dead && c.ridden == truth.ridden;
        return !c.ridden && (truth.horse == Horse::Dead || !c.shown);
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok && ++failed <= 20) std::printf("  Torrent: %s\n", what);
    };
    {   // everything arrives: only the horse's coming is ours, and it comes with our word
        World w;
        w.other.copy.here = true;
        w.run(3);
        w.call(false);
        w.run(0.15);
        check(w.other.copy.shown && w.other.shows == 1, "a horse that is called is seen at once");
        w.run(1);
        w.mount();
        w.run(5);
        check(w.same() && w.other.copy.ridden, "the rider is in the saddle");
        w.off();
        w.run(5);
        w.away();
        w.run(5);
        check(w.same(), "it is away");
        w.call(true);
        w.run(5);
        w.dies();
        w.run(8);
        check(w.other.copy.dead && w.other.wakes == 0, "a horse that has died stays dead");
        w.call(true);  // with a flask
        w.run(0.15);
        check(w.other.copy.shown && !w.other.copy.dead && w.other.wakes == 1, "a flask wakes it here too, at once");
        w.run(5);
        check(w.same(), "and it is ridden");
        check(w.other.seats + w.other.unseats + w.other.hides == 0, "getting on and off, and its leaving, are the game's own");
        w.truth = {};  // the rider loads: no packet tells that
        w.run(6);
        check(w.same() && w.other.unseats == 1 && w.other.hides == 1, "a rider who loads is off, and the horse leaves");
    }
    {   // the packets are quicker or slower than our word
        for (const double late : {0.0, 0.4, 1.2}) {
            for (const double word : {0.0, 0.4, 1.2}) {
                World w;
                w.game_delay = late;
                w.our_delay = word;
                w.other.copy.here = true;
                w.run(3);
                for (int i = 0; i < 6; ++i) {
                    w.call(i % 2 == 0);
                    w.run(4);
                    check(w.same(), "called");
                    if (i % 3 == 2) w.dies(); else w.away();
                    w.run(4);
                    check(w.same() && (i % 3 != 2 || w.other.copy.dead), "gone");
                }
                check(w.other.seats + w.other.unseats + w.other.hides + w.other.wrong_wakes == 0, "no packet that is only late is made up for");
            }
        }
    }
    {   // we come while they ride; and the game's own data of our arrival is old
        for (int old = 0; old < 4; ++old) {
            World w;
            w.call(true);
            w.run(5);
            w.other.copy = {true, (old & 1) != 0, false, old == 3};
            w.run(0.1);
            check(w.same(), "who comes sees a rider in the saddle at once");
            w.other.copy = {};
            w.run(1);
            w.off();
            w.run(1);
            w.other.copy = {true, true, false, true};
            w.run(0.1);
            check(w.same(), "who comes sees a rider who has got off on foot at once");
            w.run(5);
            check(w.same(), "old data of an arrival does not stay");
        }
    }
    {   // one packet is lost, and while we wait for it the horse dies: that is waited for anew
        World w;
        w.game_delay = 0;
        w.our_delay = 1.2;
        w.other.copy.here = true;
        w.run(3);
        w.call(false);
        w.run(3);
        w.truth.ridden = true;
        w.run(2.7);
        w.dies();
        w.run(6);
        check(w.same() && w.other.copy.dead && w.other.wakes == 0, "the wait for one thing is no wait for another");
    }
    {   // how long a rider stays in the saddle when their word says otherwise, and how long one is held back for a horse
        const auto until = [](Word said, bool waits, double from) {
            Follower f;
            const Word rides{Horse::Out, true};
            const Copy with{true, true, false, true, waits};
            for (double t = 0; t < from; t += 0.01) f.next(rides, {true, true, false, true, false}, t);
            for (double t = from; t < from + 7; t += 0.01) {
                const Step s = f.next(said, with, t);
                if (s != Step::None) return s == (waits ? Step::LetGo : Step::Unseat) ? t - from : -2.0;
            }
            return -1.0;
        };
        const auto about = [](double a, double b) { return a > b - 0.03 && a < b + 0.03; };
        for (const Horse h : {Horse::None, Horse::Out, Horse::Dead}) {
            check(about(until({h, false}, false, 1), 0.5), "just after our load what the game knows is old: half a second");
            check(about(until({h, false}, false, 5), 2.0), "later the word may only be late: the whole patience");
            check(about(until({h, false}, true, 1), 0.3) && about(until({h, false}, true, 5), 0.3), "held back for a horse: a moment, whatever the word says");
        }
        check(about(until({Horse::Out, true}, true, 5), 0.3), "who rides too: seen on foot until the horse is there");
        check(until({Horse::Out, true}, false, 5) < 0, "who sits, sits");
        // our own load is over: what the game made of them is old, and the follower of before is gone (mounts.cpp)
        Follower f;
        check(f.next({Horse::Out, false}, {true, true, false, true, true}, 50) == Step::Unseat, "after our load at once");
        OnNothing o;
        o.after(Step::Unseat, 10);
        check(o.next(true, true, 10.01) && !o.next(true, true, 10.1) && !o.next(true, true, 10.2), "and they stand up at once");
        check(o.next(true, true, 10.3) && !o.next(true, false, 10.4), "told again while they do not");
        OnNothing late;
        late.after(Step::Unseat, 10);
        check(!late.next(true, true, 11.1) && !late.next(true, true, 13.0) && late.next(true, true, 13.2), "a later pose is the game's own");
    }
    {   // a rider who is drawn on foot: on the ground, not at the height of the saddle
        check(on_floor(101.4f, 100.0f) == 100.0f, "from the saddle to the ground");
        check(on_floor(100.0f, 100.0f) == 100.0f && on_floor(100.1f, 100.0f) == 100.1f && on_floor(99.0f, 100.0f) == 99.0f,
              "who stands there already is left alone");
        check(on_floor(106.0f, 100.0f) == 106.0f, "a horse that leaps takes them along");
        check(on_floor(1.4f, kNoFloor) == 1.4f && on_floor(-80.0f, kNoFloor) == -80.0f, "no ground known");
    }
    {   // a rider in the saddle's pose with nothing under them
        OnNothing o;
        const auto runs = [&](double from, double to, bool on_foot, bool sits) {
            int ups = 0;
            for (double t = from; t < to; t += 0.03) ups += o.next(on_foot, sits, t) ? 1 : 0;
            return ups;
        };
        check(runs(0, 10, false, true) == 0, "who rides, or is about to, keeps the pose");
        check(runs(10, 20, true, false) == 0, "who is on foot and in no such pose is left alone");
        check(runs(20, 21.9, true, true) == 0 && runs(21.9, 22, true, false) == 0 && runs(22, 23.9, true, true) == 0,
              "the pose for a moment, as they get off, is the game's own");
        check(runs(23.9, 24, true, false) == 0 && runs(24, 26.2, true, true) == 1, "who sits there on nothing stands up");
        check(runs(26.2, 28.2, true, true) == 1, "and is told again when that did nothing");
    }
    long steps = 0;
    for (unsigned seed = 1; seed <= 400; ++seed) {
        World w;
        w.rng.seed(seed);
        const auto roll = [&](int n) { return static_cast<int>(w.rng() % static_cast<unsigned>(n)); };
        w.other.copy.here = true;
        double back_at = 0;
        for (int i = 0; i < 120; ++i) {
            w.game_delay = roll(15) / 10.0;
            w.our_delay = roll(15) / 10.0;
            // (a channel keeps its order)
            if (!w.other.game.empty()) w.game_delay = std::max(w.game_delay, w.other.game.back().at - w.now);
            if (!w.other.ours.empty()) w.our_delay = std::max(w.our_delay, w.other.ours.back().at - w.now);
            switch (roll(9)) {
                case 0:
                case 1: if (w.truth.horse != Horse::Out) w.call(roll(2) == 0); break;
                case 2: if (w.truth.horse == Horse::Out && !w.truth.ridden) w.mount(); break;
                case 3: if (w.truth.ridden) w.off(); break;
                case 4: if (w.truth.horse == Horse::Out) w.away(); break;
                case 5: if (w.truth.horse == Horse::Out) w.dies(); break;
                case 6: w.truth = {}; break;  // its rider loads
                case 7:  // we load
                    w.other.copy = {};
                    back_at = w.now + 3 + roll(10);
                    break;
                default: break;
            }
            w.run(roll(4) == 0 ? 0.1 : roll(30) / 10.0);
            if (!w.other.copy.here && w.now >= back_at) w.other.copy = {true, roll(2) == 0, roll(4) == 0, roll(3) == 0};
        }
        if (!w.other.copy.here) w.other.copy.here = true;
        w.run(10);
        check(w.same(), "after ten quiet seconds both games show the same");
        const int before = w.other.shows + w.other.unseats + w.other.hides;
        w.run(20);
        check(w.same() && w.other.shows + w.other.unseats + w.other.hides == before, "and it stays so without another step");
        steps += before;
    }
    check(steps > 4000, "the random runs do something");
    {
        using D = Astray::Does;
        Astray a;
        const auto seconds = [&a](const Astray::Look& l, double from, double to) {
            D last = D::Nothing;
            int times = 0;
            for (double t = from; t < to; t += 1.0 / 60) {
                const D d = a.next(l, t);
                if (d != D::Nothing) last = d, ++times;
            }
            return std::pair<D, int>{last, times};
        };
        check(seconds({true, 1.5f, false, false, false}, 0, 9).second == 0, "a figure that is where it should be: nothing");
        check(seconds({true, 40, false, true, true}, 10, 11.9).second == 0, "far away for less than two seconds: nothing");
        check(seconds({true, 1, false, false, false}, 11.9, 12).second == 0 && seconds({true, 40, false, true, true}, 12, 13.9).second == 0,
              "and it counts from the start again");
        a = {};
        check(seconds({true, 40, false, true, true}, 20, 22.5) == std::pair<D, int>{D::TakeOff, 1}, "on foot by their word, bound to their horse: taken off");
        a = {};
        check(seconds({true, 40, true, true, false}, 30, 32.5) == std::pair<D, int>{D::TakeOff, 1}, "they ride, and it is on another horse: taken off");
        a = {};
        check(seconds({true, 40, true, true, true}, 40, 46.5) == std::pair<D, int>{D::Tell, 3}, "they ride their horse, and it is elsewhere: only told");
        a = {};
        check(seconds({true, 40, false, false, false}, 50, 52.5) == std::pair<D, int>{D::Tell, 1}, "bound to nothing: only told");
        a = {};
        check(seconds({true, 6, true, true, true}, 60, 69).second == 0, "a gallop with a slow line is not far");
        check(seconds({false, 500, false, true, true}, 70, 99).second == 0, "who is not moved here, or not told, is not judged");
    }
    check(horse_is_ours(0, 0) && horse_is_ours(3, 3) && !horse_is_ours(0, 3) && !horse_is_ours(0, -1), "whose horse it is");
    return failed;
}

}  // namespace mount_test
