// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include "core/testawards.h"  // PTC_TEST_NO_AWARDS
#include "fpsu_buildcfg.h"  // FPSU_DIAGNOSTICS

// Test builds only, and the build that stands in for a release in our tests. The game's AI goes through each area's list of characters in a job of its own, from the middle of the
// world's step until task 21 of the next frame. On 2026-12-28 a host's game crashed in there on a list node that had been
// given back. This tells who changes such a list while the job runs, and says what happened to it when it is broken.
namespace coop::aiwatch {
constexpr bool kOn = FPSU_DIAGNOSTICS || PTC_TEST_NO_AWARDS;  // never in a release
bool install();
void check(const char* where);  // all lists that live: whole? If not, what stood there before, and where it was last whole
}
