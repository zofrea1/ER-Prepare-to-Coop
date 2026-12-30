// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a parry counts for whoever makes it, also when another player's game runs the enemy.
//
// In the game every PC judges the parries on its own screen, and tells nobody: there is no packet about one (a parry's hit is
// left out of 0F, 15 and 57). The parrier's own game shows sparks and takes the blow away. But the enemy staggers only by its
// script, and that runs in the game that runs the enemy. There the parry counts only if that game has seen the parrier's
// copy do it as well, at the same moment of the blow. The two pictures are apart by the way there and back, and a blow can be parried for a
// thirtieth of a second.
//
// So the parrier's game tells the others: which enemy, which of its motions, and the second in it. The one that runs the enemy
// carries it out as if it had seen it itself, on the game's own way (44AF50): the enemy is hit by a parry, and its script does the rest,
// also for the bosses that take two or three. One swing is parried once, whoever saw it and however often.
//
// The runner's picture is ahead: when the word comes, the blow is over there, and the next one may have begun. So each game keeps the last
// motions of the enemies near it, and when in them a blow could be parried (bit 10 of the action flags, 444E30). By that the runner
// sees that the parry was a good one. Copies are remembered too: whoever gets the enemy just then knows the swing.
//
// Not carried: the push that an enemy's parry gives us. That one our own game does.

#include "timeact.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <unordered_map>
#include <vector>

namespace coop::parries {

bool install();
void tick();
// Each parry that succeeds on this screen, before the enemy takes it: a teammate's copy's too. From the game's hit tasks. For
// `parry log` (runnercmd.h).
struct Seen {
    uint64_t enemy = 0;
    bool ours = false;   // by our own player
    bool again = false;  // the enemy has been parried in this swing
    timeact::Motion motion;
};
extern void (*on_seen)(const Seen& seen);
#if FPSU_DIAGNOSTICS
void set_on(bool on);  // `parries 0|1`
#endif

// ---------------------------------------------------------------- the last swings (tests\er_parries_test.h plays them)
class Swings {
public:
    static constexpr size_t kKept = 4;         // of each enemy
    static constexpr double kGone = 2.0;       // not looked at for so long: forgotten
    static constexpr double kReach = 0.6;      // seconds: a parry's word comes no later than so
    static constexpr float kOff = 0.1f;        // seconds in the motion: the frames of two games, and what a motion runs faster to catch up

    enum class Say : uint8_t {
        Parried,  // carry it out
        Wait,     // the swing has not come so far here
        Already,  // this swing is parried
        Shut,     // that motion could not be parried there
        Struck,   // something else has struck the enemy since
        Held,     // somebody has it in a throw or a critical hit
        Late,
        Unknown,  // no such motion
    };

    // One enemy, once a frame. `open`: its blow can be parried now. `parried`: it has been, in this swing (+214h bit 4).
    // `answers`: this motion is how it answers a parry that is not its last (timeact::answer).
    void see(uint64_t enemy, const timeact::Motion& m, bool open, bool parried, double now, bool answers = false) {
        One& e = all_[enemy];
        e.seen = now;
        if (m.number < 0) return;
        if (!e.count || !timeact::goes_on(e.last().at, m)) {
            answers = answers || timeact::stagger(m.number);
            if (answers && e.count) e.last().parried = true;
            // (In a chained blow's first frame the number can be new and the second still the old blow's, as seen in Dark Souls 1: that
            // was no swing, and the next frame puts it right.)
            const bool stale = e.count && e.last().frames == 1 && e.last().at.number == m.number;
            if (!stale) {
                e.last_ = (e.last_ + 1) % kKept;
                e.count += e.count < kKept;
            }
            e.last() = Swing{};
            e.last().begun = now - m.second;
            e.last().answers = answers;
        }
        Swing& s = e.last();
        s.at = m;
        ++s.frames;
        if (open) {
            if (!s.open && s.windows < s.window.size()) s.window[s.windows++] = {m.second, m.second};
            s.window[s.windows - 1].to = m.second;
        }
        s.open = open;
        s.parried = s.parried || (parried && s.windows);  // (the mark can be the last swing's for a frame)
    }
    void looked(double now) {
        for (auto it = all_.begin(); it != all_.end();) it = now - it->second.seen > kGone ? all_.erase(it) : std::next(it);
    }
    // A parry of the swing that stood at `m` on the parrier's screen.
    Say ask(uint64_t enemy, const timeact::Motion& m, double now) const {
        const Swing* swing = nullptr;
        return find(enemy, m, now, &swing);
    }
    // ... is carried out.
    void done(uint64_t enemy, const timeact::Motion& m, double now) {
        const Swing* swing = nullptr;
        find(enemy, m, now, &swing);
        if (swing) const_cast<Swing*>(swing)->parried = true;
    }
    void clear() { all_.clear(); }

private:
    struct Window {
        float from = 0, to = 0;
    };
    struct Swing {
        timeact::Motion at;  // as last seen
        unsigned frames = 0;
        double begun = 0;    // when its second 0 was
        bool parried = false, open = false;
        bool answers = false;  // it is no blow, but the answer to a parry
        std::array<Window, 6> window{};
        size_t windows = 0;
    };
    struct One {
        std::array<Swing, kKept> swing;
        size_t last_ = 0, count = 0;
        double seen = 0;
        Swing& last() { return swing[last_]; }
    };
    Say find(uint64_t enemy, const timeact::Motion& m, double now, const Swing** found) const {
        const auto it = all_.find(enemy);
        if (it == all_.end()) return Say::Unknown;
        const One& e = it->second;
        Say best = Say::Unknown;  // (of the swings that are not it)
        bool struck = false, staggered = false;
        for (size_t i = 0; i < e.count; ++i) {  // the newest first
            const Swing& s = e.swing[(e.last_ + kKept - i) % kKept];
            const int number = timeact::plain(s.at.number);
            if (s.at.number != m.number) {
                staggered = staggered || s.answers;
                struck = struck || (number >= 8000 && number < 9000);
                continue;
            }
            if (!i && s.frames == 1 && s.at.second > kOff) {  // its second may be the old blow's: ask again
                best = Say::Wait;
                continue;
            }
            if (s.at.second < m.second - kOff) {  // it has not come so far: it has just begun, or was cut short
                if (!i) best = Say::Wait;
                continue;
            }
            if (now - (s.begun + m.second) > kReach) return best == Say::Unknown ? Say::Late : best;
            *found = &s;
            if (s.parried || staggered) return Say::Already;
            if (struck) return Say::Struck;
            for (size_t w = 0; w < s.windows; ++w) {
                if (m.second >= s.window[w].from - kOff && m.second <= s.window[w].to + kOff) return Say::Parried;
            }
            return !i && s.at.second < m.second + kOff ? Say::Wait : Say::Shut;
        }
        return best;
    }
    std::unordered_map<uint64_t, One> all_;
};

// The words of others that wait for their answer.
class Asked {
public:
    static constexpr double kPatience = 0.3;  // for a swing that has not come so far, or an enemy that is just changing hands

    struct Parry {
        uint64_t from = 0, enemy = 0;
        timeact::Motion motion;
        double came = 0;
    };
    struct Answer {
        Parry parry;
        Swings::Say say;
    };
    void add(const Parry& p) {
        if (waiting_.size() < 32) waiting_.push_back(p);
    }
    // Once a frame, after the enemies were looked at. `runs(enemy)`: this game runs it. What is said is settled; a parry of an
    // enemy that we do not run is another game's to settle, and just goes. `held(enemy)`: it is in a throw or a critical hit.
    template <class Runs, class Held>
    std::vector<Answer> settle(Swings* swings, Runs&& runs, Held&& held, double now) {
        std::vector<Answer> all;
        for (auto it = waiting_.begin(); it != waiting_.end();) {
            const bool ours = runs(it->enemy), over = now - it->came > kPatience;
            Swings::Say say = ours ? swings->ask(it->enemy, it->motion, now) : Swings::Say::Wait;
            if (say == Swings::Say::Parried && held(it->enemy)) say = Swings::Say::Held;
            if (!over && (say == Swings::Say::Wait || say == Swings::Say::Unknown)) {
                ++it;
                continue;
            }
            if (say == Swings::Say::Parried) swings->done(it->enemy, it->motion, now);
            if (ours) all.push_back({*it, say});
            it = waiting_.erase(it);
        }
        return all;
    }
    void clear() { waiting_.clear(); }

private:
    std::vector<Parry> waiting_;
};

}  // namespace coop::parries
