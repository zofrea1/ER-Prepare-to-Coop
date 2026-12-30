// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the people of the world say is heard by the friends who stand by. A line is said by the game of the player it
// is said to, and the others' games never knew of it. Each line our game begins (each page it goes on to, and its end) is told to
// the others by its number, and a game whose player stands within 30 m of the one who is spoken to says the same line from its own
// copy of that person: with its voice, its text out of that game's own files, in its language, and the person's eyes on whom they
// speak to. The rules: talklogic.h.
//
// Another game's line is said here as one of those that leave the player free, and never becomes the one that "speaks to our player":
// that field is what the game's controls and all talk scripts go by. So no talk of ours waits for it, is held up or ended by it.
// Invaders are told nothing (the part is not theirs).
//
// The game's talker, one for each person of the loaded maps: kTalkerTurn is its turn, every frame, and has the line (kLineStart to
// kLineStop) in it. The game gives a person their turn only within 17 m of our player; for a teammate's line it is given up to
// the end of our own 30 m.

#include <string>
#include <vector>

namespace coop::talk {

bool install();
void tick();

// The test commands: talk state | talk hear PERSON ROW (as if we were a teammate who is spoken to: the person's talk number, a row
// of TalkParam).
bool command(const std::vector<std::string>& words);

}  // namespace coop::talk
