// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: whose bar stands there when somebody comes late to a boss who has changed.
//
// A dozen fights change their bar on the way: each form has a script of its own, which raises its bar in the same place of the
// screen. Only the first of them waits for a player to come near or into the room. In the game by itself that happens once, at
// the beginning. Of ours, somebody may have loaded the world during the fight and come through the mist when the second form is
// up: their game knows of the change and shows the second bar, then they reach the boss, the first form's script goes on, and its
// bar takes the place for the rest of the fight. Seen with Rykard (2026-12-27): the empty bar of the dead Serpent.
// So a script's order for a bar is left out when that place shows a later form of the same fight (fightstart.h), alive, and
//   another body   the one that it wants to show is dead, switched off, or has one hundredth of its health left: Rykard, Maliketh,
//                  Rennala, the Elden Beast, Fia's champions, the last boss of the Land of Shadow, Messmer, the Spiritcaller
//                  Snail and his two, the Scadutree Avatar
//   the same body  under its first name again: Godfrey, Malenia, Morgott
// The rest of what such a script does then harms nobody: a character that is switched off is not updated (3F0A20: rate -1), so it
// neither thinks nor moves, and its hit stays off (3CAEB0), whatever the script switches on.
// And one that nobody takes down. The end of a fight takes all bars down in the game that has seen him die. In one that has only heard of
// it (the flag comes from the others) the bar of a dead form may stand on: for minutes, until the next rest. It goes here, and whoever
// has it up is not in that fight any more.
// No game code here: tests\er\fightstart_test.cpp plays it.
#include "teamlogic.h"

namespace coop::bossbars {

struct Body {
    bool loaded = false, off = false;  // off: by the scripts' Change Character Enable State
    int health = 0, most = 0;
};
inline bool as_good_as_dead(const Body& b) { return b.health <= 0 || b.health <= b.most / 100; }
// Its form is over. (Some are switched off before their fight too: then they are whole.)
inline bool spent(const Body& b) { return b.loaded && (as_good_as_dead(b) || (b.off && b.health < b.most)); }
// `later`: the bar that is up is a later form's. `lives`: that one is alive. `same`: both are one body.
inline bool left_out(bool later, bool lives, bool same, const Body& wanted) {
    return later && lives && (same || wanted.off || as_good_as_dead(wanted));
}

// The bar that is up is of a fight that is won, and shows nobody who lives.
inline bool left_over(bool won, const Body& shown) { return won && shown.loaded && (shown.off || as_good_as_dead(shown)); }
constexpr double kLeftOver = 5;  // seconds: the game's own end of the fight comes first

// After dearxan. When it does not go in, the log says so, a late one may see the first form's bar, and the co-op goes on.
void install();
void tick();
// The bar of this boss is left over.
bool left_over(const teamlogic::Boss& up);

}  // namespace coop::bossbars
