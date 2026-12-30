// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// What is open to everyone, as the player reads it: once on entering the game, and after a join that found no world, where it is
// what the other choices of "Who can join" would find. The lines, their order and their conditions are Dark Souls III's
// (src/ds3/coop/session.cpp, world_notice_say and tell_other_worlds). Counting and wording only: session.cpp asks Steam, and
// shows each line once.

#include "lang.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace coop::openworlds {

// "Who can join", as it stands.
enum class Mode { Password, Open, Free };

// The players in a world (its host and its invaders included) and its room, as its lobby says them (kLobbyKeyPlayers).
inline std::string fill(int players, int room) { return std::to_string(players) + "/" + std::to_string(room); }
// False: the lobby does not say (a test build from before 1.0.0): its host is there.
inline bool read_fill(const std::string& s, int* players, int* room) {
    int p = 0, r = 0;
    const bool said = sscanf_s(s.c_str(), "%d/%d", &p, &r) == 2 && p > 0 && r > 0;
    *players = said ? p : 1;
    *room = said ? r : 2;
    return said;
}

struct Count {
    bool open_known = true, free_known = true;  // Steam has answered; what it has not said is not called empty
    int open = 0, open_players = 0;      // no password, progress saved
    int free_players = 0;                // in the fullest free play world
    int locked = 0, locked_players = 0;  // a password opens them
    void add_open(int players) { ++open, open_players += players; }
    void add_free(int players) { free_players = std::max(free_players, players); }
    void add_locked(int players) { ++locked, locked_players += players; }
};

struct Line {
    const wchar_t* text;
    int first = -1, second = -1;  // what stands for its {}; -1: it has none
};

constexpr const wchar_t* kOpenHere = TR(L"Open worlds (progress saved): {} open, {} playing. Use the Pilgrim's Lantern to join");
constexpr const wchar_t* kOpenHereSet =
    TR(L"Open worlds (progress saved): {} open, {} playing. To join, set \"Who can join\" to Open world");
constexpr const wchar_t* kOpenNone = TR(L"Open worlds (progress saved): none is open. Use the Hearth Bell to open yours");
constexpr const wchar_t* kOpenNoneSet =
    TR(L"Open worlds (progress saved): none is open. To open yours, set \"Who can join\" to Open world");
constexpr const wchar_t* kFreeHere = TR(L"Free play: {} players are in the free play world. Use the Pilgrim's Lantern to join");
constexpr const wchar_t* kFreeHereOne = TR(L"Free play: 1 player is in the free play world. Use the Pilgrim's Lantern to join");
constexpr const wchar_t* kFreeEmpty = TR(L"Free play: no free play world is open. Use the Pilgrim's Lantern to open one");
constexpr const wchar_t* kFreeHereSet =
    TR(L"Free play: {} players are in the free play world. To join, set \"Who can join\" to Free play");
constexpr const wchar_t* kFreeHereOneSet =
    TR(L"Free play: 1 player is in the free play world. To join, set \"Who can join\" to Free play");
constexpr const wchar_t* kFreeEmptySet =
    TR(L"Free play: no free play world is open. To open one, set \"Who can join\" to Free play");
constexpr const wchar_t* kPasswordHereSet =
    TR(L"Password worlds: {} open, {} playing. To join, set \"Who can join\" to Friends / Password");

// On entering the game: the open worlds, then the free play world where it is offered.
inline std::vector<Line> on_entering(const Count& c, Mode mode, bool free_offered) {
    std::vector<Line> out;
    const bool open = mode == Mode::Open, free_play = mode == Mode::Free;
    if (!c.open_known) {
    } else if (c.open > 0) {
        out.push_back({open ? kOpenHere : kOpenHereSet, c.open, c.open_players});
    } else {
        out.push_back({open ? kOpenNone : kOpenNoneSet});
    }
    if (!free_offered || !c.free_known) return out;
    if (c.free_players <= 0) {
        out.push_back({free_play ? kFreeEmpty : kFreeEmptySet});
    } else if (c.free_players == 1) {
        out.push_back({free_play ? kFreeHereOne : kFreeHereOneSet});
    } else {
        out.push_back({free_play ? kFreeHere : kFreeHereSet, c.free_players});
    }
    return out;
}

// After a join that found no world: what is open under the other choices. Nothing is open there: nothing is said.
inline std::vector<Line> elsewhere(const Count& c, Mode mode, bool free_offered) {
    std::vector<Line> out;
    if (mode != Mode::Open && c.open > 0) out.push_back({kOpenHereSet, c.open, c.open_players});
    if (mode != Mode::Free && c.free_players > 0 && free_offered) {
        if (c.free_players == 1) {
            out.push_back({kFreeHereOneSet});
        } else {
            out.push_back({kFreeHereSet, c.free_players});
        }
    }
    if (mode != Mode::Password && c.locked > 0) out.push_back({kPasswordHereSet, c.locked, c.locked_players});
    return out;
}

}  // namespace coop::openworlds
