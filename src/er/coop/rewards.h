// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: nobody is paid in a session for what was done before they came, or for what another world alone has done.
//
// The scripts of pastdeeds.h pay for a lasting flag of the world. Three ways lead to a reward that is not due, and each is
// shut where it opens; the last word is at the reward itself:
//
//   1. a guest finds the host's old flags on. Most of these scripts ask "is this my own world?" before they wait or before
//      they pay: for an old deed they hear the game's own answer, no (old(), asked by ownworld.cpp), and end or wait as a
//      phantom's do;
//   2. another game's packet 31. A main wait that one game passes, it passes in every game that runs the same event, whether
//      or not the condition holds there: a host's load runs through the achievements of all of its bosses, and a guest further
//      on, before it has the host's flags, through its own. These waits are for a flag that every game of the session has, so
//      they end by the flag alone;
//   3. the reward. A lot or an achievement of these scripts is not given when its deed is old, nor when it is not done in this
//      world at all. Nothing is marked then: at home, or on the day the boss does fall, it is still to be had.
//
// Old is what was on in the first copy of the host's flags in this session (flagsync.h), which is here before the guest
// leaves its own world. A deed done after that copy is paid, wherever the player was: loading, far away, fallen, or still on
// the way in. A new session, a rejoin too, begins with a new copy. For the host nothing is old. An invader is paid by none
// of these scripts.

#include <cstdint>

namespace coop::rewards {

// The hooks. After dearxan, before a save is loaded. False: one is not in, and the log names it; the co-op stays off.
bool install();
// This event (the game's object) is one of these scripts, and what it stands for was done in the host's world before we came.
// False in our own world.
bool old(uintptr_t event);
// This event is the tower of a great rune, in a host's world, and this player has nothing to restore there: they never got the
// rune, or have restored it at home. It is out of use for them, as for a phantom (pastdeeds.h; asked by ownworld.cpp).
bool no_rune(uintptr_t event);
// This event waits for a flag that every game of the session has: another game's packet 31 does not end its wait (2 above;
// asked by waits.cpp).
bool takes_no_release(uintptr_t event);

}  // namespace coop::rewards
