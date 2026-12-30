// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring, diagnostics builds: who runs an enemy, and what becomes of a parry, to be measured with two PCs
// (er-port\runner-study.md section 7). The commands go to the game that is to do it, the answers are in its log.
//
//   runners                 which enemies `take` and `give` hold here
//   runners take NAME       this game runs that ONE enemy from now on: its bid gets 16384 more. The owner of the block shares
//                           out as soon as the bid is there
//   runners give NAME       ... this game does not run it: no bid for it. (If nobody else bids, nobody runs it.)
//   runners free NAME|all   the script's own number is put back. The session's end does it for all
//   runners log 0|1         a line for each change of runner within 60 m, a second after it
//   boss log NAME|0         a line for each motion that ONE enemy begins (within 60 m): what ran before it and how long, who
//                           runs the enemy, how long ago the same motion last began on this screen, how long ago by the table
//                           of this game's AI, its health and whom it goes for. Without a session too
//   boss table NAME         that table: the attacks this game's AI asked for, and how long ago by its own count; and the
//                           numbers and timers of its script (aimemory.h)
//   parry log 0|1           a line for each parry that succeeds in this game (ours, or a teammate's copy), another for what
//                           came of it within a second, and one for each stagger of a parry (motions 8500, 8501)
//   parry now N [MS]        N times: presses L2 when the nearest enemy (6 m) is in a blow that can be parried, MS (0; may be
//                           below 0) after the signal in its motion; 0 stops. Below 0 a blow is only learned the first time
//                           that it is seen
//
// NAME: #N of the last `chrs`, an entity id, cNNNN (the nearest of that model), or /SELECTOR as `chrs` writes it.

#include <string>
#include <vector>

namespace coop::runnercmd {

void install();  // after dearxan
bool command(const std::vector<std::string>& w);  // game thread; false: not understood
void tick();

}  // namespace coop::runnercmd
