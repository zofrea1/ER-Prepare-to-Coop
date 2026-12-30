// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: into an Evergaol while a friend fights in there (rings.h, WayIn), put to the game: the scripts of one ring begin
// anew as the game does it for all of them at a rest, and who is in a ring is in the fight with its boss. Main thread.
//
// The stone's script has our player kneel, and ends with a warp that puts the world back (EMEVD 2004[74]). In a session the
// host decides about that, and refuses it while anybody fights a boss, wherever that is. The ring's script, which ended when the
// map was loaded, runs again only through that reset: refused, nobody had the player stand up again (seen on two PCs,
// 2026-12-25, more than a minute). So whoever asks for it gets one of the two, in any case and within seconds.

#include "teamlogic.h"

namespace coop::ringway {

int install();           // how many hooks failed
void pressed();         // the way in has come to its end: our game asks for the reset now
void goes_on();         // there will be none (Team, Game::scene_goes_on)
void world_put_back();  // all scripts of the world are about to begin anew
void load_begins();     // our player is taken elsewhere, in a session: the ring stays behind
void load_seen();       // a load runs, in a session or not
void tick();
// In a ring its boss is fought from the first moment, not only once his bar is up: he comes out when somebody goes 12 metres from
// the middle or hits him. A rest that is granted before that would take him away from who has gone in. Adds him to `f`.
void our_fight(teamlogic::Fight* f);

}  // namespace coop::ringway
