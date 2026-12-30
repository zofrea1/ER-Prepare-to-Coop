// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <cstddef>
#include <cstdint>

// Elden Ring: each area's AI has a list of the characters whose AI runs here (CSTeamAi), and a job on the game's workers goes
// through all of them in every frame. On 2026-12-28 a host's game ended in there, 1.3 s after a load: the list's head had been
// written over. Seen once in more than fifty such loads, its cause not found. A list that is found broken as the game stumbles
// over it begins anew here, empty, and the log says so: the enemies there keep their own AI, and go without what the game does
// with them as a group until the area is loaded again. A fault with a whole list is left to the game, as before.
namespace coop::aiguard {

bool install();
// From the front: how many nodes are whole, and the first that is not. True: all, and as many as the list's own count.
bool whole(uintptr_t team, size_t* good, uintptr_t* bad, uint64_t* count);
// Tests (`aibreak`): the next list that has somebody on it is broken, as it was then.
void break_one();

}  // namespace coop::aiguard
