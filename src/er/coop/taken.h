// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what a player takes in a shared world. Every game makes the treasures, the enemies' lots and the scripts'
// rewards for its own player, so each of us gets each of them, as in Prepare to Co-op's other editions. A lot is gone when
// its flag is on, and the game never sets that flag for a guest: what a guest took lay there again after the next load, in
// the host's world and at home.
//
// So in a co-op guest's game a lot's mark is asked for and set in the guest's own world (flagstore.h, taken and
// mark_taken): taken here is taken at home, and what the host has taken is still there for the guest.
//
// A thing that only one player may have is what a player lays down for the others (the game's packet 2C). The host's game
// decides who gets it and tells everyone that it is gone; that is no taking of ours, and the game's answers stay.
//
// Invaders keep all of the game's answers.

namespace coop::taken {

// The hooks. After dearxan, before a save is loaded. False: one is not in, and the log names it; the co-op stays off.
bool install();

}  // namespace coop::taken
