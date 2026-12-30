// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: why somebody is out of a session. The session library (DLNR3D) lets a member or the whole session go in a few
// places, each with a number of its own for the reason, and the game's code above it hears only "gone". The log has the
// reason, and the way that led there: a guest was lost at the ends of loads that everybody had made together (2026-12-25),
// and neither game's log said who had let go.
namespace coop::letgo {

bool install();  // without it only the log is poorer

}  // namespace coop::letgo
