// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how strong the enemies are for the number of players.
//
// The game has a correction of its own: NpcParam names a row of MultiPlayCorrectionParam, and that names a special effect
// for one, two and three other players (more than three: none). It comes on an enemy at three moments, all through one
// function (3FAF60): at its spawn, when the number of players changes, and for most bosses only when the fight starts.
// Every game does this for itself; nothing of it is sent.
//
// In a session of ours an enemy with such a row gets Prepare to Co-op's scaling in its place, by the host's six settings,
// at the same moments. It is the game's own effect with other numbers: the effect node of the character points at a row of
// ours, which has the game's fields and our rates. The row numbers in the game stay the game's, so whatever looks one up
// finds a real one.
//
// A boss whose health would pass what the game can count (524,287) is held at 524,000 and takes less damage in the same
// measure (scalelogic.h); that needs a row for its own health, made when it is first met.
//
// The host counts the co-op players who stand in its world and tells its guests (kScaling). With VicinityScaling (the
// host's) that is the most: each enemy is scaled for the players near it (vicinity.h). Every game must give an enemy the
// same most health, because an enemy's health travels as a plain number (packet 70): so the game that decides its health
// says the level with every such number, in both cases, and the others follow. When a level or a setting changes, an enemy
// keeps its share of health.
//
// The players' helpers (spirits, summoned characters, the horse) are no enemies: their team is a friend of the players' in
// the game's own table. Some of them have a correction row all the same; in our session they stay as they are.

#include "scalelogic.h"

#include <string>
#include <vector>

namespace coop::scaling {

// The hooks. The number of them that did not go in.
int install();
void tick();

// Our own settings (the INI's, or as the settings page changes them): what counts when we host. `test_players` (2 to 6, the
// hidden key TestScalingPlayers, diagnostics builds): the enemies are scaled for so many without a session.
void configure(const scalelogic::Settings& own, bool vicinity, int test_players);

// Diagnostics (rulescmd.h), the words behind `scale`. False: not understood.
bool command(const std::vector<std::string>& words);
std::string report();

}  // namespace coop::scaling
