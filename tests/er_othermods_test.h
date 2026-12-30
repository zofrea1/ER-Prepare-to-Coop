// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// othermods.h: of the DLLs in the game, those of another mod are named, the game's own, ours and the system's never.

#include "../src/er/coop/othermods.h"

namespace othermods_test {

inline int run() {
    using List = std::vector<std::wstring>;
    const std::wstring game = L"S:/steamapps/common/ELDEN RING/Game";
    const List ours = {game + L"/eldenring.exe", game + L"/PrepareToCoop/er_prepare_to_coop.dll", game + L"/steam_api64.dll",
                       game + L"/EOSSDK-Win64-Shipping.dll", game + L"/oo2core_6_win64.dll", game + L"/bink2w64.dll",
                       game + L"/amd_ags_x64.dll", L"C:/windows/system32/dinput8.dll", L"C:/windows/system32/ntdll.dll"};
    int bad = 0;
    bad += !coop::othermods::foreign(game, ours).empty();
    List with = ours;
    with.push_back(game + L"/dinput8.dll");
    with.push_back(game + L"/mods/UnlockTheFps.dll");
    with.push_back(game + L"/MODS/unlockthefps.dll");  // (the same file by another spelling)
    with.push_back(L"S:/steamapps/common/ELDEN RING/Game2/other.dll");  // a folder whose name begins the same
    bad += coop::othermods::foreign(game, with) != List{L"dinput8.dll", L"mods/unlockthefps.dll"};
    std::wstring back = game;
    for (wchar_t& c : back) c = c == L'/' ? wchar_t(92) : c;  // Windows' own separators
    bad += coop::othermods::foreign(back, with) != List{L"dinput8.dll", L"mods/unlockthefps.dll"};
    bad += !coop::othermods::foreign(game, {}).empty();
    return bad;
}

}  // namespace othermods_test
