// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the co-op's own save file. The game keeps its characters in %APPDATA%\EldenRing\<Steam id>\ER0000.sl2 and
// makes a second file of it, ER0000.sl2.bak; co-op characters go to ER0000.<SaveFileExtension> (ptc; and .ptc.bak) beside
// them, so the game does not open ER0000.sl2 in any run the launcher makes, with or without the co-op. What the two kinds
// of play do share: the folder, the game's graphics settings (GraphicsConfig.xml) and the Steam achievements. The co-op's
// save stays on this PC as far as is known (Steam's cloud rule for the game is not read yet): the mod keeps copies of it
// (savecopy.h). Two layers, as the FromSoftware cut-off has (cutoff.h):
//   1. the guard, armed in DllMain with the cut-off's layer 1 and independent of the game's code: eldenring.exe's own
//      imports of the Win32 file calls (CreateFileW and the rest) are swapped, and a path whose file name is the game's
//      save (ER*.sl2, with whatever follows it: .bak too) goes to the co-op's extension instead. It holds from the first
//      instruction of the game, also in a run that refuses the co-op, and with another version of the game. Without it
//      the launcher does not let the game start (launch.h). Only the game's own calls are seen: a program or another DLL
//      that opens the file itself is not.
//   2. the name, after the Arxan neuter: the game's save file format is given the co-op's extension where the game
//      names it (the twin of Dark Souls III's hook), so the game asks for ER0000.ptc itself and the guard has nothing
//      left to redirect.
// A file call of the game on any other .sl2 path is logged loudly ("SAVE GUARD"), once a path.

#include <cstdint>
#include <string>

namespace coop::savefile {

// DllMain. `ext` is the SaveFileExtension setting. "sl2" (the game's own save), "co2" (that of Yui's co-op mod) and nothing
// are not taken: "ptc" goes in their place, and the log says so. False: the guard could not be armed (why()), and
// nothing was changed.
bool install_guard(const char* ext);
// Diagnostics builds, the hidden key TestGraphicsConfig (before install_guard): the game's calls on GraphicsConfig.xml go to
// the file `path` (UTF-8), so that a windowed test neither reads nor writes the player's own graphics settings.
void test_graphics_config(const char* path);
// After the Arxan neuter: the game's own name of the file. False: it stays with the guard alone (why()).
bool install_name();
const char* why();

bool own_file();     // the guard is in: the game uses the co-op's save in this run
const char* extension();  // ... and its extension ("ptc")
int redirected();    // file calls the guard sent to the co-op's file
int passed();        // file calls on another .sl2 path that it let through (each logged)
// "Save file: ER0000.ptc (...)" for the log's start-up lines.
std::string report();

// Free play's vault (freeplay.cpp) stands behind the guard: the game's file calls go from the guard to these, with the path
// the guard gave them (the co-op's save, never the game's own). `calls` gets the functions that stand there now, Windows'
// own (null: the game does not import that one, so it cannot call it); put_behind puts others in their place, for each that
// the game imports (each a function with its Windows namesake's signature, any thread). False: the guard is not in, or one
// of the three calls the game keeps its save with (open, delete, copy) is missing.
struct FileCalls {
    void* create_w = nullptr;
    void* move_w = nullptr;
    void* move_ex_w = nullptr;
    void* delete_w = nullptr;
    void* copy_w = nullptr;
    void* set_attr_w = nullptr;
    void* get_attr_w = nullptr;
    void* get_attr_ex_w = nullptr;
};
bool behind_guard(FileCalls* calls);
bool put_behind(const FileCalls& calls);

// The game's import slot of `dll`!`name`, found by name in the executable's headers whatever its version (0: the game
// does not import it by name). Also for the cut-off's self-test.
uintptr_t import_slot(const char* dll, const char* name);

}  // namespace coop::savefile
