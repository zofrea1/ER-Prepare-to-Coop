// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.

// Elden Ring: two and more players on one point (src\er\coop\samespot.h), played with one game for each of them. Every game
// moves its own player and the friends' copies out of one another as the game does it, and hears late where the friends are.
//
// The bodies are a model with the numbers of four recorded rounds (2026-12-28, both games of each): 0.85 m from axis to axis at
// rest; pushed at 4.58 a second of the depth, along the line between the axes; within 8 mm along the world's +x, at 2.2 m/s; a copy
// 0.135 s behind its player. The rounds are played first, without the rule: they have to come out as recorded.
// Not shown here: that the game's own bodies do as the model does.

#include "../../src/er/coop/samespot.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>
#include <string>
#include <vector>

namespace {

namespace spot = coop::samespot;

constexpr double kApart = 0.85, kRate = 4.58, kCore = 0.008, kCoreSpeed = 2.2;

int g_checks = 0, g_failed = 0;
void check(bool ok, const std::string& what, double got) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    if (g_failed <= 40) std::printf("FAILED  %s (%.3f)\n", what.c_str(), got);
}

struct Spot {
    double x = 0, z = 0;
};
double between(Spot a, Spot b) { return std::hypot(a.x - b.x, a.z - b.z); }

struct Body {
    uint64_t id;
    Spot at;
};
// Out of all of `from` at once: the least speed that does for each.
Spot pushed(const Body& me, const std::vector<Body>& from, bool rule) {
    Spot v;
    for (int pass = 0; pass < 24; ++pass) {
        for (const Body& o : from) {
            const double dx = me.at.x - o.at.x, dz = me.at.z - o.at.z, d = std::hypot(dx, dz);
            if (d >= kApart) continue;
            const bool none = std::fabs(dx) < kCore && std::fabs(dz) < kCore;
            double nx = none ? 1 : dx / d, nz = none ? 0 : dz / d;
            if (rule) {
                const spot::Way w = spot::way(me.id, o.id, static_cast<float>(dx), 0, static_cast<float>(dz));
                if (w.x != 0 || w.z != 0) nx = w.x, nz = w.z;
            }
            const double lacks = (none ? kCoreSpeed : kRate * (kApart - d)) - (v.x * nx + v.z * nz);
            if (lacks > 0) v.x += nx * lacks, v.z += nz * lacks;
        }
    }
    return v;
}

struct Copy {
    bool here = false;
    double from = 0;  // it is in this game from then on
    Spot at, to, go;
    spot::Slide slide;
};
struct Told {
    double at;
    int who;
    Spot where;
};
struct Game {
    Spot own;
    double from = 0;
    std::vector<Copy> copies;
    std::deque<Told> wire;
};
struct Play {
    int players = 2;
    double fps = 60;
    double delay = 0.058, period = 1.0 / 30;  // of a place on its way, and between two of them: with the walk to it 0.135 s behind, as recorded
    double spread = 0;       // they are set down so far from one point, at most
    double aside = 0;        // the second one is set down exactly so far from the first one, to any side
    double later = 0;        // the second one's game sees the first one so much later than the other way round (below 0: sooner)
    double any_later = 0;    // ... or anything up to this, for each of them
    double seconds = 12;
    bool rule = true, slides = true;  // the way by the Steam ids; and the end of a slide that has begun all the same
    double wall = 11.887;    // the wall of the recorded place, m from the grace; nobody gets beyond it
    double room_x = 1e9, room_z = 1e9;  // the room to both sides
};
struct Result {
    double speed = 0;  // the fastest one's in the last second, m/s
    double least = 9;  // the least distance of two at the end
    double way = 0;    // the longest way of one
    double trembles = 0;  // the most that one still moves about in the last two seconds, m
    bool ever = false;    // was one not pushed for a moment, at any time
    int lets = 0;         // frames of the last four seconds in which one was not pushed by a friend
    double slide = 0, behind = 0;  // in the second second: the first one's speed, and how far the copy is behind
};

Spot kept(const Play& p, Spot s) {
    return {(std::max)(-p.room_x, (std::min)({s.x, p.wall, p.room_x})), (std::max)(-p.room_z, (std::min)(s.z, p.room_z))};
}

Result play(const Play& p, std::mt19937& dice) {
    const auto any = [&](double a, double b) { return a < b ? std::uniform_real_distribution<double>(a, b)(dice) : a; };
    const int n = p.players;
    const double frame = 1 / p.fps;
    std::vector<Game> games(n);
    std::vector<Spot> start(n), before(n);
    std::vector<uint64_t> ids(n);
    for (int i = 0; i < n; ++i) {
        ids[i] = 76561197960265728ull + std::uniform_int_distribution<uint32_t>(1, 2000000000)(dice);
        games[i].own = start[i] = {any(-p.spread, p.spread), any(-p.spread, p.spread)};
        games[i].copies.resize(n);
        for (int j = 0; j < n; ++j) games[i].copies[j].from = 0.5 + any(0, p.any_later) + (i == 1 ? (std::max)(p.later, 0.0) : (std::max)(-p.later, 0.0));
    }
    if (p.aside > 0) {
        const double turn = any(0, 6.283185307179586);
        games[1].own = start[1] = {start[0].x + p.aside * std::cos(turn), start[0].z + p.aside * std::sin(turn)};
    }
    double send = 0;
    Result r;
    Spot one;
    double gap = 0;
    int gaps = 0;
    std::vector<Spot> low(n, {1e9, 1e9}), high(n, {-1e9, -1e9});
    const int frames = static_cast<int>(p.seconds * p.fps), second = static_cast<int>(p.fps);
    for (int f = 0; f < frames; ++f) {
        const double now = f * frame;
        if (f == frames - second) {
            for (int i = 0; i < n; ++i) before[i] = games[i].own;
        }
        if (now >= send) {
            send += p.period;
            for (int i = 0; i < n; ++i) {
                for (int j = 0; j < n; ++j) {
                    if (i != j) games[j].wire.push_back({now + p.delay, i, games[i].own});
                }
            }
        }
        for (int i = 0; i < n; ++i) {
            Game& g = games[i];
            while (!g.wire.empty() && g.wire.front().at <= now) {
                const Told t = g.wire.front();
                g.wire.pop_front();
                Copy& c = g.copies[t.who];
                if (!c.here && now >= c.from) c.at = t.where, c.here = true;
                c.to = t.where;
                c.go = {(t.where.x - c.at.x) / (p.period * 1.05), (t.where.z - c.at.z) / (p.period * 1.05)};
            }
            const Body own{ids[i], g.own};
            std::vector<Body> others;
            std::vector<Body> push;
            for (int j = 0; j < n; ++j) {
                Copy& c = g.copies[j];
                if (!c.here) continue;
                others.push_back({ids[j], c.at});
                const bool lets = p.slides && c.slide.frame(ids[i], ids[j], static_cast<float>(g.own.x), static_cast<float>(g.own.z),
                                                            static_cast<float>(between(g.own, c.at)), 0, 0, now);
                r.lets += lets && f >= frames - 4 * second;
                r.ever = r.ever || lets;
                if (!lets) push.push_back(others.back());
            }
            const Spot v = pushed(own, push, p.rule);
            for (int j = 0; j < n; ++j) {
                Copy& c = g.copies[j];
                if (!c.here) continue;
                std::vector<Body> rest{own};
                for (const Body& o : others) {
                    if (o.id != ids[j]) rest.push_back(o);
                }
                const Spot w = pushed({ids[j], c.at}, rest, p.rule);
                if (std::hypot(c.go.x, c.go.z) * frame >= between(c.at, c.to)) c.at = c.to;
                else c.at.x += c.go.x * frame, c.at.z += c.go.z * frame;
                c.at = kept(p, {c.at.x + w.x * frame, c.at.z + w.z * frame});
            }
            g.own = kept(p, {g.own.x + v.x * frame, g.own.z + v.z * frame});
        }
        for (int i = 0; i < n && f >= frames - 2 * second; ++i) {
            const Spot at = games[i].own;
            low[i] = {(std::min)(low[i].x, at.x), (std::min)(low[i].z, at.z)}, high[i] = {(std::max)(high[i].x, at.x), (std::max)(high[i].z, at.z)};
        }
        if (f == second * 3 / 2) one = games[0].own;
        if (f > second * 3 / 2 && f <= second * 5 / 2) gap += between(games[0].own, games[0].copies[1].at), ++gaps;
        if (f == second * 5 / 2) r.slide = between(one, games[0].own);
    }
    r.behind = gaps ? gap / gaps : 0;
    for (int i = 0; i < n; ++i) {
        r.speed = (std::max)(r.speed, between(before[i], games[i].own));
        r.way = (std::max)(r.way, between(start[i], games[i].own));
        r.trembles = (std::max)(r.trembles, between(low[i], high[i]));
        for (int j = 0; j < i; ++j) r.least = (std::min)(r.least, between(games[i].own, games[j].own));
    }
    return r;
}

// The recorded rounds: how much later the second game saw the first one there (its clock 0.15 s ahead of the other's).
void recorded() {
    std::mt19937 dice(5);
    struct {
        const char* name;
        double later, speed, behind;  // m/s and m, as recorded
    } const rounds[] = {{"pum1", -0.02, 2.41, 0.324}, {"pum2", 0.015, 2.41, 0.325}, {"pun1", -0.03, 2.43, 0.324}, {"pun2", 0.01, 2.42, 0.324}};
    for (const auto& r : rounds) {
        Play p;
        p.later = r.later, p.rule = p.slides = false;
        const Result was = play(p, dice);
        p.rule = p.slides = true;
        const Result is = play(p, dice);
        const std::string name = std::string("round ") + r.name;
        check(std::fabs(was.slide / r.speed - 1) < 0.06, name + ": slides as fast as recorded", was.slide);
        check(std::fabs(was.behind / r.behind - 1) < 0.10, name + ": the copy is as far behind as recorded", was.behind);
        check(was.way > 11.8, name + ": as far as recorded, to the wall", was.way);
        check(is.speed < 0.01 && is.least > kApart - 0.02, name + ": with the rule they rest beside each other", is.least);
        check(is.way < 0.6, name + ": ... and go no more than half the way each", is.way);
        std::printf("%s: recorded %.2f m/s, %.3f m behind, 11.9 m; model %.2f, %.3f, %.1f; with the rule %.2f m each, %.3f m apart\n", r.name, r.speed,
                    r.behind, was.slide, was.behind, was.way, is.way, is.least);
    }
}

// Many arrivals on one point: with the rule they always come to rest beside each other.
void arrivals() {
    std::mt19937 dice(11);
    constexpr int kTimes = 60;
    int ran = 0;
    for (const int players : {2, 3, 6}) {
        for (const double fps : {30.0, 60.0, 144.0}) {
            for (const int ms : {0, 50, 100, 200}) {
                for (const double spread : {0.0, 0.004, 0.012, 0.03}) {
                    for (const double later : {0.05, 1.5}) {
                        int runs[2] = {};
                        double fastest[2] = {}, way[2] = {}, least = 9;
                        for (int t = 0; t < kTimes / players; ++t) {
                            for (const bool rule : {false, true}) {
                                Play p;
                                p.players = players, p.fps = fps, p.delay = ms / 1000.0, p.spread = spread, p.any_later = later, p.rule = p.slides = rule, p.wall = 1e9;
                                p.seconds = 8;
                                const Result r = play(p, dice);
                                runs[rule] += r.speed > 0.05;
                                fastest[rule] = (std::max)(fastest[rule], r.speed);
                                way[rule] = (std::max)(way[rule], r.way);
                                if (!rule) continue;
                                least = (std::min)(least, r.least);
                                const std::string name = std::to_string(players) + " players, " + std::to_string(ms) + " ms, " +
                                                         std::to_string(static_cast<int>(fps)) + " FPS, " + std::to_string(spread * 1000) + " mm, " + std::to_string(later) + " s";
                                check(r.speed < 0.02, name + ": they come to rest", r.speed);
                                check(r.least > 0.8, name + ": beside each other", r.least);
                            }
                        }
                        ran += runs[0];
                        if (fps == 60) {
                            std::printf("%d players, %3d ms, within %2.0f mm and %3.2f s: without %3d of %3d run, %.1f m/s, %4.1f m; with it %d, %.2f m, %.2f apart\n",
                                        players, ms, spread * 1000, later, runs[0], kTimes / players, fastest[0], way[0], runs[1], way[1], least);
                        }
                    }
                }
            }
        }
    }
    check(ran > 0, "without the rule some run", ran);
}

// The second half alone: it ends every slide, however it has begun.
void slides_end() {
    std::mt19937 dice(17);
    double way = 0;
    for (const int players : {2, 3}) {
        for (const int ms : {30, 58, 100, 200}) {
            for (int t = 0; t < 60; ++t) {
                Play p;
                p.players = players, p.delay = ms / 1000.0, p.any_later = 0.05, p.rule = false, p.wall = 1e9;
                const Result r = play(p, dice);
                way = (std::max)(way, r.way);
                check(r.speed < 0.02 && r.least > 0.8, std::to_string(players) + " players, " + std::to_string(ms) + " ms: a slide ends", r.speed);
            }
        }
    }
    std::printf("slides that began all the same: %.1f m at most\n", way);
}
// Three at a time, very many times: the ways alone leave a slide once in some thousand starts.
void three() {
    std::mt19937 dice(23);
    int left = 0;
    for (int t = 0; t < 3000; ++t) {
        Play p;
        p.players = 3, p.delay = 0.2, p.any_later = 1.5, p.wall = 1e9, p.seconds = 8, p.period = 1.0 / 20;
        const Result r = play(p, dice);
        left += r.speed > 0.02;
        check(r.speed < 0.02 && r.least > 0.8, "three, 3000 times: they come to rest", r.speed);
    }
    std::printf("three, 3000 starts at 200 ms: %d slide on\n", left);
}
// One stands against a wall and cannot go: then the other does, the game's own way.
void at_a_wall() {
    std::mt19937 dice(29);
    for (int t = 0; t < 300; ++t) {
        Play p;
        p.wall = 0.2, p.spread = 0.1, p.any_later = 0.5;
        const Result r = play(p, dice);
        check(r.speed < 0.02 && r.least > 0.8, "beside a wall they come to rest beside each other", r.least);
    }
}
// The end of a slide, frame by frame: `goes` m/s, `walks` of it by itself; how many of 480 frames our player is not pushed.
int let(uint64_t me, uint64_t other, float flat, float up, float goes, float walks) {
    spot::Slide a;
    int n = 0;
    for (int f = 0; f < 480; ++f) n += a.frame(me, other, goes * f / 60, 0, flat, up, walks, f / 60.0);
    return n;
}
void a_slide() {
    check(let(5, 9, 0.32f, 0, 2.4f, 0) >= 300, "a slide: ended after half a second, for a second and a half", let(5, 9, 0.32f, 0, 2.4f, 0));
    check(let(5, 9, 0.52f, 0, 1.3f, 0) > 0, "a slower one too", 0);
    check(let(9, 5, 0.32f, 0, 2.4f, 0) == 0, "the greater Steam id goes", 0);
    check(let(5, 9, 0.32f, 0, 0, 0) == 0, "no room: they stand, and all is the game's own", 0);
    check(let(5, 9, 0.32f, 0, 0.8f, 0) == 0, "... or are slowly parted", 0);
    check(let(5, 9, 0.32f, 0, 2.4f, 2.4f) == 0, "who walks has the game's own way", 0);
    check(let(5, 9, 0.75f, 0, 2.4f, 0) == 0, "beside each other: the game's own way", 0);
    check(let(5, 9, 0.32f, 1.7f, 2.4f, 0) == 0, "on the other's head: the game's own way", 0);
    check(let(0, 9, 0.32f, 0, 2.4f, 0) == 0, "not known yet: the game's own way", 0);
    const float none = std::nanf("");
    check(let(5, 9, none, 0, 2.4f, 0) + let(5, 9, 0.32f, none, 2.4f, 0) + let(5, 9, 0.32f, 0, none, 0) + let(5, 9, 0.32f, 0, 2.4f, none) == 0,
          "a place that is no number: the game's own way", 0);
}
// One after the other, as at a Stake 4 s apart: on one point they part, and all others come to rest as without the rule, to the last digit.
void one_by_one() {
    std::mt19937 dice(47);
    int same = 0;
    double least = 9, most = 0;
    for (const double later : {-4.0, -0.3, 0.0, 0.3, 4.0}) {
        for (const int ms : {0, 58, 200}) {
            for (const double aside : {0.0, 0.021, 0.05, 0.2, 0.5, 0.8, 0.849, 1.0}) {
                for (int t = 0; t < 10; ++t) {
                    Play p;
                    p.later = later, p.delay = ms / 1000.0, p.aside = aside, p.wall = 1e9;
                    std::mt19937 again = dice;
                    const Result with = play(p, dice);
                    const std::string name = std::to_string(aside) + " m aside, " + std::to_string(later) + " s later, " + std::to_string(ms) + " ms";
                    check(with.speed < 0.02 && with.least > 0.84, name + ": they come to rest beside each other", with.least);
                    if (aside == 0) continue;
                    p.rule = p.slides = false;
                    const Result without = play(p, again);
                    check(!with.ever && with.least == without.least && with.way == without.way, name + ": as without the rule", with.least - without.least);
                    ++same, least = (std::min)(least, with.least), most = (std::max)(most, with.least);
                }
            }
        }
    }
    std::printf("one by one, 2 cm and more aside: %d plays as without the rule, %.3f to %.3f m apart at the end\n", same, least, most);
}
// No room: a lift, a narrow bridge, a corner. They stand in one another, and must stand as still as without the rule.
void no_room() {
    std::mt19937 dice(31);
    struct {
        const char* name;
        double x, z;
    } const rooms[] = {{"a small lift, 1.6 m", 0.8, 0.8}, {"a very small one, 1 m", 0.5, 0.5}, {"a bridge 0.4 m wide, 3 m", 1.5, 0.2}, {"a gap 0.1 m wide, 2 m", 1, 0.05}};
    int plays = 0, ever = 0;
    double all[2] = {};  // (single rooms differ by chance: a crowd of six may take ten seconds to come to rest, with and without)
    for (const auto& room : rooms) {
        for (const int players : {2, 4, 6}) {
            for (const int ms : {0, 58, 200}) {
                double most[2] = {}, sum[2] = {};
                int lets = 0;
                constexpr int kTimes = 24;
                for (int t = 0; t < kTimes; ++t) {
                    for (const bool rule : {false, true}) {
                        Play p;
                        p.players = players, p.delay = ms / 1000.0, p.rule = p.slides = rule, p.room_x = room.x, p.room_z = room.z;
                        p.spread = t % 2 ? 0 : 0.6, p.any_later = t % 4 < 2 ? 0.05 : 1.5;
                        const Result r = play(p, dice);
                        most[rule] = (std::max)(most[rule], r.trembles), sum[rule] += r.trembles / kTimes;
                        if (rule) lets += r.lets, ever += r.ever, ++plays;
                    }
                }
                const std::string name = std::string(room.name) + ", " + std::to_string(players) + " players, " + std::to_string(ms) + " ms";
                check(lets == 0, name + ": the end of a slide is not for them", lets);
                check(sum[1] <= sum[0] + 0.03, name + ": no more trembling than without the rule", sum[1] - sum[0]);
                all[0] += sum[0] / 36, all[1] += sum[1] / 36;
                std::printf("%s: they move about %.3f m (%.3f at most) without, %.3f (%.3f) with\n", name.c_str(), sum[0], most[0], sum[1], most[1]);
            }
        }
    }
    check(all[1] <= all[0] * 1.25 + 0.001, "no room: over all no more trembling than without the rule", all[1]);
    std::printf("no room: in the last two seconds they move about %.4f m without, %.4f with; while they were pushed apart at first, %d of %d had the end of a slide\n",
                all[0], all[1], ever, plays);
}

// The way itself.
void ways() {
    std::mt19937_64 dice(3);
    for (int t = 0; t < 20000; ++t) {
        const uint64_t base = 76561197960265728ull;
        const uint64_t a = base + dice() % 2000000000, b = t % 4 ? base + dice() % 2000000000 : a + 1 + dice() % 3;
        const spot::Way ab = spot::way(a, b, 0, 0, 0), ba = spot::way(b, a, 0, 0, 0);
        check(std::fabs(std::hypot(ab.x, ab.z) - 1) < 0.001, "a way of length 1", std::hypot(ab.x, ab.z));
        check(std::fabs(ab.x + ba.x) < 0.001 && std::fabs(ab.z + ba.z) < 0.001, "opposite ways", ab.x + ba.x);
    }
    // However many: outwards takes everyone away from all the others.
    std::vector<uint64_t> all;
    for (int i = 0; i < 64; ++i) all.push_back(76561197960265728ull + dice() % 2000000000);
    for (const uint64_t me : all) {
        const spot::Way out = spot::point(me);
        for (const uint64_t o : all) {
            if (o == me) continue;
            const spot::Way w = spot::way(me, o, 0, 0, 0);
            check(w.x * out.x + w.z * out.z > 0, "64 on one spot: the way outwards leaves each of them", w.x * out.x + w.z * out.z);
        }
    }
    const auto own = [](spot::Way w) { return w.x == 0 && w.z == 0; };
    const float none = std::nanf("");
    check(own(spot::way(5, 9, 0.021f, 0, 0)) && own(spot::way(5, 9, 0.015f, 0, 0.015f)), "not on the same point: the game's own way", 0);
    check(own(spot::way(5, 9, 0, 1.7f, 0)), "on the other's head: the game's own way", 0);
    check(own(spot::way(0, 9, 0, 0, 0)) && own(spot::way(5, 0, 0, 0, 0)) && own(spot::way(5, 5, 0, 0, 0)), "not two players: the game's own way", 0);
    check(own(spot::way(5, 9, none, 0, 0)) && own(spot::way(5, 9, 0, none, 0)), "a place that is no number: the game's own way", 0);
}

}  // namespace

int main() {
    ways();
    recorded();
    arrivals();
    slides_end();
    three();
    at_a_wall();
    a_slide();
    one_by_one();
    no_room();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
