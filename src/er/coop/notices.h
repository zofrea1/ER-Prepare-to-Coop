// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: which of the game's own notices about players in each other's worlds a session of ours leaves out (text.cpp asks
// it at kNoticeHidden): our own lines say what happened. No game code here: tests/er_notices_test.h, tests/er/session_test.cpp.
//
// NetworkMsgParam's rows (the English texts):
//   100-103 "Summoning cooperator...", "You are being summoned to another world..." and their like; 105, 106, 110, 112,
//   120-122, 150-152, 160-162 it could not be done; 200-203 "Furled Finger X summoned as a cooperator"; 211, 213
//   "Objective accomplished. Returning to your world."; 230-232 a co-operator has died; 240-242, 270-272 has returned to
//   their world, a connection error; 250-252 was sent home; 260 the host has died; 262, 265, 273 the host has left the area.
// They stay: 104, 107, 108 (searches of invaders and hunters), 130, 131 (the summoned one died at home), 280 and up (the
// colosseum).
// 261, "You may now challenge the area boss", goes: the host's game sends it to every guest when the host goes through a boss's
// mist. Our own line says who fights which boss, whoever began it (team.cpp, fight_begun), and this one held it up for five
// seconds.
// Each row has a text for each kind of character. A guest of ours has type 1, a co-operator, and an invader of ours type 15, or
// that of the join, 3. The game's own summoned characters, the story's invaders and hunters have others, and keep their notices.
// That an invader of ours has come, has died or is gone, our own line says, in every game of the session: one line for each.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iterator>

namespace coop::notices {

enum class We : uint8_t { NoSession, Party, Invader };  // in a session of ours (and for a minute after it)

constexpr uint8_t kCoOperator = 1, kInvader = 15, kInvaderJoins = 3;

constexpr uint16_t kNotOurs[] = {100, 101, 102, 103, 105, 106, 110, 112, 120, 121, 122, 150, 151, 152, 160, 161, 162,
                                 200, 201, 202, 203, 211, 213, 230, 231, 232, 240, 241, 242, 250, 251, 252, 260, 262,
                                 265, 270, 271, 272, 273};
// What an invader's own game says about the end of their invasion, or of a try. All that ends one of ours comes to the game as
// a session that breaks off: "A connection error occurred. Returning to your world."
constexpr uint16_t kInvasionEnds[] = {106, 112, 121, 151, 161, 211, 213, 223, 231, 233, 234, 241, 244, 251, 260, 262, 265, 271, 273};

// On an invader's own way in: "Invading another world...", twice, for the character type of the join (3), not the one they
// have in our session.
constexpr uint16_t kInvaderComes[] = {101, 103};

// Another player has come in, and has died, has returned to their world, lost the connection or was sent home: in a host's game, in
// a guest's.
constexpr uint16_t kAnotherCame[] = {200, 202}, kAnotherGone[] = {230, 232, 240, 242, 250, 252, 270, 272};

constexpr uint16_t kBossOpen = 261;

inline bool left_out(We we, uint16_t row, uint8_t type) {
    const auto in = [row](const auto& rows) { return std::find(std::begin(rows), std::end(rows), row) != std::end(rows); };
    if (we == We::NoSession) return false;
    if (we == We::Party && row == kBossOpen && type == kCoOperator) return true;
    if ((type == kInvader || type == kInvaderJoins) && (in(kAnotherCame) || in(kAnotherGone))) return true;
    return (type == kCoOperator && in(kNotOurs)) || (we == We::Invader && (in(kInvasionEnds) || in(kInvaderComes)));
}

// Who we are in our session, and for a minute after it: the way home, and what the game says on it, come behind its end.
class Who {
public:
    void set(bool active, bool invader, uint64_t now_ms) {
        if (active) invader_ = invader;
        if (active_.exchange(active) && !active) until_ = now_ms + 60000;
    }
    We now(uint64_t now_ms) const {
        if (!active_ && now_ms >= until_) return We::NoSession;
        return invader_ ? We::Invader : We::Party;
    }

private:
    std::atomic<bool> active_{false}, invader_{false};
    std::atomic<uint64_t> until_{0};
};

}  // namespace coop::notices
