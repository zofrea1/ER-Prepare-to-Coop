// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// While Prepare to Co-op is on, the title screen's logo has "PREPARE TO CO-OP EDITION" under ELDEN RING, as in the other
// editions. The game's file is not touched: title.cpp lays our part of the picture over the game's in memory.

// dearxan's callback (coop_install_early), before the game reads its menu textures; only while the co-op is on.
void title_install_early();
