// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: room for what is drawn when very many players stand together.
//
// The game makes its renderer with fixed sizes, enough for its own six players. Two of them run out with a crowd of dressed
// people, and then the graphics driver reads through null (measured on 2026-12-27 with stand-ins, up to 63):
//   the views of render targets, 1280: rain makes characters wet, which takes 25 to 30 of them for each dressed person, and
//     they are not given back at once when it clears. 1,197 in a storm with 32 people, 1,906 with 63; with 40 the game died
//     (three times out of three, at 4K and at 1080p). Enemies in the same rain come on top;
//   the block for the data of its draws, 160 MB: up to 250 with 63 people at 4K and the best quality (with 160 the game died at
//     63 before any rain). All on one meadow: heavier places are not measured, hence a good third more than that.
// Our sessions hold 64, so both are made larger, once, before the game makes its renderer. Its counts of other views and of
// depth targets were far from full (7,429 of 49,152 and 42 of 384) and stay.

#include <string>

namespace coop::drawroom {

constexpr int kGamesMegabytes = 160, kOurMegabytes = 384;
constexpr int kGamesTargets = 1280, kOurTargets = 4096;

// Before the game makes its renderer. Other sizes for a test (hidden keys TestDrawRoom, in MB, and TestDrawTargets,
// diagnostics builds only); 0: ours. False: the game's code is not the one we know there; it keeps its own sizes.
bool install_early(int test_megabytes, int test_targets);
std::string describe();

}  // namespace coop::drawroom
