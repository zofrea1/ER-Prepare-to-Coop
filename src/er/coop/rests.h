// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the world put back by a rest, in every game of the session at the same moment; the packets about the world
// before it, which are dropped; and a grace that can be used in a session. team.cpp asks teamlogic.h what to do. Main thread.

#include <cstdint>
#include <string>

namespace coop::rests {

int install();  // returns how many hooks could not go in
void tick();
void load_ended();

void start_reset();   // the game's own reset of the world, now
bool resetting();     // it is under way
bool seated();        // our character sits at a grace
// Behind every packet our game has sent so far: "our reset `n` is done". False: the game's session does not send now.
bool send_marker(uint32_t n);

// A reset clears the flags of the moment some frames after it has begun, right before the scripts begin anew (worldflags.cpp has
// the hook there): it has begun and is still to come to that; and now they are cleared. Then the other games are told, so that
// they know which of the flags that our scripts set belong to the new world.
bool flags_go_yet();
void flags_begin_anew();

std::string report();  // for the diagnostics command

// For the test commands, which log packets. Most of those that are read are read under the library's lock, where nothing may be
// logged, nor Steam asked for a name: while reading() is true their hook keeps still, and `read_out` is called after it.
bool reading();
extern void (*read_out)(uintptr_t man, uintptr_t member, uint32_t id, const void* data, uint32_t size);

// For killpay.cpp. The game gets a packet about a death now; `before`: it does not, the packet spoke of the world before our
// last reset. On whatever thread the game reads. And: our world is put back now.
extern void (*death_told)(const void* packet, uint32_t size, bool before);
extern void (*world_put_back)();

}  // namespace coop::rests
