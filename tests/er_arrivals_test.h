// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: which arrivals have no motion of the game's, and when the others see a light for one
// (src/er/coop/arrivals.h).
#include "../src/er/coop/arrivals.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace arrivals_test {

using namespace coop::arrivals;
using coop::visible::Where;

inline int g_failed = 0;
inline void check(bool ok, const char* what) {
    if (ok) return;
    ++g_failed;
    std::printf("  FAILED: %s\n", what);
}

inline void loads() {
    Load alone;
    check(!plain(alone) && !light_for_us(alone), "without a session every load is the game's");
    Load l;
    l.together = l.arrived = true;
    check(plain(l) && light_for_us(l), "a host's travel: no motion, and a light for the others");
    l.guest = true;
    check(plain(l) && light_for_us(l), "a guest's travel: the same");
    l.arrived = false;
    check(!plain(l) && !light_for_us(l), "the way into the host's world keeps the motion, which brings the light");
    l.arrived = l.knell = true;
    check(!plain(l) && !light_for_us(l), "a guest's Death Knell keeps the game's motion");
    l.guest = false;
    check(plain(l) && !light_for_us(l), "a host's: ours alone, and its own light");
    l.knell = false;
    l.person = true;
    check(!plain(l) && !light_for_us(l), "into a person's world: the game's");
    Load invader;
    invader.arrived = true;
    check(!plain(invader) && !light_for_us(invader), "an invader's loads: the game's");
    Load home;
    home.home = true;
    check(plain(home) && !light_for_us(home), "the way home: no motion, and nobody there to see a light");
}

// One player as our game hears and sees them, a frame at a time.
struct Story {
    Other other;
    double now = 100;
    Word word;
    Look look;
    int went = 0, came = 0, lights = 0;
    std::vector<News> all;

    Story() { look.place = Where::Known; }
    // A friend who has stood beside us for a while.
    static Story beside() {
        Story s;
        s.look.seen = s.look.there = true;
        s.run(2);
        s.all.clear();
        s.went = s.came = s.lights = 0;
        return s;
    }
    void frame() {
        Look l = look;
        if (word.loading) l.place = Where::Unknown;
        if (!l.here) l.seen = false;
        l.there = l.there && l.seen;
        const News n = other.next(word, l, now);
        now += 1.0 / 60;
        if (n.what == News::None) return;
        all.push_back(n);
        ++(n.what == News::Goes ? went : came);
        lights += n.why == Why::Light;
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) frame();
    }
    // Their game's own word that a load begins, a frame later that it is a travel; and that it is over.
    void travel(bool with_light = true) {
        word.trip = word.loading = true;
        frame();
        word.light = with_light;
        look.there = false;
    }
    void stand() { word = {}; }
    bool told(std::initializer_list<News> want) const {
        if (all.size() != want.size()) return false;
        size_t i = 0;
        for (const News& n : want) {
            if (n.what != all[i].what || n.why != all[i].why) return false;
            ++i;
        }
        return true;
    }
    void print() const {
        for (const News& n : all) std::printf("    %s %d\n", n.what == News::Goes ? "goes" : "comes", static_cast<int>(n.why));
    }
};
constexpr News kGoes{News::Goes, Why::Light}, kComes{News::Comes, Why::Light};
constexpr News goes(Why why) { return {News::Goes, why}; }
constexpr News comes(Why why) { return {News::Comes, why}; }
inline void check(const Story& s, std::initializer_list<News> want, const char* what) {
    check(s.told(want), what);
    if (!s.told(want)) s.print();
}

inline void travels() {
    {
        // The First Step -> Gatefront (er-10, 03:45:21): their character stands here all the time, and is moved at the end.
        Story s = Story::beside();
        s.travel();
        s.run(0.1);
        check(s, {kGoes}, "a travel in the open world: the light of the departure at once, while their character stands there");
        s.run(4.7);
        s.stand();
        s.run(0.2);
        check(s, {kGoes}, "they stand, and their character has not been moved yet: the light waits for it");
        s.look.there = true;
        s.run(30);
        check(s, {kGoes, kComes}, "it is moved: the light where they are, once");
        s.travel();
        s.run(5);
        s.stand();
        s.look.there = true;
        s.run(3);
        check(s, {kGoes, kComes, kGoes, kComes}, "the way back has its own two");
    }
    {
        // To the Roundtable (03:46:43): their character stands on for 2.9 s, then is out of sight.
        Story s = Story::beside();
        s.travel();
        s.run(0.1);
        check(s, {kGoes}, "into another area: the light of the departure at once");
        s.run(3.5);
        s.stand();
        s.look.place = Where::Nowhere;
        s.look.seen = false;
        s.run(20);
        check(s, {kGoes, comes(Why::Elsewhere)}, "they stand where nothing is loaded here: that is said, no light");
        s.travel();
        s.run(5);
        s.stand();
        s.look.place = Where::Known;
        s.run(0.5);
        s.look.seen = s.look.there = true;
        s.run(3);
        check(s, {kGoes, comes(Why::Elsewhere), goes(Why::Unseen), kComes}, "from there to us: no light where nobody saw them go, one where they come");
    }
    {
        Story s = Story::beside();
        s.look.seen = false;
        s.run(0.3);
        s.travel();
        s.run(0.1);
        check(s, {kGoes}, "their character goes 0.3 s before the word of their load: the light is there");
        s.run(3);
        s.look.seen = true;
        s.run(0.2);
        check(s, {kGoes}, "a new one is made before they stand: the light waits for their place");
        s.stand();
        s.look.there = true;
        s.run(1);
        check(s, {kGoes, kComes}, "and comes then");
    }
    {
        Story s = Story::beside();
        s.word.trip = s.word.loading = true;
        s.run(0.5);
        check(s, {}, "the word that it is a travel follows: nothing before it");
        s.word.light = true;
        s.run(1);
        check(s, {kGoes}, "half a second later it is there");
    }
    {
        Story s = Story::beside();
        s.travel(false);
        s.run(4);
        s.stand();
        s.look.there = true;
        s.run(3);
        check(s, {goes(Why::OwnMotion), comes(Why::OwnMotion)}, "a Death Knell, a sign: their motion has the light, no second one");
    }
    {
        Story s = Story::beside();
        s.word.dead = true;
        s.run(3);
        s.travel();
        s.word.dead = false;
        s.run(4);
        s.stand();
        s.look.there = true;
        s.run(3);
        check(s, {goes(Why::Fallen), kComes}, "who has fallen: nothing where the body lay, and the light where they stand again");
        s.travel();
        s.run(0.1);
        check(s.all.back().why == Why::Light, "and the travel after that has its light again");
    }
    {
        Story s = Story::beside();
        s.travel();
        s.run(3);
        s.stand();
        s.run(0.1);
        s.travel();
        s.run(3);
        s.stand();
        s.look.there = true;
        s.run(2);
        check(s, {kGoes, comes(Why::TravelsOn), goes(Why::Unseen), kComes}, "they travel on before their character has come");
    }
    {
        Story s = Story::beside();
        s.travel();
        s.run(5);
        s.stand();
        s.run(10);
        s.look.there = true;
        s.run(3);
        check(s, {kGoes, kComes}, "their character comes ten seconds after they stood: the light is there");
    }
    {
        Story s = Story::beside();
        s.travel();
        s.run(5);
        s.stand();
        s.look.seen = false;
        s.run(60);
        check(s, {kGoes, comes(Why::Never)}, "so far away that they have no character here: that is said after a while");
        s.look.seen = s.look.there = true;
        s.run(3);
        check(s, {kGoes, comes(Why::Never), comes(Why::OnFoot)}, "minutes later they come: no light");
    }
    {
        // From one far place to another: their character stays at the first.
        Story s = Story::beside();
        s.travel();
        s.run(5);
        s.look.far = true;
        s.stand();
        s.run(19);
        check(s, {kGoes}, "far away: it may still come");
        s.run(60);
        check(s, {kGoes, comes(Why::Far)}, "it does not: that is said once, and nothing of coming back on foot");
        s.travel();
        s.run(5);
        s.look.far = false;
        s.stand();
        s.look.there = true;
        s.run(3);
        check(s, {kGoes, comes(Why::Far), kGoes, kComes}, "their next travel is to us");
    }
    {
        Story s = Story::beside();
        s.travel();
        s.run(5);
        s.look.far = true;
        s.stand();
        s.look.there = true;
        s.run(60);
        check(s, {kGoes, kComes}, "far away, and it has come: as anywhere");
        s.travel();
        s.run(5);
        s.stand();
        s.look.seen = false;
        s.run(60);
        check(s, {kGoes, kComes, kGoes, comes(Why::Never)}, "far away without a character here");
    }
}

inline void no_travels() {
    {
        Story s;
        s.word.loading = true;
        s.run(5);
        s.look.seen = true;
        s.run(0.5);
        s.stand();
        s.look.there = true;
        s.run(3);
        check(s, {comes(Why::First)}, "a join: the motion of the game's has the light");
    }
    {
        Story s = Story::beside();
        for (int i = 0; i < 5; ++i) {
            s.word.loading = s.word.light = true;  // (what the game says of itself then: arrivals.cpp)
            s.run(0.2);
            s.stand();
            s.run(3);
        }
        check(s, {}, "in no block for a moment is told as a load, and is none: nothing");
    }
    {
        Story s = Story::beside();
        s.look.place = Where::Nowhere;
        s.look.seen = false;
        s.run(100);
        check(s, {goes(Why::Elsewhere)}, "on foot into a cave that is not loaded here");
        s.look.place = Where::Known;
        s.run(0.5);
        s.look.seen = s.look.there = true;
        s.run(3);
        check(s, {goes(Why::Elsewhere), comes(Why::OnFoot)}, "and out again");
    }
    {
        Story s = Story::beside();
        s.look.seen = false;
        s.run(0.5);
        s.look.seen = true;
        s.run(3);
        check(s, {}, "their character is made anew within a second: they were not away");
        s.look.seen = false;
        s.run(5);
        check(s, {goes(Why::NoWord)}, "it goes and no word comes: that is said");
        s.travel();
        s.run(3);
        check(s, {goes(Why::NoWord), goes(Why::Unseen)}, "a travel long after: no light where they were once");
    }
    {
        Story s = Story::beside();
        s.word.trip = true;
        s.run(0.5);
        s.stand();
        s.run(3);
        check(s, {}, "a load that did not come about");
        s.look.place = Where::Nowhere;
        s.look.seen = false;
        s.run(3);
        s.look.place = Where::Known;
        s.look.seen = s.look.there = true;
        s.run(3);
        check(s, {goes(Why::Elsewhere), comes(Why::OnFoot)}, "and nothing of it is left for later");
    }
}

inline void our_loads() {
    {
        Story s = Story::beside();
        s.look.here = false;
        s.run(5);
        s.look.here = true;
        s.look.seen = false;
        s.run(1);
        s.look.seen = true;
        s.run(3);
        check(s, {goes(Why::WeLoad), comes(Why::WeLoad)}, "our own load, and they stand all the time");
    }
    // Two who travel together. They stand; our own load ends `after` seconds later, and their character is made for us then.
    const auto second = [](double after) {
        Story s = Story::beside();
        s.travel();
        s.run(1);
        s.look.here = false;
        s.run(3);
        s.stand();
        s.run(after);
        s.look.here = s.look.there = true;
        s.run(2);
        return s;
    };
    check(second(0.5), {kGoes, kComes}, "we stand half a second after them: we still see it");
    check(second(3), {kGoes, comes(Why::Missed)}, "we stand three seconds after them: we have missed it");
    {
        Story s = Story::beside();
        s.look.here = false;
        s.run(1);
        s.travel();
        s.run(1);
        s.look.here = true;
        s.look.seen = false;
        s.run(3);
        s.stand();
        s.look.seen = s.look.there = true;
        s.run(3);
        check(s, {goes(Why::WeLoad), goes(Why::WeLoad), kComes}, "they set out while we load, and come to where we stand by then");
    }
}

// Whatever happens in whatever order: each load of theirs that lasts has one line for the going and one for the coming; they never
// go twice without having come unless a load of theirs, or of ours, lies between; and no light comes without a travel.
inline void anything() {
    uint32_t seed = 20261225;
    const auto dice = [&seed](uint32_t n) {
        seed = seed * 1664525 + 1013904223;
        return (seed >> 8) % n;
    };
    int bad = 0;
    for (int run = 0; run < 4000 && bad < 5; ++run) {
        Story s;
        bool trip = false, lit = false;
        int trips = 0, goings = 0, comings = 0;
        size_t read = 0;
        bool too_many = false, dark = false, mute = false;
        const auto take = [&] {
            for (; read < s.all.size(); ++read) {
                const News& n = s.all[read];
                const bool of_a_travel = n.what == News::Goes ? n.why == Why::Light || n.why == Why::Fallen || n.why == Why::OwnMotion
                                                              : n.why == Why::Light || n.why == Why::OwnMotion || n.why == Why::Missed || n.why == Why::Never || n.why == Why::Far || n.why == Why::TravelsOn;
                if (of_a_travel) ++(n.what == News::Goes ? goings : comings);
                dark = dark || (n.why == Why::Light && !lit);
            }
            too_many = too_many || goings > trips || comings > trips;
        };
        for (int step = 0; step < 30; ++step) {
            switch (dice(9)) {
                case 0: case 1:
                    if (!trip) {
                        ++trips, trip = true, lit = dice(4) != 0;
                        s.word.trip = s.word.loading = true;
                        const size_t before = s.all.size();
                        s.frame();
                        s.word.light = lit;
                        s.look.there = false;
                        s.run(1.2);
                        // (a line for the going, whatever it is)
                        mute = mute || std::none_of(s.all.begin() + static_cast<std::ptrdiff_t>(before), s.all.end(), [](const News& n) { return n.what == News::Goes; });
                    }
                    break;
                case 2: case 3:
                    if (trip) {
                        trip = false;
                        s.word = {};
                        s.look.place = dice(3) ? Where::Known : Where::Nowhere;
                        s.look.seen = s.look.place == Where::Known && dice(5) != 0;
                        s.look.there = s.look.seen;
                        const size_t before = s.all.size();
                        const bool blind = !s.look.here;
                        s.run(blind ? 1 : 21);
                        if (!blind) mute = mute || std::none_of(s.all.begin() + static_cast<std::ptrdiff_t>(before), s.all.end(), [](const News& n) { return n.what == News::Comes; });
                    }
                    break;
                case 4: s.look.here = !s.look.here; break;
                case 5: s.look.seen = !s.look.seen && s.look.place == Where::Known, s.look.there = s.look.seen && dice(4), s.look.far = dice(2) != 0; break;
                case 6: s.word.dead = dice(3) == 0; break;
                case 7: s.look.place = dice(2) ? Where::Known : Where::Nowhere, s.look.seen = s.look.seen && s.look.place == Where::Known; break;
                default: break;
            }
            s.run(0.05 * dice(50));
            take();
        }
        if (!too_many && !dark && !mute) continue;
        ++bad;
        std::printf("  story %d: %s%s%s\n", run, too_many ? "a line too many; " : "", dark ? "a light without a travel; " : "", mute ? "a way without a line" : "");
        s.print();
    }
    check(!bad, "any order: a line for each going and coming, and no light without a travel");
}

inline int run() {
    g_failed = 0;
    loads();
    travels();
    no_travels();
    our_loads();
    anything();
    return g_failed;
}

}  // namespace arrivals_test
