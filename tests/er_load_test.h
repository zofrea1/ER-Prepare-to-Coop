// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// What a load waits for (loadwaits.h): the time of each step and of each wait, and the game's own ration of the reports of
// loaded blocks as read in 2.7.2.0 (C97EA0), with its number and with ours (loadspeed.cpp).

#include "../src/er/coop/crypters.h"
#include "../src/er/coop/loadwaits.h"

#include <cmath>
#include <cstdint>

namespace load_test {

using namespace coop::loadwaits;

// How long `blocks` reports take, a frame of `dt` seconds each time.
inline double reports(int blocks, uint32_t a_second, double dt) {
    float timer = 0;
    double t = 0;
    for (;; t += dt) {
        timer -= static_cast<float>(a_second) * static_cast<float>(dt);
        if (!(timer > 0)) timer = 0;
        while (blocks > 0 && !(timer > 0)) {
            --blocks;
            timer += 1.0f;
        }
        if (!blocks) return t;
    }
}

inline bool near(double a, double b, double by = 0.02) { return std::fabs(a - b) < by; }

inline bool ration() {
    return near(reports(25, 4, 1 / 60.0), 24 * 0.267, 0.3) && near(reports(25, 4, 1 / 240.0), 6.0, 0.3) &&
           near(reports(25, 100000, 1 / 60.0), 24 / 60.0) && near(reports(25, 100000, 1 / 1000.0), 24 / 1000.0) &&
           near(reports(1, 4, 1 / 60.0), 0);
}

// A guest's load as measured (2026-12-23, 17:13:48): the last wait is long, most of it for the reports.
inline bool guest() {
    Load l;
    double t = 100;
    if (l.step_done(3, t) || l.running()) return false;  // no load has begun: nothing to count
    l.step_done(kPlaying, t);
    l.step_done(19, t += 0.9);
    for (int s = 0; s < kLastWaitStep; ++s) l.step_done(s, t += s == 3 ? 1.6 : 0.01);
    l.frame(Wait::Own, t);
    for (int i = 0; i < 100; ++i) l.frame(i < 80 ? Wait::Turn : Wait::Weather, t += 0.075);
    l.blocks(25);
    l.blocks(3);
    if (l.step_done(kLastWaitStep, t) || !l.step_done(kHorseWait, t += 0.02) || l.running()) return false;
    const std::string s = l.line();
    return near(l.took(), 0.9 + 1.6 + 0.15 + 7.5 + 0.02) && near(l.waited(Wait::Turn), 6.0) && near(l.waited(Wait::Weather), 1.5) &&
           near(l.waited(Wait::Answer), 0) && s.find("Cleanup 0.9") != std::string::npos && s.find("WorldResWait 1.6") != std::string::npos &&
           s.find("TexStabilizeWait 7.5") != std::string::npos && s.find("SignIn") == std::string::npos &&
           s.find("6.0 s to report blocks") != std::string::npos && s.find("25 at most") != std::string::npos;
}

// From the title there is no old place; and a load that is given up does not go into the next one.
inline bool title_and_again() {
    Load l;
    l.step_done(0, 10);
    l.step_done(1, 12);
    if (!l.running()) return false;
    l.step_done(kPlaying, 50);
    l.step_done(19, 51);
    l.step_done(0, 51);  // BeginInit of the same load: it goes on
    l.frame(Wait::Own, 53);
    if (!l.step_done(kHorseWait, 53) || !near(l.took(), 3)) return false;
    l.step_done(kPlaying, 60);  // to the title, and a load from there
    l.step_done(19, 61);
    l.frame(Wait::Own, 100);
    l.step_done(0, 100);
    l.frame(Wait::Own, 104);
    return l.step_done(kHorseWait, 104) && near(l.took(), 4) && near(l.waited(Wait::Own), 4);
}

// The blocks as they were reported in a load at m60_42_36_00: the coarse ones were the 5th and the 13th in the queue.
inline bool blocks() {
    const uint32_t place = 0x3C2A2400, second = 0x3C151201, third = 0x3C0A0902, cave = 0x1F030000;
    return coarser(place) == second && coarser(second) == third && !coarser(third) && !coarser(cave) && !coarser(0) &&
           waits_for(kPlaceStep, place, place) && !waits_for(kPlaceStep, place, second) && waits_for(kCoarseStep, place, second) &&
           waits_for(kCoarseStep, place, third) && !waits_for(kCoarseStep, place, 0x3C2A2500) && !waits_for(kCoarseStep, cave, 0) &&
           waits_for(kLastWaitStep, place, cave);
}

// A session's two crypters are let go of half a minute after its end, the oldest first, and nothing that was not there.
inline bool crypters() {
    coop::crypters::Aside aside;
    aside.put(0, 1);
    if (aside.count() || aside.next(100)) return false;
    aside.put(0xA, 10);
    aside.put(0xB, 10);
    aside.put(0xC, 25);
    if (aside.next(39.9) || aside.next(40) != 0xA || aside.next(40) != 0xB || aside.next(40) || aside.count() != 1) return false;
    return aside.next(55) == 0xC && !aside.next(1000) && !aside.count();
}

inline int run() { return !crypters() + !ration() + !guest() + !title_and_again() + !blocks(); }  // how many failed

}  // namespace load_test
