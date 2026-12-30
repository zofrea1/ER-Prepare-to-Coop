// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Several players, and the box "stake or last grace" (leaving.h) of those who have fallen: what does the load of one hear about
// the boss's block from the game of another who still chooses? The team logic, the box and the filter of the packets are the
// real ones. The game is a model: its answer about a block goes out while the session's state is 6 and 3D778D4 is 1 (C94380),
// and a load that finds the block in somebody's game waits for that answer.

#include "../src/er/coop/leaving.h"
#include "../src/er/coop/teamlogic.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace box_test {

using namespace coop::teamlogic;
namespace lv = coop::leaving;
namespace rs = coop::rests;

constexpr double kFrame = 1 / 60.0, kLag = 0.05;
constexpr double kDoor = 4;       // from the death's start to its reload
constexpr double kNeeds = 3;      // so far into a load the block is asked for
constexpr double kTripMost = 180; // game.cpp: kTripMax

struct Play;
struct Player : coop::teamlogic::Game {
    Play* w = nullptr;
    Id id = 0;
    Team team{*this};
    // what they do
    bool fights = false, near_it = false;  // ... stands outside, with the boss's block loaded
    double falls = -1, chooses = 1, travels = -1;  // when; after how long at the box; into the boss's block, by a grace
    // their game
    bool alive = true, box = false, loads = false, has_block = false, trip = false;
    bool goes = false;
    Reload how = Reload::None;
    int boss = 100, protocol = lv::kIn, answers = 1;
    double door_at = -1, box_at = 0, load_at = 0, trip_at = 0;
    lv::Choice choice;
    lv::Theirs theirs;
    // what came of it
    double waited = 0, untold = 0, stood_at = -1;
    bool gave_up = false;
    int heard_old = 0;  // answers or blows about the lost fight that a new world has taken

    double now() override;
    void send(Id to, const Message& m) override;
    bool in_world() override { return !box && !loads; }
    bool resetting() override { return false; }
    void reset_world() override { boss = 100; }
    bool mark(uint32_t n) override;
    void death_goes_on(Release) override { door_at = now() + kDoor; }
    bool can_show(Id) override { return false; }
    void show(Id) override {}
    void nobody_to_show() override {}
    void reload_goes(Reload h) override { how = h, goes = true; }
    void fight_lost(const Fight&) override {}
    bool fight_runs(const Fight&) override { return has_block && in_world() && boss < 100; }
    bool bosses_dead(const Fight&) override { return false; }
    void refused(Id) override {}
    void scene_goes_on() override {}
    void teammate_died(Id) override {}
    void fight_begun(Id, const Fight&) override {}
    void rested(Id, Why, uint32_t) override {}
    void log(const std::string&) override {}
    std::string name(Id i) override { return std::to_string(i); }
    void frame();
};

struct Play {
    struct Mail {
        double at;
        Id from, to;
        Message m;
        uint32_t marker;
    };
    double t = 0;
    std::deque<Mail> mail;
    std::vector<std::unique_ptr<Player>> all;

    explicit Play(int players) {
        for (int i = 0; i < players; ++i) {
            all.push_back(std::make_unique<Player>());
            all.back()->w = this;
            all.back()->id = i + 1;
        }
    }
    Player& operator[](int i) { return *all[i]; }
    void begin() {
        for (auto& p : all) p->team.begin(p->id == 1, p->id);
        for (auto& p : all) {
            for (auto& o : all) if (o != p) p->team.joined(o->id, o->id == 1);
            if (p->id != 1) p->team.load_ended();
            p->has_block = p->fights || p->near_it;
        }
    }
    void run(double seconds) {
        for (const double end = t + seconds; t < end; t += kFrame) {
            while (!mail.empty() && mail.front().at <= t) {
                const Mail m = mail.front();
                mail.pop_front();
                Player& to = *all[m.to - 1];
                if (m.marker) to.team.marker(m.from, m.marker);
                else to.team.message(m.from, m.m);
            }
            // The boss is hurt where somebody fights it, and so it is in every game that has it.
            const bool on = t > 2 && std::any_of(all.begin(), all.end(), [](const auto& p) { return p->fights && p->alive; });
            for (auto& p : all) if (on && p->has_block && p->in_world()) p->boss = 30;
            for (auto& p : all) p->frame();
        }
    }
    // Who else has the block, and so answers for it.
    Player* owner(const Player* but) {
        for (auto& p : all) if (p.get() != but && p->has_block && !p->loads) return p.get();
        return nullptr;
    }
    bool settled() const {
        return std::all_of(all.begin(), all.end(), [](const auto& p) { return p->alive && !p->box && !p->loads && !p->gave_up; });
    }
};

inline double Player::now() { return w->t; }
inline void Player::send(Id to, const Message& m) {
    for (auto& p : w->all) if (p.get() != this && (!to || to == p->id)) w->mail.push_back({w->t + kLag, id, p->id, m, 0});
}
inline bool Player::mark(uint32_t n) {
    if (box || loads) return false;
    for (auto& p : w->all) if (p.get() != this) w->mail.push_back({w->t + kLag, id, p->id, {}, n});
    return true;
}

inline void Player::frame() {
    const double t = w->t;
    Fight f;
    f.boss[0] = {77, 5, 6};
    team.set_fight(alive && fights && in_world() ? f : Fight{});
    if (alive && falls >= 0 && t >= falls) {
        alive = fights = false;
        falls = -1;
        if (!team.fell()) door_at = t + kDoor;
    }
    if (door_at >= 0 && t >= door_at) {
        door_at = -1;
        how = team.reload_door();
        goes = how != Reload::Wait;
    }
    const bool travel = travels >= 0 && t >= travels && alive && in_world();
    if (goes || travel) {
        trip = true;
        trip_at = t;
        protocol = lv::kTrip;
        answers = 0;
        box = goes;
        box_at = t;
        loads = travel;
        load_at = t;
        if (travel) travels = -1, has_block = false, team.loading();
        goes = false;
    }
    lv::Now n;
    n.asked = box;
    n.step = box ? t - box_at > chooses ? lv::Chosen : lv::Chooses : lv::Stands;
    n.trip = trip;
    n.anew = team.anew();
    n.protocol = protocol;
    n.others = true;
    const lv::Do d = choice.frame(n, t);
    if (d.protocol >= 0) protocol = d.protocol;
    if (d.answers >= 0) answers = d.answers;
    if (box && n.step == lv::Chosen) {
        box = false;
        loads = true;
        load_at = t;
        has_block = false;
    }
    bool waits = false;
    if (loads && t - load_at >= kNeeds) {
        Player* const o = w->owner(this);
        int told = 100;  // (nobody has it: it begins anew, and a lost fight's flags are forgotten: deaths.cpp)
        if (o) {
            waits = o->protocol != lv::kIn || !o->answers;
            told = o->boss;
            if (!waits && team.worlds().judge(o->id, rs::kBlockAnswer, {}) != rs::Take::Now) told = 100;
            if (!waits && o->box && o->boss < 100) ++heard_old;
        }
        if (!waits) {
            boss = told;
            loads = trip = false;
            alive = has_block = true;
            protocol = lv::kIn;
            answers = 1;
            stood_at = t;
            team.load_ended();
        }
    }
    theirs.frame(trip, waits, team.somebody_chooses(), t);
    if (waits) waited += kFrame;
    if (waits && !theirs.on()) untold += kFrame;
    if (trip && t - trip_at - choice.took() - theirs.took() >= kTripMost) gave_up = true;
    team.set_choosing(choice.chooses() && team.anew());
    team.tick();
}

inline int g_failed = 0;
inline void check(bool ok, const char* what, const std::string& where, double is) {
    if (ok) return;
    if (++g_failed <= 12) std::printf("  FAILED: %s: %s (%.2f)\n", where.c_str(), what, is);
}

inline int run() {
    g_failed = 0;
    // Everybody who fights falls, two or three of three; one of them, or each in turn, thinks longer than the others. Whoever is
    // through first waits, is told so in that very moment, and finds the boss whole; and nobody's session ends of the wait.
    for (int who = 3; who < 8; ++who) {  // bits: who fights
        if (who == 4) continue;
        for (const double longest : {5.0, 20.0, 240.0}) {
            for (int slow = 0; slow < 3; ++slow) {
                if (!(who >> slow & 1)) continue;
                Play w(3);
                const std::string where = "fighters " + std::to_string(who) + ", player " + std::to_string(slow + 1) + " chooses after " + std::to_string(static_cast<int>(longest)) + " s";
                int more = 0;
                for (int i = 0; i < 3; ++i) {
                    if (!(who >> i & 1)) continue;
                    w[i].fights = true;
                    w[i].falls = 6 + more;
                    w[i].chooses = i == slow ? longest : 1 + 0.5 * more;
                    ++more;
                }
                w.begin();
                w.run(longest + 40);
                check(w.settled(), "everybody stands again", where, 0);
                for (auto& p : w.all) {
                    check(!p->gave_up, "nobody gives up", where, static_cast<double>(p->id));
                    check(!p->heard_old, "told of the lost fight", where, static_cast<double>(p->id));
                    if (p->stood_at >= 0) check(p->boss == 100, "the boss is whole", where, p->boss);
                    check(p->untold < 0.1, "the wait is told", where, p->untold);
                }
                for (auto& p : w.all) {
                    p->team.loading();
                    check(!p->team.anew(), "the next load is like any other", where, static_cast<double>(p->id));
                }
                const Player& first = w[(slow + 1) % 3].stood_at >= 0 ? w[(slow + 1) % 3] : w[(slow + 2) % 3];
                check(first.waited > longest - 6 && first.waited < longest + 8, "the other one waits for the choice", where, first.waited);
            }
        }
    }
    // Two lose the fight; a third one, elsewhere, travels there while one of them still thinks.
    for (int slow = 0; slow < 2; ++slow) {
        Play w(3);
        w[0].fights = w[1].fights = true;
        w[0].falls = 6, w[1].falls = 7;
        w[slow].chooses = 60, w[1 - slow].chooses = 1;
        w[2].travels = 14;
        w.begin();
        w.run(100);
        check(w.settled() && w[2].boss == 100 && !w[2].heard_old && w[2].untold < 0.1, "who travels there finds it whole", "a third one", w[2].boss);
    }
    // One has fallen outside, alone, and thinks: the world goes on, and whoever comes is answered at once. Then the two inside lose
    // the fight, and from there on nobody is told how it was.
    for (const bool lost : {false, true}) {
        Play w(3);
        w[0].near_it = true;
        w[0].falls = 4, w[0].chooses = 60;
        w[1].fights = true;
        w[2].fights = lost;
        if (lost) w[1].falls = 20, w[2].falls = 21;
        else w[2].travels = 12;
        w.begin();
        w.run(18);
        check(w[0].box && w[0].choice.held() && w[0].protocol == lv::kIn && w[0].answers == 1, "the world goes on", "one outside", lost);
        if (!lost) {
            check(w[2].stood_at > 0 && w[2].waited < 0.05 && w[2].boss == 30, "answered at once, as it is now", "one outside", w[2].waited);
            continue;
        }
        w.run(9);
        check(w[0].box && !w[0].choice.held() && w[0].protocol == lv::kTrip && w[0].answers == 0, "nobody is told any more", "one outside", 0);
        w.run(70);
        check(w.settled() && w[0].boss == 100 && w[1].boss == 100 && w[2].boss == 100, "all find it whole", "one outside", w[1].boss);
        check(!w[1].heard_old && !w[2].heard_old, "told of the lost fight", "one outside", 0);
    }
    return g_failed;
}

}  // namespace box_test
