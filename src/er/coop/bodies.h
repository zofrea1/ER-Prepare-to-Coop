// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a teammate's body in our game, after they have died and stand again. No game code: deaths.cpp gives it the
// game, tests/er_bodies_test.h a made-up one.
//
// Each player's game sends its character 15 times a second, health and all. In the others' games the character dies when
// that health comes to 0 (3D6940, 3EE730): it falls, and at the end of the fall it is marked dead (3FCE20). From there no
// packet brings it back. The game never needs one: a phantom that dies leaves the session, and in the arena the one who
// rises says so (packet 44) and the others' games let the character live again (65AFA0). With us a player rises after a
// load and stays in the session, and nobody says anything: the body stayed where it fell, with the health of the living.
//
// What tells that they live again: a body marked dead has no health, and only their own game gives it some.
//
// And a body that was never marked dead, and is not to be seen. The motion of a death fades the character out, and nothing but a motion
// that says so, or the raising, brings it back. When our game makes their character while they lie dying (we load just then), it takes
// the fade from their packets but no death of its own: they rose, stood beside us, and were not drawn for over a minute, until
// they took a step (the tester, 2026-12-27). That motion stands at its end (18002) and takes the character away again in every frame,
// so writing the number alone does not help: the motion has to go. Who has stood here faded out by it for kFaded is given the one of
// standing. It happens whenever both have fallen and one is back before the other (the tester, 2026-12-28), so it is not waited for
// long: with 1.5 s the friend was seen to come back late. Whoever is not to be seen for another reason (a disguise, a spell, a warp) is
// in no motion of dying, and left alone.

#include <cstdint>

namespace coop::bodies {

// The teammate's character in our game.
struct Copy {
    bool here = false;
    bool dead = false;  // marked dead
    int health = 0;
    bool faded = false;  // quite gone, in a motion of dying
};
constexpr double kFaded = 0.3;  // seconds
constexpr double kAgain = 1.5;  // ... before it is tried once more

enum class Step : uint8_t {
    None,
    Lies,   // news: it lies dead here
    Raise,  // it has to live again, now
    Stays,  // news: it was raised, and is dead all the same
    Show,   // it lives and stands, faded out: it has to be seen
};

// One for each teammate.
class Body {
public:
    // `stands`: their own game says that they stand in the world (teamlogic's Phase::Standing): alive, and past the load.
    Step next(bool stands, const Copy& c, double now) {
        if (!c.here || !c.dead) {
            const double since = c.here && stands && c.health > 0 && c.faded ? (faded_ < 0 ? now : faded_) : -1;
            const bool again = since >= 0 && shown_;
            *this = Body{};
            faded_ = since;
            shown_ = again;
            if (since < 0 || now - since < (again ? kAgain : kFaded)) return Step::None;
            faded_ = now;
            shown_ = true;
            return Step::Show;
        }
        faded_ = -1;
        if (raised_) {
            if (said_) return Step::None;
            said_ = true;
            return Step::Stays;
        }
        if (stands && c.health > 0) {
            raised_ = true;
            return Step::Raise;
        }
        if (lies_) return Step::None;
        lies_ = true;
        return Step::Lies;
    }

private:
    bool lies_ = false, raised_ = false, said_ = false;
    double faded_ = -1;  // since when
    bool shown_ = false;  // for this fade already
};

}  // namespace coop::bodies
