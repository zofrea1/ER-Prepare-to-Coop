// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the game gives a phantom less of than the host, and who gets it in full in our session (guestshare.cpp).
//  - The flasks. Each load that ends in another's world sets the share of them to a half (AFD940), rounded down for each kind,
//    and takes the rest of the charges away; rests and deaths refill up to that share.
//  - The charges for an enemy or a group of them: of the 45 rows that give the host any, a phantom has about half in 15 and
//    none in 15.
//  - The runes and charges for another player who has been defeated: a phantom has a third of the runes and half the charges.
//  - The key things. The bag has two lists of them, and only the player's own is ever saved. The first load into another's world
//    puts a list for the visit in its place (AF40A0): a copy of the great runes, crystal tears and pots, without the key items.
//    Talks, scripts, the shops, the crafting and the grace see none of the visitor's key items then, and whatever of all these
//    kinds is got in the visit is in that list alone: gone when it ends. The game can do so because its phantoms neither find,
//    buy nor hand over anything. Ours do, so their own list stays: what they get is theirs, and saved, from that moment on,
//    however the visit ends, and what they hand over is taken from it.
// A guest of ours is a player like the host. Invaders keep the game's share (invasions-design.md, U8).

#include <algorithm>
#include <cstdint>

namespace coop::guestshare {

struct Who {
    bool guest = false;    // a co-op guest, from the host's welcome until they are at home
    bool host = false;     // the host of a session that is up
    bool persons = false;  // in the world of one of the story's people (signfight.h), where the host is a visitor too
};

// The share of the flasks. `game`: the game's "are we a visitor?".
inline bool half_of_flasks(const Who& w, bool game) { return game && !w.guest && !w.host; }

// The key things: in a person's world the host is a visitor too, and can be given something there.
inline bool own_keys(const Who& w) { return w.guest || w.host; }

// The charges and the pay: in a person's world the host has a phantom's as well, so there all stay with the game's.
inline bool as_host(const Who& w) { return w.guest && !w.persons; }

// Never less than the host, and never less than the game gives anyway.
inline int charges(const Who& w, int games, int hosts) { return as_host(w) ? std::max(games, hosts) : games; }

constexpr uint8_t kPhantom = 1;  // a player's kind (PlayerGameData +E5h): a white phantom
inline bool paid_as_host(const Who& w, uint8_t kind) { return kind == kPhantom && as_host(w); }

// After dearxan. Returns how many places could not be changed.
int install();

}  // namespace coop::guestshare
