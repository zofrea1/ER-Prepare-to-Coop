// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the talks of a co-op guest in the host's world (talkrules.h), put to the game: the answer that opens them, what a talk
// takes out of the bag, what it hears of the bag, and that it ends when another player has settled something with the same person.
// The marks are worldflags.cpp's, the gifts handout.cpp's.
//
// All of it runs on the main thread: the game's talk scripts do.

#include <cstdint>

namespace coop::guesttalks {

// The hooks. After dearxan. False: one is not in, and the log names it; the co-op stays off, for a payment would be lost.
bool install();
// Another player's talk has changed that flag of the world.
void another(uint32_t talk, uint32_t flag);
// That talk is to end in our game now.
bool ends(uint32_t talk);

}  // namespace coop::guesttalks
