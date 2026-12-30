// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// A player thinks at the box "stake or last grace" (leaving.h), and the others go on. The game of that player is played here as
// read in 2.7.2.0: AFBEB0 goes through its steps, AF94C0 decides whether the world runs, C94380 and C97A40 answer only while
// their byte is on, CB7820 reads blows only in the session's state 6, and the world must not go in that state (B07910).

#include "../src/er/coop/leaving.h"

#include <cmath>
#include <string>

namespace leaving_test {

using namespace coop::leaving;

constexpr double kFrame = 1 / 60.0;

struct Game {
    // the game's
    bool asked = false, this_frame = false, stake = false, box = false, scene = false, resets = false;
    int step = 0, answers = 1, protocol = kIn;
    double fade = 0;
    // ours
    bool trip = false, others = true, anew = false;
    Choice choice;
    Clock clock;
    std::string line;
    double t = 100;
    // what came of it, frame by frame
    int frames_boxed = 0, ran = 0, answered = 0, read = 0;
    int lost = 0;              // kills that the load undoes
    bool left_wrong = false;   // the world went in a state in which the game ends the session
    int noted = 0;             // how often our game took its world along anew
    int kills = 0, taken = 0;  // the friends', one in each frame that runs; and how many of them the load brings back
    int late = 0;              // frames after the choice in which the world still ran, or blows were read

    void order(bool with_stake) {
        asked = true;
        stake = with_stake;
        trip = true;
        protocol = kTrip;
        taken = kills;
    }
    void frame() {
        // our tick comes first
        Now n;
        n.asked = asked;
        n.step = asked ? step : 0;
        n.trip = trip;
        n.anew = anew;
        n.protocol = protocol;
        n.others = others;
        n.held_up = scene || resets;
        const Do d = choice.frame(n, t);
        if (d.protocol >= 0) protocol = d.protocol;
        if (d.answers >= 0) answers = d.answers;
        if (d.run) this_frame = true;
        if (d.noted_anew) taken = kills, ++noted;
        if (clock.frame(n, t)) line = clock.line(true);
        // the world's frame
        bool runs = step == 0 && !scene && !resets;
        if (this_frame) runs = true;
        this_frame = false;
        kills += runs;
        if (step == Chooses && box) {
            ++frames_boxed;
            ran += runs;
            answered += answers;
            read += protocol == kIn;
        }
        // (The first frame after the answer is the game's own: our tick has not seen it.)
        if (step > Chosen && (runs || (protocol == kIn && trip) || answers)) ++late;
        // the end of the frame: the old world's way out
        if (asked) switch (step) {
            case Stands: step = stake ? Fades : FadesOut; answers = 0; fade = 0.5; break;
            case Fades: if (faded()) step = Asks; break;
            case Asks: box = true; step = Chooses; break;
            case Chooses: if (!box) { step = Chosen; fade = 0.5; } break;
            case Chosen: step = FadesAgain; break;
            case FadesOut: case FadesAgain: if (faded()) step = Saves; break;
            case Saves: step = Goes; break;
            case Goes:
                left_wrong = left_wrong || (trip && protocol != kTrip);
                lost = kills - taken;
                asked = false;
                step = 0;
                break;
            default: break;
        }
        t += kFrame;
    }
    bool faded() { return (fade -= kFrame) <= 0; }
    void run(double seconds) {
        for (const double end = t + seconds; t < end;) frame();
    }
};

inline bool near(double a, double b, double by = 0.06) { return std::fabs(a - b) < by; }
inline bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

// Four minutes at the box: a friend's questions are answered and their blows count in every frame of it; then it goes as ever.
inline bool long_choice() {
    Game g;
    g.run(1);
    g.order(true);
    g.run(240.6);
    if (g.step != Chooses || g.frames_boxed < 14000) return false;
    if (g.ran != g.frames_boxed || g.answered != g.frames_boxed || g.read != g.frames_boxed) return false;
    // (No limit of ours counts it: what is left of the trip's time is that of any other trip.)
    if (!near(g.choice.took(), 240.6, 0.1) || !g.choice.held()) return false;
    g.box = false;
    g.run(2);
    return !g.asked && !g.left_wrong && !g.late && g.kills > 14000 && !g.lost && g.noted == 1 && g.protocol == kTrip && g.answers == 0 && !g.choice.held() &&
           near(g.choice.took(), 240.6, 0.1) && has(g.line, "the player's choice (the stake) 240.") && has(g.line, "the fade 0.5") &&
           has(g.line, "the fade after it 0.5");
}

// The death of 2026-12-24 on the Deck, 8.0 s; and the next travel starts its count anew.
inline bool as_measured() {
    Game g;
    g.order(true);
    g.run(7.5);
    g.box = false;
    g.run(1);
    if (g.asked || g.left_wrong || !near(g.clock.took(), 8.0, 0.1) || !has(g.line, "the player's choice (the stake) 7.0")) return false;
    g.protocol = kIn;  // the load is over
    g.answers = 1;
    g.order(false);
    g.run(1);
    if (g.asked || g.noted != 1) return false;
    return !g.asked && g.choice.took() == 0 && !g.left_wrong && !g.late && !has(g.line, "choice") && near(g.clock.took(), 0.55) && has(g.line, "the fade 0.5");
}

// Answered in the very first frame it can be.
inline bool at_once() {
    Game g;
    g.order(true);
    for (int i = 0; i < 200 && g.step != Chooses; ++i) g.frame();
    g.box = false;
    g.run(1);
    return !g.asked && !g.left_wrong && !g.late && g.protocol == kTrip && g.answers == 0;
}

// A travel, and a death without a stake: not one write of ours.
inline bool travel() {
    Choice c;
    Now n;
    n.asked = n.trip = n.others = true;
    n.protocol = kTrip;
    for (int step : {0, 5, 5, 7, 8}) {
        n.step = step;
        const Do d = c.frame(n, 1);
        if (d.protocol != -1 || d.answers != -1 || d.run || d.noted_anew) return false;
    }
    return c.took() == 0;
}

// Nobody is with us: our world stands still at the box, as the game has it. And without a session nothing is written.
inline bool alone() {
    Game g;
    g.others = false;
    g.order(true);
    g.run(3);
    g.box = false;
    g.run(1);
    if (!g.frames_boxed || g.ran || g.noted || g.asked) return false;
    Game none;
    none.order(true);
    none.trip = false;
    none.protocol = 0;
    none.run(3);
    return none.frames_boxed && !none.ran && !none.answered && none.protocol == 0 && near(none.choice.took(), 3, 0.1);
}

// A cutscene, and a rest that puts the world back, stop it for their own time.
inline bool stops_of_its_own() {
    Game g;
    g.order(true);
    g.run(1);
    const int before = g.ran;
    g.scene = true;
    g.run(1);
    if (g.ran != before || g.protocol != kIn || !g.answers) return false;
    g.scene = false;
    g.run(1);
    return g.ran > before;
}

// The host's session ends while a guest thinks: the state it has then is not ours to change.
inline bool session_ends() {
    Game g;
    g.order(true);
    g.run(2);
    g.trip = false;
    g.protocol = 0;
    g.run(1);
    if (g.protocol != 0 || g.answers != 0 || g.choice.held()) return false;
    g.box = false;
    g.run(1);
    return g.protocol == 0 && !g.asked && !g.noted;
}

// A second order during the choice (a cutscene's warp of the host's) sets the trip's state again: it is taken back.
inline bool second_order() {
    Game g;
    g.order(true);
    g.run(2);
    g.protocol = kTrip;
    g.run(0.1);
    if (g.protocol != kIn) return false;
    g.box = false;
    g.run(1);
    return !g.left_wrong && g.protocol == kTrip;
}

// We die twice, and at the second box the friends have gone: our world stood still, and is as old as the order.
inline bool then_alone() {
    Game g;
    for (const bool others : {true, false}) {
        g.others = others;
        g.protocol = kIn;
        g.answers = 1;
        g.order(true);
        g.run(3);
        g.box = false;
        g.run(1);
    }
    // (The world may run in the very frame of the order: so it is at each load of the game's.)
    return !g.asked && g.lost <= 1 && g.noted == 1;
}

// Everybody has fallen: the world begins anew with the load, and until then it stands still and nobody is told how it was.
inline bool world_over() {
    Game g;
    g.order(true);
    g.anew = true;
    g.run(20);
    if (g.step != Chooses || !g.choice.chooses() || g.choice.held() || g.choice.goes_on()) return false;
    if (g.ran || g.answered || g.read || g.protocol != kTrip || g.answers != 0) return false;
    g.box = false;
    g.run(2);
    return !g.asked && !g.left_wrong && !g.late && !g.noted && g.lost <= 1 && !g.choice.chooses() && near(g.choice.took(), 20, 0.1);
}

// The others lose a boss fight while we think: from the next frame on nobody is told any more. What we take along is the world
// as it was then, with all that has died until then.
inline bool lost_meanwhile() {
    Game g;
    g.order(true);
    g.run(10);
    if (!g.choice.held() || !g.choice.goes_on()) return false;
    g.anew = true;
    const int ran = g.ran, answered = g.answered;
    g.run(10);
    if (g.step != Chooses || g.choice.held() || !g.choice.chooses() || g.protocol != kTrip || g.answers != 0) return false;
    if (g.ran != ran || g.answered != answered || g.noted != 1) return false;
    g.box = false;
    g.run(1);
    return !g.asked && !g.left_wrong && !g.late && g.noted == 1 && !g.lost;
}

// Our load waits for somebody's choice: told from the first moment to the last, not counted, and no other wait is.
inline bool for_theirs() {
    Theirs w;
    double t = 50;
    const auto pass = [&](double seconds, bool trip, bool waits, bool choose) {
        for (const double end = t + seconds; t < end; t += kFrame) w.frame(trip, waits, choose, t);
    };
    pass(2, false, false, true);
    pass(5, true, true, false);  // a slow owner
    if (w.on() || w.took() != 0) return false;
    pass(3, true, false, true);  // somebody thinks, and our load has enough to do
    if (w.on() || w.took() != 0) return false;
    pass(0.1, true, true, true);
    if (!w.on()) return false;
    pass(100, true, false, true);  // (it asks for another block meanwhile)
    pass(100, true, true, true);
    if (!w.on() || !near(w.took(), 200.1, 0.1)) return false;
    pass(10, true, true, false);  // chosen: their load runs
    if (w.on() || !near(w.took(), 200.1, 0.1)) return false;
    pass(1, false, false, false);
    pass(1, true, true, false);  // the next trip
    return !w.on() && w.took() == 0;
}

inline int run() {  // how many failed
    return !long_choice() + !as_measured() + !at_once() + !travel() + !alone() + !stops_of_its_own() + !session_ends() + !second_order() +
           !then_alone() + !world_over() + !lost_meanwhile() + !for_theirs();
}

}  // namespace leaving_test
