// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Co-op page of the settings page (fps-unlock/src/common/settingspage.h): open a world, join one, leave,
// who is there, and the settings of a session. (Dark Souls III has its rows in coop.cpp; what the page does here with no
// item in the player's hand is new.)
//
// The page draws and acts on the render thread, the session runs on the game thread: what the player chooses waits for
// tick(), and tick() hands the page a copy of what it shows.

#include "session.h"

#include <cstddef>
#include <string>

namespace coop::coopmenu {

enum class Action { kHost, kJoin, kLeave, kInvade };  // (the page has no row for the last: the hotkey and the item)

struct Start {
    session::Config session;        // what the session starts with; the page's copy from here on
    std::string typed_password;     // the INI's Password, or the one put by (LastPassword)
    std::string friends_secret;     // the password of a world for friends alone (coop.cpp, friends_secret)
    bool friends_join = true;       // the FriendsJoin key itself (a friends-only world lets friends in anyway)
    bool friends_offered = false;   // the friends list is on (friends.h): its lines, "Who can join" and "Friends join ..."
    bool free_offered = false;      // free play can be chosen
    void (*act)(Action) = nullptr;  // on the game thread, as the hotkeys do
    void (*friends_only)(bool on) = nullptr;  // "Who can join" is friends alone now, or no longer. Render thread
    void (*spirit_ashes)(bool on) = nullptr;  // SpiritAshes. Render thread
    void (*warp_effects)(bool on) = nullptr;  // WarpEffects. Render thread
    void (*smooth_players)(bool on) = nullptr;  // SmoothPlayers. Render thread
    void (*death_debuffs)(bool on) = nullptr;  // DeathDebuffs. Render thread
    void (*vicinity_scaling)(bool on) = nullptr;  // VicinityScaling. Render thread
    void (*overhead_display)(int mode) = nullptr;  // OverheadPlayerDisplay. Render thread
};

// Adds the page, once, after the translations are registered.
void install(const Start& start);
// Each co-op tick, on the game thread.
void tick();
// Diagnostics (the remote control); no session is needed. False: another command.
//   coopmenu test N       the page as a host with N invented players; 0: as it is
//   coopmenu open|close   the page
//   coopmenu notice TEXT  the notice box with TEXT, `coopmenu lines TEXT` the players' panel (a | begins a new line); no
//                         TEXT: takes it away
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::coopmenu
