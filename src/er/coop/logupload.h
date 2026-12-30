// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The log upload (UploadLogs, off by default): when the game closes, this game's log (ER-Prepare-to-Coop.log, next to the DLL)
// is sent to the developer's upload folder that UploadLogsTo names (its user and password are the developer's upload account),
// as <UploadLogsName or the PC's name>-ER/<the log's start>.log, so the developer gets the logs of the players who help with
// the mod without asking for files. A log that a crash or a kill left behind goes at the next start instead (log_init keeps it
// as ER-Prepare-to-Coop.log.prev). Nothing is sent unless both keys are set, and only the logs of runs that had them set.
// The log holds the Steam names and ids of the players met, their characters' names and the PC's name.
//
// The game's end is seen where exitdlc.cpp sees it, as its flow finishes: everything is saved, and nothing is torn down yet.
// Not at its ExitProcess: held there, the game's other threads run on into what is gone (Dark Souls III, 2026-12-20).

namespace coop::logupload {

// `dll_path`: our DLL's path (the log and the record of what was sent lie beside it). `exit_watched`: game_ends() will be
// called. Sends the earlier logs not sent yet, on a thread of its own.
void install(const wchar_t* dll_path, bool on, const char* to, const char* name, bool exit_watched);
// The game's main thread, as the game closes: waits for the upload, twelve seconds at most.
void game_ends();

}  // namespace coop::logupload
