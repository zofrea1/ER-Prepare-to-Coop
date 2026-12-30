// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Which of the game's notices a session of ours leaves out (notices.h). That an invader reads our line instead, in every end:
// tests/er/session_test.cpp.
#include "../src/er/coop/notices.h"

#include <cstdio>
#include <initializer_list>

namespace notices_test {

inline int run() {
    using namespace coop::notices;
    int failed = 0;
    const auto is = [&](We we, uint16_t row, uint8_t type, bool out, const char* what) {
        if (left_out(we, row, type) == out) return;
        ++failed;
        std::printf("FAILED: notice %u for type %u: %s\n", row, type, what);
    };
    constexpr uint8_t kDuelist = 2, kHunter = 6;
    for (const auto row : std::initializer_list<uint16_t>{106, 112, 121, 151, 161, 211, 223, 231, 241, 260, 262, 265, 271, 273}) {
        is(We::Invader, row, kInvader, true, "an invader of ours reads our own line");
        is(We::Party, row, kInvader, false, "about an invader, in the party's games: as the game does");
        is(We::NoSession, row, kInvader, false, "without a session of ours: as the game does");
        is(We::NoSession, row, kCoOperator, false, "without a session of ours: as the game does");
    }
    // Who has died or is gone: our own line alone, for a friend and for an invader. The story's invaders keep the game's.
    for (const auto row : std::initializer_list<uint16_t>{230, 232, 240, 242, 250, 252, 270, 272}) {
        for (const uint8_t type : {kCoOperator, kInvader, kInvaderJoins}) {
            for (const We we : {We::Party, We::Invader}) is(we, row, type, true, "ours alone");
            is(We::NoSession, row, type, false, "without a session of ours: as the game does");
        }
        for (const uint8_t type : {uint8_t{21}, uint8_t{22}, uint8_t{23}, uint8_t{24}, kDuelist, kHunter}) {
            is(We::Party, row, type, false, "one of the story's people, or of the game's own players: as the game does");
        }
    }
    for (const auto row : std::initializer_list<uint16_t>{200, 202, 203}) {
        for (const uint8_t type : {kInvader, kInvaderJoins}) is(We::Party, row, type, row != 203, "a player who invades: ours alone");
        for (const uint8_t type : {uint8_t{21}, uint8_t{22}, uint8_t{23}, uint8_t{24}}) is(We::Party, row, type, false, "the story's invaders: the game's");
        for (const We we : {We::Party, We::Invader}) is(we, row, kCoOperator, true, "about a friend: ours alone");
    }
    is(We::Invader, 104, kInvader, false, "the search");
    for (const auto row : std::initializer_list<uint16_t>{101, 103}) {
        for (const uint8_t type : {uint8_t{3}, kInvader}) is(We::Invader, row, type, true, "our invader's own way in");
        is(We::Party, row, 3, false, "another's character: as the game does");
        is(We::Party, row, kCoOperator, true, "our guest's way in");
    }
    is(We::Party, 271, kCoOperator, true, "a guest of ours");
    for (const We we : {We::NoSession, We::Party, We::Invader}) {
        for (const uint8_t type : {kCoOperator, kInvader, kDuelist}) {
            is(we, 261, type, we == We::Party && type == kCoOperator, "the area's boss: our own line names it to the party");
        }
    }
    is(We::Party, 271, kDuelist, false, "a character the game itself has summoned");
    is(We::Party, 271, kHunter, false, "a hunter");
    return failed;
}

}  // namespace notices_test
