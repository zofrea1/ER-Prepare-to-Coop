// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the update check (CheckForUpdates). Once in each start the newest releases on Prepare to Co-op's GitHub page (one
// page for all editions) are looked through for this edition's file, and a newer version of it is announced in a box on the
// title screen until a character is loaded. While no release has a file for Elden Ring, nothing is announced. Nothing in a
// session tells anyone to update. A test build never asks.

#include <string>

namespace coop::updates {

// Asks on a thread of its own, for a few seconds at most; without an answer nothing happens. `version`: what to compare
// with, this build's when it is empty (the hidden TestVersion key).
void start(const std::string& version);
// The game's thread, each frame: shows the notice until the first character is loaded, then takes it away for good. An
// answer that comes later is only in the log.
void tick();
// Another notice is on the screen (coop.cpp: a Steam emulator); this one waits for its end.
void hold(bool held);

}  // namespace coop::updates
