// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of what the game counts in frames (src/er/framebeat.h): the same per second at every rate above and below 60,
// and nothing at all is changed from 55 to 65.

#include "../src/er/framebeat.h"

#include <cstdio>
#include <random>

namespace er_frames_test {

using namespace framefix;

// The game's clock (E85F20): the step it takes for a frame is the mean of its last 16, and 1/20 s at most.
struct Game {
    Pace pace;
    double held[16];
    int count = 0;
    explicit Game(double first) { std::fill(held, held + 16, first); }
    float frame(double seconds, double cap) {
        held[count++ % 16] = seconds;
        double sum = 0;
        for (const double h : held) sum += h;
        return pace.tick(static_cast<float>((std::min)(sum / 16, 0.05)), static_cast<float>(1 / cap));
    }
};

// An enemy's ways as the game keeps them (BE9BD3 to BE9C1E, BEA3E0): the mean of the last ten of a ring of thirty.
struct Ways {
    float places[32][4] = {};  // (two more than the game has, to see that nothing is put there)
    int next = 0, oldest = 0;
    float mean = 0;  // of the first number of each
    void step(float way, int times) {
        const float now[4] = {way, 0, 0, 0};
        if (next == oldest && !times) times = 1;
        put_ways(places, &next, now, times - 1);
        if (times) {
            std::copy(now, now + 4, places[next]);
            next = (next + 1) % 30;
        }
        if ((next - oldest + 30) % 30 > 10) oldest = (next + 20) % 30;
        float sum = 0;
        int n = 0;
        for (int i = oldest; i != next; i = (i + 1) % 30, ++n) sum += places[i][0];
        mean = sum / n;
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what, double rate) {
        if (ok) return;
        ++failed;
        std::printf("FAIL frames at %.0f: %s\n", rate, what);
    };
    // Frames of a rate, `swing` of a frame longer and shorter by turns.
    const auto frame = [](double rate, double swing, int i) { return (1 + (i % 2 ? swing : -swing)) / rate; };

    for (const double rate : {55.0, 57.0, 60.0, 62.0, 65.0}) {
        for (const double swing : {0.0, 0.15, 0.4}) {
            for (const double cap : {rate, 60.0, 120.0, 240.0}) {
                Game game(1 / rate);
                float most = 0;
                for (int i = 0; i < 2000; ++i) most = (std::max)(most, game.frame(frame(rate, swing, i), cap));
                check(most == 0, "nothing is changed from 55 to 65", rate);
            }
        }
    }
    std::mt19937 dice(5);
    const auto roll = [&dice](double from, double to) { return std::uniform_real_distribution<double>(from, to)(dice); };
    {
        // A PC that wavers from 55 to 65, slowly and quickly, each frame a little off besides.
        for (const double seconds : {0.5, 3.0, 20.0}) {
            Game game(1 / 60.0);
            float most = 0;
            for (double t = 0; t < 120;) {
                const double one = roll(0.95, 1.05) / (60 + 5 * std::sin(t * 6.2832 / seconds));
                most = (std::max)(most, game.frame(one, 120));
                t += one;
            }
            check(most == 0, "a PC that wavers from 55 to 65 is left alone", 60);
        }
        // One that wavers round where the change is made does not go to and fro.
        for (const double rate : {54.5, 58.0, 62.0, 65.5}) {
            Game game(1 / 60.0);
            int changes = 0;
            for (int i = 0; i < 20000; ++i) {
                const Pace::Rate was = game.pace.rate();
                game.frame(roll(0.8, 1.2) / rate, 120);
                changes += game.pace.rate() != was;
            }
            check(changes <= 1, "no to and fro", rate);
        }
        // Long frames alone: one, and two that the game's mean holds one behind the other.
        for (const double stall : {0.04, 0.1, 0.3, 5.0}) {
            Game game(1 / 60.0), fast(1 / 120.0);
            float most = 0;
            bool stays = true;
            for (int i = 0; i < 1000; ++i) {
                const bool is_long = i % 200 == 100 || i % 200 == 112;
                most = (std::max)(most, game.frame(is_long ? stall : 1 / 60.0, 120));
                fast.frame(is_long ? stall : 1 / 120.0, 120);
                stays = stays && (i < 50 || fast.pace.rate() == Pace::Rate::Faster);
            }
            check(most == 0, "a long frame alone changes nothing", 60);
            check(stays, "a long frame alone changes nothing", 120);
        }
        Game game(1 / 60.0);  // a cap of 60, and the clock brings a run of short frames: still nothing
        float most = 0;
        for (int i = 0; i < 400; ++i) most = (std::max)(most, game.frame(i % 200 < 100 ? 0.008 : 0.0167, 60));
        check(most == 0, "a cap of 60 takes no frame for a short one", 60);
    }

    // The caps: the rate itself, the game's 60, and one far above what the PC holds.
    const auto counts = [&](double rate, double cap) {
        for (const double swing : {0.0, 0.15}) {
            Game game(1 / 60.0);
            float part = 0;
            for (int i = 0; i < 200; ++i) part = game.frame(frame(rate, swing, i), cap);
            check(part > 0, "the PC's rate is seen", rate);
            check((game.pace.rate() == Pace::Rate::Faster) == (rate > 60), "faster is told from slower", rate);
            // A step of 1/30 a frame, 60 times a second: 2 a second. So an enemy's wait falls, and a body is limp in 0.5 s.
            double fell = 0, took = 0, limp = 0;
            Turns turns;
            int told = 0;
            for (int i = 0; i < static_cast<int>(rate * 4); ++i) {
                part = game.frame(frame(rate, swing, i), cap);
                fell += part / 30.0;
                told += turns.count(1, game.pace.clock());
                took += 1 / rate;
                if (!limp && fell >= 0.999) limp = took;
            }
            check(std::fabs(fell / took - 2) < 0.02, "a step a frame falls by 2 s in a second", rate);
            check(std::fabs(told / took - 60) < 1.5, "60 turns a second", rate);
            check(limp > 0.49 && limp < 0.501 + 1 / rate, "a body goes limp in half a second", rate);
        }
        // An enemy's way turns (by less than makes the game forget the old ones): 1/6 s later none of the old is in it.
        for (int phase = 0; phase < 5; ++phase) {
            Ways ways;
            Turns turns;
            const double t0 = 50 + phase * 0.0031;
            double done = 0;
            const int before = static_cast<int>(rate);
            for (int i = 0; i < before * 2 && !done; ++i) {
                ways.step(i < before ? 0.0f : 1.0f, turns.count(3, t0 + i / rate));
                if (ways.mean > 0.999f) done = (i + 1 - before) / rate;
            }
            check(done > 0.14 && done < 0.168 + 1.5 / rate, "an enemy's way is the mean of the last 1/6 s", rate);
            check(ways.places[30][0] == 0 && ways.places[31][0] == 0, "the ring's thirty places and no more", rate);
        }
    };
    for (const double rate : {30.0, 40.0, 45.0, 50.0}) {
        for (const double cap : {rate, 60.0, 120.0}) counts(rate, cap);
    }
    for (const double rate : {72.0, 90.0, 120.0, 144.0, 165.0, 240.0}) counts(rate, rate);
    for (const double rate : {5.0, 12.0, 20.0}) {  // never more than a game at 20 counts
        Game game(1 / rate);
        Turns turns;
        float most = 0;
        int times = 0;
        for (int i = 0; i < 200; ++i) {
            most = (std::max)(most, game.frame(1 / rate, 60));
            times = (std::max)(times, turns.count(1, game.pace.clock()));
        }
        check(most > 2.9f && most < 3.001f && times == 3, "at most three of the game's frames in one", rate);
        Turns late;
        late.count(1, 10);
        check(late.count(1, 10.09) == 3 && late.count(1, 10.0901) == 0 && late.count(1, 20) == 1, "nothing is made up for", rate);
    }

    for (const double rate : {72.0, 90.0, 120.0, 144.0, 165.0, 240.0}) {
        // An attack that can be parried, 1/30 s long: two throws of the dice, as at 60.
        for (int phase = 0; phase < 5; ++phase) {
            Turns attack;
            int signals = 0;
            const int frames = static_cast<int>(std::ceil(rate / 30 - 0.01));
            for (int i = 0; i < frames; ++i) signals += attack.due(7, 100 + phase * 0.003 + i / rate);
            check(signals == 2, "two signals of an attack of 1/30 s", rate);
            check(attack.due(7, 101), "the next attack is told at once", rate);
            check(attack.due(8, 101), "and so is another one's", rate);
        }
    }

    // The scripts' waits: a time is a time at every rate; the few frames after a warp are never fewer than the script says.
    for (const int frames : {30, 45, 60, 100}) check(waits_in_seconds(frames, false) && waits_in_seconds(frames, true), "a long wait is a time", 40);
    for (const int frames : {5, 10}) check(!waits_in_seconds(frames, false) && waits_in_seconds(frames, true), "a short wait keeps its frames", 40);
    for (const int frames : {1, 2}) check(!waits_in_seconds(frames, false) && !waits_in_seconds(frames, true), "the next frame is the next frame", 40);

    // The stick: how often does a quick turn stop the character? At every phase of the frames against the turn.
    const auto stops = [&](double rate, double turn_ms, bool mend, bool* same) {
        int stopped = 0;
        for (int phase = 0; phase < 20; ++phase) {
            StickPast past;
            Stick games;
            bool stop = false;
            for (int i = 0; i < static_cast<int>(rate / 2); ++i) {
                const double t = (i + phase / 20.0) / rate;
                const double part = (std::min)((std::max)((t - 0.25) / (turn_ms / 1000), 0.0), 1.0);
                Stick now;
                now.x = static_cast<float>(std::sin(part * 3.14159265));
                now.z = static_cast<float>(std::cos(part * 3.14159265));
                const Stick then = past.before(1, games, now, 10 + t, static_cast<float>(1 / rate), mend);
                if (same && !(then == games)) *same = false;
                stop = stop || too_quick(then, now);
                games = now;
            }
            stopped += stop;
        }
        return stopped;
    };
    for (const double rate : {30.0, 60.0, 120.0}) {
        bool same = true;
        stops(rate, 60, false, &same);
        check(same, "without the mend the stick is held against what the game holds it against", rate);
    }
    bool same = true;
    stops(60, 60, true, &same);
    check(same, "at 60 the mend is the game's own way", 60);
    check(stops(60, 60, false, nullptr) == 20 && stops(120, 60, false, nullptr) == 0, "the fault: a turn in 60 ms stops at 60 only", 120);
    check(stops(60, 90, false, nullptr) == 0, "a slow turn never stops", 60);
    check(stops(30, 110, false, nullptr) == 20 && stops(40, 90, false, nullptr) == 20, "the fault: a slow turn stops below 60", 40);
    for (const double rate : {30.0, 40.0, 45.0, 50.0, 75.0, 90.0, 100.0, 120.0, 144.0, 165.0, 240.0}) {
        // (At 30, one phase of twenty turns by just 45 degrees in each of two frames.)
        check(stops(rate, 60, true, nullptr) >= (rate == 30 ? 19 : 20), "a turn in 60 ms stops", rate);
        check(stops(rate, 90, true, nullptr) == 0 && stops(rate, 110, true, nullptr) == 0, "a slow turn does not", rate);
    }
    {
        // Locked on, the game's other function keeps the stick; the first frame of the free run knows only that.
        StickPast past;
        Stick a, b, c;
        a.z = b.x = 1;
        c.z = -1;
        for (int i = 0; i < 10; ++i) past.before(1, a, a, 1 + i / 240.0, 1 / 240.0f, true);
        check(past.before(1, b, c, 2, 1 / 240.0f, true) == b, "what the game has kept since counts", 240);
        Stick rest;
        check(past.before(1, rest, a, 3, 1 / 240.0f, true) == rest, "a stick at rest stays the game's affair", 240);
        check(past.before(1, rest, a, 4, 1 / 40.0f, true) == rest, "a stick at rest stays the game's affair", 40);
    }
    // The memory of the enemies' scripts: 30 frames from one cleaning to the next at most, half a second at most.
    for (int rate : {20, 30, 60, 90, 120, 144, 240, 500}) {
        int frames = 0;
        for (float left = 0.5f; left > 0; left -= memory_step(1.0f / rate)) ++frames;
        check(frames >= 1 && frames <= 31 && frames <= rate / 2 + 1, "the scripts' memory waits for no more frames than at 60", rate);
    }
    check(memory_step(0) == kGameFrame && memory_step(-1) == kGameFrame && memory_step(std::nanf("")) == kGameFrame, "a frame without time", 0);
    if (!failed) std::printf("frames: the same per second at every rate, nothing changed from 55 to 65\n");
    return failed;
}

}  // namespace er_frames_test
