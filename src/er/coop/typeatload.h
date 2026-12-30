// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: as what our own character comes out of a load (deaths.cpp asks it at kTypeAtLoad). No game code here, so that
// tests/er_team_test.cpp can go through it.
//
// Whoever dies leaves their runes (5FD3C0), and there the game notes the type for the next load: the one of the own world,
// for in the game a visitor's death is the way home. A guest of ours loads the host's world again. With that note they came
// back as a host (seen on two PCs on 2026-12-23): the host's name line and team, and every question of the scripts for "a
// player in their own world" answered with yes.

namespace coop::typeatload {

constexpr int kNoNote = -1;   // the record keeps its type
constexpr int kOwnWorld = 0;  // a player in their own world
constexpr int kFriend = 1;    // a white phantom: as what a guest of ours joins (game.cpp)
constexpr int kInvader = 15;

// What the note has to be when a load begins. `guest_stays`: we are a guest of ours, and this load keeps the session;
// `own_world`: the world that is loading is our own; `note`, `type`: the game's note, and the record's type now.
constexpr int note(bool guest_stays, bool own_world, int note, int type) {
    if (guest_stays && !own_world) return kFriend;
    // A session that ends between a trip's request and its load: our own world is loaded, and nobody has noted anything.
    if (own_world && note == kNoNote && (type == kFriend || type == kInvader)) return kOwnWorld;
    return note;
}

}  // namespace coop::typeatload
