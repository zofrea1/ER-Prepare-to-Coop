// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of Elden Ring's free play vault (src/er/vault.h): the hooks are called as the game calls Windows, on a folder of
// this test's own, and the player's save and its .bak must come through every free play byte for byte: when all goes well,
// when any single step of the vault fails, when the program ends at any of them, when it is killed at a random moment.
// tests\er\build_vault_test.bat builds and runs it; exit code 0 when all pass.
//
//   vault_test                       everything
//   vault_test play FOLDER N LEAK    (the test's own child) one free play that ends the program at its Nth step
//   vault_test loop FOLDER           (the same) free play that saves until it is killed
//   vault_test hold FOLDER           (the same) in free play until its input closes

#include "coop/freelists.h"
#include "vault.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace coop;

int g_failed = 0, g_checks = 0;
#define CHECK(cond)                                               \
    do {                                                          \
        ++g_checks;                                               \
        if (!(cond)) {                                            \
            ++g_failed;                                           \
            std::printf("FAILED line %d: %s\n", __LINE__, #cond); \
        }                                                         \
    } while (0)

std::wstring g_dir, g_exe;
std::wstring at(const wchar_t* name) { return g_dir + L"\\" + name; }
std::wstring save() { return at(L"ER0000.ptc"); }
std::wstring second() { return at(L"ER0000.ptc.bak"); }

// ---------------------------------------------------------------- straight to Windows: the test's own look at the files
bool put(const std::wstring& path, const std::string& bytes) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok = WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr) && n == bytes.size();
    CloseHandle(h);
    return ok;
}
std::string get(const std::wstring& path) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "<none>";
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    std::string b(static_cast<size_t>(size.QuadPart), '\0');
    DWORD n = 0;
    if (!b.empty()) ReadFile(h, &b[0], static_cast<DWORD>(b.size()), &n, nullptr);
    CloseHandle(h);
    b.resize(n);
    return b;
}
bool there(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
std::vector<std::wstring> files() {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW(at(L"*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(d.cFileName);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    return out;
}
void clean() {
    for (const std::wstring& f : files()) {
        SetFileAttributesW(at(f.c_str()).c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(at(f.c_str()).c_str());
    }
}
// A file whose name begins so holds exactly these bytes.
bool somewhere(const wchar_t* prefix, const std::string& bytes) {
    for (const std::wstring& f : files()) {
        if (_wcsnicmp(f.c_str(), prefix, std::wcslen(prefix)) == 0 && get(at(f.c_str())) == bytes) return true;
    }
    return false;
}
std::string noise(size_t n, unsigned seed) {
    std::string s(n, '\0');
    unsigned v = seed * 2654435761u + 1;
    for (char& c : s) {
        v ^= v << 13, v ^= v >> 17, v ^= v << 5;
        c = static_cast<char>(v);
    }
    return s;
}

// ---------------------------------------------------------------- the steps of the disk, counted
int g_step = 0;        // the calls on the disk so far, the vault's and the game's
int g_fail_at = 0;     // this one fails, once
int g_end_at = 0;      // the program ends before this one (odd: before it, even: after it)
bool g_leak = false;   // the vault's hold shares the file with everybody: a write past the hooks is possible

bool step(const std::function<void()>& run) {
    ++g_step;
    if (g_fail_at == g_step) {
        SetLastError(ERROR_WRITE_FAULT);
        return false;
    }
    if (g_end_at && g_end_at == g_step * 2 - 1) TerminateProcess(GetCurrentProcess(), 77);
    run();
    if (g_end_at && g_end_at == g_step * 2) {
        TerminateProcess(GetCurrentProcess(), 77);
    }
    return true;
}
HANDLE WINAPI d_create(LPCWSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD d, DWORD f, HANDLE t) {
    HANDLE h = INVALID_HANDLE_VALUE;
    if (g_leak && a == GENERIC_READ && s == FILE_SHARE_READ) s |= FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    return step([&] { h = CreateFileW(n, a, s, sa, d, f, t); }) ? h : INVALID_HANDLE_VALUE;
}
BOOL WINAPI d_copy(LPCWSTR a, LPCWSTR b, BOOL keep) {
    BOOL ok = FALSE;
    return step([&] { ok = CopyFileW(a, b, keep); }) ? ok : FALSE;
}
BOOL WINAPI d_move(LPCWSTR a, LPCWSTR b) {
    BOOL ok = FALSE;
    return step([&] { ok = MoveFileW(a, b); }) ? ok : FALSE;
}
BOOL WINAPI d_move_ex(LPCWSTR a, LPCWSTR b, DWORD f) {
    BOOL ok = FALSE;
    return step([&] { ok = MoveFileExW(a, b, f); }) ? ok : FALSE;
}
BOOL WINAPI d_del(LPCWSTR n) {
    BOOL ok = FALSE;
    return step([&] { ok = DeleteFileW(n); }) ? ok : FALSE;
}

// As at the game's start: nothing known yet.
void new_run() {
    vault::State& s = vault::state();
    for (vault::Entry& e : s.entries) {
        if (e.held != INVALID_HANDLE_VALUE) CloseHandle(e.held);
    }
    s.entries.clear();
    s.seen.clear();
    s.swept.clear();
    if (s.mark) CloseHandle(s.mark);
    s.mark = nullptr;
    s.phase.store(vault::Phase::Open);
    s.calls = {&d_create, &d_move, &d_move_ex, &d_del, &d_copy, &SetFileAttributesW, &GetFileAttributesW, &GetFileAttributesExW};
    s.disk = {&d_create, &d_copy, &d_move_ex, &d_del};
    vault::notes();
    g_step = g_fail_at = g_end_at = 0;
    g_leak = false;
}
bool noted(const std::vector<std::string>& lines, const char* part) {
    for (const std::string& l : lines) {
        if (l.find(part) != std::string::npos) return true;
    }
    return false;
}

// ---------------------------------------------------------------- the game, through the hooks (0x2413D20, 0x24147E0, 0x2414C80)
bool game_there(const std::wstring& path) {
    const HANDLE h = vault::hk_create(path.c_str(), 0, 0, nullptr, OPEN_EXISTING, 0x2000080, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}
std::string game_read(const std::wstring& path) {
    const HANDLE h = vault::hk_create(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "<none>";
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    std::string b(static_cast<size_t>(size.QuadPart), '\0');
    DWORD n = 0;
    if (!b.empty()) ReadFile(h, &b[0], static_cast<DWORD>(b.size()), &n, nullptr);
    CloseHandle(h);
    b.resize(n);
    return b;
}
// In place when the file is there and has the size, else the whole file anew; then the .bak.
bool game_save(const std::string& bytes) {
    const std::wstring path = save();
    const bool in_place = game_there(path) && game_read(path).size() == bytes.size();
    const HANDLE h = vault::hk_create(path.c_str(), in_place ? GENERIC_READ | GENERIC_WRITE : GENERIC_WRITE, 0, nullptr,
                                      in_place ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok = WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr) && n == bytes.size();
    CloseHandle(h);
    if (!ok) return false;
    if (game_there(second()) && !vault::hk_delete(second().c_str())) return false;
    return vault::hk_copy(path.c_str(), second().c_str(), TRUE) != 0;
}
std::string game_load() {
    const std::string b = game_read(save());
    return b != "<none>" ? b : game_read(second());
}
bool arm() { return vault::begin_closing() && vault::close(); }
bool only_the_save(size_t n = 2) { return files().size() == n && there(save()) && (n < 2 || there(second())); }

// The player's own play: one save written, so both files are there.
const std::string kMine = noise(300007, 1), kFree = noise(300007, 2), kFree2 = noise(311111, 3), kLater = noise(300007, 4);
void fresh() {
    clean();
    new_run();
    CHECK(game_save(kMine));
    CHECK(get(save()) == kMine && get(second()) == kMine && only_the_save());
    g_step = 0;
}

// ---------------------------------------------------------------- the scenes
void names() {
    CHECK(vault::is_save(L"C:\\a\\ER0000.ptc"));
    CHECK(vault::is_save(L"C:/a/er0000.PTC.bak"));
    CHECK(vault::is_save(L"ER0001.sl2"));
    CHECK(!vault::is_save(nullptr) && !vault::is_save(L"") && !vault::is_save(L"C:\\ER0000.ptc\\"));
    CHECK(!vault::is_save(L"C:\\a\\ER0000.ptc.freeplay") && !vault::is_save(L"C:\\a\\ER0000.ptc.bak.freeplay"));
    CHECK(!vault::is_save(L"ER0000.ptc.before-freeplay") && !vault::is_save(L"ER0000.ptc.before-freeplay.kept-1"));
    CHECK(!vault::is_save(L"ER0000.ptc.freeplay-changed") && !vault::is_save(L"ER0000.ptc.before-freeplay.part"));
    CHECK(!vault::is_save(L"ER000.ptc") && !vault::is_save(L"ER00000.ptc") && !vault::is_save(L"ERROR.txt"));
    CHECK(!vault::is_save(L"C:\\a\\ER0000.*") && !vault::is_save(L"GraphicsConfig.xml"));
    CHECK(vault::shown(L"C:\\76500000000000000\\ER0000.ptc") == "ER0000.ptc");
}

void one_free_play() {
    fresh();
    CHECK(vault::knows_save() && vault::last_written() != 0);
    CHECK(arm() && vault::armed());
    CHECK(!vault::begin_closing() && !vault::close());  // once is enough
    CHECK(game_load() == kMine);                        // begins with the player's own save
    CHECK(game_save(kFree) && game_load() == kFree);    // the game sees what it wrote
    CHECK(get(save()) == kMine && get(second()) == kMine);
    CHECK(game_save(kFree2) && game_load() == kFree2 && game_read(second()) == kFree2);  // another size: the file anew
    CHECK(get(save()) == kMine && get(second()) == kMine);
    CHECK(get(at(L"ER0000.ptc.freeplay")) == kFree2 && get(at(L"ER0000.ptc.bak.freeplay")) == kFree2);
    CHECK(get(at(L"ER0000.ptc.before-freeplay")) == kMine && get(at(L"ER0000.ptc.bak.before-freeplay")) == kMine);
    // The scratch save broken: the game takes its second one, as it would its own.
    CHECK(vault::hk_delete(save().c_str()) && !game_there(save()) && game_load() == kFree2);
    CHECK(vault::hk_get_attr(save().c_str()) == INVALID_FILE_ATTRIBUTES && there(save()));
    CHECK(!vault::hk_delete(save().c_str()) && GetLastError() == ERROR_FILE_NOT_FOUND);
    WIN32_FILE_ATTRIBUTE_DATA d{};
    CHECK(vault::hk_get_attr_ex(second().c_str(), GetFileExInfoStandard, &d) && d.nFileSizeLow == kFree2.size());
    CHECK(vault::hk_set_attr(second().c_str(), FILE_ATTRIBUTE_READONLY) && !(GetFileAttributesW(second().c_str()) & FILE_ATTRIBUTE_READONLY));
    CHECK(vault::hk_set_attr(second().c_str(), FILE_ATTRIBUTE_NORMAL));
    CHECK(vault::hk_move(second().c_str(), save().c_str()) && game_read(save()) == kFree2 && !game_there(second()));
    CHECK(vault::hk_move_ex(save().c_str(), second().c_str(), 0) && game_read(second()) == kFree2);
    CHECK(get(save()) == kMine && get(second()) == kMine);
    const vault::Report r = vault::put_away();
    CHECK(r.files == 2 && !r.changed && !r.unread && !r.refused && r.redirected > 0 && !vault::armed());
    CHECK(only_the_save() && get(save()) == kMine && get(second()) == kMine);
    CHECK(game_load() == kMine && game_save(kLater) && get(save()) == kLater && get(second()) == kLater);
    // And again, from the new save.
    CHECK(arm() && game_load() == kLater && game_save(kFree));
    CHECK(vault::put_away().changed == 0 && get(save()) == kLater && get(second()) == kLater && only_the_save());
    CHECK(vault::put_away().files == 0);  // not armed: nothing
    // Two spellings of one file are one file, and other files are none of the vault's.
    CHECK(arm());
    SetCurrentDirectoryW(g_dir.c_str());
    CHECK(game_read(L"ER0000.ptc") == kLater && game_read(L".\\er0000.PTC") == kLater);
    const HANDLE h = vault::hk_create(at(L"other.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    CHECK(h != INVALID_HANDLE_VALUE);
    CloseHandle(h);
    CHECK(there(at(L"other.txt")) && vault::hk_delete(at(L"other.txt").c_str()) && !there(at(L"other.txt")));
    // A copy of the save to another name, and back.
    CHECK(vault::hk_copy(save().c_str(), at(L"mine.txt").c_str(), TRUE) && get(at(L"mine.txt")) == kLater);
    CHECK(put(at(L"mine.txt"), "x") && vault::hk_copy(at(L"mine.txt").c_str(), save().c_str(), FALSE) && game_read(save()) == "x");
    CHECK(DeleteFileW(at(L"mine.txt").c_str()));
    CHECK(vault::put_away().files == 2 && get(save()) == kLater && only_the_save());
}

// While armed nobody can touch the real files, whatever way they come.
void held() {
    fresh();
    CHECK(arm());
    for (const std::wstring& p : {save(), second()}) {
        CHECK(CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr) == INVALID_HANDLE_VALUE);
        CHECK(!put(p, "nothing"));
        CHECK(!DeleteFileW(p.c_str()));
        CHECK(!MoveFileExW(p.c_str(), at(L"gone.txt").c_str(), MOVEFILE_REPLACE_EXISTING));
        CHECK(!CopyFileW(at(L"ER0000.ptc.freeplay").c_str(), p.c_str(), FALSE));
        CHECK(CopyFileW(p.c_str(), at(L"looked.txt").c_str(), FALSE) && DeleteFileW(at(L"looked.txt").c_str()));  // (a backup may read)
    }
    CHECK(vault::put_away().changed == 0);
    CHECK(put(save(), kLater) && DeleteFileW(second().c_str()));  // the player's own again
}

// Files that are not there when free play begins.
void missing() {
    clean();
    new_run();
    CHECK(!vault::begin_closing());  // the game has named no save yet
    CHECK(!game_there(save()));
    CHECK(vault::last_written() == 0);
    CHECK(!arm() && !vault::armed() && files().empty());  // and there is none
    CHECK(noted(vault::notes(), "no save file yet"));
    CHECK(put(save(), kMine));
    CHECK(arm() && game_save(kFree) && game_read(second()) == kFree && !there(second()));  // no .bak yet
    const vault::Report r = vault::put_away();
    CHECK(r.files == 2 && !r.changed && only_the_save(1) && get(save()) == kMine);
    // A save with another number, first named while the vault is armed.
    CHECK(put(at(L"ER0001.ptc"), kLater) && arm());
    CHECK(game_read(at(L"ER0001.ptc")) == kLater);
    const HANDLE h = vault::hk_create(at(L"ER0001.ptc").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    CHECK(h != INVALID_HANDLE_VALUE);
    CloseHandle(h);
    CHECK(game_read(at(L"ER0001.ptc")).empty() && get(at(L"ER0001.ptc")) == kLater);
    CHECK(vault::put_away().files == 3 && get(at(L"ER0001.ptc")) == kLater && files().size() == 2);
    // One that cannot be taken in is refused, not let through.
    CHECK(arm());
    const HANDLE other = CreateFileW(at(L"ER0001.ptc").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(other != INVALID_HANDLE_VALUE);
    CHECK(vault::hk_create(at(L"ER0001.ptc").c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr) ==
              INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED);
    CHECK(!vault::hk_delete(at(L"ER0001.ptc").c_str()) && !vault::hk_copy(save().c_str(), at(L"ER0001.ptc").c_str(), FALSE));
    CloseHandle(other);
    CHECK(vault::put_away().refused == 3 && get(at(L"ER0001.ptc")) == kLater && files().size() == 2);
}

// The save cannot be held (another program writes it), or any one step of the arming fails: no free play, nothing left, and the
// game's saves are the player's again.
void refused() {
    fresh();
    const HANDLE other = CreateFileW(save().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(other != INVALID_HANDLE_VALUE && !arm() && !vault::armed());
    CloseHandle(other);
    CHECK(only_the_save() && noted(vault::notes(), "could not be held"));
    CHECK(arm() && vault::put_away().files == 2);
    int failures = 0;
    for (int n = 1;; ++n) {
        fresh();
        g_fail_at = n;
        const bool armed = arm();
        const int steps = g_step;
        g_fail_at = 0;
        if (!armed) {
            ++failures;
            CHECK(!vault::armed() && get(save()) == kMine && get(second()) == kMine);
            CHECK(only_the_save());
            CHECK(game_save(kLater) && get(save()) == kLater && get(second()) == kLater);
        } else {
            // (That step was not needed: the write to the disk ahead of time.)
            CHECK(game_save(kFree) && get(save()) == kMine);
            CHECK(vault::put_away().changed == 0 && get(save()) == kMine && get(second()) == kMine && only_the_save());
        }
        if (steps < n) break;
        if (n > 200) {
            CHECK(!"the arming ends");
            break;
        }
    }
    CHECK(failures >= 10);
    // Every step after it fails once: the player's save is the same, whatever is left beside it.
    for (int n = 1;; ++n) {
        fresh();
        CHECK(arm());
        g_step = 0;
        g_fail_at = n;
        game_save(kFree);
        vault::put_away();
        const int steps = g_step;
        g_fail_at = 0;
        CHECK(!vault::armed() && get(save()) == kMine && get(second()) == kMine);
        new_run();
        CHECK(game_load() == kMine && game_there(second()));  // the next start clears up
        CHECK(get(save()) == kMine && get(second()) == kMine);
        for (const std::wstring& f : files()) {
            CHECK(f == L"ER0000.ptc" || f == L"ER0000.ptc.bak" || f.find(L".kept-") != std::wstring::npos);
        }
        if (steps < n) break;
        if (n > 200) {
            CHECK(!"the free play ends");
            break;
        }
    }
}

// A write that got past everything: the file is set aside and the copy put back.
void changed() {
    fresh();
    g_leak = true;
    CHECK(arm() && game_save(kFree));
    CHECK(CopyFileW(at(L"ER0000.ptc.freeplay").c_str(), save().c_str(), FALSE) && DeleteFileW(second().c_str()));
    vault::Report r = vault::put_away();
    CHECK(r.changed == 2 && r.restored == 2 && get(save()) == kMine && get(second()) == kMine);
    CHECK(get(at(L"ER0000.ptc.freeplay-changed")) == kFree && files().size() == 3);
    CHECK(noted(vault::notes(), "CHANGED DURING FREE PLAY"));
    // It can be done again (the file set aside before is replaced), and each step of the way back may fail: the player's bytes are
    // there in every case, in the save or in a copy that is kept.
    for (int n = 1;; ++n) {
        fresh();
        g_leak = true;
        CHECK(arm() && game_save(kFree));
        CHECK(CopyFileW(at(L"ER0000.ptc.freeplay").c_str(), save().c_str(), FALSE));
        g_step = 0;
        g_fail_at = n;
        r = vault::put_away();
        const int steps = g_step;
        g_fail_at = 0;
        CHECK(somewhere(L"ER0000.ptc", kMine) && get(second()) == kMine);
        CHECK(get(save()) == kMine || somewhere(L"ER0000.ptc.before-freeplay", kMine));
        new_run();
        game_load();
        game_there(second());
        CHECK(get(save()) == kMine || somewhere(L"ER0000.ptc.before-freeplay.kept-", kMine));
        CHECK(get(second()) == kMine);
        if (steps < n) break;
        if (n > 200) {
            CHECK(!"the way back ends");
            break;
        }
    }
    // Not readable at the check: left alone, the copy kept.
    fresh();
    g_leak = true;
    CHECK(arm());
    // (The vault's own hold goes first here: Windows lets nobody lock out a reader who is in.)
    CloseHandle(vault::state().entries[0].held);
    vault::state().entries[0].held = INVALID_HANDLE_VALUE;
    const HANDLE other = CreateFileW(save().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(other != INVALID_HANDLE_VALUE);
    r = vault::put_away();
    CloseHandle(other);
    CHECK(r.unread == 1 && r.changed == 0 && get(save()) == kMine && somewhere(L"ER0000.ptc.before-freeplay.kept-", kMine));
}

// What earlier runs left, at the game's first call on its save.
void next_start() {
    fresh();
    new_run();
    CHECK(put(at(L"ER0000.ptc.freeplay"), kFree) && put(at(L"ER0000.ptc.bak.freeplay"), kFree));
    CHECK(put(at(L"ER0000.ptc.before-freeplay"), kMine) && put(at(L"ER0000.ptc.bak.before-freeplay"), kMine));
    CHECK(put(at(L"ER0000.ptc.before-freeplay.part"), "half") && put(at(L"ER0000.ptc.bak.before-freeplay.part"), "half"));
    CHECK(game_load() == kMine && game_there(second()) && only_the_save());
    CHECK(noted(vault::notes(), "is as it was before it"));
    // The player went on without us: the save is newer than the copy, and stays.
    new_run();
    CHECK(put(at(L"ER0000.ptc.before-freeplay"), kFree) && game_load() == kMine && get(save()) == kMine);
    CHECK(!there(at(L"ER0000.ptc.before-freeplay")) && somewhere(L"ER0000.ptc.before-freeplay.kept-", kFree));
    // The save is gone, the copy is there: it comes back.
    clean();
    new_run();
    CHECK(put(at(L"ER0000.ptc.before-freeplay"), kMine) && game_load() == kMine && get(save()) == kMine && only_the_save(1));
    // Read-only leftovers go too, and a .bak that was never named before the next free play is looked after when it begins.
    fresh();
    new_run();
    CHECK(put(at(L"ER0000.ptc.freeplay"), kFree) && SetFileAttributesW(at(L"ER0000.ptc.freeplay").c_str(), FILE_ATTRIBUTE_READONLY));
    CHECK(put(at(L"ER0000.ptc.bak.before-freeplay"), kLater));
    CHECK(game_load() == kMine && !there(at(L"ER0000.ptc.freeplay")));
    CHECK(arm() && somewhere(L"ER0000.ptc.bak.before-freeplay.kept-", kLater));
    vault::put_away();
    CHECK(get(save()) == kMine && get(second()) == kMine);
    // A save that is read-only stays so, and free play works.
    fresh();
    CHECK(SetFileAttributesW(save().c_str(), FILE_ATTRIBUTE_READONLY));
    CHECK(arm() && game_save(kFree) && game_load() == kFree);
    CHECK(vault::put_away().changed == 0 && get(save()) == kMine && only_the_save());
    CHECK(GetFileAttributesW(save().c_str()) & FILE_ATTRIBUTE_READONLY);
}

// The game's save thread meets the vault while it closes: it waits, and then writes where it should.
void waiting() {
    for (int fails = 0; fails < 2; ++fails) {
        fresh();
        CHECK(vault::begin_closing());
        std::atomic<bool> done{false};
        std::thread game([&] {
            game_save(kFree);
            done.store(true);
        });
        Sleep(60);
        CHECK(!done.load() && get(save()) == kMine);
        if (fails) vault::state().disk.copy = [](LPCWSTR, LPCWSTR, BOOL) -> BOOL { return FALSE; };
        CHECK(vault::close() == !fails);
        game.join();
        CHECK(get(save()) == (fails ? kFree : kMine) && get(second()) == (fails ? kFree : kMine));
        CHECK(vault::put_away().files == (fails ? 0 : 2));
        CHECK(only_the_save());
    }
}

// ---------------------------------------------------------------- the program ends
struct Child {
    HANDLE process = nullptr, input = nullptr;
};
Child start(const std::wstring& args, bool piped = false) {
    Child c;
    std::wstring line = L"\"" + g_exe + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    HANDLE read = nullptr;
    if (piped) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        CreatePipe(&read, &c.input, &sa, 0);
        SetHandleInformation(c.input, HANDLE_FLAG_INHERIT, 0);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = read;
        si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    }
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, &line[0], nullptr, nullptr, piped, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        c.process = pi.hProcess;
    }
    if (read) CloseHandle(read);
    return c;
}
int wait(const Child& c) {
    DWORD code = 99;
    if (!c.process) return 99;
    WaitForSingleObject(c.process, 60000);
    GetExitCodeProcess(c.process, &code);
    CloseHandle(c.process);
    if (c.input) CloseHandle(c.input);
    return static_cast<int>(code);
}

int child_play(int end_at, bool leak) {
    new_run();
    g_leak = leak;
    game_load();
    game_there(second());
    g_step = 0;
    g_end_at = end_at;
    if (!arm()) return 1;
    game_save(kFree);
    game_save(kFree2);
    if (leak) CopyFileW(at(L"ER0000.ptc.freeplay").c_str(), save().c_str(), FALSE);
    vault::put_away();
    return 0;
}
int child_loop() {
    new_run();
    game_load();
    game_there(second());
    for (int i = 0;; ++i) {
        if (!arm()) return 1;
        for (int k = 0; k < 3; ++k) game_save((i + k) % 2 ? kFree : kFree2);
        vault::put_away();
    }
}
int child_hold() {
    new_run();
    game_load();
    if (!arm()) return 1;
    game_save(kFree);
    put(at(L"ready.txt"), "x");
    std::getchar();
    vault::put_away();
    return 0;
}

// The program ends before and after every single step of a whole free play, and then the game starts again.
void ends_at_every_step() {
    const std::wstring dir = L"\"" + g_dir + L"\"";
    int ended = 0;
    for (int leak = 0; leak < 2; ++leak) {
        for (int n = 1; n < 400; ++n) {
            fresh();
            const int code = wait(start(L"play " + dir + L" " + std::to_wstring(n) + L" " + std::to_wstring(leak)));
            if (code != 0 && code != 77) std::printf("  the helper ended with %d at step %d, leak %d\n", code, n, leak);
            CHECK(code == 0 || code == 77);
            if (!leak) CHECK(get(save()) == kMine && get(second()) == kMine);
            new_run();
            const std::string mine = game_load();
            CHECK(game_there(second()));
            CHECK(get(second()) == kMine);
            if (!leak) {
                CHECK(mine == kMine && get(save()) == kMine && only_the_save());
            } else {
                CHECK(get(save()) == kMine || somewhere(L"ER0000.ptc.before-freeplay.kept-", kMine));
            }
            if (code == 0) break;
            ++ended;
        }
    }
    CHECK(ended > 60);
    std::printf("ended at %d steps\n", ended);
}
void killed_at_random() {
    const std::wstring dir = L"\"" + g_dir + L"\"";
    unsigned v = GetTickCount();
    for (int i = 0; i < 40; ++i) {
        fresh();
        const Child c = start(L"loop " + dir);
        v = v * 1103515245u + 12345u;
        Sleep(30 + (v >> 16) % 90);
        TerminateProcess(c.process, 77);
        CHECK(wait(c) == 77);
        CHECK(get(save()) == kMine && get(second()) == kMine);
        new_run();
        CHECK(game_load() == kMine && game_there(second()) && only_the_save() && get(save()) == kMine);
    }
}
// A second game with the same save while the first is in free play: it clears nothing away, and has no free play. (The game opens
// its save for itself alone, so it cannot even read one that the first one's vault holds.)
void second_game() {
    fresh();
    const Child c = start(L"hold \"" + g_dir + L"\"", true);
    for (int i = 0; i < 200 && !there(at(L"ready.txt")); ++i) Sleep(20);
    CHECK(there(at(L"ready.txt")));
    new_run();
    CHECK(game_load() == "<none>" && !game_save(kLater) && get(save()) == kMine && get(second()) == kMine);
    CHECK(there(at(L"ER0000.ptc.freeplay")) && there(at(L"ER0000.ptc.before-freeplay")));
    CHECK(!arm() && noted(vault::notes(), "another game is in free play"));
    CHECK(there(at(L"ER0000.ptc.freeplay")) && get(save()) == kMine);
    DWORD n = 0;
    WriteFile(c.input, "\n", 1, &n, nullptr);
    CHECK(wait(c) == 0);
    DeleteFileW(at(L"ready.txt").c_str());
    CHECK(only_the_save() && get(save()) == kMine && get(second()) == kMine);
    CHECK(arm() && vault::put_away().files == 2);
}

// What the co-op owes in memory only (coop/freelists.h).
std::vector<int> g_owed;
std::string g_told;
std::mutex g_told_lock;
int g_waits = 0;
void owed_lists() {
    freeplay::keep<g_owed>("a list");
    freeplay::keep<g_told, g_told_lock>("a list with a lock");
    freeplay::keeps({"one of its own", [] { g_waits = 0; }, [] { g_waits = -1; }});
    g_owed = {1, 2, 3};
    g_told = "mine";
    g_waits = 5;
    freeplay::lists_back();  // not put by: nothing
    CHECK(g_owed.size() == 3 && g_waits == 5 && !freeplay::lists_are_aside() && !freeplay::nothing_comes_yet());
    for (int i = 0; i < 2; ++i) {
        freeplay::lists_aside();
        CHECK(g_owed.empty() && g_told.empty() && g_waits == 0 && freeplay::lists_are_aside() && freeplay::nothing_comes_yet());
        freeplay::lists().armed = true;
        CHECK(!freeplay::nothing_comes_yet());
        g_owed.push_back(9);  // free play's own
        g_told = "its own";
        freeplay::lists_aside();  // (once is enough)
        CHECK(g_owed.size() == 1);
        freeplay::lists_back();
        CHECK(g_owed.size() == 3 && g_owed[2] == 3 && g_told == "mine" && g_waits == -1 && !freeplay::lists_are_aside());
        CHECK(!freeplay::nothing_comes_yet());
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    wchar_t me[MAX_PATH], temp[MAX_PATH];
    GetModuleFileNameW(nullptr, me, MAX_PATH);
    g_exe = me;
    if (argc > 2) {
        g_dir = argv[2];
        if (!_wcsicmp(argv[1], L"play")) return child_play(argc > 3 ? _wtoi(argv[3]) : 0, argc > 4 && _wtoi(argv[4]) != 0);
        if (!_wcsicmp(argv[1], L"loop")) return child_loop();
        if (!_wcsicmp(argv[1], L"hold")) return child_hold();
        return 2;
    }
    GetTempPathW(MAX_PATH, temp);
    g_dir = std::wstring(temp) + L"ptcer-vault-test-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(g_dir.c_str(), nullptr);
    names();
    owed_lists();
    one_free_play();
    held();
    missing();
    refused();
    changed();
    next_start();
    waiting();
    ends_at_every_step();
    killed_at_random();
    second_game();
    clean();
    SetCurrentDirectoryW(temp);
    RemoveDirectoryW(g_dir.c_str());
    std::printf(g_failed ? "vault_test: %d of %d checks FAILED\n" : "vault_test: all passed (%d of %d checks failed)\n", g_failed, g_checks);
    return g_failed ? 1 : 0;
}
