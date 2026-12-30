// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what keeps the players of a session together where the game's own multiplayer would send them home: after a
// boss, after a death, out of a boss's area (rules.cpp), with deaths (deaths.cpp), rests (rests.cpp) and what the games of a
// team tell each other about them (team.cpp, teamlogic.h). Everything is written for one rule: the game's own code runs,
// and only its questions about multiplayer get another answer.

#include "../addr.h"

namespace coop::rules {

// Written by session.cpp at the end of each of its ticks; `leaving` also right before the leave itself.
struct State {
    bool active = false;   // a session of ours is up: we host it, or stand in the host's world
    bool host = false;
    bool guest = false;    // a co-op guest
    bool invader = false;  // we have invaded the host's world: `active` too, but neither host nor guest
    bool leaving = false;  // we leave on purpose: the game's own way home may run
    bool closing = false;  // host: the world is being closed
};
State& state();

// In a session of ours that nobody is leaving, as host or co-op guest.
bool together();
bool together_as_guest();
bool at_hosts();  // as a co-op guest in the host's world, not in the world of one of the story's people (signfight.h)

// The hooks of all four files. After dearxan. Returns how many could not go in (each is named in the log): the co-op must
// stay off then.
int install();
// Each frame, after the session's tick.
void tick();
// GuestWorldEvents of the other editions: whether guests run the world's events. Not used here (worldflags decides).
void set_guest_world_events(bool on);

// For the four files: a hook or a changed call, with a log line that names the site when it does not go in (false).
bool detour(const addr::Site& site, void* hook, void** original);
bool mid_hook(const addr::Site& site, coop::MidFn fn);
bool redirect(const addr::Site& call, const addr::Site& target, const void* fn);

}  // namespace coop::rules
