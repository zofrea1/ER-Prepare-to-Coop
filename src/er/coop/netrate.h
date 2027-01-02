// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what our game makes of the places that the others' games send (sendrate.h sends). The rules are netwalk.h's, without
// game code.
//
// At every rate, the game's own too:
// - Two places that come close together are no jump. The game puts a character down at once when the way is more than 16 m/s
//   (people) or 20 (players) in the time since the last place, whatever is left of the way before. A warp stays one.
// Above the game's own rate (NetworkTickRate):
// - The way to a new place is given the time since the last one plus a margin (NetworkSmoothing, DynamicSmoothing): the game
//   gives a tenth or a twentieth, 1 ms at 60 a second, and a place a little late made the character stand.
// - An enemy that changes hands walks on, and gives its lead over the new runner up over the next steps. In the game it stood until
//   the first place came, and then jumped or ran back to it; or went to a place that had lain there since our game took it over.
//
// A character is drawn about one update and its margin behind, plus the way of the packet: 45 ms at 60 a second on an even line.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace coop::netrate {

constexpr int kVanilla = 15;        // the game's own: a clock of 0.067 s, 12 a second at 60 frames
constexpr int kMaxSmoothing = 200;  // ms

// After dearxan. False when something of it did not match this version of the game: named in the log, all of it is off, and the
// others are told to keep the game's own rate (session::set_net_ready).
bool install();
// NetworkSmoothing in ms (0 .. kMaxSmoothing): the margin for late places above the game's own rate.
void set_smoothing(int ms);
// DynamicSmoothing: each character's own margin, from how evenly its places come (25 ms .. kMaxSmoothing; NetworkSmoothing is
// where it starts). Off: NetworkSmoothing for all.
void set_dynamic(bool on);
// The margin in ms that a character is drawn with now, by what moves it (chr+588h of a character that another game moves);
// -1 for none (the game's own rate, or no place came lately).
int smoothing_ms(uintptr_t manip);
// Our own game moves this character in every so many frames (chr+B4h: 1, or 2, 5, 30 for who is far off or out of our picture).
int every(uintptr_t chr);
// The packet of places that has just been read is from this player (rests.cpp knows).
void places_from(uint64_t player);
// Each frame, the game's main thread: the session's rate (session::net_rate). 0, or kVanilla and below: the game's own,
// where only a jump that is none is changed.
void tick(int rate);
// SmoothPlayers. Any thread. Then each frame, the game's main thread: every other player's character here, and their horses. The game
// saves on characters when it is slow or many are near (chr+B4h), and a friend who is moved by half seems to slide. Each has a
// limit of its own (+B8h, below 0 none), which the game asks last: 0, in every frame.
void set_smooth_players(bool on);
void every_frame(const std::vector<uintptr_t>& others);
// Each frame, the same thread: the characters of the other co-op players here. Once a minute the log says how far the game saved on them.
void watch_saving(const std::vector<uintptr_t>& friends);
// Diagnostics: `netrate`; `netrate take 0|1` (all of the game's own, or ours), `netrate dynamic 0|1`, `netrate saving`.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::netrate
