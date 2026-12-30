// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a teammate who is where our game has nothing loaded.
//
// Everybody goes where they like, and each game loads what is around its own player. A player's place comes to the others as
// a map block and where in it. The open world's blocks lie on one grid that every game can reckon with, loaded or not. A
// cave, a castle or the other world of the map lies somewhere of its own, and a game that has not loaded it cannot say where:
// it then leaves the teammate's character where it stood last (4EABC0 asks 61F420, and keeps the old place at a no). So
// somebody who has gone into a cave stands at its door for as long as they are inside, with their health going up and down.
//
// Such a character is switched off here, with the switch that the scripts have for characters (Change Character Enable
// State): not drawn, not solid, no enemy's prey. It is on again once its place can be told: they came out, or we loaded what
// they are in. The game's own question decides, so nothing else is out of sight than what stands wrong.

#include <cstdint>

namespace coop::session {
struct PeerInfo;
}

namespace coop::visible {

// ---------------------------------------------------------------- the rule (tests\er_visible_test.h plays it)
enum class Where : uint8_t {
    Unknown,   // they load, or have not said yet
    Known,     // our game can tell the place
    Nowhere,   // it cannot: their block lies in nothing that we have loaded
};
// The teammate's character in our game.
struct Copy {
    bool here = false;
    bool off = false;
};
enum class Step : uint8_t { None, Hide, Show };

// One for each teammate.
class Sight {
public:
    // Their next packets take the character to its place first; else it would be seen running from the cave's door.
    static constexpr double kSettle = 0.5;

    // We load: they get another character here, which is made where they are. What was out of sight before says nothing of it,
    // and is asked no more; only somebody whose place nobody can say at our first look stays as they were.
    void we_load() { anew_ = true; }

    Step next(Where where, const Copy& c, double now) {
        const bool anew = anew_;
        anew_ = false;
        if (!c.here) {
            *this = Sight{};
            return Step::None;
        }
        if (where == Where::Nowhere) {
            known_ = -1;
            hidden_ = true;
        } else if (where == Where::Known && hidden_) {
            if (known_ < 0) known_ = now;
            if (anew || now - known_ >= kSettle) {
                *this = Sight{};
                return c.off ? Step::Show : Step::None;
            }
        }
        // (also when something else has switched it on meanwhile: their rise after a death)
        return hidden_ && !c.off ? Step::Hide : Step::None;
    }
    bool hidden() const { return hidden_ && !anew_; }

private:
    bool hidden_ = false, anew_ = false;
    double known_ = -1;  // since when their place can be told again
};

// ---------------------------------------------------------------- in the game
bool install();
// Game thread, every frame, after what raises the teammates' bodies (deaths.cpp) and before the horses ask (mounts.cpp).
void tick();
// This teammate's character is out of sight here (their horse goes with it: mounts.cpp).
bool hides(uint64_t id);
// Whether our game can tell where they are.
Where where(const coop::session::PeerInfo& p);

}  // namespace coop::visible
