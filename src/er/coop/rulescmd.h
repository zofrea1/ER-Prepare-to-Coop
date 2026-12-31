// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring, diagnostics builds: the test commands of deaths, boss fights and rests (as testcmd.h's: a line in
// fpsu-cmd.txt, the answer in the log). A stand-in teammate makes most of it testable by one player who hosts.
//
//   team                    everybody's state, what is held, what is dropped
//   team rest | time        as if a rest, or time passed at a grace, wanted the world put back
//   team late SECONDS       for that long this game starts no reset: it answers as one that loads during a rest
//   team bar NAME | off     a boss bar that no boss has (any number), for our own fight
//   team bar dead           ... its boss is dead, and not beaten: the next form is awaited
//   team beaten             ... it is beaten
//   team mate in | out      the stand-in joins, leaves
//   team mate fight         ... stands in the boss fight we are in, or fell in
//   team mate stand | down | ready | load   ... stands outside, has fallen, waits with its reload, loads
//   team mate rest          ... rests (we host)
//   team go                 what is held goes on now
//   scale                   how the enemies are scaled
//   scale game | off | ours     in a session: the game's own correction; none; Prepare to Co-op's (scaling.h)
//   scale players N [near] | 0    scaled for N players, whoever is there, with or without a session; near: only the
//                           enemies near us, as if the others stood where we do
//   scale keys EH ED EP BH BD BP    our own six settings: enemies' health, damage, posture, bosses' (percent)
//   scale list [METRES]     the enemies with a correction row: their numbers, their level, and who decides it
//   scale near              the players whose places count, and how the enemies here are scaled
//   scale check             each enemy's most health against the settings; a line for every one that is wrong
//   spectate                whom the camera shows, and who could be shown
//   spectate nearest [N]    the camera on the nearest (or the Nth) living character, alive as we are; the direction we
//                           run in stays the camera's
//   spectate off            back on ourselves
//   spectate next | last    as the D-pad, right and left, while we have fallen and watch
//   knell ...               the Death Knell's way (knell.h)
//   memory ...              the Memory of Grace (graceitem.h)
//   cooldowns 0             each game's AIs remember only what they did there, as in the game (aimemory.h); 1 as before. In every
//                           game of the session
//   arrivals arrival|departure   the light of a travel where we stand (arrivals.h)
//   jolly alone 0|1   with 1 a gesture of ours counts as made together, without a session; jolly again: the fifteen minutes
//                     between two of them are over (jolly.h)
//   blossom           how many Crimson Blossoms we have and what they cost; blossom give, blossom wither; blossom alone 1: they
//                     stay without a session (blossoms.h)
//   mount                   every player's Torrent in our game, and what its owner's game says of it
//   mount shared 1          who runs a teammate's horse is shared out as for an enemy, as in the game; 0 as before
//   mount look 0..3         teammates' horses are made in this look, from the next load on; `off`: as their games tell.
//                           Our own horse is left alone
//   runners 0               who runs an enemy is shared out by the game's clocks alone, and the bosses that wait for the host
//                           are there for a guest only with the host (runners.h), both as in the game; 1 as before
//   parries 0               a parry counts only when the game that runs the enemy sees it, as in the game (parries.h); 1 as
//                           before. In every game of the session
//   runners fallen 0        whoever lies dead bids for enemies as the living do; 1 as before
//   runners often 0         our bids for enemies go out by the game's 5 s clock; 1 as before (each half second)
//   runners minds 0         we bid in full for an enemy whose mind the scripts have switched off here; 1 as before (next to nothing)
//   runners take | give | free | log, parry log | now     who runs one enemy, and what becomes of a parry (runnercmd.h)
//   late SECONDS           whoever joins next has our data only so much later, as over a slow line (unread.h); 0: at once
//   samespot 0              two players on one point push each other along, as in the game (samespot.h); 1 as before. In every
//                           game of the session
//   mount queue 1           players and horses go into the world after the enemies, as in the game; 0 as before
// To die: `health me 0`.

#include <cstddef>

namespace coop::rulescmd {

// The remote thread: true when the line is one of ours; it runs at the next tick.
bool remote(const char* line, char* reply, size_t size);
void tick();

}  // namespace coop::rulescmd
