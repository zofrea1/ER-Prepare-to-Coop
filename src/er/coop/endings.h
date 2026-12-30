// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the endings and the next journey in a session (Dark Souls III's hold_ending, raise_ending and hk_ending_session
// in rules.cpp, ending_tick in session.cpp).
//
// The game knows one place that begins either: a step of the loaded world looks at six flags in every frame (20 to 24: an
// ending; 30: the next journey), and with one of them on, and no session, it asks for the end of this world. With a session
// it only turns them off again. Nothing else in the game raises the number of a character's journeys. So this is where a
// visitor's game is held off, whatever turned a flag on: a script, a talk, a packet, the host's flags copied over.
//
//   A guest or an invader: never. From the host's welcome until its own world's flags are in use again it hears "there is a
//   session", also in the moments before the game has one and after it has lost it, when it still stands in the host's world.
//   The host: what its own game asks for is kept, the world closes in the ordinary way (the others go home with their own
//   saves as they are), and once the host stands alone in its world the game is asked again. The same for a player at home
//   who has only asked to join somebody: the search ends first.
//
// What leads there is refused to visitors already where it is written (worldflags.cpp), and the scripts and talks that
// decide are the host's alone (eventlists.h).

#include <cstdint>

namespace coop::endings {

// The hook. After dearxan, before a save is loaded. False: it is not in; the co-op must stay off then.
bool install();
// The co-op's tick, after the session's.
void tick();
// The ending or journey that waits until the host is alone (its flag), 0 for none.
uint32_t held();

}  // namespace coop::endings
