// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring, diagnostics builds: the test commands of the session (RemoteControl = true, a line in fpsu-cmd.txt). They
// run on the game's main thread, in the co-op's next tick, and answer in the log. In a release build they do nothing.
//
//   session               the game's session, ours, the players, the filter's counters, the three patches
//   coophost, coopjoin    as the keys do, with the password of the INI
//   coopinvade            looks for a world to invade; an invader: for another player to hunt
//   coopleave
//   cooptravel GRACE      to a grace, by its entity (graces.tsv), as the follow and the teammates' graces do
//   coopreload [X Y Z]    a load of the loaded world that puts the character where it stands, moved by X Y Z metres (the
//                         Death Knell's and the Vigil Soapstone's way)

#include <cstddef>

namespace coop::sessioncmd {

// Any thread. False: not a command of these.
bool remote(const char* line, char* reply, size_t size);
void tick();

}  // namespace coop::sessioncmd
