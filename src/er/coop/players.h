// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include "roomlogic.h"

#include <cstdint>
#include <string>

// Elden Ring: room for up to 64 players in a session (players.cpp).
namespace coop::players {

// Before the game makes its managers and its memory (coop_install_early): room for `asked` players in a session. With six or
// fewer nothing of the game is changed. All or nothing: false when a place has other bytes or could not be changed, and
// sessions keep to six. `test_fail` (diagnostics builds, TestFailPatch): the change that is to fail, -1 each in turn first.
bool install_early(int asked, int test_fail = 0);
// How many players a session can hold in this run of the game: six, or what install_early() made room for. A game has one room
// from its start to its end.
int room();
// The game's own tables are ours: every place in a session is good here. False: the first six are.
bool wide();
// Every frame on the game's main thread.
void tick();
void log_status();      // the start-up line
std::string describe();  // for the test commands (crowd.h)
bool has_tag(uint64_t character);  // ... of those that we have given a tag

}  // namespace coop::players
