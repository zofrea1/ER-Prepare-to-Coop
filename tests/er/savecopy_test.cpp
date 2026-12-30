// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// A save copied here from a file marked read-only (savecopy.h, allow_writing): the mark comes off the save, its .bak and our copies,
// and off nothing else; other marks stay, and a file that is not there is no fault. In a folder of its own under the build folder.
#include "coop/savecopy.h"
#include "coop/startlog.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <string>

namespace core::startlog {
int g_told = 0;
void info(const char*, ...) { ++g_told; }
void error(const char*, ...) { g_told += 100; }
}  // namespace core::startlog

namespace {
int g_failed = 0;
void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    g_failed += !ok;
}
void put(const std::wstring& name, DWORD marks) {
    SetFileAttributesW(name.c_str(), FILE_ATTRIBUTE_NORMAL);
    const HANDLE f = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    SetFileAttributesW(name.c_str(), marks);
}
bool read_only(const std::wstring& name) { return (GetFileAttributesW(name.c_str()) & FILE_ATTRIBUTE_READONLY) != 0; }
bool opens(const std::wstring& name) {
    const HANDLE f = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    return f != INVALID_HANDLE_VALUE;
}
}  // namespace

int wmain(int, wchar_t** argv) {
    std::wstring dir = argv[0];
    dir = dir.substr(0, dir.find_last_of(L"\\/") + 1) + L"files\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring save = dir + L"ER0000.ptc", games = dir + L"ER0000.sl2";
    put(save, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN);
    put(save + L".bak", FILE_ATTRIBUTE_READONLY);
    put(save + L".copy2", FILE_ATTRIBUTE_READONLY);
    put(games, FILE_ATTRIBUTE_READONLY);
    check(!opens(save), "a read-only save cannot be opened for writing");
    coop::savecopy::allow_writing(save);
    check(core::startlog::g_told == 3, "three files are told of, and no fault");
    check(!read_only(save) && opens(save), "the save can be written again");
    check((GetFileAttributesW(save.c_str()) & FILE_ATTRIBUTE_HIDDEN) != 0, "its other marks stay");
    check(opens(save + L".bak") && opens(save + L".copy2"), "so can its second file and a copy");
    check(read_only(games), "the game's own save keeps its mark");
    core::startlog::g_told = 0;
    coop::savecopy::allow_writing(save);
    coop::savecopy::allow_writing(dir + L"ER0001.ptc");
    check(core::startlog::g_told == 0, "nothing to do, nothing said");
    SetFileAttributesW(games.c_str(), FILE_ATTRIBUTE_NORMAL);
    printf(g_failed ? "%d failed\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
