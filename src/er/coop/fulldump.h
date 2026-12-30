// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring only, diagnostics builds only: a dump of the whole memory when the game crashes, for a fault that the small
// dumps cannot explain (2026-12-23: a free block of the game's heap written over long before the crash).
//
//   * On only with the hidden key TestFullDump = FOLDER, which the test harness writes; the folder has to be there. A dump
//     is several GB and holds everything the game had in memory, the player's account data too: it stays on the PC it was
//     made on, and only the newest two are kept.
//   * The filter for unhandled exceptions is put in again at each fault's first notice (a vectored handler), as the
//     game's own start replaces the one put in earlier. A fault the game handles by itself writes nothing.
//   * Another process writes the dump, PrepareToCoop-ER.exe --dump (fulldump_write.h): the crashed one only waits.
// Log lines: "FULL DUMP: ..."; the last one of a crash begins with "FULL DUMP: END".
namespace coop::fulldump {

// DllMain. `folder` empty: off.
void install(const char* folder);

}  // namespace coop::fulldump
