// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: scaling by vicinity (src\er\coop\vicinity.h), played with two to six games on slow links. Part of
// er_team_test.cpp. Each game has its own copy of every enemy it has loaded, as in Elden Ring; the players walk, die and
// load along a road of map blocks, the blocks change their owners, and hits fall all the while.
//
// The packets are modelled after what was read of the game (map-world.md 1 and 4): the host keeps the list of the owners;
// an owner reports an enemy's health when it changes and all of them every second; a hit goes to the owner as a difference.
// Not shown here: that the game's own functions do what was read of them.

#include "../src/er/coop/scalelogic.h"
#include "../src/er/coop/vicinity.h"

#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <random>
#include <vector>

namespace vicinity_test {

namespace vic = coop::vicinity;
namespace sl = coop::scalelogic;

constexpr double kFrame = 0.05, kBlock = 200, kLoads = 300;
constexpr int kBlocks = 8, kEach = 3, kEnemies = kBlocks * kEach;

struct Copy {
    bool here = false;
    int own = 0, level = 0, most = 0, health = 0;
    uint32_t word = 0;   // the slot's upper half, and its health
    int told = -1;
    bool fresh = false;  // a number has come
    bool out = false;    // it goes out with the next packet
    int from_most = 0, from_level = -1;  // (for the checks) what the sender had when it wrote the number
};
struct Net {
    double at;
    std::function<void()> does;
};
struct Game {
    std::vector<Copy> e{static_cast<size_t>(kEnemies)};
    std::vector<vic::Trail> trails;
    int owner[kBlocks];
    double x = 0, goal = 0, speed = 0, state_until = 0, round_at = 0, info_at = 0, all_at = 0;
    enum { Stands, Dead, Loads } state = Stands;
    std::vector<double> owned_since = std::vector<double>(kBlocks, -1);
};

class Run {
public:
    Run(unsigned seed, bool vicinity) : rng_(seed), vicinity_(vicinity) {
        games_.resize(2 + seed % 5);
        const size_t n = games_.size();
        for (Game& g : games_) {
            g.trails.resize(n);
            for (int& o : g.owner) o = -1;
            g.x = g.goal = real(0, kBlock * kBlocks);
            g.round_at = real(0, 1);
            g.info_at = real(0, 1);
            g.all_at = real(0, 1);
        }
        link_.assign(n * n, 0);
        last_.assign(n * n, 0);
        for (double& l : link_) l = real(0.02, 0.3);
        near_since_.assign(n * kEnemies, 1e9);
        near_last_.assign(n * kEnemies, -1e9);
        clock_.assign(n, 0);
        breaks_.assign(n, 0);
        breaks_then_.assign(n * kEnemies, 0);
        for (double& p : places_) p = real(0, kBlock);
    }
    int failed = 0;
    long numbers = 0, changes = 0, handovers = 0, hits = 0;

    void play() {
        const double end = real(60, 180);
        while (now_ < end) step(true);
        // Everybody stands still, and all is told.
        for (Game& g : games_) g.goal = g.x;
        const double quiet = now_ + 60;  // (a death, the load after it, and ten seconds)
        while (now_ < quiet) step(false);
        for (int i = 0; i < kEnemies; ++i) {
            const Game* first = nullptr;
            for (Game& g : games_) {
                const Copy& c = g.e[static_cast<size_t>(i)];
                if (!c.here) continue;
                int count = 0;
                for (const Game& p : games_) count += std::fabs(p.x - place(i)) <= vic::kNear[kind(i)];
                check(c.level == (vicinity_ ? vic::level_of_count(count, session_level()) : session_level()), "the level at the end");
                if (!first) first = &g;
                const Copy& f = first->e[static_cast<size_t>(i)];
                check(f.level == c.level && f.most == c.most && f.health == c.health, "all games agree at the end");
            }
        }
    }

private:
    std::mt19937 rng_;
    bool vicinity_;
    double now_ = 0;
    std::vector<Game> games_;
    std::vector<double> link_, last_, near_since_, near_last_, clock_;
    std::vector<int> breaks_, breaks_then_;  // each player's deaths and loads, all, and when last near each enemy
    std::vector<Net> net_;
    double places_[kEnemies];
    int host_owner_[kBlocks] = {-1, -1, -1, -1, -1, -1, -1, -1};

    double real(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng_); }
    int whole(int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng_); }
    void check(bool ok, const char* what) {
        if (!ok && ++failed <= 3) std::printf("FAILED (vicinity, %.2f s): %s\n", now_, what);
    }
    int session_level() const { return static_cast<int>(games_.size()) - 1; }
    double place(int i) const { return i / kEach * kBlock + places_[i]; }
    static int kind(int i) { return i % 7 == 0; }
    const sl::Keys& keys(int i) const {
        static const sl::Settings s;
        return kind(i) ? s.boss : s.enemy;
    }
    bool loaded(const Game& g, int block) const {
        return g.state != Game::Loads && std::fabs(g.x - (block + 0.5) * kBlock) <= kLoads;
    }
    // In the order of sending for each pair, as both channels do it.
    void send(size_t from, size_t to, std::function<void()> f) {
        const size_t l = from * games_.size() + to;
        last_[l] = std::max(last_[l], now_ + (from == to ? 0 : link_[l] * real(0.7, 1.6)));
        net_.push_back({last_[l], std::move(f)});
    }
    void to_level(Copy& c, int i, int level) {
        if (c.level == level) return;
        ++changes;
        const int before = c.most;
        c.level = level;
        c.most = static_cast<int>(static_cast<float>(c.own) * sl::rates(keys(i), level).health);
        c.health = sl::share(c.health, before, c.most);
    }
    bool mine(size_t g, int block) const { return games_[g].owner[block] == static_cast<int>(g); }
    int rule(const Game& g, int i) const {
        if (!vicinity_) return session_level();
        int count = 0;
        for (const vic::Trail& t : g.trails) {
            std::vector<vic::Point> at;
            for (const auto& s : t.steps()) at.push_back({s.spot.pos[0], 0, 0});
            count += vic::near_any(at, {static_cast<float>(place(i)), 0, 0}, vic::kNear[kind(i)]);
        }
        return vic::level_of_count(count, session_level());
    }

    void owners() {  // the host's list: the first to load a block has it, then another who has it
        for (int b = 0; b < kBlocks; ++b) {
            int& o = host_owner_[b];
            if (o >= 0 && loaded(games_[static_cast<size_t>(o)], b)) continue;
            const int was = o;
            o = -1;
            for (size_t g = 0; g < games_.size() && o < 0; ++g) {
                if (loaded(games_[g], b)) o = static_cast<int>(g);
            }
            if (o == was) continue;
            handovers += was >= 0 && o >= 0;
            const int now_has = o;
            for (size_t g = 0; g < games_.size(); ++g) {
                send(0, g, [this, g, b, now_has] { games_[g].owner[b] = now_has; });
            }
        }
    }
    void walk(size_t n, bool busy) {
        Game& g = games_[n];
        if (g.state != Game::Stands) {
            if (now_ < g.state_until) return;
            if (g.state == Game::Dead) {  // the reload after it
                g.state = Game::Loads;
                g.state_until = now_ + real(2, 20);
                return;
            }
            if (busy && real(0, 1) < 0.5) g.x = g.goal = real(0, kBlock * kBlocks);  // it woke or arrived elsewhere
            g.state = Game::Stands;
            ++breaks_[n];
        }
        if (g.x == g.goal && busy && real(0, 1) < 0.02) {
            g.goal = real(0, 1) < 0.7 ? std::max(0.0, std::min(kBlock * kBlocks, g.x + real(-150, 150))) : real(0, kBlock * kBlocks);
            g.speed = real(2, 12);
        }
        const double way = g.speed * kFrame;
        g.x = std::fabs(g.goal - g.x) <= way ? g.goal : g.x + (g.goal > g.x ? way : -way);
        if (busy && real(0, 1) < 0.0006) {
            g.state = real(0, 1) < 0.5 ? Game::Dead : Game::Loads;
            g.state_until = now_ + real(1, 25);
        }
    }
    void hit(size_t n) {
        Game& g = games_[n];
        const int i = whole(0, kEnemies - 1);
        Copy& c = g.e[static_cast<size_t>(i)];
        if (g.state != Game::Stands || !c.here || c.health <= 1 || std::fabs(g.x - place(i)) > 60) return;
        ++hits;
        const int damage = std::min(whole(1, 60), c.health - 1);  // (nobody dies here: that is another packet)
        c.health -= damage;
        const int owner = g.owner[i / kEach];
        if (owner < 0 || owner == static_cast<int>(n)) return;
        send(n, static_cast<size_t>(owner), [this, owner, i, damage] {
            Copy& o = games_[static_cast<size_t>(owner)].e[static_cast<size_t>(i)];
            if (o.here && mine(static_cast<size_t>(owner), i / kEach)) o.health = std::max(1, o.health - damage);
        });
    }
    void report(size_t n, int i) {
        const Copy c = games_[n].e[static_cast<size_t>(i)];
        for (size_t to = 0; to < games_.size(); ++to) {
            if (to == n) continue;
            send(n, to, [this, to, i, c] {
                Copy& mine_too = games_[to].e[static_cast<size_t>(i)];
                if (!mine_too.here) return;
                mine_too.word = c.word;
                mine_too.told = c.told;
                mine_too.fresh = true;
                mine_too.from_most = c.from_most;
                mine_too.from_level = c.from_level;
            });
        }
    }
    void frame(size_t n) {
        Game& g = games_[n];
        for (int b = 0; b < kBlocks; ++b) {
            const bool now_here = loaded(g, b);
            for (int i = b * kEach; i < (b + 1) * kEach; ++i) {
                Copy& c = g.e[static_cast<size_t>(i)];
                if (c.here == now_here) continue;
                c = {};
                if (!now_here) continue;
                c.here = true;
                c.own = c.most = c.health = 500 + 331 * i;
                to_level(c, i, vic::level_for(mine(n, b), vic::level_in(c.word), false, rule(g, i)));
            }
            double& since = g.owned_since[static_cast<size_t>(b)];
            if (!mine(n, b) || !now_here) {
                since = -1;
            } else if (since < 0) {
                since = now_;
            }
        }
        // the round, then the packets that wait, then each enemy's number: the game's own order
        const bool round = now_ >= g.round_at;
        if (round) g.round_at = now_ + 1;
        const bool all = now_ >= g.all_at;
        if (all) g.all_at = now_ + 1;
        for (int i = 0; i < kEnemies; ++i) {
            Copy& c = g.e[static_cast<size_t>(i)];
            if (!c.here) continue;
            const bool own = mine(n, i / kEach);
            if (round) to_level(c, i, vic::level_for(own, vic::level_in(c.word), false, rule(g, i)));
            if (own && (c.out || all) && c.told >= 0) report(n, i);
            c.out = false;
            if (own) {
                const int said = vic::level_in(c.word);
                const uint32_t shown = static_cast<uint32_t>(whole(0, 1) ? whole(0, 99999) : 0);
                c.word = vic::with_level(shown, c.level);
                check(vic::level_in(c.word) == c.level && vic::without_level(c.word) == shown, "the word keeps both");
                c.out = said != c.level || c.told != c.health;
                c.told = c.health;
                c.fresh = false;
                c.from_most = c.most;
                c.from_level = c.level;
            } else {
                const int said = vic::level_in(c.word);
                if (said >= 0) to_level(c, i, said);
                if (c.fresh && c.told >= 0) {
                    ++numbers;
                    check(c.from_level == c.level && c.from_most == c.most, "a number meets the most health it was counted with");
                    c.health = c.told;
                }
                c.fresh = false;
            }
        }
        if (now_ >= g.info_at) {  // where we are, each second, to everybody and to ourselves
            g.info_at = now_ + 1;
            vic::Spot at;
            at.map = 0;
            at.pos[0] = static_cast<float>(g.x);
            const bool stands = g.state == Game::Stands;
            for (size_t to = 0; to < games_.size(); ++to) {
                send(n, to, [this, to, n, at, stands] {
                    vic::Trail& t = games_[to].trails[n];
                    if (stands) {
                        t.stands(now_, at);
                    } else {
                        t.away();
                    }
                });
            }
        }
    }
    // What anybody would see from above: who has been near an enemy for a while counts, who has long been away does not.
    void watch() {
        if (!vicinity_) return;
        const size_t n = games_.size();
        for (size_t p = 0; p < n; ++p) {
            const Game& g = games_[p];
            if (g.state == Game::Stands) clock_[p] += kFrame;
            for (int i = 0; i < kEnemies; ++i) {
                const double away = std::fabs(g.x - place(i)), at = vic::kNear[kind(i)];
                double& since = near_since_[p * kEnemies + static_cast<size_t>(i)];
                if (g.state != Game::Stands || away > at - 16) {
                    since = 1e9;
                } else if (since > now_) {
                    since = now_;
                }
                if (g.state == Game::Stands && away <= at + 1) {
                    near_last_[p * kEnemies + static_cast<size_t>(i)] = clock_[p];
                    breaks_then_[p * kEnemies + static_cast<size_t>(i)] = breaks_[p];
                }
            }
        }
        for (size_t o = 0; o < n; ++o) {
            for (int i = 0; i < kEnemies; ++i) {
                const Copy& c = games_[o].e[static_cast<size_t>(i)];
                const double since = games_[o].owned_since[static_cast<size_t>(i / kEach)];
                if (!c.here || since < 0 || now_ - since < 3 || now_ < 5) continue;
                int sure = 0, maybe = 0;
                for (size_t p = 0; p < n; ++p) {
                    const size_t k = p * kEnemies + static_cast<size_t>(i);
                    sure += now_ - near_since_[k] > 3;
                    // A second until a place is dropped, one until the next round, 0.8 for the slowest link and what it
                    // varies, two frames. And places are told each second: the others miss up to one second of standing
                    // before a death or a load, and one after it.
                    maybe += clock_[p] - near_last_[k] < vic::kKeep + 3 + 2 * (breaks_[p] - breaks_then_[k]);
                }
                check(c.level >= vic::level_of_count(sure, session_level()), "who is near counts");
                check(c.level <= vic::level_of_count(maybe, session_level()), "who has long been away does not count");
            }
        }
    }
    void step(bool busy) {
        now_ += kFrame;
        for (size_t i = 0; i < net_.size();) {
            // the oldest first; what they send themselves comes later
            size_t first = net_.size();
            for (size_t k = 0; k < net_.size(); ++k) {
                if (net_[k].at <= now_ && (first == net_.size() || net_[k].at < net_[first].at)) first = k;
            }
            if (first == net_.size()) break;
            const auto does = std::move(net_[first].does);
            net_.erase(net_.begin() + static_cast<std::ptrdiff_t>(first));
            does();
            i = 0;
        }
        for (size_t n = 0; n < games_.size(); ++n) walk(n, busy);
        owners();
        for (size_t n = 0; n < games_.size(); ++n) {
            if (busy) hit(n);
            frame(n);
        }
        watch();
    }
};

// The rule itself, second by second. The number of failures.
inline int rule_test() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok) std::printf("FAILED (vicinity): %s\n", what), ++failed;
    };
    const auto near_to_zero = [](const vic::Trail& t) {
        std::vector<vic::Point> at;
        for (const auto& s : t.steps()) at.push_back({s.spot.pos[0], 0, 0});
        return vic::near_any(at, {0, 0, 0}, vic::kNear[0]);
    };
    const auto spot = [](float x) {
        vic::Spot s;
        s.map = 0;
        s.pos[0] = x;
        return s;
    };
    vic::Trail t;
    double now = 100;
    check(!near_to_zero(t), "nobody has stood anywhere");
    for (int i = 0; i < 60; ++i) t.stands(now += 1, spot(20));
    check(t.steps().size() == 1 && near_to_zero(t), "who stands still leaves one place");
    for (int i = 0; i < 9; ++i) t.stands(now += 1, spot(500));
    check(near_to_zero(t), "nine seconds away: still counted");
    t.away();
    now += 600;
    t.stands(now, spot(500));
    check(near_to_zero(t), "ten minutes dead or loading are no time away");
    t.stands(now += 1, spot(500));
    t.stands(now += 1, spot(500));
    check(!near_to_zero(t), "more than ten seconds away: let go");
    t.stands(now += 1, spot(99));
    check(near_to_zero(t), "back again: counted at once");
    check(vic::level_of_count(0, 5) == 0 && vic::level_of_count(1, 5) == 0 && vic::level_of_count(3, 5) == 2 &&
              vic::level_of_count(6, 3) == 3, "levels");
    // Three of us, two of them in a person's world: there it is a fight of two, and outside of one.
    check(vic::level_of_count(2, vic::level_without(2, 1)) == 1 && vic::level_of_count(1, vic::level_without(2, 2)) == 0 &&
              vic::level_without(1, 2) == 0 && vic::level_without(2, 0) == 2, "levels of two worlds");
    // (the game's table: 1 to itself a friend, 16 to itself and to 1 a foe, 2 to 1 a friend)
    constexpr uintptr_t kFriend = 0x3B1F0B8, kFoe = 0x3B1F0C0;
    check(vic::stands_by_us(kFriend, kFriend, kFriend) && !vic::stands_by_us(kFriend, kFoe, kFriend), "a helper and a foe where we are at home");
    check(!vic::stands_by_us(kFoe, kFoe, kFriend) && !vic::stands_by_us(kFoe, kFriend, kFriend) && !vic::stands_by_us(0, 0, 0),
          "intruders have no helper, and their opponent is none");
    check(vic::level_for(true, 4, false, 1) == 1 && vic::level_for(false, 4, true, 1) == 4 && vic::level_for(false, -1, false, 1) == 1 &&
              vic::level_for(true, -1, true, 3) == 0, "who decides");
    check(vic::level_in(0) == -1 && vic::level_in(99999) == -1, "the game's own report says no level");
    for (int l = 0; l < sl::kLevels; ++l) {
        check(vic::level_in(vic::with_level(99999, l)) == l && vic::without_level(vic::with_level(99999, l)) == 99999, "the word");
    }
    return failed;
}

}  // namespace vicinity_test
