// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "othermods.h"

#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>

namespace coop::othermods {

namespace {

// The first look after the title is up (a mod loader loads its mods some seconds after the start), then two more.
constexpr ULONGLONG kLooks[] = {15000, 60000, 300000};

std::string utf8(const std::wstring& w) {
    std::string s(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    return s;
}

}  // namespace

void tick() {
    static const ULONGLONG began = GetTickCount64();
    static size_t look = 0;
    static std::vector<std::wstring> told;
    if (look >= std::size(kLooks) || GetTickCount64() - began < kLooks[look]) return;
    ++look;
    wchar_t exe[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return;
    const std::wstring path(exe, n);
    const size_t cut = path.find_last_of(L"\\/");
    if (cut == std::wstring::npos) return;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snap == INVALID_HANDLE_VALUE) return;  // (asked again at the next look)
    std::vector<std::wstring> modules;
    MODULEENTRY32W m{};
    m.dwSize = sizeof(m);
    for (BOOL ok = Module32FirstW(snap, &m); ok; ok = Module32NextW(snap, &m)) modules.emplace_back(m.szExePath);
    CloseHandle(snap);
    for (const std::wstring& name : foreign(path.substr(0, cut), modules)) {
        if (std::find(told.begin(), told.end(), name) != told.end()) continue;
        told.push_back(name);
        LOG_INFO("[coop] Another mod is in the game: %s (not part of Prepare to Co-op; what it changes and shows is its own)",
                 utf8(name).c_str());
    }
}

}  // namespace coop::othermods
