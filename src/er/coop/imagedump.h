// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Dark Souls III only, diagnostics builds: writes eldenring.exe's image as it is in memory to a file, for the
// port's reverse engineering (on disk part of the game's code is encrypted by Arxan; after dearxan it is plain). The
// file is a PE that tools load like the original: every section's file position is made its address in the image.
// Nothing of the game is changed by it.
//   - the hidden key DumpImage = <full path> writes it from dearxan's callback (the game's entry point: the code as
//     dearxan leaves it, no game code run yet, the game's data as on disk);
//   - the remote command `dumpimage <full path>` writes it from the running game (data initialised).

#include <string>

namespace coop::imagedump {

// Returns one line for the log ("image written: ..." or why not).
std::string write(const wchar_t* path);

}  // namespace coop::imagedump
