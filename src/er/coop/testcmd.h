// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring, diagnostics builds: the commands for tests in the game (RemoteControl = true: a line in fpsu-cmd.txt, the
// answer in fpsu-remote.txt and the log), and a log line for each of the session's packets about the shared world.
// Everything here runs on the game's main thread, from the co-op's tick; nothing of it is in a release build.
//
//   state                      the player's block, position and health; the session, the login, the online bytes, the
//                              session library's Steam sign-in
//   chrs [N] [METRES]          the loaded characters, nearest first (20): number, block / selector, entity id, NpcParam,
//                              model, team, health, distance; in a session also the block's owner and whether we run it
//   blocks                     in a session: every block with an owner, and who
//   blocks room NUMBER         how many may have one, in our game (blockowners.h: 4096; the game's own: 128). A small number
//                              shows with two players what a full list does
//   flag ID [ID ..]            event flags, read
//   setflag ID 0|1             ... set, as the game's own scripts do
//   give KIND ID [NUMBER]      an item: weapon, armor, talisman, goods or ash, by its param row (goods 8000 1)
//   warp ENTITY                to a grace, by its asset entity (er-data\facts\graces.tsv, grace_entity: the Church of Elleh
//                              is 1042361950), as the graces' menu does
//   health me|#N|ENTITY HP     sets health (#N: from the last `chrs`). In a session it holds only when the block is ours
//   packets [on|off|HEX,HEX..] which packets have a log line (at first 35, 36, 42, 43, 45). Others than these are logged
//                              by number and size alone
//   gift [..]                  gifts for everybody in the session (handout.h): gift lot 100010, gift gesture 104, gift told lot 100010
//   lostkeys [again]           the key things that a visit had lost (lostkeys.h): what is lost now; again: look once more
//   signin                     the release for the Steam sessions (cutoff.h), then the session library's sign-in to
//                              Steam. It makes no session, and FromSoftware's login stays refused
//   flaglog [on|all|off|copy]  the event flags the game changes (worldflags.h)
//   coophooks [all]            which of our hooks have never run since the start (hookwatch.h; remote.cpp, any thread, the title too)
//
// A Steam id is never written: players are "me", "player N" (the place in the session's list) or "nobody".

#include <cstdint>
#include <string>
#include <vector>

namespace coop::testcmd {

// The loaded characters, for runnercmd.cpp (diagnostics builds only, on the game's main thread).
struct Found {
    uintptr_t ins = 0;    // ChrIns*, 0: none
    uint64_t handle = 0;  // block and selector, as they lie at ChrIns+70h
    uint32_t entity = 0;
    int npc = 0, model = 0, hp = 0;
    float metres = -1;  // from our player; below 0: not known
    uint64_t name = 0;  // by which the game finds it (chrname.h)
};
std::vector<Found> found();  // nearest first
// #N of the last `chrs`, an entity id, cNNNN (the nearest of that model), BLOCK/SELECTOR or /SELECTOR as `chrs` writes them.
bool pick(const std::string& name, Found* out);
std::string text(const Found& one);
std::string who(uint64_t steam_id);         // "me", "player N"
bool our_block(uint64_t handle);            // in a session: do we own the block of this character

// The two packet hooks. After dearxan (the code lies in regions Arxan puts back), before the game makes its session.
void install();
// The co-op's tick: runs the waiting commands.
void tick();

}  // namespace coop::testcmd
