// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: a teammate in a cave that our game has not loaded (src/er/coop/visible.h). The game keeps their
// character where it could last be placed; their own word where they are comes once a second.
#include "../src/er/coop/visible.h"

#include <cmath>
#include <cstdio>
#include <random>

namespace visible_test {

using namespace coop::visible;

struct World {
    // what is true: the cave's inside (true) or the open world (false), and whether we have the cave loaded
    bool inside = false, loading = false, cave_loaded = false;
    // our game
    Copy copy{true, false};
    float true_x = 0, drawn_x = 0;  // where they are and where our game puts them
    double now = 0, said_at = 0;
    Where said = Where::Known;
    bool said_inside = false;
    Sight sight;
    int hides = 0, shows = 0, seen_wrong = 0;

    // Whether a place can be told is asked in every frame, of the place that was said last.
    Where asked() const { return said == Where::Unknown ? said : said_inside && !cave_loaded ? Where::Nowhere : Where::Known; }
    void frame() {
        now += 1.0 / 60;
        if (!loading && !(inside && !cave_loaded)) drawn_x = true_x;
        if (now - said_at >= 1.0) said_at = now, said = loading ? Where::Unknown : Where::Known, said_inside = inside;
        const Step step = sight.next(asked(), copy, now);
        if (step == Step::Hide) copy.off = true, ++hides;
        if (step == Step::Show) copy.off = false, ++shows;
        if (copy.here && !copy.off && drawn_x != true_x && !loading) ++seen_wrong;
    }
    void run(double seconds) {
        for (int i = 0, n = static_cast<int>(std::lround(seconds * 60)); i < n; ++i) frame();
    }
    void goes(bool in) {  // through the cave's door: a load of theirs
        loading = true;
        run(4);
        inside = in;
        true_x += 1000;
        loading = false;
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("FAILED: %s\n", what);
    };
    {
        World w;
        w.run(5);
        check(w.hides == 0 && !w.copy.off, "a teammate in the open world is seen");
        w.goes(true);
        w.run(3);
        check(w.copy.off && w.hides == 1 && w.sight.hidden(), "one who has gone into a cave is not");
        check(w.seen_wrong <= 61, "at the latest when they have said so");
        w.seen_wrong = 0;
        w.run(600);
        check(w.hides == 1 && w.shows == 0, "it is said and done once");
        w.goes(false);
        w.run(3);
        check(!w.copy.off && w.shows == 1 && w.seen_wrong == 0, "back outside they are seen, and never in the wrong place");
    }
    {   // we go in after them: the cave is loaded, they have not moved
        World w;
        w.goes(true);
        w.run(3);
        w.cave_loaded = true;
        w.run(0.4);
        check(w.copy.off, "their packets place them first");
        w.run(0.3);
        check(!w.copy.off && w.drawn_x == w.true_x, "then they are seen");
        w.cave_loaded = false;  // and out again
        w.true_x += 5;
        w.run(0.1);
        check(w.copy.off, "at once out of sight when we leave them");
    }
    {   // we travel in after them (review 10, 1): on when the screen opens, not off and on again
        World w;
        w.goes(true);
        w.run(3);
        check(w.sight.hidden(), "in a cave of their own");
        w.sight.we_load();
        check(!w.sight.hidden(), "while we load nobody counts as hidden: their horse comes in with them");
        w.copy = Copy{true, false};
        w.cave_loaded = true;
        w.drawn_x = w.true_x;
        w.hides = 0;
        w.run(5);
        check(!w.copy.off && w.hides == 0 && !w.sight.hidden(), "they are seen from the first frame on");
        w.sight.we_load();  // and we travel away again
        w.copy = Copy{true, false};
        w.cave_loaded = false;
        w.frame();
        check(w.copy.off && w.hides == 1 && w.sight.hidden(), "where nothing of theirs is loaded: out of sight at the first look");
        w.sight.we_load();  // a load while they load too: nobody can say where they are
        w.copy = Copy{true, false};
        w.loading = true;
        w.said = Where::Unknown;
        w.said_at = w.now;
        w.frame();
        check(w.copy.off && w.sight.hidden(), "their place not known at our first look: as they were");
        w.loading = false;
        w.cave_loaded = true;
        w.run(1.8);
        check(!w.copy.off && !w.sight.hidden(), "and seen when it is");
    }
    {   // they load inside (a death, a grace): nothing is known, nothing changes
        World w;
        w.goes(true);
        w.run(3);
        w.loading = true;
        w.run(10);
        check(w.copy.off && w.shows == 0, "a load inside does not bring the character back to the door");
        w.loading = false;
        w.run(3);
        check(w.copy.off && w.hides == 1, "nor its end");
        w.copy.off = false;  // the rise after a death has switched it on
        w.run(0.1);
        check(w.copy.off && w.hides == 2, "what else switches it on is undone");
    }
    {   // our own load: another character of theirs, which is on
        World w;
        w.goes(true);
        w.run(3);
        w.copy.here = false;
        w.run(5);
        check(!w.sight.hidden(), "without a character nothing is hidden");
        w.copy = Copy{true, false};
        w.run(0.1);
        check(w.copy.off, "the new one is not shown at the door either");
    }
    {   // one that the game itself has switched off is not ours to switch on
        World w;
        w.copy.off = true;
        w.run(5);
        check(w.copy.off && w.shows == 0 && w.hides == 0, "the game's own switch is left alone");
    }
    std::mt19937 rng{7};
    long steps = 0;
    for (int seed = 0; seed < 300; ++seed) {
        World w;
        for (int i = 0; i < 60; ++i) {
            switch (rng() % 5) {
                case 0: w.goes(rng() % 2 != 0); break;
                case 1: w.cave_loaded = !w.cave_loaded; break;
                case 2: w.copy.here = false; w.run(1); w.copy = Copy{true, false}; break;
                default: w.true_x += 1; break;
            }
            w.run(static_cast<double>(rng() % 30) / 10.0);
        }
        w.run(3);
        check(w.copy.off == (w.inside && !w.cave_loaded), "after three quiet seconds: seen where they are, or not at all");
        steps += w.hides + w.shows;
    }
    check(steps > 2000, "the random runs do something");
    return failed;
}

}  // namespace visible_test
