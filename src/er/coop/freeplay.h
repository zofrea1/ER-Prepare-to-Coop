// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: free play's hold on the game (docs/FREE-PLAY.md): the vault that keeps the save out of the game's reach while
// a player is in free play (../vault.h, behind the save guard here), the game's own return to the title screen, which is
// where free play ends, and what the co-op itself keeps in memory for the player's own character. The session's side (who
// is in free play, the worlds, their rules) is session.cpp's.
//
// One rule holds all of it together: what is in the game's memory is free play's exactly as long as the vault is armed. It
// is armed before the first moment of free play, right after a save the game was asked for, and put away when the title
// screen has begun: the game reads the profile and the character from the file again after that.
//
// The game's main thread, all of it, unless it says otherwise.

#include "freelists.h"

#include <cstddef>

namespace coop::freeplay {

// Puts the vault behind the save guard's hooks of the game's file calls, watches the title screen, and takes the game's
// achievements out of free play's reach. False (once, with a line in the log) when any of it cannot be done: free play is
// then not offered.
bool install();
// The vault can be armed. Any thread.
bool available();

// Arming takes a moment: the game saves, then the save is copied. Our character must stand in its own world, without a
// session. `why`: for the log. Nothing when it is under way or done.
void arm(const char* why);
enum class Arming { None, Working, Armed, Failed };  // Failed: until the next arm() or give_up()
Arming arming();
// No free play after all: it was not armed yet, or it could not be. (Once armed only the title screen ends it.)
void give_up();
bool armed();  // any thread

// Every co-op tick, before the session's: goes on with the arming, puts the vault away where the title's beginning could not,
// and writes the vault's own lines to the log.
void tick();

// Asks the game for its return to the title screen, as the "yes" of Quit Game does. False: no character stands in a world.
bool request_title();
// How many times the title screen has begun: at the start, after Quit Game, after any other return to it. Any thread.
unsigned title_entries();

// Diagnostics: `freeplay` the state, `freeplay calls` the game's calls on its save so far, each kind once with its count,
// `freeplay arm` and `freeplay title` for a test on one PC. False: another command.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::freeplay
