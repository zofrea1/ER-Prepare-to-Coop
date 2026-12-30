// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
// What the FPS Unlock asks about the game (fps-unlock-er/src/er/core/gamestate.h), from what the co-op knows of it.
#include "core/gamestate.h"

#include "game.h"
#include "session.h"

namespace core::gamestate {

double now() { return coop::game::now(); }
bool in_game() { return coop::game::in_game(); }
bool loading() { return coop::game::loading(); }
bool in_company() { return coop::session::active(); }

}  // namespace core::gamestate
