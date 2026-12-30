// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: two co-op players who come to stand on the same point, as after a death each at one grace (samespot.cpp).
//
// Nobody is pushed by another character here. Each one's body (an upright capsule) moves itself out of what it stands in, faster
// the deeper it is (45F000, 466070, C5D540), and each game does that for its own player and for the friend's copy. The way is the
// line from the other's axis to its own. Where the two axes lie within 8 mm there is no such line, and it is a way that is the same
// for every body: the world's +x. So both players went that way, each in their own game; and as a copy follows its player 0.135 s
// late, each one's game saw the friend just BEHIND its own player from then on, and pushed it further: 12 m side by side at
// 2.4 m/s, until a wall stopped them (all of five rounds, 2026-12-28). 11 mm apart they parted as one would expect.
//
// So the way is chosen for them there. Each player has a point on a circle, made of their Steam id, and two of them part along the
// line between their points: opposite ways, and the same two ways in every game, without a word between the games. However many
// stand on one spot, each has a way out, the one outwards. All else is the game's own, how fast they go too, and from the next
// frame or two on, when there is a line between them, the way as well.
//
// Two who are pushed the same way by a third one can come to such a slide too (seen in the test's model only, once in some thousand
// starts of three). It is known by what never happens else: a player who does not walk is deep in a friend for half a second, and
// has gone half a metre in that time (Slide). Then one of the two, the one with the smaller Steam id, is not pushed by the other for
// a moment, and the other goes. The game has that itself: a contact between an invader and an enemy is given the body's own speed
// (C5F1A5), and neither stops nor moves it. Players who stand close because there is no room, on a lift or a bridge, go nowhere once
// they have been pushed apart as far as it goes, and from then on all is the game's own.

#include <cmath>
#include <cstdint>

namespace coop::samespot {

constexpr float kSame = 0.02f;   // m between the axes: on the same point. Nobody walks so far into another
constexpr float kLevel = 0.5f;   // m up or down: not one who stands on the other's head

struct Way {
    float x = 0, z = 0;  // of length 1; both 0: the game's own
};

// A player's point on the circle.
inline Way point(uint64_t id) {
    const double turn = static_cast<double>((id * 0x9E3779B97F4A7C15ull) >> 32) / 4294967296.0 * 6.283185307179586;
    return {static_cast<float>(std::cos(turn)), static_cast<float>(std::sin(turn))};
}
// The way of the first one's body out of the second one's. x, up, z: from the second one's place to the first one's.
inline Way way(uint64_t me, uint64_t other, float x, float up, float z) {
    if (!me || !other || me == other) return {};
    if (!(x * x + z * z < kSame * kSame) || !(std::fabs(up) < kLevel)) return {};  // (also a place that is no number)
    const Way a = point(me), b = point(other);
    const float dx = a.x - b.x, dz = a.z - b.z, d = std::sqrt(dx * dx + dz * dz);
    if (d < 0.0001f) return {me < other ? -1.0f : 1.0f, 0};
    return {dx / d, dz / d};
}

constexpr float kDeep = 0.7f;     // m between the axes: in one another. Side by side they are 0.85 m apart, walking against each other too
constexpr double kAfter = 0.5;    // s of that: the game parts two of them in half the time
constexpr float kGone = 0.5f;     // m in that time: 1.7 m/s and more is a slide's (200 ms late), and 2.4 as recorded
constexpr float kStands = 0.3f;   // m/s of its own motion: no more is standing, also dead or getting up
constexpr double kLets = 1.5;     // s; if the other is still there then, it cannot go, and the game's own pushing holds

// Our player and one friend, each frame.
class Slide {
public:
    // Is our player not pushed by this friend now? x, z: our place; flat, up: m from the friend's; walks: m/s, our own motion's.
    bool frame(uint64_t me, uint64_t other, float x, float z, float flat, float up, float walks, double now) {
        if (!(me < other) || !me || !(flat < kDeep) || !(std::fabs(up) < kLevel) || !(walks < kStands)) {
            since_ = lets_ = -1;
            return false;
        }
        if (lets_ >= 0 && now >= lets_ && now - lets_ < kLets) return true;
        if (lets_ >= 0 || since_ < 0 || now < since_) {
            begin(x, z, now);
            return false;
        }
        if (now - since_ < kAfter) return false;
        const bool gone = std::hypot(x - x_, z - z_) >= kGone;
        begin(x, z, now);
        if (gone) lets_ = now;
        return gone;
    }

private:
    void begin(float x, float z, double now) {
        x_ = x, z_ = z, since_ = now, lets_ = -1;
    }
    float x_ = 0, z_ = 0;
    double since_ = -1, lets_ = -1;
};

// ---------------------------------------------------------------- the game's side (samespot.cpp)
bool install();  // false: a hook is not in, and two on one point slide as in the game
void tick();     // every frame on the game's main thread
// Diagnostics, for `samespot`: off, all is the game's own. Each meeting has a line in the log by itself.
void set_on(bool on);

}  // namespace coop::samespot
