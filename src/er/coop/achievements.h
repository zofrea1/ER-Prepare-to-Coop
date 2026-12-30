// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
// Elden Ring's own Steam achievements: the game runs under its own app (1245620), so they work as the game's. What is
// ported so far is the test runs' swallow (achievements.cpp says what is not).
#pragma once

#include <cstdint>

#include "core/testawards.h"  // PTC_TEST_NO_AWARDS

namespace coop::achievements {

// Every co-op tick: `enabled` (the Achievements setting) decides whether a boss witnessed in our session is awarded.
// No helper is started.
void tick(bool enabled);

// Free play (docs/FREE-PLAY.md): from here on the game's own award of an achievement does nothing while the vault is
// armed (freeplay::armed), and is the game's as ever otherwise. False: the game's award is not the expected one, and
// nothing was changed.
bool hold_in_free_play();

// Test runs (diagnostics builds, unless the hidden key TestNoAchievements = false turns it off; every run of a
// PTC_TEST_NO_AWARDS build): nothing the run does reaches the account's achievements or stats. Steam's object
// ISteamUserStats gets a copy of its own method table with the writes replaced by a line in the log (no code and no table
// of the game or of Steam is changed). When it does not go on, the game is closed.
// test_swallow_start: DllMain, once. test_swallow_steam: from the ownership gate; nothing without the swallow.
void test_swallow_start();
void test_swallow_steam(const char* where);

// Test (stress "ach get N", "ach witness FLAG", "ach set N"): Steam's state of ACHnn; "witness" runs the game's award
// for the flag's boss, "set" calls Steam's own SetAchievement and StoreStats as the game does; both only when the
// account has that achievement already, and "set" only with the swallow on, so a test never unlocks one.
void test(const char* line, char* reply, size_t size);
// Remastered's helper opened a page in the Steam overlay; Elden Ring has none: false.
bool open_web(const char* url);
bool can_open_web();

// A world event whose map script awards an achievement to the player whose game runs it (a bell rung, a boss
// defeated): whether `flag` (the award event's own flag) is one.
bool witnessed_award(int flag);
// That event happened in another player's game of our co-op session (its flag came on here from a session message):
// the game's own award call gives us its achievement too (the user's rule, 2026-11-26). `from`: whose message.
void witnessed(int flag, const char* from);

}  // namespace coop::achievements
