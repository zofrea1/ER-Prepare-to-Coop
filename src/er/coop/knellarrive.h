// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the end of a trip with the Death Knell: we appear beside the teammate as a summoned player does, and when that
// motion lets us act again the price is due, once. No game code: knell.cpp gives it the game, tests/er_knell_test.h a
// made-up one.
//
// No price for who never got there: a load that does not come, a death, or another load before the motion is over. Nor for an
// invader (the other editions' rule).

#include <cstdint>

namespace coop::knell {

// The two motions of a summoned player (RoleParam's summonStartAnimId), and the second in which each lets go (its time act:
// from there on one can roll, strike and walk out of it).
struct Appearing {
    int motion;
    float lets_go;
};
constexpr Appearing kAppearing[] = {{63010, 3.9f}, {63020, 5.667f}};
constexpr int kRise = 63000;  // how the game has us stand up in our own world after every load
inline const Appearing* appearing(int motion) {
    for (const Appearing& a : kAppearing) {
        if (a.motion == motion) return &a;
    }
    return nullptr;
}

// What our character is in the middle of: one of the motions above and how far it is, 0 when it is none of them.
struct Motion {
    int id = 0;
    float at = 0;
};

enum class Arrived : uint8_t {
    Paid,
    NoLoad,   // the game did not load
    TooLong,  // ... or was not done with it
    Fell,
    Taken  // another load, or a trip, before the motion was over
};
inline const char* arrived_name(Arrived a) {
    static const char* const kNames[] = {"the price is due", "no load came", "the load took too long", "we fell", "a load took us away"};
    return kNames[static_cast<int>(a)];
}

// The game: bool standing(); bool fallen(); bool visitor(); Motion motion(); void appear(int motion); void over(Arrived);
// `over` comes once for each trip.
template <class G>
class Arrival {
public:
    static constexpr double kLoadBegins = 20, kLoadEnds = 200;
    // A visitor's game has it appear by itself after a load: we ask only when that does not come.
    static constexpr double kGamesOwn = 3;
    static constexpr double kAgain = 0.5;  // between two requests: one is lost when the game's own comes in the same frame
    static constexpr double kNever = 8;    // ... and after this long it is not coming: no motion, but the price

    explicit Arrival(G& game) : g_(game) {}

    bool idle() const { return step_ == Step::None; }

    // Right after the trip began: `load`, or we were set down in place.
    void begin(bool load, int motion, double now) {
        step_ = load ? Step::Load : Step::Appear;
        motion_ = motion;
        since_ = now;
        left_ = seen_ = false;
        ask_at_ = now;
    }
    void tick(double now) {
        if (step_ == Step::None) return;
        const bool standing = g_.standing();
        if (step_ == Step::Load) {
            if (!standing) {
                left_ = true;
                if (now - since_ > kLoadEnds) end(Arrived::TooLong);
                return;
            }
            if (!left_) {
                if (now - since_ > kLoadBegins) end(Arrived::NoLoad);
                return;
            }
            step_ = Step::Appear;
            since_ = now;
            ask_at_ = now + (g_.visitor() ? kGamesOwn : 0);
        }
        if (!standing) return end(Arrived::Taken);
        if (g_.fallen()) return end(Arrived::Fell);
        const Motion m = g_.motion();
        if (const Appearing* const a = appearing(m.id)) {
            motion_ = m.id;  // (the game's own choice for a visitor)
            seen_ = true;
            over_at_ = now - m.at + a->lets_go;
            if (m.at >= a->lets_go) end(Arrived::Paid);
            return;
        }
        // A hit has ended it: the price comes when it would have.
        if (seen_ && m.id != kRise) {
            if (now >= over_at_) end(Arrived::Paid);
            return;
        }
        if (now - since_ > kNever) return end(Arrived::Paid);
        if (now < ask_at_) return;
        ask_at_ = now + kAgain;
        g_.appear(motion_);
    }

private:
    void end(Arrived how) {
        step_ = Step::None;
        g_.over(how);
    }

    enum class Step : uint8_t { None, Load, Appear };
    G& g_;
    Step step_ = Step::None;
    int motion_ = 0;
    bool left_ = false;  // the load has begun
    bool seen_ = false;  // the motion has begun
    double since_ = 0, ask_at_ = 0, over_at_ = 0;
};

// Half of the runes that lie where we fell last, rounded down; what we carry is ours. -1: none lie anywhere.
inline int half_left(bool lies, int runes) { return lies && runes > 0 ? runes / 2 : -1; }

}  // namespace coop::knell
