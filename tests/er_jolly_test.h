// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Two who make The Ring or Ring of Miquella side by side (src/er/coop/jolly.h): two games look on, each at its own player and at the
// other's character, which it sees a little later.

#include "../src/er/coop/jolly.h"

#include <cstdio>
#include <random>

namespace jolly_test {
using coop::jolly::Together;
using Said = Together::Said;

inline int g_bad = 0;
inline void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_bad < 10) std::printf("  line %d: %s\n", line, what);
}
#define JOLLY(x) check((x), #x, __LINE__)

constexpr double kFrame = 1.0 / 60;
constexpr int kRing = coop::jolly::kTheRing, kMiquella = coop::jolly::kRingOfMiquella;
constexpr int kWave = 7, kRest = 92;  // GestureParam: two of the others
constexpr float kLasts = 2.5f;        // a gesture's first motion

struct Body {  // what the time act notes of somebody
    int gesture = coop::jolly::kNoGesture;
    double since = -100;
    int motion(double now) const {
        if (gesture < 0) return 0;
        const double t = now - since;
        const bool held = gesture == kRest || gesture == kRing;  // (as c0000's files have it: 81081 is there, 81101 is not)
        return t < 0 ? 0 : t < kLasts ? 80000 + gesture * 10 : held ? 80001 + gesture * 10 : 0;
    }
    void makes(int g, double now) {
        gesture = g;
        since = now;
    }
};
// What gesture_of finds in this frame. `gaps`: in every fifth one the game notes no motion.
inline int seen_of(const Body& b, double now, bool gaps) {
    return gaps && static_cast<int>(now * 60) % 5 == 0 ? coop::jolly::kNotNoted : coop::jolly::begins(b.motion(now));
}
inline bool g_heals = false;  // both have a healing of this kind running
struct Game {
    Together together;
    int thanks = 0, warmth = 0;
    uint64_t with = 0;
    void frame(double now, const Body& me, const std::vector<Together::Seen>& others, bool gaps = false) {
        const int g = seen_of(me, now, gaps);
        uint64_t who = 0;
        switch (together.tick(now, g, static_cast<float>(now - me.since), others, &who, [] { return g_heals; })) {
            case Said::Warmth: ++warmth; [[fallthrough]];
            case Said::Thanks: ++thanks, with = who; break;
            case Said::Nothing: break;
        }
    }
};

struct Pair {
    Body body[2];
    Game game[2];
    double now = 1000, late = 0.15;
    float metres = 3;
    bool there = true, gaps = false;
    void run(double seconds) {
        for (const double end = now + seconds; now < end; now += kFrame) {
            for (int i : {0, 1}) {
                const Body& other = body[1 - i];
                std::vector<Together::Seen> seen;
                if (there) seen.push_back({uint64_t(2 - i), seen_of(other, now - late, gaps), static_cast<float>(now - late - other.since), metres});
                game[i].frame(now, body[i], seen, gaps);
            }
        }
    }
    bool both(int thanks, int warmth) const {
        for (const Game& g : game) {
            if (g.thanks != thanks || g.warmth != warmth) return false;
        }
        return true;
    }
};

inline int run() {  // how many failed
    using coop::jolly::begins;
    JOLLY(begins(81080) == kRing && begins(81100) == kMiquella && begins(1081080) == kRing);
    JOLLY(begins(80070) == kWave && begins(80920) == kRest && begins(81150) == 115 && begins(1080070) == kWave);
    for (const int other : {-1, 0, 80071, 80922, 79990, 82000, 20000, 43000}) JOLLY(begins(other) == coop::jolly::kNoGesture);

    {  // who is given a gesture: who has neither the early edition's nor the other, and whose mark does not wait already
        static uint32_t on = 0;
        const auto is = [](uint32_t flag) { return flag == on; };
        for (const auto& h : coop::jolly::kHints) {
            on = 0;
            JOLLY(coop::jolly::lacks(h, is));
            for (const uint32_t flag : {h.early, h.has, h.won}) {
                on = flag;
                JOLLY(!coop::jolly::lacks(h, is));
            }
            on = 60849;  // (the other one's)
            JOLLY(coop::jolly::lacks(h, is));
        }
    }
    {  // one a second after the other: both are warmed, once, however long the gesture is held
        Pair p;
        p.run(1);
        p.body[0].makes(kRing, p.now);
        p.run(1);
        JOLLY(p.both(0, 0));
        p.body[1].makes(kRing, p.now);
        p.run(60);
        JOLLY(p.both(1, 1) && p.game[0].with == 2 && p.game[1].with == 1);
        // Again: the line, no warmth, and after a quarter of an hour the warmth.
        for (const int warm : {1, 1, 2}) {
            if (warm == 2) p.run(900);
            const int before = p.game[0].thanks;
            for (int i : {0, 1}) p.body[i].makes(kMiquella, p.now);
            p.run(10);
            JOLLY(p.both(before + 1, warm));
        }
    }
    {  // on the move, with frames in which the game notes no motion: one gesture stays one
        Pair p;
        p.gaps = true;
        for (int before : {0, 1, 2}) {
            for (int i : {0, 1}) p.body[i].makes((before + i) % 2 ? kRing : kMiquella, p.now);
            p.run(10);
            JOLLY(p.both(before + 1, 1));
        }
    }
    {  // healed already, perhaps by something stronger: the line alone, and the next one warms at once
        Pair p;
        for (const bool heals : {true, true, false}) {
            g_heals = heals;
            const int before = p.game[0].thanks;
            for (int i : {0, 1}) p.body[i].makes(kRing, p.now);
            p.run(10);
            JOLLY(p.both(before + 1, heals ? 0 : 1));
        }
    }
    for (const float metres : {-1.0f, 10.5f, 9.5f}) {
        Pair p;
        p.metres = metres;
        for (int i : {0, 1}) p.body[i].makes(kMiquella, p.now);
        p.run(10);
        JOLLY(p.both(metres == 9.5f, metres == 9.5f));
    }
    // Each of the two with each, and every other gesture with every one of these: only the two count, and in any pairing.
    for (int mine = 0; mine <= 116; ++mine) {
        for (const int theirs : {kRing, kMiquella, kWave, mine}) {
            Pair p;
            p.body[0].makes(mine, p.now);
            p.run(0.5);
            p.body[1].makes(theirs, p.now);
            p.run(8);
            const int both = (mine == kRing || mine == kMiquella) && (theirs == kRing || theirs == kMiquella);
            JOLLY(p.both(both, both));
        }
    }
    {  // another gesture in between takes nothing away
        Pair p;
        p.body[0].makes(kMiquella, p.now);
        p.run(1);
        p.body[0].makes(kWave, p.now);
        p.run(1);
        p.body[1].makes(kRing, p.now);
        p.run(5);
        JOLLY(p.both(1, 1));
    }
    {  // too late, nobody there, one alone
        Pair p;
        p.body[0].makes(kRing, p.now);
        p.run(3.3);
        p.body[1].makes(kRing, p.now);
        p.run(10);
        p.body[0].makes(kMiquella, p.now);
        p.run(10);
        p.there = false;
        for (int i : {0, 1}) p.body[i].makes(kRing, p.now);
        p.run(10);
        JOLLY(p.both(0, 0));
    }
    {  // broken off by the same one: begun anew, and that one counts
        Pair p;
        for (int n = 0; n < 5; ++n) {
            p.body[0].makes(kRing, p.now);
            p.run(1);
        }
        p.body[1].makes(kRing, p.now);
        p.run(5);
        JOLLY(p.both(1, 1));
    }
    {  // three at once: one line for us, not one for each
        Game g;
        Body b;
        b.makes(kRing, 1000);
        for (double now = 1000; now < 1005; now += kFrame) {
            const Together::Seen one{2, coop::jolly::begins(b.motion(now)), static_cast<float>(now - b.since), 2};
            Together::Seen other = one;
            other.id = 3;
            g.frame(now, b, {one, other});
        }
        JOLLY(g.thanks == 1 && g.warmth == 1);
    }
    {  // a load between the two
        Pair p;
        p.body[0].makes(kRing, p.now);
        p.run(1);
        for (Game& g : p.game) g.together.rest();
        p.body[0].gesture = coop::jolly::kNoGesture;
        p.body[1].makes(kRing, p.now);
        p.run(5);
        JOLLY(p.both(0, 0));
    }
    // At random: never without both, and both games say the same but at the edge of the three seconds.
    std::mt19937 random(20261225);
    int yes = 0, no = 0;
    for (int n = 0; n < 3000; ++n) {
        Pair p;
        const double apart = random() % 600 / 100.0;
        const int mine = random() % 3 ? kRing : kRest;
        p.late = random() % 40 / 100.0;
        p.body[0].makes(mine, p.now);
        p.run(apart);
        p.body[1].makes(random() % 2 ? kRing : kMiquella, p.now);
        p.run(6);
        const bool same = mine == kRing;
        if (!same || apart > 3.4) {  // (between: the one who was second saw the other begin later than it was)
            JOLLY(p.both(0, 0));
            ++no;
        } else if (apart < 2.5) {
            JOLLY(p.both(1, 1));
            ++yes;
        }
    }
    JOLLY(yes > 500 && no > 500);
    std::printf("Jolly cooperation: %d pairs warmed, %d not\n", yes, no);
    return g_bad;
}
#undef JOLLY

}  // namespace jolly_test
