// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: our character stays in the ring of the Death Knell while its view is open and while the other game is asked, and
// the others see it so. As in the other editions: the motion stands still where it is. It is still the item's use, and in that
// part of it the game takes no step, roll, attack, item, change of weapon or gesture. A hit lands.
//
// No way leads to staying held: nothing is written into the character. The game asks each frame whether a character's motion
// stands still (knell.cpp), and the answer is a lease of half a second that has to be renewed. No game code:
// tests/er_knell_test.h.

#include <atomic>
#include <cstdint>
#include <map>

namespace coop::knell {

// The bell's motions, those of the Wraith Calling Bell: 50460 sounds at 0.8 and 0.97, the item acts at 1.13, and from 1.97 on
// everything can break in; 50461, a ring right after another, is 0.13 earlier. Held from kStill on: by then what the motion does
// to us (stamina, effects) is done. A motion that is further than kLate is let run.
constexpr int kRingFrom = 50460, kRingTo = 50461;
constexpr float kStill = 1.47f, kLate = 1.8f;
// The game's reactions to hits. One of them beside the ring's motion: the ring is over, also when the hit cost no health. (While
// the step is 0 the change from one motion to the next would not come to its end, and both would go on being there.)
constexpr int kHurtFrom = 5000, kHurtTo = 5999;
// Thrown up: the game's reaction to a hit from below (W_DamageLv9_Upper; which of the three is the last such hit's choice). The
// root's way in 5710: 1.3 m up from 0.47 to 0.57 s, down at 0.87.
constexpr int kLaunchFrom = 5710, kLaunchTo = 5712;

// ---------------------------------------------------------------- who stands still
// Written by the main thread, read by whichever thread steps a character.
class Still {
public:
    static constexpr int kMost = 64;
    static constexpr double kLease = 0.5;

    void keep(uintptr_t chr, double now) {
        One* free = nullptr;
        for (One& o : all_) {
            const uintptr_t who = o.chr.load(std::memory_order_relaxed);
            if (who == chr) return o.until.store(now + kLease, std::memory_order_relaxed);
            if (!free && (!who || o.until.load(std::memory_order_relaxed) < now)) free = &o;
        }
        if (!free || !chr) return;
        free->chr.store(0, std::memory_order_release);
        free->until.store(now + kLease, std::memory_order_release);
        free->chr.store(chr, std::memory_order_release);
        any_.store(true, std::memory_order_release);
    }
    void free(uintptr_t chr) {
        for (One& o : all_) {
            if (o.chr.load(std::memory_order_relaxed) == chr) o.chr.store(0, std::memory_order_release);
        }
    }
    bool any() const { return any_.load(std::memory_order_acquire); }
    bool holds(uintptr_t chr, double now) const {
        for (const One& o : all_) {
            if (chr && o.chr.load(std::memory_order_acquire) == chr) return now < o.until.load(std::memory_order_acquire);
        }
        return false;
    }

private:
    struct One {
        std::atomic<uintptr_t> chr{0};
        std::atomic<double> until{0};
    };
    One all_[kMost];
    std::atomic<bool> any_{false};  // somebody has been held since the start: until then the question costs nothing
};

// ---------------------------------------------------------------- our own character
struct Stance {
    uintptr_t chr = 0;     // 0: none
    bool mounted = false;  // on Torrent nobody is held: horse and rider move together
    float ring = -1;       // the second of the ring's motion; below 0: not in it
};
class Hold {
public:
    static constexpr double kLimit = 126;  // the view's two minutes, the question's five seconds, and one
    static constexpr double kGone = 0.1;   // this long out of the motion: something else has our character

    bool on() const { return on_; }
    // Something has taken our character out of the ring while it was held. Until the ring is over for us as well.
    bool torn() const { return torn_; }
    double since() const { return since_; }

    // Every frame. `wanted`: the view is open, or the other game is asked. True: held in this frame.
    bool tick(double now, bool wanted, const Stance& s) {
        if (!wanted) {
            on_ = torn_ = over_ = false;
            return false;
        }
        if (!on_) {
            if (over_ || !s.chr || s.mounted || !(s.ring >= kStill && s.ring < kLate)) return false;
            on_ = true;
            chr_ = s.chr;
            since_ = seen_ = now;
            return true;
        }
        if (s.ring >= 0) seen_ = now;
        if (s.chr != chr_ || s.mounted || now - seen_ > kGone) {
            torn_ = true;
        } else if (now - since_ <= kLimit) {
            return true;
        }
        let_go();
        return false;
    }
    // Not again for this ring: the launch.
    void let_go() {
        on_ = false;
        over_ = true;
    }

private:
    bool on_ = false, torn_ = false, over_ = false;
    uintptr_t chr_ = 0;
    double since_ = 0, seen_ = 0;
};

// ---------------------------------------------------------------- the others
// Whoever is held says so to everybody, again each second, and says when it is over. Nobody stays held for whose word has not come.
constexpr double kSay = 1, kLapse = 3;
class Others {
public:
    void told(uint64_t who, bool held, double now) {
        if (held) {
            until_[who] = now + kLapse;
        } else {
            until_.erase(who);
        }
    }
    void clear() { until_.clear(); }
    bool any() const { return !until_.empty(); }
    template <typename See>
    void each(double now, See&& see) {
        for (auto it = until_.begin(); it != until_.end();) {
            if (now >= it->second) {
                it = until_.erase(it);
            } else {
                see(it->first);
                ++it;
            }
        }
    }

private:
    std::map<uint64_t, double> until_;
};

}  // namespace coop::knell
