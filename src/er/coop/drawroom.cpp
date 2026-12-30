// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "drawroom.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../addr.h"
#include "fpsu_buildcfg.h"
#include "log.h"

namespace coop::drawroom {
namespace {
constexpr size_t kLength = 10, kNumberAt = 6;  // C7 85 disp32 imm32
int g_megabytes = kGamesMegabytes, g_targets = kGamesTargets;

bool put(const addr::Site& site, uint32_t number) {
    if (!addr::matches(site) || site.size < kLength) return false;
    uint8_t code[kLength];
    std::memcpy(code, site.code, sizeof(code));
    std::memcpy(code + kNumberAt, &number, sizeof(number));
    return addr::patch(site, code, sizeof(code));
}
int wanted(int test, int ours, int least, int most) { return FPSU_DIAGNOSTICS && test > 0 ? std::clamp(test, least, most) : ours; }
}  // namespace

bool install_early(int test_megabytes, int test_targets) {
    const int megabytes = wanted(test_megabytes, kOurMegabytes, kGamesMegabytes, 1024);
    const int targets = wanted(test_targets, kOurTargets, kGamesTargets, 16384);
    // Each by itself: one larger size is good without the other.
    if (megabytes != kGamesMegabytes && put(addr::kDrawRoom, static_cast<uint32_t>(megabytes) << 20)) g_megabytes = megabytes;
    if (targets != kGamesTargets && put(addr::kDrawTargets, static_cast<uint32_t>(targets))) g_targets = targets;
    return g_megabytes == megabytes && g_targets == targets;
}

std::string describe() {
    char line[120];
    std::snprintf(line, sizeof(line), "%d MB and %d targets for what is drawn (the game: %d and %d)", g_megabytes, g_targets, kGamesMegabytes, kGamesTargets);
    return line;
}

}  // namespace coop::drawroom
