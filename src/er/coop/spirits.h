// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: spirit ashes in a co-op session. The game refuses them in any multiplayer; Prepare to Co-op lets the host
// and every guest call their own at a rebirth monument (SpiritAshes, the host's setting, on by default).
//
// The item itself refuses nothing. What refuses is the monuments' script (t000002000: GetIsRealMultiplayer), and it gets
// another answer in our session. Two things follow: the monument's flag "already called here" counts only when this
// player's own call set it (the game hands the block owner's flags to the others), and a spirit follows the player who
// called it (the game takes the session's host as the master of all). An invader and the colosseum keep the game's
// answers everywhere.
//
// The others see it. The game can do that, for the colosseum alone: a spirit gets one of ten slots of its owner's, the
// others make a copy in the same slot, and from then on its position, health and animations travel as an enemy's do, sent
// by the owner's game. In our session the owner tells the others over our own channel (made, gone), and tells them again
// when somebody has loaded: each player loads alone, and a load takes every copy with it. The book of the copies is
// spiritbook.h: a copy ends with its owner, however the owner goes.

#include <cstddef>
#include <cstdint>

namespace coop::spirits {

// After dearxan. False: spirit ashes stay as the game has them (the log names the place); the co-op goes on without.
bool install();
// Our own setting; as a guest the host's holds. `seen` false (TestSpiritsSeen = 0, diagnostics builds only): the others
// see nothing of our spirits, nor we of theirs. Before install().
void configure(bool allowed, bool seen);
// The settings page's row (any thread). In a session of ours as host the guests are told on the next tick; a spirit that
// has been called stays.
void allow(bool allowed);
// Free play begins, or is over: its worlds have them, whatever our own setting says meanwhile (session.h, set_free_rules).
void free_rules(bool on);
void tick();
// In our session, and the host allows them.
bool allowed_here();
// As the host: the highest of the places that the players' spirits have (spiritbook.h), 0 our own.
int last_place();

// The same for what the player reads: in our session as above, at home our own setting.
bool allowed_with_us();

// A character that was called with a spirit ash: every player's own, and the copies of the others'. The game marks it when
// it is made ([chr+1C9h] bit 2). `chr`: a ChrIns.
bool is_spirit(uintptr_t chr);

// `spirits`: the state, to the log and as the reply; the log also lists every spirit here with its health and place.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::spirits
