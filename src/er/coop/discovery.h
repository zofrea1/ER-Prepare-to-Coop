// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The item discovery that a session adds to this player's own (session.h, item_discovery): +50 while the host's world is open to
// invaders, +300 in free play. The game asks one function for the figure, whether it rolls what an enemy or a place gives or
// shows it on the status screen, so both have it.

namespace coop::discovery {

bool install();
void tick();  // main thread

}  // namespace coop::discovery
