// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: free play's rules (docs/FREE-PLAY.md), without the game and without Steam: what its lobby says, which of two
// worlds is the older one, who fits into which, whose turn it is to open the next one, and the fixed rules of such a world.
// session.cpp carries them out; the times are Dark Souls III's, but for the turns, which count from a player's own arrival at
// home here (Elden Ring's loads are long, and long for some).

#include "../../shared/joinproof.h"
#include "../../shared/levelcap.h"
#include "session.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace coop::freeplan {

// ---------------------------------------------------------------- times, in seconds
constexpr double kOffer = 60;        // "use it again to open one" stands for so long
constexpr double kPassOver = 120;    // a world that did not take us, or did not answer
constexpr double kPassOverFull = 30;
constexpr double kFirstLook = 4;     // between two worlds: the first look for another, once our own world stands
constexpr double kLookEvery = 8;     // ... and the next ones
constexpr double kTurn = 8;          // each player before us in the order has so long to open the next world
constexpr int kTurnsMost = 6;
constexpr double kReopen = 30;       // a host whose own world closed
constexpr double kYielded = 120;     // ... and one who closed it for an older one
constexpr double kMergeEvery = 30, kMergeAge = 20;  // a host looks for an older world; ours is at least so old
constexpr double kBeatEvery = 10;    // a host's sign of life in the lobby
constexpr uint32_t kBeatDead = 60;   // ... which is this old: nobody opens there
constexpr double kRemindEvery = 900;
constexpr double kTitleWithin = 25;  // the title that was asked for; then the player reads how to get there
constexpr double kAskAgain = 0.5;

// ---------------------------------------------------------------- what the lobby says
struct World {
    uint64_t lobby = 0;
    uint32_t born = 0;  // when it was opened, by Steam's clock
    uint32_t tie = 0;   // a number of its own, for two of the same second
    uint32_t beat = 0;  // its host's last sign of life, by Steam's clock
    int players = 0;    // in it, its host and its invaders included
    int room = 0;
};
inline std::string words(const World& w) {
    char b[80];
    std::snprintf(b, sizeof(b), "%u %u %u %d %d", w.born, w.tie, w.beat, w.players, w.room);
    return b;
}
inline bool read(const std::string& s, World* w) {
    std::istringstream in(s);
    World r;
    if (!(in >> r.born >> r.tie >> r.beat >> r.players >> r.room)) return false;
    if (!r.born || r.players < 1 || r.room < 2 || r.room > session::kMaxSessionPlayers) return false;
    r.lobby = w->lobby;
    *w = r;
    return true;
}

// The word that a search asks for. Only games that can play together find each other: it has the game's data and maps in it.
// `realm`: FreePlayRealm, a test's own (never a real player's). It is no secret, and need not be dear to try.
inline std::string key(const std::string& realm, uint32_t version, const uint8_t data[32], const uint8_t maps[32]) {
    std::string s = "ptcer/free/1/" + realm + "/" + std::to_string(version) + "/";
    s.append(reinterpret_cast<const char*>(data), 32);
    s.append(reinterpret_cast<const char*>(maps), 32);
    uint8_t hash[32];
    joinproof::sha256(s.data(), s.size(), hash);
    char hex[33] = {};
    for (int i = 0; i < 16; ++i) std::snprintf(hex + 2 * i, 3, "%02x", hash[i]);
    return hex;
}
// What stands for the password when such a player knocks: nobody comes into a free play world whose own save is not put away.
inline std::string password(const std::string& realm) { return "ptcer/free/knock/1/" + realm; }

// ---------------------------------------------------------------- which world
inline bool older(const World& a, const World& b) { return a.born != b.born ? a.born < b.born : a.tie < b.tie; }

enum class Fit { Yes, Full, TooBig, Dead };
// For `players` of us, whose games all have room for at least `room`. A world never gets smaller for who comes in, so one that
// holds more than our game does is not for us. `clock`: Steam's, 0 not known.
inline Fit fit(const World& w, int players, int room, uint32_t clock) {
    if (clock && w.beat && clock > w.beat && clock - w.beat > kBeatDead) return Fit::Dead;
    if (w.room > room) return Fit::TooBig;
    return w.players + players <= w.room ? Fit::Yes : Fit::Full;
}

// How many of the others go before us, by their Steam ids: every game of the world comes to the same order by itself.
inline int rank(const std::vector<uint64_t>& others, uint64_t self) {
    const auto before = std::count_if(others.begin(), others.end(), [self](uint64_t id) { return id < self; });
    return static_cast<int>(std::min<std::ptrdiff_t>(before, kTurnsMost));
}

// ---------------------------------------------------------------- the world's rules
// Fixed, whatever its host's settings say: invaders come and go freely, whatever their level, with no pause between two and as
// many as there is room for; the invasions' rewards and more item discovery; and the room that this game has.
inline session::Config rules(const session::Config& own) {
    session::Config c = own;
    c.password.clear();
    c.friends_only = c.friends_join = false;
    c.allow_invaders = c.invasion_rewards = c.invasion_bonus = true;
    c.invasion_cooldown_s = 0;
    c.invader_level_gap = levelcap::kGapOff;
    c.extra_invaders = session::kMaxSessionPlayers;
    c.max_players = std::max(players::kGamePlayers, own.room);
    return c;
}
// How often a second the games tell where everybody is falls with how many are there (the other editions' steps); a host who has asked
// for less keeps it.
inline int net_rate(int own, int here) { return std::min(own, here <= 8 ? 60 : here <= 16 ? 30 : here <= 32 ? 20 : 15); }

}  // namespace coop::freeplan
