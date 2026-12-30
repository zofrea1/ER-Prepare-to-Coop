// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how often our game tells the others where our character and the enemies it runs are (NetworkTickRate). What the
// others' games make of it is netrate.h's.
//
// The game has one clock for both, CSSessionManager+1CCh: at 0.067 s it sends our character's place (packet 1) and begins a
// round of the enemies' places (packet 4: 30 of them at most in a packet, one packet sent a frame). It is put back to 0 and not by
// 0.067, so at 60 frames a second it is every fifth frame: 12 a second. Three slower clocks (who runs which enemy, health)
// wait for this one too, and only get more exact when it goes faster.
//
// In our session the clock is ours: ready in the frame nearest to when the next update is due, not ready in any other. The
// host's rate holds for all. The game sends to everybody at once, so as long as one of the players has a version that does
// not know the rate, the game's own holds: their game puts a character at once where two updates come close together.
//
// The game's round names every enemy that it runs, 19 bytes each, also those that stand. Above its own rate those that have
// not moved are left out, but for one time in kStill: 27 enemies would be 31 KB a second to each player.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace coop::sendrate {

constexpr int kGames = 15;  // 1 / 0.067
constexpr int kMost = 60;
constexpr double kStill = 0.25;  // s

// When an update is due: `rate` a second on average, at most one a frame.
class Due {
  public:
    // `dt`: this frame's seconds. True: this frame sends.
    bool frame(double dt, int rate) {
        const double gap = 1.0 / rate;
        m_since += dt;
        if (m_since < gap - dt / 2) return false;
        m_since -= gap;
        if (m_since > gap / 2) m_since = gap / 2;  // too few frames for the rate: nothing is made up for
        return true;
    }

  private:
    double m_since = 0;
};

// Which of the characters that we run have moved since the others were last told.
class Moved {
  public:
    struct Pose {
        float at[7] = {};  // place, and facing as a quaternion
    };
    bool tell(uint64_t who, const Pose& pose, double now) {
        Told& t = m_told[who];
        bool same = t.when > 0 && now - t.when < kStill;
        for (int i = 0; same && i < 7; ++i) same = std::fabs(pose.at[i] - t.pose.at[i]) < (i < 3 ? 0.005f : 0.0005f);
        if (same) return false;
        t = {pose, now, t.pose, t.when};
        return true;
    }
    // The middle of our world moves (horseplace.h): what is told from here on is in other numbers than what was told before.
    void world_moves(double now) { m_moves = now; }
    // How it walked when the others were last told, m/s; 0 when it stood. False: not told lately. (Another game has just taken it
    // over: netwalk.h.)
    bool speed(uint64_t who, double now, float to[3]) const {
        const auto it = m_told.find(who);
        if (it == m_told.end() || now - it->second.when > kStill + 0.1) return false;
        const Told& t = it->second;
        if (t.before_when < m_moves && m_moves <= t.when) return false;  // (8 to 40 m that it never went)
        const double gap = t.when - t.before_when;
        const bool walked = gap > 0 && gap < 0.15 && now - t.when < 0.15;
        for (int i = 0; i < 3; ++i) to[i] = walked ? static_cast<float>((t.pose.at[i] - t.before.at[i]) / gap) : 0.0f;
        return true;
    }
    void clear() { m_told.clear(); }
    size_t known() const { return m_told.size(); }

  private:
    struct Told {
        Pose pose;
        double when = 0;
        Pose before;
        double before_when = 0;
    };
    std::unordered_map<uint64_t, Told> m_told;
    double m_moves = -1;
};

bool install();
// Each frame, the game's main thread: the session's rate (session::net_rate), 0: the game's own.
void tick(int rate);
// A character that our game has run until now (its handle): how it walked. False when it was not told of lately.
bool speed_of(uint64_t who, float to[3]);
// Diagnostics: `sendrate`, `sendrate N` (0: the session's again), `sendrate all 0|1` (also who stands).
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::sendrate
