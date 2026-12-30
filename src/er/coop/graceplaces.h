// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: which site of grace is nearest to a place, and whether a load has taken somebody to another part of the world
// (a sending gate, a trapped chest, a scene). For the lines about it (session.cpp). No game code here:
// tests/er_graceplaces_test.h.

#include <cstddef>
#include <cstdint>
#include <iterator>

namespace coop::graceplaces {

struct Row {
    uint32_t grace;  // its entity
    uint32_t block;
    float x, y, z;   // in the block
};
#include "graceplaces.inc"

struct Spot {
    uint32_t block = 0xFFFFFFFF;  // 0xFFFFFFFF: nowhere
    float pos[3] = {};
};

// The open world (60, and the shadow realm's 61) is one place, cut into blocks of 256 metres; every other map is a place of
// its own. The block's last number (its size, its edition) does not count.
constexpr float kBlockSize = 256.0f;
constexpr bool open_world(uint32_t block) { return block >> 24 == 60 || block >> 24 == 61; }
constexpr uint32_t place_of(uint32_t block) { return open_world(block) ? block & 0xFF000000 : block & 0xFFFFFF00; }

// The square of the distance between two spots of the same place.
inline float apart2(const Spot& a, const Spot& b) {
    float x = a.pos[0] - b.pos[0], y = a.pos[1] - b.pos[1], z = a.pos[2] - b.pos[2];
    if (open_world(a.block)) {
        x += kBlockSize * (static_cast<int>(a.block >> 16 & 0xFF) - static_cast<int>(b.block >> 16 & 0xFF));
        z += kBlockSize * (static_cast<int>(a.block >> 8 & 0xFF) - static_cast<int>(b.block >> 8 & 0xFF));
    }
    return x * x + y * y + z * z;
}

constexpr float kFar = 150.0f;  // so far a load has to take somebody to be worth a word
inline bool far_apart(const Spot& a, const Spot& b) {
    if (a.block == 0xFFFFFFFF || b.block == 0xFFFFFFFF) return false;
    return place_of(a.block) != place_of(b.block) || apart2(a, b) > kFar * kFar;
}

// The entity of the nearest grace in the same place; 0: it has none that may be named.
inline uint32_t nearest(const Spot& s) {
    const Row* best = nullptr;
    float least = 0;
    for (const Row& r : kRows) {
        if (place_of(r.block) != place_of(s.block)) continue;
        const float d = apart2({r.block, {r.x, r.y, r.z}}, s);
        if (!best || d < least) best = &r, least = d;
    }
    return best ? best->grace : 0;
}

}  // namespace coop::graceplaces
