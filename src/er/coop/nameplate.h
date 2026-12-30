// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what stands beside another player's name (OverheadPlayerDisplay, with the values of the Dark Souls editions):
// over their head, in the list at the left when they are out of view, and at an invader's health bar.
//
// "lerp" is measured here. The game does not put another player's character where the newest packet says, it walks it there:
// in 1.05 times the time that has passed between that packet and the one before (3D62B0), or 1.1 times for a horse (3D4730),
// so that the next one comes just before it arrives. That time is how far behind the packets a character is drawn. In the
// Dark Souls editions the number is the mod's own margin for late packets (netrate.h), which this edition does not have; what
// it tells a player is the same.

#include <cstdint>

namespace coop::nameplate {

constexpr int kMost = 5;  // OverheadPlayerDisplay: 0 to 5

struct Parts {
    bool level, deaths, ping, lerp;
};
constexpr Parts parts_of(int mode) {
    switch (mode) {
        case 0: return {false, false, false, false};
        case 1: return {false, false, true, false};
        case 2: return {true, false, false, false};
        case 3: return {false, true, false, false};
        case 4: return {true, false, true, false};
        default: return {true, false, true, true};
    }
}

// How long one character takes to where its newest packet says, from what the game keeps about it each frame.
class Behind {
  public:
    // `walker`: what moves the character (another one: it has mounted, or was made again). `packet`: the newest packet's
    // number, 0 where the game keeps none. `since`: the game's seconds since that packet. `share`: of the time between two
    // packets, what the way takes.
    void frame(uintptr_t walker, uint32_t packet, float since, float share) {
        if (walker != m_walker) {
            *this = Behind{};
            m_walker = walker;
        } else if (packet != m_packet || since < m_since) {
            // (What stood there a frame ago is what the game has just reckoned with. Above 2 s it does not walk but jumps.)
            const float way = m_since * share;
            if (m_seen && m_since > 0 && m_since <= kJump) m_way = m_way < 0 ? way : m_way + (way - m_way) * kNew;
            m_seen = true;
        }
        m_packet = packet;
        m_since = since;
    }
    // Milliseconds, -1: not known, or no packet for a while.
    int ms() const { return m_way < 0 || !(m_since <= kJump) ? -1 : static_cast<int>(m_way * 1000.0f + 0.5f); }

  private:
    static constexpr float kJump = 2.0f, kNew = 0.1f;
    uintptr_t m_walker = 0;
    uint32_t m_packet = 0;
    float m_since = 0, m_way = -1;
    bool m_seen = false;  // a packet has come: the time before the first one is none between two
};

// A foe who is locked on or was hit has the game's bar for foes over their head, with the same name and words: then the
// player's tag is not there as well. That happens to a duellist (tome.h), whose character has a friend's type: an invader's has
// no tag at all.
constexpr bool tag_stands(bool the_game_says, bool foe, bool bar_shown) { return the_game_says && !(foe && bar_shown); }

// After dearxan. What does not go in is named in the log, and the name stands there alone.
void install();
void set_mode(int mode);  // any thread
// Each frame, after the session's tick.
void tick();

}  // namespace coop::nameplate
