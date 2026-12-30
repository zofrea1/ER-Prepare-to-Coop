// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The Finger Severer in the hand of a session's host, and the game's menu "Send selected player back home".
//
// In a guest's hand the item asks "Return to your world?" and leads home; that is our own leave (rules.cpp). In a host's
// hand the game opens a menu instead, with up to three of the co-operators, and sends the chosen one home by an event
// (4044) to every game. A session of ours has no such parting: the guest's game would begin the game's own way home while
// rules.cpp holds the scripts' leaves back. So it is Dark Souls III's rule here too (its Black Separation Crystal): the
// item closes the host's world, as "Leave or disband" on the Co-op page does, after the game's own question, which says
// so. With a character of the game's own summoned the menu stays, for that character alone.
//
// The game asks "are we away from home?" in three places on the way (kSeverOpen, kSeverWait, kSeverUsed): a yes takes the
// host along the guest's way, up to the script OnLeaveMagic, where rules.cpp takes over.

#include <cstddef>

namespace coop::severer {

// From rules::install. Returns how many of the three guards did not go in (each is named in the log), and the co-op must
// stay off then: the menu without our players, no player sent home by it, and no such event taken from another game. The
// item's own way, all of it or nothing, may fail alone: the host then gets the menu, with nobody of ours in it.
int install();

// Test commands (the remote control): `severer`: what was asked and held back so far; `severer npc 1|0`: as if a character
// of the game's own were summoned. False: not one of these.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::severer
