// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: which other mods are in the game, for the log alone. A DLL in the game's folder (dinput8.dll and its `mods`
// folder, for example) is loaded into our start too, may change the same places of the game as we do, and shows its own
// warnings, which a player takes for ours (2026-12-24, a Steam Deck: "Could not find signature!", from UnlockTheFps).
// The module list of our own process is read, no more; nothing is refused, opened or changed.

#include <algorithm>
#include <cwctype>
#include <iterator>
#include <string>
#include <vector>

namespace coop::othermods {

// Once in a while: logs each DLL once that lies in the game's folder and is neither the game's nor ours.
void tick();

// What lies in the game's folder as it is installed, and what is ours (lower case, from the folder on).
inline constexpr const wchar_t* kKnown[] = {
    L"eldenring.exe",
    L"amd_ags_x64.dll",
    L"bink2w64.dll",
    L"eossdk-win64-shipping.dll",
    L"oo2core_6_win64.dll",
    L"steam_api64.dll",
    L"preparetocoop/er_prepare_to_coop.dll",
};

inline std::wstring plain(std::wstring s) {
    for (wchar_t& c : s) c = c == L'\\' ? L'/' : static_cast<wchar_t>(std::towlower(c));
    return s;
}

// The rule: of `modules` (full paths) the names, as from `folder` on (the game's, without a separator at its end), of those
// that are another mod's. In the order given, no name twice.
inline std::vector<std::wstring> foreign(const std::wstring& folder, const std::vector<std::wstring>& modules) {
    const std::wstring base = plain(folder) + L"/";
    std::vector<std::wstring> out;
    for (const std::wstring& path : modules) {
        const std::wstring p = plain(path);
        if (p.size() <= base.size() || p.compare(0, base.size(), base) != 0) continue;
        const std::wstring name = p.substr(base.size());
        if (std::any_of(std::begin(kKnown), std::end(kKnown), [&](const wchar_t* k) { return name == k; })) continue;
        if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    }
    return out;
}

}  // namespace coop::othermods
