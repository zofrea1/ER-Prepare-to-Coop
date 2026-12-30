// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// How a character that another game moves gets from place to place (netwalk.h). The game's own rule (3D4730 and its step in 3D3B10)
// is played here, alone and with ours over it, on a recorded gallop and on made ones.

#include "../src/er/coop/netwalk.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <utility>
#include <vector>

namespace netrate_test {

using namespace coop::netwalk;

struct Told {
    int frame;  // of a game at 60 a second, when it came
    float x, y, z;
};
// Kale on the screen of the game that does not run him, 2026-12-24 (net-A4on, 30.7 to 38.6 s): at each frame that a place came.
const Told kGallop[] = {
    {0, -11.764f, 6.038f, 3.498f}, {6, -11.549f, 5.998f, 3.956f}, {10, -11.531f, 6.006f, 4.395f}, {16, -11.615f, 5.961f, 4.695f},
    {22, -11.761f, 5.923f, 4.941f}, {28, -11.962f, 5.871f, 5.259f}, {34, -12.129f, 5.839f, 5.483f}, {38, -12.299f, 5.842f, 5.720f},
    {44, -12.457f, 5.885f, 5.891f}, {50, -12.562f, 5.936f, 6.055f}, {56, -12.643f, 5.962f, 6.203f}, {62, -12.745f, 6.006f, 6.333f},
    {66, -12.815f, 5.998f, 6.480f}, {72, -12.901f, 6.023f, 6.602f}, {78, -13.175f, 5.962f, 6.889f}, {84, -13.893f, 5.820f, 7.473f},
    {88, -14.710f, 5.817f, 7.957f}, {94, -15.617f, 5.900f, 8.260f}, {100, -16.539f, 5.972f, 8.343f}, {106, -17.445f, 5.859f, 8.250f},
    {112, -18.345f, 5.800f, 7.966f}, {116, -19.204f, 5.798f, 7.547f}, {122, -19.960f, 5.866f, 6.966f}, {128, -20.546f, 5.973f, 6.241f},
    {134, -20.975f, 5.922f, 5.439f}, {140, -21.207f, 5.816f, 4.654f}, {144, -21.224f, 5.816f, 4.624f}, {150, -21.013f, 5.899f, 4.602f},
    {156, -20.477f, 6.131f, 4.261f}, {162, -20.013f, 6.148f, 3.549f}, {166, -19.592f, 6.004f, 3.002f}, {172, -19.001f, 6.049f, 2.492f},
    {178, -18.463f, 6.166f, 2.105f}, {184, -18.068f, 6.210f, 1.816f}, {190, -17.587f, 6.169f, 1.554f}, {194, -17.052f, 6.062f, 1.372f},
    {200, -16.745f, 6.074f, 1.564f}, {206, -16.312f, 6.173f, 1.797f}, {212, -15.820f, 6.211f, 1.789f}, {218, -15.290f, 6.193f, 1.843f},
    {222, -14.737f, 6.092f, 1.997f}, {228, -14.193f, 6.009f, 2.235f}, {234, -13.666f, 6.107f, 2.558f}, {240, -13.238f, 6.208f, 2.897f},
    {244, -12.870f, 6.206f, 3.243f}, {252, -12.526f, 6.121f, 3.692f}, {256, -12.251f, 6.011f, 4.206f}, {262, -12.025f, 6.044f, 4.735f},
    {268, -11.949f, 6.017f, 5.145f}, {273, -12.046f, 6.025f, 5.715f}, {279, -12.278f, 6.046f, 6.111f}, {285, -12.580f, 6.030f, 6.386f},
    {291, -12.936f, 5.994f, 6.709f}, {297, -13.325f, 5.976f, 7.015f}, {301, -13.620f, 5.975f, 7.199f}, {307, -13.855f, 5.922f, 7.339f},
    {313, -14.178f, 5.875f, 7.521f}, {319, -14.453f, 5.841f, 7.655f}, {325, -14.720f, 5.829f, 7.787f}, {329, -14.958f, 5.865f, 7.866f},
    {335, -15.146f, 5.920f, 7.953f}, {341, -15.292f, 5.947f, 8.048f}, {347, -15.445f, 5.990f, 8.118f}, {351, -15.583f, 5.998f, 8.208f},
    {357, -15.718f, 6.012f, 8.278f}, {363, -15.948f, 6.026f, 8.367f}, {369, -16.728f, 5.840f, 8.534f}, {376, -17.685f, 5.816f, 8.617f},
    {380, -18.635f, 5.873f, 8.513f}, {386, -19.514f, 5.978f, 8.193f}, {392, -20.299f, 5.920f, 7.725f}, {398, -20.970f, 5.794f, 7.090f},
    {404, -21.566f, 5.774f, 6.331f}, {408, -22.002f, 5.806f, 5.488f}, {414, -22.237f, 5.921f, 4.572f}, {420, -22.529f, 5.997f, 3.881f},
    {426, -22.622f, 5.895f, 3.009f}, {430, -22.311f, 5.729f, 2.105f}, {438, -21.684f, 5.799f, 1.663f}, {442, -20.936f, 5.991f, 1.255f},
    {450, -20.194f, 6.156f, 0.750f}, {456, -19.530f, 6.061f, 0.424f}, {460, -18.804f, 6.032f, 0.224f}, {466, -18.107f, 6.139f, 0.046f},
    {472, -17.603f, 6.222f, -0.083f},
};

enum class Who { Game, OwnRate, Ours };

struct Seen {
    int jumps = 0, stood = 0, frames = 0;  // stood: although it had not arrived for good
    float longest = 0;                     // m in one frame
};

// The game's walker, its frame, and ours over it.
struct Walker {
    Who who;
    Settings s;
    Frames frames;
    Copy copy;
    Walk w;
    float at[3] = {}, yaw = 0;
    double now = 100;
    bool jumped = false;

    Walker(Who whose, double rate, bool dynamic, float limit) : who(whose) {
        s.own_rate = whose == Who::OwnRate;
        s.dynamic = dynamic;
        s.period = 1 / rate;
        w.limit = limit;
        copy.clear(s);
    }
    void put(float x, float y, float z) { at[0] = w.to[0] = x, at[1] = w.to[1] = y, at[2] = w.to[2] = z; }
    void told(float x, float y, float z, float facing) {
        const float to[3] = {x, y, z}, gap = w.since;
        float way[3];
        for (int i = 0; i < 3; ++i) w.to[i] = to[i], way[i] = to[i] - at[i];
        const double metres = length(way);
        w.at_once = metres >= 0.001 && (gap <= 0 || gap > 2 || metres / gap > w.limit);
        for (int i = 0; i < 3; ++i) w.go[i] = metres < 0.001 ? 0 : w.at_once ? way[i] : way[i] / (gap * static_cast<float>(w.slack));
        const float turn = std::remainder(facing - yaw, 6.2831853f);
        w.facing = facing;
        w.turn_at_once = gap <= 0 || std::fabs(turn) > 1.5707964f;
        w.turn[1] = w.turn_at_once ? turn : turn / gap;
        if (who != Who::Game) copy.place(&w, frames, now, s);
        w.since = 0;
    }
    // One frame. The metres it moved. `every`: the game moves it in every so many frames only, for all of them at once.
    float frame(double dt, int every = 1) {
        const float was[3] = {at[0], at[1], at[2]};
        const float rest[3] = {w.to[0] - at[0], w.to[1] - at[1], w.to[2] - at[2]};
        jumped = w.at_once;
        const double lasts = dt * every;
        if (w.at_once || length(w.go) * lasts > length(rest)) {
            std::copy(w.to, w.to + 3, at);
            std::fill(w.go, w.go + 3, 0.0f);
            w.at_once = false;
        } else {
            for (int i = 0; i < 3; ++i) at[i] += static_cast<float>(w.go[i] * lasts);
        }
        yaw += static_cast<float>(w.turn_at_once ? w.turn[1] : w.turn[1] * lasts);
        if (w.turn_at_once) w.turn[1] = 0, w.turn_at_once = false;
        w.since += static_cast<float>(lasts);
        pass(dt);
        const float d[3] = {at[0] - was[0], at[1] - was[1], at[2] - was[2]};
        return static_cast<float>(length(d));
    }
    // A frame in which the game leaves it out: it does not even count the time.
    void pass(double dt) {
        now += dt;
        frames.frame(now);
    }
};

// How seldom our game moved a teammate's horse while both rode apart (found, 2026-12-24, lerp-ride60: 49 to 123 m off, chr+B4h, at 60
// frames a second): until when, in s, in every 30th frame and in every one by turns. Its label said 135 to 200 ms in that minute.
const double kSaved[] = {1.94,  2.60,  4.58,  5.68,  9.07,  9.78,  12.30, 13.38, 15.86, 19.03, 23.54, 24.25,
                         25.97, 26.72, 30.17, 30.82, 33.04, 36.86, 44.91, 45.63, 46.83, 47.64, 50.00};

// Places as they come: at a time, in s.
struct Place {
    double when;
    float x, y, z;
};

inline Seen play(const std::vector<Place>& places, Who who, double rate, double fps, float limit, bool dynamic = true, bool enemy = true) {
    Walker w(who, rate, dynamic, limit);
    w.w.enemy = enemy;
    w.w.slack = enemy ? 1.1 : 1.05;
    w.put(places[0].x, places[0].y, places[0].z);
    w.w.since = static_cast<float>(1 / rate);
    Seen seen;
    size_t next = 0;
    const double start = places[0].when;
    for (int f = 0; start + f / fps <= places.back().when; ++f) {
        const Place* newest = nullptr;  // (only the newest one is kept: page +20h)
        for (; next < places.size() && places[next].when <= start + f / fps + 1e-6; ++next) newest = &places[next];
        if (newest) w.told(newest->x, newest->y, newest->z, 0);
        const float moved = w.frame(1 / fps);
        if (f < fps / 2) continue;  // (the start: its margin and its speed are not known yet)
        ++seen.frames;
        seen.jumps += w.jumped;
        seen.stood += moved < 0.0005f;
        seen.longest = std::max(seen.longest, moved);
    }
    return seen;
}

inline std::vector<Place> gallop() {
    std::vector<Place> v;
    for (const Told& t : kGallop) v.push_back({t.frame / 60.0, t.x, t.y, t.z});
    return v;
}
// The same way told `rate` times a second, each place up to `late` s late, as they come (never one before an older one).
inline std::vector<Place> gallop_at(double rate, double late, unsigned seed) {
    const std::vector<Place> told = gallop();
    std::mt19937 dice(seed);
    std::uniform_real_distribution<double> by(0, late);
    std::vector<Place> v;
    size_t i = 0;
    for (double t = 0; t <= told.back().when; t += 1 / rate) {
        while (i + 2 < told.size() && told[i + 1].when <= t) ++i;
        const Place &a = told[i], &b = told[i + 1];
        const float k = static_cast<float>(std::min(1.0, (t - a.when) / (b.when - a.when)));
        const double when = std::max(t + by(dice), v.empty() ? 0.0 : v.back().when);
        v.push_back({when, a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k});
    }
    return v;
}

inline int run() {
    int wrong = 0;
    const auto must = [&wrong](bool good, const char* what) {
        if (!good) ++wrong, std::printf("  NOT: %s\n", what);
    };
    const auto say = [](const char* what, const Seen& s) {
        std::printf("  %-52s %d jumps, %d of %d frames stood, longest step %.2f m\n", what, s.jumps, s.stood, s.frames, s.longest);
    };
    // The recorded gallop, as it came.
    {
        const Seen game = play(gallop(), Who::Game, 12, 60, 16), own = play(gallop(), Who::OwnRate, 12, 60, 16);
        std::printf("\n");
        say("recorded gallop, the game", game);
        say("recorded gallop, the game's rate with our jump test", own);
        must(game.jumps == 7, "the game's own rule jumps where the game has jumped: seven times");
        must(own.jumps == 0, "no jump in the recorded gallop at the game's own rate");
        must(own.longest < 0.28f, "such a way gets the usual time: 13 m/s, not 18");
        for (const bool dynamic : {true, false}) {
            const Seen ours = play(gallop(), Who::Ours, 60, 60, 16, dynamic);
            say("recorded gallop, ours (a slow sender)", ours);
            must(ours.jumps == 0, "no jump in the recorded gallop with ours");
        }
    }
    // The same way at 60 a second, unevenly, at every frame rate; at 32 and 20 a second (a slow game, a round of many enemies).
    for (const double fps : {30.0, 60.0, 240.0}) {
        for (const double rate : {60.0, 32.0, 20.0}) {
            Seen game, ours;
            for (unsigned seed = 1; seed <= 20; ++seed) {
                const std::vector<Place> places = gallop_at(rate, 0.020, seed);
                const Seen a = play(places, Who::Game, rate, fps, 16), b = play(places, Who::Ours, 60, fps, 16);
                for (const auto& [sum, one] : {std::pair<Seen*, const Seen*>{&game, &a}, {&ours, &b}}) {
                    sum->jumps += one->jumps, sum->stood += one->stood, sum->frames += one->frames;
                    sum->longest = std::max(sum->longest, one->longest);
                }
            }
            char what[80];
            std::snprintf(what, sizeof(what), "%.0f a second, 0 to 20 ms late, %.0f FPS, the game", rate, fps);
            say(what, game);
            std::snprintf(what, sizeof(what), "%.0f a second, 0 to 20 ms late, %.0f FPS, ours", rate, fps);
            say(what, ours);
            must(ours.jumps == 0, "no jump with places that come unevenly");
            must(ours.stood * 50 <= ours.frames, "it hardly ever stands on its way");
        }
    }
    // A player who falls and lands (net-D, 2026-12-24, 19.46 s: 1.37 m in the 67 ms since the last place, 20.5 m/s, over their 20).
    {
        const auto fall = [](const std::vector<int>& gaps) {  // in frames, over and over
            std::vector<Place> v;
            size_t n = 0;
            for (int f = 0; f < 300; f += gaps[n++ % gaps.size()]) {
                const double t = std::max(0.0, f / 60.0 - 1);
                v.push_back({f / 60.0, static_cast<float>(3 * f / 60.0), static_cast<float>(-std::min(18.0, 10 * t * t)), 0});
            }
            return v;
        };
        const std::vector<int> theirs = {5, 5, 4, 6}, fast = {1, 1, 2, 1, 1, 3};
        const Seen game = play(fall(theirs), Who::Game, 12, 60, 20, true, false), own = play(fall(theirs), Who::OwnRate, 12, 60, 20, true, false);
        const Seen ours = play(fall(fast), Who::Ours, 60, 60, 20, true, false);
        say("a player falls 18 m, the game", game);
        say("a player falls 18 m, the game's rate with our test", own);
        say("a player falls 18 m, ours", ours);
        must(game.jumps > 0, "the game puts down a player who falls fast");
        must(own.jumps == 0 && ours.jumps == 0, "a fall is no jump");
    }
    // A warp is still a jump: while it walks, and after it stood. And one jump does not hide the next.
    for (const Who who : {Who::OwnRate, Who::Ours}) {
        std::vector<Place> v;
        const double rate = who == Who::Ours ? 60 : 12;
        float x = 0;
        for (int i = 0; i < 6 * rate; ++i) {
            x += static_cast<float>(5 / rate);
            if (i == 2 * static_cast<int>(rate) || i == 4 * static_cast<int>(rate)) x += 6;
            if (i == 2 * static_cast<int>(rate) + 1) x += 2.5f;
            v.push_back({i / rate, x, 0, 0});
        }
        const Seen s = play(v, who, rate, 60, 16);
        must(s.jumps == 3, "three warps are three jumps, also the short one right after the first");
    }
    // Its game moves it only every 5th or 30th frame (chr+B4h, out of that game's picture). It is told when it has moved, and four
    // times a second. It walks in between, later but without a dash.
    // (60 of ours: the 30th at 30 a second, told three times in between. There the first long step may be a jump.)
    for (const int every : {5, 30, 60}) {
        const float speed = every == 60 ? 2.0f : 4.0f;
        Walker w(Who::Ours, 60, true, 16);
        w.w.since = 1 / 60.0f;
        float told = -1, longest = 0;
        int jumps = 0, last = 0;
        for (int f = 0; f < 900; ++f) {
            const float x = static_cast<float>(f / every * every) * speed / 60;
            if (x != told || f - last >= 15) w.told(x, 0, 0, 0), told = x, last = f;
            const float moved = w.frame(1 / 60.0);
            jumps += f > 0 && w.jumped;  // (from its first long step on)
            if (f < 180) continue;
            longest = std::max(longest, moved);
        }
        std::printf("  moved every %d frames by its game, %.0f m/s: %d jumps, longest step %.3f m\n", every, speed, jumps, longest);
        must(jumps <= (every == 60 ? 1 : 0) && longest < (every == 5 ? 0.09f : 0.2f), "who is moved seldom by its game walks");
    }
    // OUR game moves it in every 30th frame (every 5th) while it is out of our picture. Its places come as evenly as ever: the margin
    // stays, and back in the picture it is where it belongs at once.
    for (const int seldom : {30, 5, 2}) {
        for (const double fps : {60.0, 30.0, 144.0}) {
            Walker w(Who::Ours, 60, true, 30);
            w.w.since = 1 / 60.0f;
            std::mt19937 dice(7);
            std::uniform_real_distribution<double> by(0, 0.004);
            double most = 0, behind = 0, longest = 0, x = 0, told = -1;
            int jumps = 0, part = 0;
            bool back = false;  // no place has come since it is in the picture again
            for (int f = 0; f / fps < 50; ++f) {
                const double t = f / fps;
                while (t >= kSaved[part] && part < 22) ++part, back = part % 2 != 0;
                const int every = part % 2 ? 1 : seldom;
                for (double at = told < 0 ? 0 : told + 1 / 60.0; at + by(dice) <= t; at += 1 / 60.0) told = at, x = 14 * at;
                if (f % every) {
                    w.pass(1 / fps);
                    continue;
                }
                w.w.every = every;
                const bool news = static_cast<float>(x) != w.w.to[0], first = back && news;
                if (news) w.told(static_cast<float>(x), 0, 0, 0), back = false;
                const float moved = w.frame(1 / fps, every);
                if (t < 1) continue;
                most = std::max(most, w.copy.smoothing());
                jumps += w.jumped && !(first && seldom >= kSeldomLooked);
                if (every > 1 || back || first) continue;  // (put there before it is seen)
                longest = std::max(longest, moved * fps);
                behind = std::max(behind, 14 * t - w.at[0]);
            }
            std::printf("  our game moves it every %d frames by turns, %.0f FPS: margin %.0f ms at most, %d jumps; in the picture %.2f m behind, %.0f m/s at most\n",
                        seldom, fps, most * 1000, jumps, behind, longest);
            must(most < 0.034, "how seldom we look is no late place");
            must(jumps == 0, "and no jump, but for the first place in the picture");
            must(behind < 14 * 0.075 && longest < 14 * 1.35, "back in the picture it is where it belongs");
        }
    }
    // A patrol that its runner does not see either: a place each 0.5 s. We turn to it at any time in between. It is put only while it
    // has just come into the picture, else it walks there.
    {
        float longest = 0;
        int put = 0;
        for (int turn = 0; turn < 30; ++turn) {
            Walker w(Who::Ours, 60, true, 16);
            w.w.since = 1 / 60.0f;
            for (int f = 0; f < 400; ++f) {
                const int seen_at = 240 + turn, every = f < seen_at ? 30 : 1;
                const bool looks = f % every == 0;
                if (looks && f % 30 == 0) {
                    w.w.every = every;
                    w.w.seen = std::max(0, f - seen_at) / 60.0;
                    w.told(1.5f * f / 60, 0, 0, 0);
                }
                const float moved = looks ? w.frame(1 / 60.0, every) : (w.pass(1 / 60.0), 0.0f);
                if (f <= seen_at + 6) continue;
                longest = std::max(longest, moved);
                put += w.jumped;
            }
        }
        std::printf("  a patrol told twice a second, we turn to it: longest step in the picture %.3f m, put there %d times\n", longest, put);
        must(put == 0 && longest < 0.05f, "in full view it walks");
    }
    // Another friend takes it over while we do not look, and that one's first place is the first in the picture: put there, and it goes
    // on from there, without a step back.
    {
        Walker w(Who::Ours, 60, true, 16);
        w.w.since = 1 / 60.0f;
        w.copy.runner(1);
        float back = 0;
        for (int f = 0; f < 300; ++f) {
            const int every = f < 241 ? 30 : 1;
            if (f % every) {
                w.pass(1 / 60.0);
                continue;
            }
            if (f == 241) w.copy.runner(2);
            w.w.every = every;
            w.told(4.0f * f / 60 - (f < 241 ? 0 : 0.4f), 0, 0, 0);
            const float was = w.at[0];
            w.frame(1 / 60.0, every);
            if (f > 241) back = std::min(back, w.at[0] - was);
            if (f == 241) must(std::fabs(w.at[0] - w.w.to[0]) < 0.001f && std::fabs(w.at[0] - (4.0f * f / 60 - 0.4f)) < 0.001f, "put where the new runner has it");
        }
        std::printf("  a new runner as it comes into the picture: %.3f m back at most\n", -back);
        must(back > -0.001f, "and no step back after it");
    }
    // Who stands is told four times a second, and warps at any time in between: that is a jump, a short one too. Then it stands and
    // warps once more. And who starts to walk or to run out of standing does not jump.
    for (const float metres : {1.5f, 2.0f, 3.0f, 3.9f, 6.0f}) {
        int jumps = 0, wanted = 0;
        for (const double fps : {30.0, 60.0, 240.0}) {
            for (int phase = 0; phase < 15; ++phase) {
                std::vector<Place> v;
                double last = -1;
                float x = 0, told = -1;
                for (int f = 0; f < 420; ++f) {
                    if (f < 60) x += 4 / 60.0f;  // walks, stands for two seconds, warps, stands, warps
                    if (f == 180 + phase || f == 300 + phase) x += metres;
                    if (x != told || f / 60.0 - last >= 0.25 - 1e-6) v.push_back({f / 60.0, x, 0, 0}), told = x, last = f / 60.0;
                }
                jumps += play(v, Who::Ours, 60, fps, 16).jumps;
                wanted += 2;
            }
        }
        std::printf("  out of standing, a warp of %.1f m: %d of %d are jumps\n", metres, jumps, wanted);
        must(jumps == wanted, "a warp out of standing is a jump");
    }
    for (const float speed : {2.0f, 5.0f, 12.0f}) {
        Seen all;
        for (int phase = 0; phase < 15; ++phase) {
            std::vector<Place> v;
            double last = -1;
            float x = 0, told = -1;
            for (int f = 0; f < 300; ++f) {
                if (f >= 120 + phase) x += speed / 60;
                if (x != told || f / 60.0 - last >= 0.25 - 1e-6) v.push_back({f / 60.0, x, 0, 0}), told = x, last = f / 60.0;
            }
            const Seen s = play(v, Who::Ours, 60, 60, 16);
            all.jumps += s.jumps, all.longest = std::max(all.longest, s.longest);
        }
        std::printf("  out of standing, off at %.0f m/s: %d jumps, longest step %.3f m\n", speed, all.jumps, all.longest);
        must(all.jumps == 0 && all.longest < speed / 60 * 1.6f, "who starts to walk out of standing walks");
    }
    // Who stands is told four times a second. Its first step is not stretched over that time.
    {
        Walker w(Who::Ours, 60, true, 16);
        w.w.since = 1 / 60.0f;
        float x = 0;
        for (int f = 0; f < 300; ++f) {
            const bool walks = f < 60 || f >= 247;
            if (walks) x += 5 / 60.0f;
            if (walks || f % 15 == 0) w.told(x, 0, 0, 0);
            w.frame(1 / 60.0);
        }
        must(x - w.at[0] < 0.75f, "after standing it keeps up again");
        must(w.copy.smoothing() < 0.08, "standing teaches no margin");
    }
    // Another game takes it over: it had it 0.5 m behind. Ours walks on, never back, and is with the new one a second later.
    {
        Walker w(Who::Ours, 60, true, 16);
        const float speed[3] = {4, 0, 0};
        w.copy.leaves_us(speed, w.s);
        std::copy(speed, speed + 3, w.w.go);
        w.w.to[0] = static_cast<float>(4 * kCoast);
        float x = -0.5f, back = 0, longest = 0;
        for (int f = 0; f < 90; ++f) {
            x += 4 / 60.0f;
            if (f >= 4) w.told(x, 0, 0, 0);
            const float was = w.at[0];
            w.frame(1 / 60.0);
            back = std::min(back, w.at[0] - was);
            longest = std::max(longest, w.at[0] - was);
        }
        std::printf("  a change of runner, 0.5 m apart: %.3f m back at most, longest step %.3f m, %.2f m behind at last\n", -back, longest, x - w.at[0]);
        must(back > -0.001f, "it does not walk back to the new runner's place");
        must(longest < 0.14f, "nor jump");
        must(std::fabs(x - w.at[0]) < 0.45f, "and it is where the new runner has it soon");
    }
    // Whose word holds, and the packet without the old runner's places.
    {
        Runners r;
        must(r.takes(7, 1, 0) && r.takes(7, 1, 1) && r.changes(7) == 0, "one runner is no change");
        must(r.takes(7, 2, 2) && r.changes(7) == 1, "another one is");
        must(!r.takes(7, 1, 2.1) && r.takes(7, 2, 2.2) && r.changes(7) == 1, "the old one's late places are not taken");
        must(r.takes(7, 1, 3) && r.changes(7) == 2, "it may take it back");
        uint8_t p[128] = {3};
        int size = 1;
        for (int i = 0; i < 3; ++i) {
            const bool on = i == 1;
            p[size] = static_cast<uint8_t>(10 + i);
            p[size + kNameBytes + 8] = p[size + kNameBytes + 9] = on ? 0 : 0xFF;
            size += kNameBytes + kPlaceBytes + (on ? kOnBytes : 0);
        }
        int out = 0;
        const int left = filter(p, size, [](uint64_t who) { return who != 11; }, &out);
        must(out == 1 && p[0] == 2 && left == 1 + 2 * (kNameBytes + kPlaceBytes) && p[1] == 10 && p[1 + kNameBytes + kPlaceBytes] == 12,
             "one place is taken out of a packet whole");
        uint8_t bad[8] = {2, 1, 1};
        out = 0;
        must(filter(bad, 8, [](uint64_t) { return false; }, &out) == 8 && bad[0] == 2 && !out, "a short packet stays as it is");
    }
    return wrong;
}

}  // namespace netrate_test
