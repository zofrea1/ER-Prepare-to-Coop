// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the end of the old world, between a load's order and the load itself; without the game, so that the offline test
// (tests/er_leaving_test.h) runs this very code.
//
// Read in the game's code of 2.7.2.0 (AFBEB0). It goes in steps (MoveMapStep+12Ah), one a frame at most. For a travel, and for
// most deaths: 0 -> 5 the screen and the sound fade (0.5 s) -> 7 a save that still runs -> 8 the world goes. A player who has
// died near a Stake of Marika gets a box in between, "Choose revival location": 0 -> 1 the fade -> 2, 3 the box, for as long
// as it is open -> 4, 6 the sound and a second fade -> 7 -> 8.
//
// With the first step the game stops its world (no enemy moves, no blow counts, no script runs) and answers the others about
// blocks no more. Alone nobody notices. In a session the others would wait for whoever thinks at that box: who loads a block
// or walks into a new area waits for the host's answer, and for that of the player who runs the block; and the enemies which
// that player runs stand still and take no blows. A box that stops nothing in a session is the game's own rule for its help
// boxes. So the choice belongs to lying dead, not to the load: until it is made, the world goes on as it did a moment before,
// and our session's state is "in the session", in which the game reads and answers everything. The load begins with the choice.
//
// Not so when this world is to begin anew with the load: everybody has fallen, or a boss fight is lost, and one is through with
// the box before another. The game of the one who still thinks is then the only one that has the boss's block, and would tell of
// the boss as the lost fight left it: hurt, its dead still dead, until the next rest. So there it is as the game has it: this
// world stands still and says nothing, and a load that needs its blocks waits for the choice. That player is told so (Theirs).

#include <cstdio>
#include <string>

namespace coop::leaving {

enum Step { Stands = 0, Fades = 1, Asks = 2, Chooses = 3, Chosen = 4, FadesOut = 5, FadesAgain = 6, Saves = 7, Goes = 8, kSteps = 10 };

inline bool choosing(int step) { return step >= Fades && step <= Chooses; }

// The session's two states that matter here (game.h: kProtocolIn, kProtocolTrip).
constexpr int kIn = 6, kTrip = 7;

struct Now {
    bool asked = false;   // a load is asked for, and the old world is not gone yet
    int step = Stands;
    bool trip = false;    // ... and our session goes on through it
    bool anew = false;    // our world, or a lost boss fight in it, is to begin anew: nobody may be told any more how it is
    int protocol = 0;
    bool others = false;  // somebody is with us
    bool held_up = false; // the world stands still for a reason of its own: a cutscene, or a rest that puts it back
};

// What is to be written in this frame; -1: nothing.
struct Do {
    int protocol = -1;
    int answers = -1;  // about blocks
    bool run = false;  // the world runs in this frame
    bool noted_anew = false;  // the choice is made, and the world has gone on since the order (world_went_on)
};

class Choice {
public:
    // At the begin of each frame, before the game's.
    Do frame(const Now& n, double t) {
        if (n.asked && !asked_) took_ = 0, ran_ = false;  // another load
        asked_ = n.asked;
        const bool open = n.asked && choosing(n.step);
        if (open_) took_ += t - at_;
        open_ = open;
        at_ = t;
        Do d;
        chooses_ = open && n.trip;
        if (chooses_ && !n.anew && (n.protocol == kIn || n.protocol == kTrip)) {
            held_ = true;
            if (n.protocol != kIn) d.protocol = kIn;
            d.answers = 1;
            d.run = n.others && !n.held_up;
            ran_ = ran_ || d.run;
        } else if (held_) {
            // As the game has it from here on. (A session that has ended meanwhile has a state of its own.)
            held_ = false;
            if (n.trip && n.protocol == kIn) d.protocol = kTrip;
            if (n.step != Stands) d.answers = 0;
            d.noted_anew = ran_ && n.trip;
        }
        goes_on_ = n.asked && (n.step == Stands || held_);
        return d;
    }
    // The box is open on a trip of ours.
    bool chooses() const { return chooses_; }
    // A load is asked for, and the old world has not stopped yet, or goes on for the others.
    bool goes_on() const { return goes_on_; }
    // The session's state is "in the session" for the sake of the box, although a trip has begun.
    bool held() const { return held_; }
    // How long the player has thought in this trip. No limit of ours counts that: the game has none.
    double took() const { return took_; }

private:
    bool asked_ = false, open_ = false, held_ = false, ran_ = false, chooses_ = false, goes_on_ = false;
    double at_ = 0, took_ = 0;
};

// The other side of the box: our own load waits for the answers about blocks of somebody who still chooses. Their choice has no
// limit, so ours does not count this time either; and the player is told what the load waits for.
class Theirs {
public:
    // `waits`: only such answers are missing. `they_choose`: somebody is at the box, by their own word.
    void frame(bool trip, bool waits, bool they_choose, double t) {
        if (on_) took_ += t - at_;
        at_ = t;
        if (!trip) took_ = 0;
        on_ = trip && they_choose && (waits || on_);  // (once it waits it does so until they have chosen)
    }
    bool on() const { return on_; }
    double took() const { return took_; }

private:
    bool on_ = false;
    double at_ = 0, took_ = 0;
};

// The same steps for the log: how long each held the load.
class Clock {
public:
    // True: the old world is gone, and line() tells how.
    bool frame(const Now& n, double t) {
        if (n.asked && !on_) {
            *this = Clock();
            on_ = true;
            begun_ = t;
        } else if (on_) {
            in_[step_] += t - at_;
        }
        if (!on_) return false;
        at_ = t;
        on_ = n.asked;
        const int was = step_;
        step_ = n.step >= 0 && n.step < kSteps ? n.step : 0;
        if (choosing(was) && !choosing(step_) && step_ != Stands) chosen_ = true;
        return !on_;
    }
    // The box has been answered (or closed).
    bool chosen() const { return chosen_; }
    double took() const { return at_ - begun_; }

    std::string line(bool stake) const {
        char s[200];
        std::snprintf(s, sizeof(s), "%.1f s", took());
        std::string all = s;
        const char* comma = ": ";
        const auto part = [&](const char* what, double seconds, bool always) {
            if (seconds < 0.05 && !always) return;
            std::snprintf(s, sizeof(s), "%s%s %.1f", comma, what, seconds);
            all += s;
            comma = ", ";
        };
        part("before it", in_[Stands], false);
        part("the fade", in_[FadesOut] + in_[Fades], false);
        if (chosen_) part(stake ? "the player's choice (the stake)" : "the player's choice (the last grace)", in_[Asks] + in_[Chooses], true);
        part("the fade after it", in_[Chosen] + in_[FadesAgain], false);
        part("the save", in_[Saves], false);
        return all;
    }

private:
    bool on_ = false, chosen_ = false;
    int step_ = 0;
    double begun_ = 0, at_ = 0;
    double in_[kSteps] = {};
};

// The game's side (leaving.cpp): the game's frame on its main thread, before the world's.
bool install();
void tick();
bool held();
bool chooses();
bool world_goes_on();      // Choice::goes_on
bool waits_for_theirs();  // Theirs::on
double choice_took();     // our own choice, and what our load has waited for others' choices
// In this frame, while the old world still stands: the choice is made, and the world has gone on since the load's order. What a
// host's game took along at the order (its dead, its broken things, time and weather) is older than the world by now.
bool world_went_on();

}  // namespace coop::leaving
