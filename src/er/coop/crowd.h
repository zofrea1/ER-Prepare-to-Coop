// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <cstddef>

// Elden Ring: more than six players tried with nobody else here (crowd.cpp). Diagnostics builds only.
//
//   players              the room of this run, the party's entries, the network's memory
//   players check        fills the game's own tables for the others with made-up players, as many as it has places for, looks each up
//                        and gives them back: alone in our own world only, all in one frame. One line says how many came out right
//   npcs N [R] [human|enemy]   the N nearest living characters of the map stand in for players: friends of ours and members of the party,
//                        in rings around us from R metres on (3). npcs 0: out of the party again (the game switches them off)
//   npclist              each of them: its entry, health and distance, and whose the six tags are
//   perf S               the frames of the game's main thread for S seconds
namespace coop::crowd {

bool remote(const char* line, char* reply, size_t size);  // any thread; what it asks for is done in tick(), and the log has it
void tick();

}  // namespace coop::crowd
