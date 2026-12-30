// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring (as Dark Souls III): copies of the co-op's save (savefile.h), taken before the game opens it: ER0000.ptc.copy1
// to .copy3 beside it, the last three that differ. Whether Steam's cloud keeps the co-op's save is not known, and the
// game's own second file (ER0000.ptc.bak) is written again with every save, so without these a save that breaks may be
// lost. To go back to a copy: with the game closed, rename it to ER0000.ptc. A copy keeps the save's own date.
//
// Only a whole save is copied (whole() below), so a broken or empty one never takes a good copy's place, and a copy is
// written under a temporary name first and renamed once it is on the disk.

#include <cstdint>
#include <string>
#include <vector>

namespace coop::savecopy {

constexpr int kKept = 3;

// Copies `save` when it is whole and differs from the newest copy, in the place of the oldest. The log says what was
// done. Not in DllMain, and before the game has the file open (savefile.cpp, path_for).
void make(const std::wstring& save);

// A save that was copied here from a file marked read-only keeps that mark, and the game then stops at its title with "Failed to
// save game. Save data is corrupted." (2026-12-28). So the mark is taken off the co-op's own files: the save and what stands
// beside it under its name. Before make(), which writes there too.
void allow_writing(const std::wstring& save);

// The file is a whole save: a "BND4" archive whose entries all lie inside the file and carry the MD5 of their contents
// in their first 16 bytes. An empty, short or torn file is not. `why` says what is wrong.
bool whole(const std::vector<uint8_t>& file, std::string* why);

}  // namespace coop::savecopy
