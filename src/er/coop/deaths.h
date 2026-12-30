// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: our own deaths in a session, for team.cpp (which asks teamlogic.h what to do): a death that waits while a
// teammate stands in the boss fight, a reload that waits for the others, what of the world a reload keeps, where the runes
// lie and where the player rises. Main thread.

#include "bossbars.h"
#include "teamlogic.h"

#include <cstdint>
#include <string>
#include <vector>

namespace coop::deaths {

int install();  // returns how many hooks could not go in
void tick();

// From the logic.
void goes_on(teamlogic::Release why);     // the death that waited
void reload_goes(teamlogic::Reload how);  // the reload that waited
void forget_fight(const teamlogic::Fight& f);
uintptr_t chr_of(const teamlogic::Boss& b);  // 0: not loaded here
uintptr_t chr_of_entity(uint32_t entity);     // ... by the number in the map's data
bossbars::Body body(uintptr_t chr);
// The boss with this number in the map's data, `bar` the name on his bar. False: not loaded here, or dead.
bool boss_here(uint32_t entity, int32_t bar, teamlogic::Boss* b);
bool fight_runs(const teamlogic::Fight& f, const teamlogic::Fight& bars);  // `bars`: the boss bars that are up
bool bosses_dead(const teamlogic::Fight& f);

// From the session.
void session_begins(bool guest);
void load_begins();   // our own, before the game carries it out
void no_load_came();  // ... and it has not
void load_ended();
void going_home();
void session_ends();
// The same for our own last grace alone, when we go out as an invader: whatever happens in the other world, ours stays.
void invasion_begins();
void invasion_ends();

// The invader who has fallen while another one stands (invaderfall.h).
uint64_t invader_watches();                // whom the camera shows them, 0: nobody
std::vector<uint64_t> invader_choices();  // ... and all whom it can
void invader_shows(int step);              // the next (1) or the last (-1) of those
// The grace (its entity) is the one our own world has as our last: where we rise there, or rested or travelled to last.
bool own_last_grace(uint32_t entity);
bool dying();    // the game has begun our death, and no load has raised us yet
bool staying();  // we play in the session, and nothing takes us out of it: no leave, no way home, no end of the host's session

std::string report();  // for the diagnostics command

}  // namespace coop::deaths
