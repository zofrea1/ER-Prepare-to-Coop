// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring, diagnostics builds: what the lines of `runners log`, `boss log`, `parry log` and `parry now` say (runnercmd.h). No game
// code: runnercmd.cpp looks at the enemies once a frame and gives it what it sees, tests/er_runners_test.h plays it.

#include "timeact.h"

#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace coop::runnerwatch {

// Who runs an enemy: a player's Steam id, or one of these. Only the owner of its block knows which other player it is.
constexpr uint64_t kNobody = 0, kAnother = 1;

using timeact::goes_on, timeact::kRing, timeact::Motion, timeact::overlay, timeact::plain, timeact::running, timeact::stagger;

constexpr bool blow(int motion) { return (plain(motion) >= 3000 && plain(motion) <= 3999) || plain(motion) == 4000; }
inline std::string text(const Motion& m) {
    char s[48];
    if (m.number < 0) return "none";
    std::snprintf(s, sizeof(s), "%d at %.2f s", m.number, m.second);
    return s;
}

// The motions an enemy comes to within a while.
class Trail {
public:
    void begin(const Motion& m) {
        last_ = m;
        came_.clear();
        anew_ = false;
    }
    void see(const Motion& m) {
        if (!goes_on(last_, m)) {
            anew_ = anew_ || last_.number == m.number;
            if (came_.size() < 6) came_.push_back(m.number);
        }
        last_ = m;
    }
    bool anew() const { return anew_; }  // one began again from its start
    bool staggered() const {
        for (const int n : came_) {
            if (stagger(n)) return true;
        }
        return false;
    }
    // " > 3005 > 0", or nothing.
    std::string text() const {
        std::string s;
        for (const int n : came_) s += " > " + std::to_string(n);
        return s;
    }

private:
    Motion last_;
    std::vector<int> came_;
    bool anew_ = false;
};

// `runners log`: each change of runner, told kAfter seconds later with what the enemy did in between.
class Changes {
public:
    static constexpr double kAfter = 1.0, kGone = 0.5;

    struct Change {
        uint64_t who = 0, from = 0, to = 0;
        double at = 0, told = 0;
        std::string why;  // as it was at the change
        Motion before, later;
        Trail trail;
        bool here = true;  // still looked at when it is told
    };

    // One enemy, once a frame. `self`: our Steam id. `why()` is asked at a change only.
    template <typename Why>
    void see(uint64_t who, uint64_t runner, uint64_t self, const Motion& motion, double now, Why&& why) {
        const auto [it, fresh] = seen_.try_emplace(who);
        One& e = it->second;
        if (!fresh && changed(e.runner, runner, self)) {
            if (e.open) close(e, now, true);  // it changed again before the second was over
            e.open = true;
            e.change = Change{who, e.runner, runner, now, 0, why(), e.motion, {}, {}, true};
            e.change.trail.begin(e.motion);
        }
        if (e.open) e.change.trail.see(motion);
        // (who the other is, is not forgotten when the block gets another owner)
        if (fresh || runner != kAnother || changed(e.runner, runner, self)) e.runner = runner;
        e.motion = motion;
        e.last = now;
        if (e.open && now - e.change.at >= kAfter) close(e, now, true);
    }
    // After the frame's enemies: what is to be told now.
    std::vector<Change> told(double now) {
        for (auto it = seen_.begin(); it != seen_.end();) {
            if (now - it->second.last <= kGone) {
                ++it;
                continue;
            }
            if (it->second.open) close(it->second, now, false);
            it = seen_.erase(it);
        }
        return std::exchange(ready_, {});
    }
    void clear() { *this = Changes{}; }

private:
    struct One {
        uint64_t runner = 0;
        Motion motion;
        double last = 0;
        bool open = false;
        Change change;
    };
    // "Another" is any of the others: a block that gets a new owner is no change of runner.
    static bool changed(uint64_t from, uint64_t to, uint64_t self) {
        if (from == to) return false;
        if (from == kAnother) return to == self || to == kNobody;
        if (to == kAnother) return from == self || from == kNobody;
        return true;
    }
    void close(One& e, double now, bool here) {
        e.open = false;
        e.change.later = e.motion;
        e.change.told = now;
        e.change.here = here;
        ready_.push_back(e.change);
    }
    std::unordered_map<uint64_t, One> seen_;
    std::vector<Change> ready_;
};

// `parry log`: the staggers of a parry, and what came of each parry within a second.
class Parries {
public:
    static constexpr double kAfter = 1.0;

    struct Stagger {
        uint64_t who = 0;
        Motion before, now;
    };
    struct Came {
        uint64_t who = 0;
        int number = 0;  // the parry's, as its first line gave it
        Trail trail;
        double after = -1;  // the stagger came so many seconds after the parry; below 0: none came
    };

    int parried(uint64_t who, const Motion& motion, double now) {
        open_.push_back({who, ++count_, now, -1, {}});
        open_.back().trail.begin(motion);
        return count_;
    }
    void see(uint64_t who, const Motion& motion, double now, std::vector<Stagger>* staggers) {
        const auto [it, fresh] = last_.try_emplace(who, Last{motion, now});
        if (!fresh && stagger(motion.number) && !goes_on(it->second.motion, motion)) {
            staggers->push_back({who, it->second.motion, motion});
        }
        it->second = {motion, now};
        for (Open& o : open_) {
            if (o.who != who) continue;
            o.trail.see(motion);
            if (o.after < 0 && o.trail.staggered()) o.after = now - o.at;
        }
    }
    std::vector<Came> came(double now) {
        std::vector<Came> done;
        for (auto it = open_.begin(); it != open_.end();) {
            if (now - it->at < kAfter) {
                ++it;
                continue;
            }
            done.push_back({it->who, it->number, it->trail, it->after});
            it = open_.erase(it);
        }
        for (auto it = last_.begin(); it != last_.end();) it = now - it->second.at > 0.5 ? last_.erase(it) : std::next(it);
        return done;
    }
    void clear() { *this = Parries{}; }

private:
    struct Last {
        Motion motion;
        double at;
    };
    struct Open {
        uint64_t who;
        int number;
        double at, after;
        Trail trail;
    };
    std::unordered_map<uint64_t, Last> last_;
    std::vector<Open> open_;
    int count_ = 0;
};

// `parry now N MS`: when to press. A blow can be parried while a signal in its motion stands (bit 10 of the action flags, for
// 1/30 to 1/15 s; 444E30 asks for it). We press MS after its start. To press before it (MS below 0) its second in that motion
// must be known: from the blow in which it was seen first. (Each enemy's own: two kinds have the same numbers, not the seconds.)
class Timing {
public:
    static constexpr double kRest = 1.5;  // seconds between two presses

    void begin(int times, int ms) {
        left_ = times;
        late_ = ms / 1000.0f;
        done_ = false;
        last_ = {};
        press_ = -1e9;
    }
    int left() const { return left_; }
    // The enemy in front, once a frame. True: press now.
    bool see(uint64_t who, const Motion& motion, bool signal, double now) {
        if (who != who_ || !goes_on(last_, motion)) done_ = false;  // another swing
        who_ = who;
        last_ = motion;
        if (left_ <= 0 || motion.number < 0) return false;
        if (signal && !known_.count({who, motion.number})) {
            known_[{who, motion.number}] = motion.second;
            if (late_ < 0) done_ = true;  // too late for this one
        }
        const auto at = known_.find({who, motion.number});
        if (at == known_.end() || done_ || motion.second < at->second + late_) return false;
        done_ = true;  // one press for each swing, also when it does not come for the rest of the last one
        if (now - press_ < kRest || motion.second > at->second + late_ + 0.1f) return false;
        press_ = now;
        --left_;
        return true;
    }
    float known(uint64_t who, int motion) const {
        const auto at = known_.find({who, motion});
        return at == known_.end() ? -1 : at->second;
    }

private:
    std::map<std::pair<uint64_t, int>, float> known_;
    int left_ = 0;
    float late_ = 0;
    uint64_t who_ = 0;
    Motion last_;
    bool done_ = false;
    double press_ = -1e9;
};

// `boss log`: every motion that ONE enemy begins, and what this game's AI knew of it. The AI's dice give an attack that was
// asked for less than its cooldown ago next to no weight. The time since then stands in a table of the AI, and that is
// counted on, and set back, only in the game that runs the enemy. So this keeps two times for each motion: since it was last
// begun on this screen, whoever ran the enemy, and what the AI's table said before the attack was asked for.
class Attacks {
public:
    static constexpr float kNever = -1, kUnknown = -2;

    struct Entry {
        int number = 0;     // the attack's, as the AI's script names it
        float passed = 0;   // seconds since it was asked for
    };
    struct Began {
        Motion now, before;
        float after = 0;                      // seconds after the start of the motion before it
        float seen = kNever, counted = kNever;  // seconds since its last start on this screen; ... by the AI's table
        bool asked = false;                   // this game's AI asked for it
    };

    // Once a frame. True: a motion began.
    bool see(const Motion& motion, const std::vector<Entry>& table, double now, Began* out) {
        for (const Entry& e : table) {
            const auto [it, fresh] = table_.try_emplace(plain(e.number), Row{});
            Row& r = it->second;
            // It is asked for in each frame until it begins: its time stays at about 0. What stood there before counts.
            if (e.passed < kJust) {
                if (fresh) r.before = first_ ? kUnknown : kNever;
                else if (r.passed >= kJust) r.before = r.passed;
                r.asked = now;
            }
            r.passed = e.passed;
        }
        first_ = false;
        if (motion.number < 0) return false;
        const bool began = last_.number < 0 || !goes_on(last_, motion);
        if (began) {
            Began b;
            b.now = motion;
            b.before = last_;
            b.after = start_ < 0 ? kNever : float(now - start_);
            const auto seen = seen_.find(plain(motion.number));
            if (seen != seen_.end()) b.seen = float(now - seen->second);
            const auto row = table_.find(plain(motion.number));
            if (row != table_.end()) {
                b.asked = now - row->second.asked <= kAsking;
                b.counted = b.asked ? row->second.before : row->second.passed;
            }
            seen_[plain(motion.number)] = start_ = now;
            *out = b;
        }
        last_ = motion;
        return began;
    }

private:
    static constexpr double kAsking = 0.25;
    static constexpr float kJust = 0.1f;
    struct Row {
        float passed = 0, before = kNever;
        double asked = -1e9;
    };
    std::map<int, Row> table_;
    std::map<int, double> seen_;
    Motion last_;
    double start_ = -1;
    bool first_ = true;
};
inline std::string seconds(float s) {
    char t[24];
    if (s < 0) return s <= Attacks::kUnknown ? "?" : "never";
    std::snprintf(t, sizeof(t), "%.1f s", s);
    return t;
}

}  // namespace coop::runnerwatch
