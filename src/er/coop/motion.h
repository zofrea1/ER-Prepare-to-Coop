// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// ELDEN RING: NOT PORTED. This is Dark Souls III's header, taken over so that the co-op's start runs with stubs
// (tools/make_er_stubs.py). What it says about the game, its addresses included, is Dark Souls III's. The agent who
// ports the module rewrites it for Elden Ring and takes these lines out.

// How the other players' characters move and animate in our world. Dark Souls III sends a player's behavior graph (its
// active states and variables) by itself, so their gait and their bonfire ceremonies show without us, unlike PTDE's
// and Remastered's (motion.cpp has what was read of it). The interface stays Remastered's, for session.cpp:
//
//  * Gait: nothing to report (kUnknown) and nothing to set.
//  * Bonfire ceremonies: which one a character plays is read here, ours is told to the others for their books, and a
//    copy the game's own sync left behind is put right.

#include <cstdint>
#include <vector>

namespace coop::motion {

enum Gait : int8_t { kUnknown = -1, kStand = 0, kWalk = 1, kRun = 2, kSprint = 3 };

// kHold / kRelease (1.5.0): the Death Knell's crouch, the sender's character held where its animation is (anim 0).
enum AnimKind : uint8_t { kStart = 0, kStop = 1, kHold = 2, kRelease = 3 };

struct Anim {
    uint8_t kind;  // 0 an event animation starts, 1 the event animation is stopped, 2/3 the Knell's hold
    int32_t anim;
    uint8_t loop;
};

// The bonfire's warp (Lua_Warp 0x491D70; DSR 7725).
constexpr int kWarpAnim = 68100;

bool install();
// Bonfire event animations are passed on to the other players and shown here (default on).
void set_bonfire_animations(bool on);

// Our own gait this frame (game thread, every frame).
Gait local_gait();
// Event animations the local player started or stopped since the last call.
std::vector<Anim> take_local_anims();
// The synced event animation the local player is looping right now (the bonfire sit), 0 none.
int local_loop_anim();

// Remastered's stick tilt for the gait message (since 2026-11-21); 0 here.
constexpr double kWalkStickScale = 2000.0;
uint8_t local_walk_stick();
// The gait another player reports: not needed here (above).
void set_remote_gait(uintptr_t chr, Gait gait, int walk_stick = -1);
void clear_remote_gaits();
// Another player's ceremony started or stopped. The game's own sync shows it, so nothing is done at the first ask; when
// it is asked for again 2 s later and their character here still does not show it, it is put right with the game's own
// start (the sitting loop only) or stop. False when nothing was done.
bool play_remote_anim(uintptr_t chr, const Anim& a);
// The synced event animation that character is looping in our game, 0 none.
int remote_loop_anim(uintptr_t chr);
// The synced event animation that character plays (looping or not), 0 none.
int remote_open_anim(uintptr_t chr);
// Any event animation the character plays (a bonfire ceremony, a door, a lever, the fog gate, ...: 60000..69999 of its
// animation set), 0 none.
int held_event_anim(uintptr_t chr);
// The character sits at a bonfire, past the rest (the sitting loop).
bool seated(uintptr_t chr);
// True for the animations that are passed on (Remastered Seamless Co-op's list).
bool synced_anim(int anim);
// The Death Knell's arrival (knell.cpp): Remastered passes it on to the others. Here the game's own sync does (its state
// is one of those it sends), so this does nothing.
void send_knell_arrival(int anim);
// An event animation (60000s) started on a character here, once, as the game's own events start one. False when the
// character has no event module or the game's start is not this build's.
bool start_event_anim(uintptr_t chr, int anim);
// An event fired at a character's behavior graph by its name (L"W_DamageLarge"), as the game's scripts fire theirs.
bool fire_graph_event(uintptr_t chr, const wchar_t* event);
// The Death Knell's crouch (1.5.0): the others hold our character's animations where they are (on) or let them go.
void send_knell_hold(bool on);
// A character's animations held where they are (its behavior graph's speed at 0), or let go again at the speed they
// had. False when the character has no graph to hold.
bool hold_anims(uintptr_t chr, bool on);
// Its animations are held (by hold_anims, or by anything else that set that speed to 0).
bool anims_held(uintptr_t chr);
// After a load: the characters held before it are gone.
void forget_held();
// One of those arrivals (a start of it from another player is shown): none here, the game's own sync shows them.
bool knell_arrival_anim(int anim);
// How long one of them plays, to where its player can act again (the arrivals' TAE windows; the price's stagger).
double knell_anim_seconds(int anim);

// Diagnostics (world.cpp's `anims` and `animtest`): one character's animation in the log, with the states our game
// last sent for ours; the game's own start of the sitting loop, or its stop, on a character here.
void log_anims(uintptr_t chr, const char* who);
bool test_anim(uintptr_t chr, bool sit);

}  // namespace coop::motion
