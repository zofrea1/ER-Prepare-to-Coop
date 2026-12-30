// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: packet 31, by which a map script that passes a wait in one game passes it in all of them. waitrules.h says for
// which waits that must not be, and rewards.h for which scripts.

#include <cstdint>

namespace coop::waits {

// The hooks. After dearxan, before a save is loaded. False: one is not in, and the log names it; the co-op stays off.
bool install();
// Whether our player could be asked something now: alive, on foot, in no menu. Without it: always.
void set_free(bool (*fn)());
void tick();  // the co-op's tick
// Told of each wait that a script goes past: `own`, our game itself has passed it, else another player's packet lets it past.
// Also without a session (then there are only our own).
void set_passed(void (*fn)(uintptr_t script, uint32_t event, uint32_t line, bool own));
uint32_t parameter(uintptr_t script, uint32_t at);  // its own parameter, as its maker gave it; 0: it has none there
int next_line(uintptr_t script, uint32_t event);    // the line it goes on with (after its wait), -1: it does not run any more
// This script (the game's object) follows another player as a phantom does, and hears that this is another's world.
bool as_phantom(uintptr_t event);

}  // namespace coop::waits
