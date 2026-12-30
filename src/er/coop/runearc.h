// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Great Runes and the Rune Arc for the guests of a session. The game keeps both for the living player: a phantom
// cannot use an arc (its goods row says so), and a Great Rune that is lit at home gives it nothing abroad. In our session a
// guest is a player like the host:
//  - the arc's row says that a guest can use it, and so do those of the two Irises of the Land of Shadow;
//  - "is this the living player?" is yes for our guests at the two places that ask it about Great Runes: what a lit rune
//    gives (4A7360, for our own character and for a guest's in our game), and that a death puts it out (3FCE20).
// A rune that was lit at home works in the host's world, and one that was lit there still burns at home. Invaders are not
// asked about: they stay as the game has them.

namespace coop::runearc {

// After dearxan. When something does not go in, the log names it, guests stay without their Great Runes, and the co-op goes on.
void install();
void tick();

}  // namespace coop::runearc
