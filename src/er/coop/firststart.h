// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring (as Dark Souls III): the first start of the co-op on a Steam account. There is no co-op save yet: a box asks whether it begins as a copy
// of the normal save or of Seamless Co-op's (src/shared/saveimport.h, importbox.h).
//
// When: right after the game's SteamAPI_Init (extension.cpp, owned), on the game's main thread, which waits meanwhile. Steam has said
// whose account it is, which names the save's folder. Should the gate on SteamAPI_Init be missing, the box comes from the start-up
// thread while the game runs, and the game's first call on its save waits for the answer. A run that refuses the co-op asks nothing.

namespace coop::firststart {

// Looks, asks if there is anything to ask, and copies. `dll_path`: the INI beside it names the language. Once a run.
void ask(const wchar_t* dll_path, const char* save_extension, bool remote_control, const char* test_answer);

// The game's first call on its save (savefile.cpp), before anything else is done with the file.
void before_the_save();

}  // namespace coop::firststart
