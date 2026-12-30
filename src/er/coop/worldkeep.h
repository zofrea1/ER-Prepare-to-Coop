// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: whether a load of the host's takes the world's dead along (deaths.cpp asks it as each load begins). No game code
// here, so that tests/er_worldkeep_test.h can go through it.
//
// Read in the game's code of 2.7.2.0. Every game remembers who is dead in the blocks around it that it has not loaded
// (ChrNonActiveBlockManager: its own, and those of packet 45), and whoever loads a block that nobody has is told out of the
// host's. For the blocks further away the host has a book of its own (deadbook.h). Any load empties that memory (61AEE0), and
// only what GameMan took along before (5F4040) is there again at its end (50D490); the book goes by the same. The game does so
// for a scene's warp and for the way to a person's world; a death empties it on purpose. A travel by the map or at a grace, a
// sending gate and a trapped chest do neither (596470, 5F8DD0). Alone that is how a travel fills the world again. In a session
// it did so for whatever a friend had killed and ridden away from: the host came there, or sent them back there, and the
// enemies stood again, in both games. They stay dead until someone rests.

namespace coop::worldkeep {

struct Now {
    bool host = false;       // the world of the session is our game's to remember; a guest's list is not the world's
    bool own_world = false;  // the loaded one. In a person's world the game has put ours away in the same place
    bool death = false;      // a death's reload: whether the world starts over is asked at its own door (teamlogic.h)
    bool resetting = false;  // a rest puts the world back this moment, and the dead of before it are not all gone yet
    int others = 0;          // players with us, invaders too: their games remember the dead as well
};

constexpr bool keeps(const Now& n) { return n.host && n.own_world && !n.death && !n.resetting && n.others > 0; }

// The host's book of the dead (deadbook.h): empty and out of use, laid aside while we are in a person's world, or in use.
enum class Book { Closed, Aside, Open };
constexpr Book book(const Now& n) { return !n.host || n.others <= 0 ? Book::Closed : n.own_world ? Book::Open : Book::Aside; }

}  // namespace coop::worldkeep
