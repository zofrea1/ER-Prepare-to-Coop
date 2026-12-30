// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: a teammate dies and rises, as another player's game sees it (src/er/coop/bodies.h). What the game
// does with the other's character is played as it was read: a health that comes to 0 starts the fall (3D6940), the end of
// the fall marks it dead (3FCE20), and no packet takes the mark away. Their packets come 15 times a second, late, and some
// not at all; their word how they are comes in order, sooner or later than the packets.
#include "../src/er/coop/bodies.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <random>

namespace bodies_test {

using namespace coop::bodies;

struct World {
    struct Frame {
        double at;
        int health, life;
    };
    struct Said {
        double at;
        bool stands;
    };
    double now = 0, frame_at = 0, frame_delay = 0.1, word_delay = 0.1;
    int loss = 0;  // of a hundred
    std::mt19937 rng{1};
    int roll(int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); }

    // their game
    int health = 800, life = 1;
    bool stands = true, sends = true;
    // the way
    std::deque<Frame> frames;
    std::deque<Said> words;
    // our game
    Copy copy{true, false, 800};
    bool said = true;
    double fall = 2, marked_at = -1;  // how long the fall takes; when it ends
    int died_in = 0;                  // which of their lives has ended here
    Body body;
    int raised = 0, wrong = 0, lies = 0, stays = 0, shown = 0;
    bool call_works = true;

    void word(bool s) {
        stands = s;
        const double at = now + word_delay;
        words.push_back({words.empty() ? at : std::max(at, words.back().at), s});
    }
    void dies() {
        health = 0;
        word(false);
    }
    void loads() { sends = false; }
    void rises() {
        sends = true;
        health = 800;
        ++life;
        word(true);
    }
    void we_load() {
        copy = Copy{};
        marked_at = -1;
    }
    void we_are_back() { copy = {true, false, std::max(health, 1)}; }

    void tick() {
        now += 1.0 / 60;
        if (now >= frame_at) {
            frame_at = now + 1.0 / 15;
            if (sends && roll(100) >= loss) frames.push_back({now + frame_delay, health, life});
        }
        while (!frames.empty() && frames.front().at <= now) {
            if (copy.here) {
                const int was = copy.health;
                copy.health = frames.front().health;
                if (was > 0 && copy.health == 0 && !copy.dead && marked_at < 0) {
                    marked_at = now + fall;
                    died_in = frames.front().life;
                }
            }
            frames.pop_front();
        }
        while (!words.empty() && words.front().at <= now) {
            said = words.front().stands;
            words.pop_front();
        }
        if (copy.here && marked_at >= 0 && now >= marked_at) {
            marked_at = -1;
            copy.dead = true;
            copy.health = 0;
        }
        switch (body.next(said, copy, now)) {
            case Step::None: break;
            case Step::Lies: ++lies; break;
            case Step::Stays: ++stays; break;
            case Step::Show: ++shown; copy.faded = false; break;
            case Step::Raise:
                ++raised;
                if (life == died_in) ++wrong;
                if (call_works) {
                    copy.dead = false;
                    copy.health = 800;
                    marked_at = -1;
                }
                break;
        }
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) tick();
    }
    bool same() const { return !copy.here || (stands ? !copy.dead && copy.health > 0 : copy.dead); }
};

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok && ++failed <= 20) std::printf("  the others' bodies: %s\n", what);
    };
    {   // outside a boss fight
        World w;
        w.run(3);
        w.dies();
        w.run(5);
        check(w.copy.dead && w.lies == 1 && w.raised == 0, "who dies lies dead here");
        w.loads();
        w.run(8);
        check(w.copy.dead && w.lies == 1 && w.raised == 0, "and stays so while they load");
        w.rises();
        w.run(0.3);
        check(w.same() && w.raised == 1 && w.wrong == 0, "who rises lives again here, at once");
        w.run(60);
        check(w.same() && w.raised == 1 && w.stays == 0, "once");
        w.dies();
        w.run(5);
        check(w.copy.dead && w.lies == 2, "and dies again");
    }
    {   // one packet without health of somebody who lives: the game kills the body here all the same
        World w;
        w.run(3);
        w.frames.push_back({w.now, 0, w.life});
        w.run(1.9);
        check(!w.copy.dead && w.raised == 0, "a packet without health of a living one: the body here falls");
        w.run(0.5);
        check(w.same() && w.raised == 1 && w.stays == 0, "and lives again at the end of the fall, without a load of theirs");
        w.run(60);
        check(w.same() && w.raised == 1, "once");
    }
    {   // in a boss fight their own game says that they stand until their fall is over (seen on 2026-12-24: 0.3 s more than ours)
        World w;
        w.run(3);
        w.health = 0;
        w.run(2.4);
        check(w.copy.dead && w.lies == 1 && w.raised == 0, "a word that comes late raises nobody who has no health");
        w.word(false);
        w.run(30);
        check(w.copy.dead && w.raised == 0, "nor does the time after it");
    }
    {   // our game makes their character while they lie dying: faded out, never marked dead (seen on 2026-12-27)
        World w;
        w.we_load();
        w.dies();
        w.run(2);
        w.copy = {true, false, 0, true};
        w.run(9);
        check(w.shown == 0, "who lies there faded out is not shown");
        w.loads();
        w.run(4);
        check(w.shown == 0, "nor while they load");
        w.rises();
        w.run(0.25);
        check(w.shown == 0 && w.copy.faded, "who rises is given time to be seen by themselves");
        w.run(0.5);
        check(w.shown == 1 && !w.copy.faded && w.raised == 0, "and is shown then");
        w.run(60);
        check(w.shown == 1, "once");
        for (int i = 0; i < 40; ++i) {  // a motion that fades for a moment is its own affair
            w.copy.faded = true;
            w.run(0.2);
            w.copy.faded = false;
            w.run(0.1);
        }
        check(w.shown == 1, "a short fade is left alone");
        Body body;  // and one whom the motion of standing does not help is not asked for it all the time
        int asked = 0;
        for (double t = 100; t < 110; t += 1.0 / 60) asked += body.next(true, {true, false, 500, true}, t) == Step::Show;
        check(asked == 7, "it is tried again, but seldom");
    }
    {   // in a boss fight they lie there for minutes; then the team has won
        World w;
        w.dies();
        w.run(300);
        check(w.copy.dead && w.raised == 0, "who waits for the fight's end lies there");
        w.loads();
        w.run(6);
        w.rises();
        w.run(0.3);
        check(w.same() && w.raised == 1, "and lives again after it");
    }
    {   // their word is there before a packet with their new health, and the other way round; their load is quicker than the fall
        for (const double late : {0.0, 0.2, 1.5}) {
            for (const double word : {0.0, 0.2, 1.5}) {
                for (const double fall : {0.5, 2.0, 9.0}) {
                    World w;
                    w.frame_delay = late;
                    w.word_delay = word;
                    w.fall = fall;
                    for (int i = 0; i < 4; ++i) {
                        w.dies();
                        w.run(3);
                        w.loads();
                        w.run(4);
                        w.rises();
                        w.run(12);
                        check(w.same() && w.raised == i + 1 && w.wrong == 0 && w.stays == 0, "each death is followed by one rise");
                    }
                }
            }
        }
    }
    {   // their old character is still sent, whole, while they load: it is not raised before they stand
        World w;
        w.dies();
        w.run(4);
        w.health = 800;
        w.run(5);
        check(w.copy.dead && w.copy.health > 0 && w.raised == 0, "a new health before they stand is waited out");
        w.rises();
        w.run(1);
        check(w.same() && w.raised == 1, "and then they rise");
    }
    {   // we load while they lie there: a new character comes, and it dies when their health is here
        World w;
        w.dies();
        w.run(4);
        w.we_load();
        w.run(10);
        w.we_are_back();
        w.run(5);
        check(w.copy.dead && w.raised == 0, "after our own load they lie there too");
        w.loads();
        w.run(5);
        w.we_load();
        w.run(3);
        w.rises();
        w.run(3);
        w.we_are_back();
        w.run(20);
        check(w.same() && w.raised == 0, "and a character that is new after they rose needs nothing");
    }
    {   // the call does nothing: said once, and not tried in every frame
        World w;
        w.call_works = false;
        w.dies();
        w.run(4);
        w.loads();
        w.run(4);
        w.rises();
        w.run(10);
        check(w.raised == 1 && w.stays == 1, "a body that cannot be raised is raised once");
    }
    long deaths = 0, rises = 0;
    for (unsigned seed = 1; seed <= 400; ++seed) {
        World w;
        w.rng.seed(seed);
        w.loss = w.roll(3) * 20;
        double back_at = 0;
        for (int i = 0; i < 80; ++i) {
            w.frame_delay = w.roll(8) / 10.0;
            if (!w.frames.empty()) w.frame_delay = std::max(w.frame_delay, w.frames.back().at - w.now);
            w.word_delay = w.roll(15) / 10.0;
            w.fall = 0.3 + w.roll(60) / 10.0;
            switch (w.roll(6)) {
                case 0:
                case 1:
                    if (w.stands) {
                        w.dies();
                        ++deaths;
                    }
                    break;
                case 2: if (!w.stands) w.loads(); break;
                case 3: if (!w.stands) w.rises(); break;
                case 4:
                    w.we_load();
                    back_at = w.now + 2 + w.roll(10);
                    break;
                default: break;
            }
            w.run(w.roll(4) == 0 ? 0.1 : w.roll(40) / 10.0);
            if (!w.copy.here && w.now >= back_at) w.we_are_back();
        }
        if (!w.copy.here) w.we_are_back();
        if (!w.stands && !w.sends) w.rises();
        w.run(12);
        check(w.same(), "after twelve quiet seconds the body is as its owner");
        check(w.wrong == 0 && w.stays == 0, "nobody is raised before they rose");
        rises += w.raised;
    }
    check(deaths > 3000 && rises > 1000, "the random runs do something");
    return failed;
}

}  // namespace bodies_test
