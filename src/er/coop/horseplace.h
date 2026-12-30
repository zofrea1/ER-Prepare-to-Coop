// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: where a teammate's Torrent is in our world. No game code: mounts.cpp gives it the game, tests/er_horse_test.h
// two made-up ones.
//
// A horse's place goes over the wire as the way from the horse's own origin (ChrIns +80h) to where it is (CA99B0 sends,
// 3D4540 reads). For an enemy that origin is its spot in the map, the same in every game. A horse has no spot: its origin is
// the middle of the world at the moment that game made it, and each game's world has its middle elsewhere, by where it
// loaded. So a teammate's horse, and its rider with it, stood off by the way between the two (90 m, and in the sky).
//
// Every game therefore says where the origin of its own horse is, as a place in a map block, and the others give their copy
// the same one. The wire carries about 2,040 m, and only 6 cm steps far out: so the origin is moved after a long ride. That
// is said first and done a little later; between the two, and for packets still on the way, the others know both, and a
// horse is where the way leads nearest to where it was.
//
// The game moves the middle of its world in two halves: the map's blocks at the end of a frame (61DDD0), the characters at the start
// of the next one (6206C0). Our tick stands between the two, always. A character's place read there is not where its block says:
// the horse seemed to have been made anew, and for one frame the others were told an origin that was off by the way of the move
// (8 to 40 m). A rider was seen standing aside for a moment, twice a minute.

#include <cmath>
#include <cstdint>

namespace coop::mounts {

constexpr float kFarHidden = 50, kFarOut = 250;  // metres from its origin: a horse not called, one that is out
constexpr double kNotice = 2.0;                  // seconds between the word and the deed

// Our own horse's origin.
class OwnOrigin {
public:
    enum class Step : uint8_t {
        None,
        Now,     // it moves to where we are, at once: nobody sees the horse
        Tell,    // it will move to where the horse is: tell the others
        Switch,  // it moves to the place that was told
    };
    Step next(bool out, float metres, double now) {
        if (!out) {
            told_ = false;
            return metres > kFarHidden ? Step::Now : Step::None;
        }
        if (told_) {
            if (now < at_) return Step::None;
            told_ = false;
            return Step::Switch;
        }
        if (!(metres > kFarOut)) return Step::None;
        told_ = true;
        at_ = now + kNotice;
        return Step::Tell;
    }
    void reset() { told_ = false; }

private:
    bool told_ = false;
    double at_ = 0;
};

// Whether only the first half of such a move is done: then no place is compared with a block's. `mark`: the game's own
// (FieldArea+241h). It is up for one frame; one that stays up means nothing.
class Halves {
public:
    static constexpr double kMost = 0.5;  // s
    bool between(bool mark, double now) {
        if (!mark) {
            since_ = -1;
            return false;
        }
        if (since_ < 0) since_ = now;
        return now - since_ < kMost;
    }

private:
    double since_ = -1;
};

inline float metres2(const float a[3], const float b[3]) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

// A place in a map block: it stays true when a game moves the middle of its world. `to_world(block, at, to)`: that place in
// this game's world now, false when the game does not know the block here.
constexpr uint32_t kNoBlock = ~0u;
struct Spot {
    uint32_t block = kNoBlock;
    float at[3] = {};
};
template <class ToWorld>
bool spot_of(ToWorld&& to_world, uint32_t block, const float world[3], Spot* to) {
    const float zero[3] = {};
    float middle[3];
    if (block == kNoBlock || !to_world(block, zero, middle)) return false;  // (blocks are not turned)
    to->block = block;
    for (int i = 0; i < 3; ++i) to->at[i] = world[i] - middle[i];
    return true;
}

// What a game says of its own horse: the origin in use, and the one before it or the next one.
struct Origins {
    uint32_t block = kNoBlock;
    float at[2][3] = {};
};

class OwnHorse {
public:
    enum Did : int { kNothing = 0, kNews = 1, kMoved = 2 };
    void reset() { *this = OwnHorse{}; }

    // `block`: where we stand. `at`: the horse when it is out, else we. `origin`: as the game has it; with kMoved, as it has
    // to be now. With kNews the others have to be told, at once.
    template <class ToWorld>
    int next(ToWorld&& to_world, uint32_t block, bool out, const float at[3], float origin[3], double now) {
        Spot is;
        if (!spot_of(to_world, block, origin, &is)) return kNothing;
        int did = kNothing;
        float told[3];
        if (now_.block == kNoBlock || !to_world(now_.block, now_.at, told) || metres2(told, origin) > 0.01f) {
            now_ = other_ = is;  // (a load has made the horse anew)
            mover_.reset();
            did = kNews;
        }
        if (both_ && now >= until_) {  // (a copy that has no place yet could take the wrong one of two)
            both_ = false;
            other_ = now_;
            did = kNews;
        }
        switch (mover_.next(out, std::sqrt(metres2(at, origin)), now)) {
            case OwnOrigin::Step::None: return did;
            case OwnOrigin::Step::Tell:
                if (!spot_of(to_world, block, at, &other_)) return did;
                both_ = true;
                until_ = now + 2 * kNotice;
                return kNews;
            case OwnOrigin::Step::Now:
                if (!spot_of(to_world, block, at, &now_)) return did;
                break;
            case OwnOrigin::Step::Switch:
                if (!to_world(other_.block, other_.at, told)) return did;
                now_ = other_;
                break;
        }
        other_ = is;
        both_ = true;
        until_ = now + kNotice;
        to_world(now_.block, now_.at, origin);
        return kNews | kMoved;
    }
    template <class ToWorld>
    Origins word(ToWorld&& to_world, uint32_t block) const {
        Origins o;
        float world[3];
        Spot now, other;
        if (now_.block == kNoBlock || !to_world(now_.block, now_.at, world) || !spot_of(to_world, block, world, &now)) return o;
        if (!to_world(other_.block, other_.at, world) || !spot_of(to_world, block, world, &other)) other = now;
        o.block = block;
        for (int i = 0; i < 3; ++i) o.at[0][i] = now.at[i], o.at[1][i] = other.at[i];
        return o;
    }

private:
    OwnOrigin mover_;
    Spot now_, other_;
    bool both_ = false;  // they are two, until then
    double until_ = 0;
};

// The origin a packet was counted from: `way` out of the packet, `was` where the copy stands. False: nothing was said yet, or
// the block is not known here.
template <class ToWorld>
bool origin_of_packet(ToWorld&& to_world, const Origins& o, const float way[3], const float was[3], float origin[3]) {
    float best = -1;
    for (const auto& in_block : o.at) {
        float from[3];
        if (o.block == kNoBlock || !to_world(o.block, in_block, from)) return false;
        const float at[3] = {from[0] + way[0], from[1] + way[1], from[2] + way[2]};
        const float m = metres2(at, was);
        if (best >= 0 && !(m < best)) continue;
        best = m;
        for (int i = 0; i < 3; ++i) origin[i] = from[i];
    }
    return true;
}

}  // namespace coop::mounts
