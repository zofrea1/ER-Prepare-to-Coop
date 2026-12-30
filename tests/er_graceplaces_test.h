// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The nearest site of grace, and what is far away (src\er\coop\graceplaces.h). Part of er_team_test.cpp.

#include "../src/er/coop/graceplaces.h"

#include <cmath>
#include <cstdio>

namespace graceplaces_test {

using namespace coop::graceplaces;

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) std::printf("graceplaces: FAILED: %s\n", what), ++failed;
    };
    const uint32_t kElleh = 0x3C2A2400, kHold = 0x0B0A0000, kLeyndell = 0x0B000000, kSelliaTunnel = 0x20080000;
    check(std::size(kRows) > 350, "the table is whole");
    for (const Row& r : kRows) {
        const Spot at{r.block, {r.x, r.y, r.z}};
        const uint32_t n = nearest(at);
        bool same = n == r.grace;
        for (const Row& o : kRows) same = same || (o.grace == n && place_of(o.block) == place_of(r.block) && apart2(at, {o.block, {o.x, o.y, o.z}}) == 0);
        check(same, "a grace is the nearest to itself");
    }
    check(nearest({kElleh, {-30, 91, 60}}) == 1042361950, "beside the Church of Elleh");
    check(nearest({kElleh, {-12, 90, -80}}) == 1042361951, "at the First Step");
    // The same place, told from the block to the south: 256 metres are between the two blocks' middles.
    check(nearest({0x3C2A2300, {-12.0f, 90, 256.0f - 54.5f}}) == 1042361951, "a block's neighbour has the same grace");
    check(nearest({kElleh | 0x10, {-12, 90, -80}}) == 1042361951, "another edition of the block");
    check(nearest({kHold, {-322.8f, -21.96f, -308}}) == 11101950, "the Roundtable Hold");
    check(nearest({kSelliaTunnel, {0, 80, 90}}) == 32081950, "the trapped chest's end");
    check(nearest({0x63000000, {}}) == 0, "a map without graces");
    check(!far_apart({kElleh, {0, 0, 0}}, {kElleh, {100, 0, 100}}), "141 metres are not far");
    check(far_apart({kElleh, {0, 0, 0}}, {kElleh, {110, 0, 110}}), "155 metres are");
    check(!far_apart({kElleh, {127, 0, 0}}, {0x3C2B2400, {-127, 0, 0}}), "over a block's edge it is a step");
    check(far_apart({kElleh, {0, 0, 0}}, {kHold, {0, 0, 0}}) && far_apart({kLeyndell, {}}, {kHold, {}}), "another map is far");
    check(!far_apart({kElleh, {}}, {}) && !far_apart({}, {kElleh, {}}), "nowhere is not far");
    return failed;
}

}  // namespace graceplaces_test
