// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the map scripts of a co-op guest run as if the world were its own (Dark Souls III's own_world_answer,
// rules.cpp), so a guest alone at the other end of the map opens doors, starts bosses and takes the ways the game keeps
// for the host. What they change in the world travels by worldflags.h. The exceptions, by event, are in eventlists.h:
//
//   1. scripts that still see another's world: the endings, the changes of the whole world, a journey's start;
//   2. scenes and warps that something shared sets off: they are for whoever is there, and nobody else's game shows them
//      or carries its player off, holds it still meanwhile, or moves the place where it rises. That goes for the host
//      too. Whoever has fallen, or watches the others' fight, sees none of them and stays: the death is still to come to
//      its end;
//   3. ways the game closes in multiplayer: open in a session of ours, for the host too.
//
// And the scenes themselves: in the game's own multiplayer a guest's script waits for the host's packet 68 before it
// shows one, for ever when the host's game does not run the same script. In a session of ours each game shows its own.
//
// And of a boss's two doors, the owner's and the guests', a guest has the owner's alone.
//
// Invaders keep all of the game's answers. A guest that leaves, or whose session is over, gets the game's own to "whose
// world is it" from that moment on, while it still stands in the host's world: nobody hears any more what it changes there.

#include <cstdint>
#include <string>
#include <vector>

namespace coop::ownworld {

// The hooks. After dearxan, before a save is loaded. False: one is not in, and the log names it; the co-op stays off.
bool install();
// The co-op's tick, after the session's.
void tick();
// Whether our player has fallen in a fight that goes on, or watches it (rules.cpp's; asked on the main thread). Without it
// only the health counts.
void set_absent(bool (*fn)());
// The same of another player of the session, by their id (asked on the main thread). Without it nobody has fallen.
void set_fallen(bool (*fn)(uint64_t id));
// Another co-op player is in a fight in that map (PeerInfo::fights): alive, and in no load. True also while one is in such a
// fight and it is not known where. Any thread.
bool friend_fights_in(uint32_t map);
// Our player stands that near to this entity, as a script would ask. The game's thread.
bool near_us(uint32_t entity, float metres);
// We are a co-op guest: from the host's welcome until our own world's flags are in use again.
bool guest();
// Our player has been set down in the room of a boss (the region of its door) and has not come through it: the scenes of that
// fight are ours all the same, until the next load. The game's thread.
void set_down_in(uint32_t region);
// A load of ours begins that leads on into the fight we are in: what we have stood in stays (fightplace.h).
void carried_on();
// A flag of the world was changed by this game's own code (worldflags.cpp), on any thread.
void changed_here(uint32_t flag, bool on);

// Diagnostics builds, the test command:
//   ownworld                   whose answers the scripts get now, the marks, what was answered
//   ownworld REGION            is our player in that region (the count the game gives)
//   ownworld ENTITY METRES     is our player that near to it
void command(const std::vector<std::string>& words);

}  // namespace coop::ownworld
