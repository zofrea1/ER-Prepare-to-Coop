// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: enemies that wait for somebody to run them (src/er/coop/runners.h), in a small game after 4DF940: bids
// by a 5 s clock, sharing out by a 3 s clock, both also when their mark is set; what is measured at the user's PC on 12-24 (a
// rest at the Church of Elleh: 66 enemies made 1.1 to 1.9 s after the reset, 26 of them without anybody for 6.5 s more).
#include "../src/er/coop/runners.h"
#include "../src/er/coop/runnerwatch.h"
#include "../src/er/coop/shareout.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>

namespace runners_test {

using namespace coop::runners;

struct Line {
    bool ours = true;         // the block is ours; else its owner is `way` seconds away
    double way = 0.05;        // one way
    int lost = 0;             // so many of our first bids are lost
    bool mend = true;         // our part is in
    bool nobody = false;      // nobody's bid counts: too far away for all
    double dt = 1.0 / 60, end = 12;
    double bid_clock = 0, share_clock = 0;  // where the game's clocks stand at the start
};
// A boss and two who fight him, one fight of 40 s after another: he comes from 55 m, then strides about between them, and they walk
// round him. How often does he change hands? `often`: ours, else by the game's clock. The first of the two owns the block.
struct Between {
    int coming = 0, near = 0;       // changes while he comes, and after it
    int needless = 0;               // of the later ones: the one who got him was nearer by less than 2 m, or farther away
    double way = 0, fight = 0;      // seconds of each
};
inline void between(bool often, double line, double speed, uint32_t seed, Between* seen) {
    struct Spot {
        double x, y;
        double to(const Spot& o) const { return std::hypot(x - o.x, y - o.y); }
        bool step(const Spot& goal, double by) {
            const double d = to(goal);
            if (d <= 0.3) return false;
            x += (goal.x - x) * by / d, y += (goal.y - y) * by / d;
            return true;
        }
    };
    struct Letter {
        double at;
        int what;  // the guest's bid, or who runs him by the owner's word
    };
    const double dt = 1.0 / 30;
    Spot boss{}, goal{}, man[2]{}, to[2]{};
    double begun = -99, rest = 0, next_bid[2] = {0.7, 3.1}, next_share = 1.3, looked = 0;
    int runner = 0, table[2] = {0, 0}, known[2] = {0, 0};
    bool there = false, had[2] = {true, false};
    std::deque<Letter> to_owner, to_guest;
    Anew anew[2];
    Bids bids;
    const auto dice = [&](double most) { return ((seed = seed * 1664525u + 1013904223u) >> 16) / 65536.0 * most; };
    const auto beside = [&](const Spot& s, double r) {
        const double a = dice(6.28);
        return Spot{s.x + std::cos(a) * r, s.y + std::sin(a) * r};
    };
    for (double t = 0; t < 400; t += dt) {
        if (t - begun > 40) {
            begun = t, boss = {0, 55}, goal = {0, 0}, man[0] = to[0] = {-3, 0}, man[1] = to[1] = {3, -1}, there = false, rest = 0;
        }
        if (!boss.step(goal, speed * dt)) {
            there = true;
            if ((rest -= dt) < 0) goal = beside(man[dice(2) < 1 ? 0 : 1], 1 + dice(4)), rest = 0.5 + dice(1.5);
        }
        for (int i = 0; i < 2; ++i) {
            if (!man[i].step(to[i], 3 * dt) && there && dice(1) < dt) to[i] = beside(boss, 3);
        }
        (there ? seen->fight : seen->way) += dt;
        const bool look = t >= looked;
        if (look) looked = t + 0.1;
        bool one = false;
        for (int who = 0; who < 2; ++who) {
            const bool has = known[who] == who, got = look && has && !had[who];
            if (look) had[who] = has;
            const bool clock = t >= next_bid[who], ours = anew[who].next(got, often ? 2 : 0, t);
            if (clock) next_bid[who] += 5;
            if (!clock && !ours) continue;
            const int bid = 1536 + static_cast<int>(255 * (1 - boss.to(man[who]) / 64)) + (has ? static_cast<int>(kStays) : 0);
            if (who) to_owner.push_back({t + line, bid});
            else table[0] = bid;
        }
        for (; !to_owner.empty() && to_owner.front().at <= t; to_owner.pop_front()) table[1] = to_owner.front().what, one = true;
        for (; !to_guest.empty() && to_guest.front().at <= t; to_guest.pop_front()) known[1] = to_guest.front().what;
        if (one) bids.read(true, t);
        if (!bids.read(false, t) && t < next_share) continue;
        if (t >= next_share) next_share += 3;
        const int gets = table[1] > table[0] ? 1 : 0;
        if (gets != runner) {
            ++(there ? seen->near : seen->coming);
            seen->needless += there && boss.to(man[runner]) - boss.to(man[gets]) < 2;
        }
        runner = known[0] = gets;
        to_guest.push_back({t + line, gets});
    }
}

struct Seen {
    double longest = 0;  // an enemy waited so long
    int never = 0;       // so many had nobody at the end
    int rounds = 0;      // asked for by us
    int shared = 0;      // by the owner of the block
    double last_round = -1;
};
inline Seen play(const Line& l) {
    struct Enemy {
        double made, given = -1;
    };
    std::vector<Enemy> all;
    for (int i = 0; i < 66; ++i) all.push_back({1.1 + 0.8 * i / 66});
    struct Letter {
        double at;
        std::vector<int> about;
    };
    std::deque<Letter> bids, results;
    std::vector<int> last_bid;  // as the owner has it
    Rounds rounds;
    Bids read;
    Seen seen;
    double bid = l.bid_clock, share = l.share_clock;
    int lost = l.lost;
    bool bid_now = false, share_now = false;
    for (double now = 0; now < l.end; now += l.dt) {
        // the load steps
        for (int i = 0; i < static_cast<int>(all.size()); ++i) {
            if (now < all[i].made || all[i].given >= 0) continue;
            if (l.mend && rounds.waits(i, now)) bid_now = share_now = true, ++seen.rounds, seen.last_round = now;
        }
        // the net's frame: our bid, the bids read, the sharing out, the results read
        bid += l.dt, share += l.dt;
        if (bid >= 5.0) bid = 0, bid_now = true;
        if (share >= 3.0) share = 0, share_now = true;
        const double way = l.ours ? 0 : l.way;
        if (bid_now) {
            Letter b{now + way, {}};
            for (int i = 0; i < static_cast<int>(all.size()); ++i) {
                if (now >= all[i].made && !l.nobody) b.about.push_back(i);
            }
            if (lost > 0 && !l.ours) {
                --lost;
            } else {
                bids.push_back(b);
            }
        }
        bid_now = false;
        bool more = true;
        while (more) {
            more = !bids.empty() && bids.front().at <= now;
            if (more) last_bid = bids.front().about, bids.pop_front();
            if (l.mend && !l.ours && read.read(more, now)) share_now = true;
        }
        if (share_now) results.push_back({now + way, last_bid}), ++seen.shared;
        share_now = false;
        while (!results.empty() && results.front().at <= now) {
            for (const int i : results.front().about) {
                if (all[i].given < 0) all[i].given = now;
            }
            results.pop_front();
        }
    }
    for (const Enemy& e : all) {
        if (e.given < 0) {
            ++seen.never;
        } else {
            seen.longest = (std::max)(seen.longest, e.given - e.made);
        }
    }
    return seen;
}

// A boss that waits for the host (3F3720), in a small game after 400CF0: active within 200 m of the own player, to 220 m; the
// host's game says when it is active there (packets 29 and 3A); each game bids for what is active in it, the best bid runs it.
struct Boss {
    bool mend = true, invader = false;  // the other player is a co-op guest, or an invader
    double other = 20;                  // so far from the boss, all the time; hits it for 10 a second while it is there
    double (*host)(double now) = nullptr;
    double (*third)(double now) = nullptr;  // a co-op guest beside the two, who does not hit it; null: there is none
    double dt = 1.0 / 60, end = 60;
};
struct Fight {
    double there = 0;      // the share of the time in which the other player had it
    int came = 0;          // so many times it appeared for them
    double nobody = 0;     // the longest time in which it was active for somebody and no game that has it ran it
    double fell = -1;      // when its health was gone, the same number in every game (a hit goes to the owner of its block)
    double health = 300;
    double statue = 0;     // the longest time in which it was active for the other player and nobody ran it
    bool host_ran = false, other_ran = false, third_ran = false;
};
inline Fight play(const Boss& b) {
    Fight f;
    bool active[3] = {}, mark = false;
    int runner = -1;
    double bid = 0, share = 0, alone = 0, about = -1, stands = 0;
    int best = -1, had = 0, frames = 0;
    for (double now = 0; now < b.end; now += b.dt, ++frames) {
        const double away[3] = {b.host(now), b.other, b.third ? b.third(now) : 1000};
        const auto invades = [&b](int i) { return i == 1 && b.invader; };
        const auto game = [&mark](int i) { return i == 0 || mark; };
        for (int i = 0; i < 3; ++i) {
            const bool may = b.mend ? may_come(game(i), !invades(i), invades(i), runner >= 0) : game(i);
            const bool is = f.fell < 0 && may && away[i] < (active[i] ? 220 : 200);
            f.came += i == 1 && is && !active[1];
            active[i] = is;
        }
        if (active[0] != mark && about < 0) about = now + 0.1;
        if (about >= 0 && now >= about) mark = active[0], about = -1;
        bid += b.dt, share += b.dt;
        if (bid >= 5) {
            bid = 0, best = -1;
            int most = 0;
            for (int i = 0; i < 3; ++i) {
                Moved m;
                const int ours = active[i] && may_bid(game(i), invades(i)) ? coop::runners::bid(256 * 5 + static_cast<int>(255 * (std::max)(0.0, 1 - away[i] / 64)), m, {true, true}) : 0;
                if (ours > most) most = ours, best = i;
            }
        }
        if (share >= 3) share = 0, runner = best;
        const bool runs = runner >= 0 && active[runner];
        (runner == 0 ? f.host_ran : runner == 1 ? f.other_ran : f.third_ran) |= runs;
        stands = active[1] && !runs ? stands + b.dt : 0;
        f.statue = (std::max)(f.statue, stands);
        alone = (active[0] || active[1] || active[2]) && !runs ? alone + b.dt : 0;
        f.nobody = (std::max)(f.nobody, alone);
        had += active[1];
        if (active[1] && f.fell < 0 && (f.health -= 10 * b.dt) <= 0) f.fell = now;
    }
    f.there = f.fell >= 0 ? had / (f.fell / b.dt) : static_cast<double>(had) / frames;
    return f;
}

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) ++failed;
        std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    };
    // The worst of all places the two clocks can stand in.
    const auto worst = [](Line l) {
        Seen w;
        for (double b = 0; b < 5; b += 0.5) {
            for (double s = 0; s < 3; s += 0.5) {
                l.bid_clock = b, l.share_clock = s;
                const Seen one = play(l);
                w.longest = (std::max)(w.longest, one.longest), w.never = (std::max)(w.never, one.never);
                w.rounds = (std::max)(w.rounds, one.rounds), w.shared = (std::max)(w.shared, one.shared);
                w.last_round = (std::max)(w.last_round, one.last_round);
            }
        }
        return w;
    };
    Line l;
    l.mend = false;
    const Seen game = worst(l);
    check(game.longest > 5 && game.longest < 8.1, "by the game's clocks alone an enemy waits up to 8 s (as measured: 6.5 s)");
    l.mend = true;
    const Seen ours = worst(l);
    check(ours.never == 0 && ours.longest < 0.3, "our own block: nobody waits longer than a quarter of a second");
    check(ours.rounds >= 1 && ours.rounds <= 6, "... with a few rounds for all 66 together");
    l.ours = false;
    const Seen far_off = worst(l);
    check(far_off.never == 0 && far_off.longest < 0.75, "another game's block, 50 ms away: three quarters of a second at most");
    l.way = 0.15, l.lost = 1;
    const Seen bad = worst(l);
    check(bad.never == 0 && bad.longest < 1.2, "... 150 ms away, and the first bid is lost: 1.2 s at most");
    l = Line{};
    l.nobody = true;
    l.end = 60;
    const Seen none = play(l);
    check(none.never == 66 && none.rounds <= 12 && none.last_round < 4.5, "enemies that nobody bids for: a few rounds, then the game's clock alone");

    {   // a second rest is a new wait, a third of a second without the question is not
        Rounds r;
        int asked = 0;
        for (double t = 0; t < 10; t += 0.1) asked += r.waits(7, t);
        check(asked == 5, "one enemy that waits for ever is asked for five times");
        check(!r.waits(7, 10.3), "... and not again after a short pause");
        check(r.waits(7, 20), "... but at once when it waits anew, after the next rest");
        check(!r.waits(8, 20.1) && r.waits(8, 20.3), "another one waits until a quarter of a second has gone by");
        for (uint64_t i = 100; i < 400; ++i) r.waits(i, 30);
        r.waits(1, 40);
        check(r.known() <= 2, "whoever waits no more is forgotten");
    }
    {   // two at sword's length of one enemy, a round every quarter of a second: how often it changes hands in ten minutes
        const auto bid = [](double far, bool runs, uint32_t stays) {
            return 0x400 + static_cast<int>(255 * (1 - (std::min)(far, 64.0) / 64)) + static_cast<int>(runs ? stays : 0);
        };
        const auto changes = [&](uint32_t stays) {
            int by = 0, n = 0;
            for (double t = 0; t < 600; t += Rounds::kLeast) {
                const double a = 2.5 + 1.5 * std::sin(t * 1.3), b = 2.5 + 1.5 * std::sin(t * 0.9 + 1);
                const int one = bid(a, by == 0, stays), two = bid(b, by == 1, stays);
                const int next = one == two ? by : one > two ? 0 : 1;
                n += next != by, by = next;
            }
            return n;
        };
        check(changes(0) > 100, "the game's bonus of 0: two who fight one enemy hand it over all the time");
        check(changes(kStays) == 0, "ours: whoever runs it keeps it");
        check(bid(12, true, kStays) < bid(6, false, kStays), "... until another is much nearer");
        check(bid(1, true, kStays) < bid(40, false, kStays) + 8192, "... or a boss's script wants another");
    }
    {   // the border of two map blocks. The game's own number: 1536 in the picture, 0 in our block, 1280 in another
        const auto theirs = [](const Moved& m, double far) {
            const int level = (m.marks & 8) ? 6 : m.every == -1 ? (m.kind == 4 ? 1 : 5) : 0;
            return level * 256 + static_cast<int>(255 * (1 - (std::min)(far, 64.0) / 64)) + m.script;
        };
        // Games in a session, each with one enemy, and the owner's round: 0 is no bid, and without a bid nobody runs it.
        struct Game {
            Moved m;
            double far;
            bool in_its_block, ours;  // `ours`: with this rule; else the game alone, its gate in front of its number (4E3397)
        };
        constexpr int kNobody = -1;
        const auto round = [&](const std::vector<Game>& all, int last) {
            int best = 0, runs = kNobody;
            for (int i = 0; i < static_cast<int>(all.size()); ++i) {
                const Game& g = all[i];
                Others o;
                for (int k = 0; k < static_cast<int>(all.size()); ++k) {
                    if (k != i) (all[k].in_its_block ? o.in_its_block : o.elsewhere) = true;
                }
                const int game = theirs(g.m, g.far) + (last == i ? static_cast<int>(kStays) : 0);
                const bool gate = g.m.every >= -1 && g.m.every <= 4 ? true : (g.m.marks & 8) != 0 || g.m.script > 0;
                const int b = g.ours ? bid(game, g.m, o) : gate ? game : 0;
                if (b > best) best = b, runs = i;
            }
            return runs;
        };
        const Moved behind{5, 0x40}, far_behind{30, 0x40}, beyond{-1, 0x40}, seen{5, 0x48}, seen_beyond{2, 0x48};
        const int before[] = {kNobody, 0, 1};
        for (const int last : before) {  // whoever had it: nobody, we, the friend
            check(round({{behind, 3, true, false}, {beyond, 60, false, false}}, last) == 1, "the game alone: one behind us goes to the friend beyond the border, and stands");
            check(round({{behind, 3, true, true}, {beyond, 60, false, true}}, last) == 0, "ours: we keep it, or get it back");
            check(round({{behind, 30, true, true}, {beyond, 5, false, true}}, last) == 0, "... and when the friend is nearer, for only we move it");
            check(round({{far_behind, 63, true, true}, {beyond, 1, false, true}}, last) == 0, "... and as far as the game counts");
            check(round({{behind, 3, true, true}, {seen_beyond, 60, false, true}}, last) == 1, "a friend beyond who sees it has it: they move it");
            check(round({{seen, 60, true, true}, {beyond, 3, false, true}}, last) == 0, "we see it: ours");
            check(round({{beyond, 40, false, true}}, last) == 0, "nobody else there: ours, though we do not move it");
            check(round({{beyond, 40, false, true}, {beyond, 10, false, true}}, kNobody) == 1, "all beyond: the nearer one");
            check(round({{behind, 3, true, true}, {behind, 9, true, true}}, last) == kNobody, "all in its block and nobody looks: nobody's, as the game has it");
            check(round({{behind, 3, true, false}, {behind, 9, true, false}}, last) == kNobody, "... which it does");
            check(round({{behind, 20, true, true}, {behind, 3, true, true}, {beyond, 2, false, true}}, last) == 1, "two in its block, one beyond: the nearer of the two");
            check(round({{behind, 3, true, true}, {beyond, 60, false, false}}, last) == 1, "a friend with an older version: as before");
            Moved wants = beyond;
            wants.script = 8192;
            check(round({{behind, 3, true, true}, {wants, 60, false, true}}, last) == 1, "a boss's script decides in any case");
        }
        Others both;
        both.in_its_block = both.elsewhere = true;
        for (const Moved m : {Moved{-1, 0x41}, Moved{-1, 0x00}, Moved{-1, 0x40, 4}, Moved{-1, 0x40, 0, true}, Moved{0, 0x40}, Moved{4, 0x40}, seen}) {
            check(bid(1300, m, both) == 1300, "not one of those: the game's own number");
        }
        for (int n = kNotMoved; n <= 0x7FFF; ++n) check(bid(n, beyond, both) > 0 && bid(n, beyond, {}) > 0, "never 0 from beyond: nobody else may have it");
        Moved loads = far_behind;
        loads.in_force = false;
        check(bid(1300, loads, {}) == 1300 && bid(1300, loads, both) == 1300, "one that waits to be loaded: the game's own number, or nobody would ever run it");
        Others here;
        here.in_its_block = true;
        Moved wanted = behind;
        wanted.script = 1;
        Others lies;
        lies.fallen = true;
        check(bid(1300, behind, lies) == 1300 && bid(1300, far_behind, lies) == 1300, "one lies dead: we bid for what is behind us too, or it would stay with them");
        check(bid(1300, beyond, lies) == 21, "... and for one beyond the border by nearness: they do not count as standing there");
        check(bid(1600, seen, here) == 1600 && bid(90, wanted, here) == 90, "all in its block: one that we see, or that a script wants for us, is bid for as ever");
        Moved given = behind;
        given.script = -30000;
        check(bid(0, given, both) == 0, "one that a script takes from us stays without our bid");
    }
    {   // the owner: once for all bids of a frame, and what comes too soon is not lost
        Bids b;
        check(!b.read(false, 0), "no bid: nothing to share out");
        check(!b.read(true, 1) && !b.read(true, 1) && b.read(false, 1), "three calls of a frame, two bids: shared out once, after the last");
        check(!b.read(true, 1.1) && !b.read(false, 1.1), "a bid a tenth of a second later waits ...");
        check(b.read(false, 1.26) && !b.read(false, 1.6), "... and has its turn soon, once");
    }
    {   // the bosses that wait for the host: the user's bridge on 12-26, the host 277 m off at the Gatefront
        Boss b;
        b.host = [](double) { return 277.0; };
        b.mend = false;
        const Fight as_game = play(b);
        check(as_game.there == 0 && as_game.fell < 0, "by the game's rule a guest at the bridge has no Night's Cavalry while the host is 277 m away");
        b.mend = true;
        const Fight alone = play(b);
        check(alone.there > 0.99 && alone.came == 1 && alone.other_ran && !alone.host_ran, "ours: it is there, and the guest's game runs it");
        check(alone.nobody < 8.1 && alone.fell > 29 && alone.fell < 31, "... after no longer than any enemy waits, and it falls");
        b.host = [](double now) { return now < 10 ? 277.0 : now < 12 ? 277 - 80 * (now - 10) : now < 20 ? 117.0 : 117 + 80 * (now - 20); };
        const Fight ride = play(b);
        check(ride.there > 0.99 && ride.came == 1, "the host rides near and away again in the middle of the fight: it does not blink");
        check(ride.fell == alone.fell && ride.other_ran && !ride.host_ran, "... keeps its wounds, and who stands nearer goes on running it");
        b.mend = false;
        const Fight before = play(b);
        check(before.came == 1 && before.there < 0.5 && before.fell < 0, "by the game's rule it came with the host and went with them, half beaten");
        b.mend = true, b.invader = true;
        const Fight invader = play(b);
        check(invader.came >= 1 && invader.there < 0.6 && invader.fell < 0, "an invader without a co-op player there: it comes with the host and goes with them");
        b.host = [](double) { return 277.0; };
        const Fight nobody = play(b);
        check(nobody.there == 0 && !nobody.other_ran, "... and with the host far away it never comes: an invader's game does not bid for it");
        b.third = [](double) { return 60.0; };
        const Fight beside = play(b);
        check(beside.there > 0.7 && beside.came == 1 && beside.third_ran && !beside.other_ran, "a co-op guest is there too, three times as far off: the guest's game runs it, and the invader sees it");
        check(beside.nobody < 8.1 && beside.fell > 29, "... from when it is given to the guest on, and it falls for all");
        b.third = [](double now) { return now < 20 ? 60.0 : 60 + 80 * (now - 20); };
        const Fight left = play(b);
        check(left.came == 1 && left.there < 0.6 && left.fell < 0 && !left.other_ran, "the guest rides away: it goes for the invader too, whose game never runs it");
        check(left.statue < 8.1, "... and stands there like a post no longer than until the next round");
        b.third = nullptr;
        b.host = [](double) { return 30.0; };
        const Fight with_host = play(b);
        check(with_host.there > 0.7 && with_host.other_ran, "while the host has it an invader's game may run it, as any other enemy");
        check(may_come(true, false, false, false) && !may_come(false, false, false, true) && !may_come(false, false, true, false),
              "what the game lets in, comes: at home, for the host, for all that do not wait for the host");
    }
    // The lines of the measuring commands (runnerwatch.h). A knight's combo: 3004 for 1.2 s, 3005 for 1 s, then it stands.
    using namespace coop::runnerwatch;
    constexpr uint64_t kMe = 76561, kFriend = 76562, kFoe = 7, kOther = 8;
    constexpr double kFrame = 1.0 / 60;
    const auto combo = [](double t) {
        return t < 1.2 ? Motion{3004, float(t)} : t < 2.2 ? Motion{3005, float(t - 1.2)} : Motion{0, float(t - 2.2)};
    };
    {   // a change in the middle of a blow, seen by the block's owner and by the other
        for (const bool owner : {true, false}) {
            Changes c;
            std::vector<Changes::Change> told;
            int asked = 0;
            for (double t = 0; t < 4; t += kFrame) {
                const uint64_t runner = t < 0.6 ? kMe : owner ? kFriend : kAnother;
                c.see(kFoe, runner, kMe, combo(t), t, [&] { return ++asked, std::string("why"); });
                for (const auto& one : c.told(t)) told.push_back(one);
            }
            check(told.size() == 1 && asked == 1, "one change of runner: one line, and the bid is asked for once");
            check(told[0].from == kMe && told[0].to == (owner ? kFriend : kAnother) && told[0].here, "... from whom to whom");
            check(told[0].before.number == 3004 && std::fabs(told[0].before.second - 0.6f) < 0.05f, "... in which motion, at which second");
            check(told[0].told - told[0].at >= 1 && told[0].later.number == 3005, "... and what it did a second later");
            check(told[0].trail.text() == " > 3005" && !told[0].trail.anew(), "... by which motions, none of them begun anew");
        }
    }
    {   // the late record of the old runner: the blow begins again
        Changes c;
        std::vector<Changes::Change> told;
        for (double t = 0; t < 3; t += kFrame) {
            const double own = t < 0.65 ? t : t - 0.65;
            c.see(kFoe, t < 0.6 ? kMe : kAnother, kMe, combo(own), t, [] { return std::string(); });
            for (const auto& one : c.told(t)) told.push_back(one);
        }
        check(told.size() == 1 && told[0].trail.anew() && told[0].trail.text() == " > 3004", "a blow that begins anew after the change is told so");
    }
    {   // to and fro within a second; a block that gets another owner; an enemy that goes
        Changes c;
        size_t n = 0;
        for (double t = 0; t < 1; t += kFrame) {
            c.see(kFoe, t < 0.2 ? kMe : t < 0.5 ? kFriend : kMe, kMe, combo(t), t, [] { return std::string(); });
            n += c.told(t).size();
        }
        check(n == 1, "it changed back before the second was over: the first change is told then");
        const auto rest = c.told(2);
        check(rest.size() == 1 && !rest[0].here && c.told(3).empty(), "... the second when the enemy is no longer seen, and that is said");
        Changes d;
        for (double t = 0; t < 3; t += kFrame) {
            d.see(kFoe, t < 0.5 ? kFriend : t < 1 ? kAnother : t < 1.5 ? kFriend : kAnother, kMe, combo(t), t, [] { return std::string(); });
            check(d.told(t).empty(), "a block that gets another owner is no change of runner");
        }
        d.see(kFoe, kFriend + 5, kMe, {}, 3.02, [] { return std::string(); });
        const auto third = d.told(4.1);
        check(third.size() == 1 && third[0].from == kFriend && third[0].to == kFriend + 5, "from one of the others to a third: the owner sees it, and still knows who the first one was");
    }
    {   // parries: with a stagger 0.13 s later, and with none
        Parries p;
        std::vector<Parries::Stagger> staggers;
        std::vector<Parries::Came> came;
        for (double t = 0; t < 3; t += kFrame) {
            const Motion m = t < 0.63 ? combo(t) : Motion{5008500, float(t - 0.63)};
            if (std::fabs(t - 0.5) < kFrame / 2) {
                check(p.parried(kFoe, combo(t), t) == 1 && p.parried(kOther, combo(t), t) == 2, "parries are numbered");
            }
            p.see(kFoe, m, t, &staggers);
            p.see(kOther, combo(t), t, &staggers);
            for (const auto& one : p.came(t)) came.push_back(one);
        }
        check(staggers.size() == 1 && staggers[0].who == kFoe && staggers[0].before.number == 3004, "one stagger, once, with the motion before it");
        check(came.size() == 2 && came[0].after > 0.1 && came[0].after < 0.17, "a parry's stagger is told with its delay");
        check(came.size() == 2 && came[1].after < 0 && came[1].trail.text() == " > 3005", "... and a parry of which nothing came");
    }
    {   // `boss log`: the AI's table of a game that runs the enemy, then does not, then runs it again
        // 3000 at 1 s and 13 s here, 3000 at 21 s and 3006 at 25 s by the other's AI, 3000 at 31 s here again. The table
        // stands still from 20 s to 30 s.
        struct Start { double at; int number; bool here; };
        const Start starts[] = {{1, 3000, true}, {5, 5003006, true}, {13, 3000, true}, {21, 3000, false}, {25, 5003006, false}, {31, 3000, true}};
        Attacks a;
        std::vector<Attacks::Entry> table;
        std::vector<Attacks::Began> began;
        for (double t = 0; t < 34; t += kFrame) {
            const bool runs = t < 20 || t >= 30;
            if (runs) for (Attacks::Entry& e : table) e.passed += float(kFrame);
            Motion m{0, float(t)};
            for (const Start& s : starts) {
                if (runs && s.here && t >= s.at - 0.4 && t < s.at) {  // asked for in each frame until the motion before it lets it in
                    const auto it = std::find_if(table.begin(), table.end(), [&](const auto& e) { return e.number == s.number % 1000000; });
                    if (it == table.end()) table.push_back({s.number % 1000000, 0});
                    else it->passed = 0;
                }
                if (t >= s.at && t < s.at + 2) m = {s.number, float(t - s.at)};
            }
            Attacks::Began b;
            if (a.see(m, table, t, &b)) began.push_back(b);
        }
        std::vector<Attacks::Began> blows;
        for (const auto& b : began) if (blow(b.now.number)) blows.push_back(b);
        const auto near = [](float is, double want) { return std::fabs(is - want) < 0.1; };
        check(began.size() == 13 && blows.size() == 6, "a line for each motion that begins, the standing between them too");
        check(blows[0].asked && blows[0].seen < 0 && blows[0].counted == Attacks::kNever && blows[0].before.number == 0, "the first of its kind: never before");
        check(blows[2].asked && near(blows[2].seen, 12) && near(blows[2].counted, 11.6), "alone the AI's count is what the screen saw, less the time it had to wait");
        check(!blows[3].asked && near(blows[3].seen, 8) && near(blows[3].counted, 7), "asked for by the other's AI: ours counted to the change and stands");
        check(!blows[4].asked && near(blows[4].seen, 20) && near(blows[4].after, 2), "... its number without the set; so long after the motion before it");
        check(blows[5].asked && near(blows[5].seen, 10) && near(blows[5].counted, 7.6), "ours again: ten seconds after the last one our AI counts from its own last one");
        check(seconds(blows[0].counted) == "never" && seconds(Attacks::kUnknown) == "?" && seconds(7.61f) == "7.6 s", "its words");
        Attacks late;
        Attacks::Began b;
        check(late.see({3000, 0.5f}, {{3000, 0.0f}}, 0, &b) && b.asked && b.counted == Attacks::kUnknown, "a log that begins in the middle does not say never");
        check(!late.see({3000, 0.6f}, {{3000, 0.2f}}, 0.1, &b) && late.see({3000, 0.0f}, {{3000, 1.0f}}, 0.9, &b) && !b.asked && near(b.seen, 0.9),
              "the same motion begun anew is a start of its own");
    }
    {   // the time act's ring: an entry for each motion that runs, the shield's overlay first (found's recording of c4351)
        Motion ring[kRing];
        int first = 0, next = 0;
        const auto frame = [&](std::initializer_list<Motion> all) {
            first = next;
            for (const Motion& m : all) ring[next] = m, next = (next + 1) % kRing;
            return running(ring, first, next);
        };
        for (int i = 0; i < 13; ++i) {
            const float t = i / 60.0f;
            const Motion m = frame({{43000, t}, {1003001, t}});
            check(m.number == 1003001 && m.second == t, "the blow counts, not the overlay, all the way round the ring");
        }
        check(frame({{4043000, 1}, {4003003, 0.5f}}).number == 4003003, "... with a set's own number too");
        check(frame({{3003, 0.2f}, {43000, 1}}).number == 3003 && frame({{0, 2}}).number == 0, "the overlay last, and none at all");
        check(frame({{43000, 1.5f}}).number == 43000, "nothing but the overlay: that one");
        frame({{43000, 2}, {3003, 0.9f}});
        check(frame({}).number == 3003, "a frame in which nothing is written: the last that was");
        check(running(ring, -1, 3).number < 0 && running(ring, 3, 0xFFFFFF).number < 0, "no ring: none");
    }
    {   // when to press: the signal of 3004 is at 0.40 s, that of 3005 at 0.30 s, each 1/30 s long
        const auto swings = [&](int ms, int times, double end, std::vector<double>* at) {
            Timing press;
            press.begin(times, ms);
            for (double t = 0; t < end; t += kFrame) {
                const Motion m = combo(std::fmod(t, 3.0));
                const double start = m.number == 3004 ? 0.40 : 0.30;
                const bool signal = m.number > 0 && m.second >= start && m.second < start + 1.0 / 30;
                if (press.see(kFoe, m, signal, t)) at->push_back(std::fmod(t, 3.0));
            }
            return press.left();
        };
        const auto near = [](double a, double b) { return std::fabs(a - b) < 0.03; };
        std::vector<double> at;
        check(swings(0, 3, 9, &at) == 0 && at.size() == 3, "three presses, one for each combo: the second blow comes too soon after the first");
        check(near(at[0], 0.40) && near(at[1], 0.40) && near(at[2], 0.40), "... each at the signal");
        at.clear();
        swings(50, 2, 9, &at);
        check(at.size() == 2 && near(at[0], 0.45) && near(at[1], 0.45), "50 ms after the signal");
        at.clear();
        swings(-100, 2, 12, &at);
        check(at.size() == 2 && near(at[0], 0.30) && near(at[1], 0.30), "100 ms before it: the first blow is only learned");
        at.clear();
        swings(0, 0, 9, &at);
        check(at.empty(), "0 times: none");
        Timing two;  // the same number, another enemy: 1003000 has its signal at 0.60 s with c4350, at 0.70 s with c4310
        two.begin(9, -200);
        const auto blow_of = [&](uint64_t who, double signal, double from) {
            double pressed = -1;
            for (double t = 0; t < 1.5; t += kFrame) {
                if (two.see(who, {1003000, float(t)}, t >= signal && t < signal + 1.0 / 15, from + t)) pressed = t;
            }
            return pressed;
        };
        check(blow_of(kFoe, 0.6, 0) < 0 && near(blow_of(kFoe, 0.6, 3), 0.4), "the second blow is pressed at, 200 ms before its signal");
        check(blow_of(kOther, 0.7, 6) < 0 && near(blow_of(kOther, 0.7, 9), 0.5), "another enemy's signal is learned by itself");
    }
    {   // a friend loads (12-27): the owner's table, shared out by the game's own rule (shareout.h)
        using coop::shareout::Bid;
        using coop::shareout::Link;
        using coop::shareout::Player;
        std::vector<Bid> host{{0x3C2A2500, 0x39820, 1600, 1}}, friends{{0x3C2A2500, 0x39820, 1787, 1}};
        Player a{1, 0, host.data(), host.data() + host.size()}, b{2, 0, friends.data(), friends.data() + friends.size()};
        Link head{}, la{}, lb{};
        head = {&la, &lb, nullptr}, la = {&lb, &head, &a}, lb = {&head, &la, &b};
        const auto runs = [&] {  // the marks stand at each round's begin
            host[0].marks = friends[0].marks = 1;
            coop::shareout::ShareOut out;
            check(out.run(&head, 0), "shared out");
            return b.size() && friends[0].marks & 1 ? 2 : host[0].marks & 1 ? 1 : 0;
        };
        check(runs() == 2, "the friend is nearer to the soldier and runs him");
        check(runs() == 2, "their old bid wins again as long as it lies there: he stood frozen, with the friend 4 km away");
        b.last = b.first;  // (what the game's own function does)
        check(runs() == 1, "forgotten: he is the host's in the same frame");
        Loads loads;
        check(!loads.next(false, false, 0) && loads.next(true, true, 1), "a load, by their own word: at once");
        check(!loads.next(false, false, 5) && !loads.next(false, true, 6) && !loads.next(false, true, 6.9), "in no block for a moment: their enemies stay theirs");
        check(loads.next(false, true, 7.1) && !loads.next(false, false, 7.2), "for a second: no more, until they stand somewhere");
        check(loads.next(true, true, 20) && loads.next(true, true, 21.4) && !loads.next(true, true, 21.6) && !loads.next(true, false, 26),
              "what was on its way is forgotten too, the first bids from where they arrive are not");
        check(!loads.next(false, false, 27) && loads.next(true, true, 30), "and the next load as the first");
        // a friend falls and watches (12-28, Godrick): what they run goes to whoever lives
        b.last = b.first + 1;
        friends[0].bid = 1600 + 255 + kStays;
        check(runs() == 2, "the fallen friend beside him, with the bonus: he would stay theirs, and stand");
        friends[0].bid = static_cast<uint16_t>(coop::runners::lying(friends[0].bid, true));
        check(runs() == 1, "by our rule he is the host's");
        for (const int least : {1 + 255 / 64, 256, 1280}) {
            host[0].bid = static_cast<uint16_t>(least);
            check(runs() == 1, "... however little the living bid");
        }
        host[0].bid = 0;
        check(runs() == 2, "whom nobody else wants, they keep");
        using coop::runners::lying;
        check(lying(0, true) == 0 && lying(1300 + 8192, false) == 1 && lying(1300, true) > lying(1300, false), "none stays none; of two fallen, whoever runs it keeps it");
        // A friend at the mist whose game has loaded since the fight began, 3 m from where the boss stood; the one who fights him 40 m away.
        const int inside = 1536 + 95, outside = 1536 + 243;
        check(mindless(true, 0) && lying(outside, false) < inside && lying(outside, true) < inside, "a boss whose mind is off at a friend's goes to whoever fights him");
        check(!mindless(false, 0) && !mindless(true, 8192), "... an enemy whose mind is on, or whom a script wants, is bid for as ever");
        coop::runners::Fall fall;
        check(!fall.next(false, 0) && fall.next(true, 1) && fall.next(true, 2.4) && !fall.next(true, 2.6) && !fall.next(true, 60), "forgotten as they fall, not what they bid after it");
        check(!fall.next(false, 61) && fall.next(true, 62), "and at the next fall again");
        coop::runners::OwnFall own;
        int asked = 0;
        double last = 0;
        check(!own.next(false, 9), "not while we stand");
        for (double t = 10; t < 30; t += 1.0 / 60) {
            if (own.next(true, t)) ++asked, last = t;
        }
        check(asked == 2 && last - 10 > Loads::kStragglers, "our own new bids go out at once, and once more when the others hear them again");
        check(!own.next(false, 31) && own.next(true, 32), "... at each fall");
        Bids bids;
        bids.again(10);
        check(!bids.read(false, 10.1) && bids.read(false, 10.3) && !bids.read(false, 11), "once more when our own new bids are there");
    }
    {   // a boss comes to two (12-28): with bids of one age he stays with one of them
        Between before, mended;
        for (uint32_t seed = 1; seed <= 6; ++seed) {
            for (const double line : {0.01, 0.05, 0.15}) {
                for (const double speed : {3.5, 5.0, 8.0}) between(false, line, speed, seed, &before), between(true, line, speed, seed, &mended);
            }
        }
        const auto a_minute = [](int n, double seconds) { return n * 60 / seconds; };
        std::printf("  a boss and two, changes a minute: %.1f while he comes, %.1f near them, %.1f of these for less than 2 m; with ours %.1f, %.1f, %.1f\n",
                    a_minute(before.coming, before.way), a_minute(before.near, before.fight), a_minute(before.needless, before.fight),
                    a_minute(mended.coming, mended.way), a_minute(mended.near, mended.fight), a_minute(mended.needless, mended.fight));
        check(mended.coming * 4 < before.coming, "a boss who comes to two changes hands less than a quarter as often");
        check(mended.needless * 4 < before.needless, "... and near them less than a quarter as often for a hand's breadth");
        Anew anew;
        check(!anew.next(true, 1, 1) && !anew.next(true, 0, 2), "alone we bid by the game's clock");
        check(anew.next(false, 2, 3) && !anew.next(false, 2, 3.4) && anew.next(false, 2, 3.5), "with another there each half second");
        check(!anew.next(true, 2, 3.6) && anew.next(false, 2, 3.75) && !anew.next(false, 2, 4.1), "and sooner when an enemy has come to us, once");
        check(Anew::every(8) == 0.5 && Anew::every(64) == 4, "with 64 players each 4 s");
    }
    {   // the black screen of a rest (12-30): not for what only another player's word is missing to
        using coop::runners::black_enough;
        using coop::runners::BlackTime;
        using coop::runners::Nearest;
        check(!black_enough(1.9f, false, {5, 5, 0}) && black_enough(2.0f, false, {5, 5, 0}), "two seconds for the others' word");
        check(!black_enough(3, false, {5, 4, 1}) && !black_enough(3, false, {5, 4, 0}), "... our own files and makings are waited for");
        check(!black_enough(3, true, {5, 5, 0}) && !black_enough(3, false, {}), "... and what else the game waits for");
        Rounds rounds;
        rounds.waits(7, 1.0);
        check(rounds.waiting(7, 1.05) && !rounds.waiting(7, 1.2) && !rounds.waiting(8, 1.0), "it waits as long as its load step asks");
        BlackTime t;
        t.add(0.25f, false, {});
        t.add(0.5f, true, {3, 3, 0});
        t.add(1, false, {3, 1, 2});
        t.add(2, false, {2, 1, 0});
        t.add(4, false, {1, 1, 0});
        t.add(0.25f, false, {});
        check(t.all == 8 && t.events == 0.5f && t.reading == 1 && t.making == 2 && t.word == 4 && t.rest() == 0.5f && t.last.late == 1, "each second counts for one thing");
    }
    return failed;
}

}  // namespace runners_test
