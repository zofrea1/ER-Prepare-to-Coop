// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the free play vault (docs/FREE-PLAY.md): while it is armed, nothing the game does reaches the player's save.
// The other editions have one of their own (src/shared/vault.h, src/ds3/vault.h); this one is stricter, because Elden Ring
// writes its save in place, and keeps a second one, ER0000.ptc.bak, that it deletes and copies anew after each save.
//
// The game's save logic is left alone. Its file calls are hooked instead (coop/freeplay.cpp puts the hooks below behind the
// save guard's, coop/savefile.h, so the path they see is the co-op's save and never ER0000.sl2). While the vault is armed:
//   - every call on the save or its .bak, reading or writing, goes to a scratch file beside it, "<save>.freeplay", which was
//     made as a copy when the vault was armed. The game sees its own writes, as it would without us;
//   - the vault holds each real file open for reading, and shares it with readers only. So no call at all can write, rename
//     or delete it, not even one that gets past the hooks: Windows refuses it.
// So a crash, a power cut or a closed window leaves the real files as they were, with nothing to undo. The game's memory still
// holds the free play character and world: that is why free play ends only at the title screen, where the vault is put away
// before the game reads the save again.
//
// A further line of defence: when the vault is armed each real file's hash is noted and a copy is kept beside it
// ("<save>.before-freeplay"). When it is put away the files are checked; one that changed all the same is set aside
// ("<save>.freeplay-changed") and the copy put back.
//
// Arming has two steps. begin_closing() is the game thread's, in a moment in which the game saves nothing; from there on the
// game's calls on the save wait. close() makes the copies, on a thread of its own (tens of MB), and lets the calls go on. If
// anything in it fails, all of it is undone and the vault stays open: then there is no free play.
//
// "The save": a file whose name is ER, four digits, a dot and anything (ER0000.ptc, ER0000.ptc.bak), in whatever folder.
//
// Header-only and free of the game: tests/er/vault_test.cpp runs it on a folder of its own, and ends it at every one of its
// steps. The hooks run on whatever thread the game saves from, so nothing here logs: notes() hands the lines to the game
// thread.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <mutex>
#include <string>
#include <vector>

namespace coop::vault {

using CreateFileFn = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using MoveFileFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR);
using MoveFileExFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR, DWORD);
using DeleteFileFn = BOOL(WINAPI*)(LPCWSTR);
using CopyFileFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR, BOOL);
using SetAttrFn = BOOL(WINAPI*)(LPCWSTR, DWORD);
using GetAttrFn = DWORD(WINAPI*)(LPCWSTR);
using GetAttrExFn = BOOL(WINAPI*)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);

constexpr wchar_t kScratchSuffix[] = L".freeplay";         // (also the start of .freeplay-changed)
constexpr wchar_t kCopySuffix[] = L".before-freeplay";     // (also of its .part and .kept-)
constexpr wchar_t kChangedSuffix[] = L".freeplay-changed";
constexpr wchar_t kPartSuffix[] = L".part";
constexpr wchar_t kSecondSuffix[] = L".bak";  // the game's own second file
constexpr int kWaitSeconds = 60;              // the longest a call of the game waits for close()

// The vault's own file work. (The test puts others in, to let them fail or to end the program there.)
struct Disk {
    CreateFileFn create = &CreateFileW;
    CopyFileFn copy = &CopyFileW;
    MoveFileExFn move_ex = &MoveFileExW;
    DeleteFileFn del = &DeleteFileW;
};
// What stood behind the save guard before the hooks: a call goes on there. Null: the game does not import it.
struct Calls {
    CreateFileFn create = nullptr;
    MoveFileFn move = nullptr;
    MoveFileExFn move_ex = nullptr;
    DeleteFileFn del = nullptr;
    CopyFileFn copy = nullptr;
    SetAttrFn set_attr = nullptr;
    GetAttrFn get_attr = nullptr;
    GetAttrExFn get_attr_ex = nullptr;
};

enum class Phase { Open, Closing, Armed };

// One real file behind the armed vault.
struct Entry {
    std::wstring path;     // its full path
    bool existed = false;  // it was there when the vault took it in
    uint64_t size = 0;     // and its size and hash then
    uint64_t hash = 0;
    HANDLE held = INVALID_HANDLE_VALUE;  // open for reading, shared with readers only
};

struct State {
    Calls calls;
    Disk disk;
    std::atomic<Phase> phase{Phase::Open};
    std::atomic<unsigned> redirected{0};  // the game's calls sent to a scratch file since the vault was armed
    std::atomic<unsigned> refused{0};     // and those refused (no scratch file could be made)
    std::mutex lock;                      // the four below; held through close() and put_away()
    std::condition_variable turned;       // the phase is not Closing any more
    std::vector<Entry> entries;
    std::vector<std::wstring> seen;   // the saves the game has named in this run
    std::vector<std::wstring> swept;  // and those looked after for what an earlier run left
    HANDLE mark = nullptr;            // the named mutex of this save's free play
    std::mutex notes_lock;
    std::vector<std::string> notes;
};

inline State& state() {
    static State s;
    return s;
}

// What put_away() found.
struct Report {
    int files = 0;     // real files behind the vault
    int changed = 0;   // of those, changed all the same (set aside, the copy put back)
    int restored = 0;  // copies put back
    int unread = 0;    // files that could not be read for the check (left as they are)
    unsigned redirected = 0;
    unsigned refused = 0;
};

// ---------------------------------------------------------------- names
inline const wchar_t* file_name(const wchar_t* path) {
    const wchar_t* name = path;
    for (const wchar_t* p = path; *p; ++p) {
        if (*p == L'\\' || *p == L'/' || *p == L':') name = p + 1;
    }
    return name;
}

inline bool contains(const wchar_t* s, const wchar_t* part) {
    const size_t n = std::wcslen(s), m = std::wcslen(part);
    for (size_t i = 0; i + m <= n; ++i) {
        if (_wcsnicmp(s + i, part, m) == 0) return true;
    }
    return false;
}

inline bool ends_with(const std::wstring& s, const wchar_t* suffix) {
    const size_t m = std::wcslen(suffix);
    return s.size() >= m && _wcsicmp(s.c_str() + s.size() - m, suffix) == 0;
}

// The game's save or its second file, and none of the vault's own (each has one of the two suffixes in its name). A search's
// pattern is no file.
inline bool is_save(const wchar_t* path) {
    if (!path || !*path) return false;
    const wchar_t* name = file_name(path);
    if (_wcsnicmp(name, L"ER", 2) != 0) return false;
    for (int i = 2; i < 6; ++i) {
        if (name[i] < L'0' || name[i] > L'9') return false;
    }
    if (name[6] != L'.' || std::wcspbrk(name, L"*?")) return false;
    return !contains(name, kScratchSuffix) && !contains(name, kCopySuffix);
}

// A path as the vault keys it: full, so that two spellings of one file are one entry with one scratch file.
inline std::wstring full_path(const wchar_t* path) {
    wchar_t buf[1024];
    const DWORD n = GetFullPathNameW(path, static_cast<DWORD>(_countof(buf)), buf, nullptr);
    return n > 0 && n < _countof(buf) ? std::wstring(buf, n) : std::wstring(path);
}

inline bool same_path(const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }
inline bool holds(const std::vector<std::wstring>& list, const std::wstring& path) {
    for (const std::wstring& p : list) {
        if (same_path(p, path)) return true;
    }
    return false;
}

// ---------------------------------------------------------------- notes
// The file's name for the log, without its folder: that is named after the player's Steam id.
inline std::string shown(const std::wstring& path) {
    const wchar_t* name = file_name(path.c_str());
    char b[128] = {};
    WideCharToMultiByte(CP_UTF8, 0, name, -1, b, static_cast<int>(sizeof(b)) - 1, nullptr, nullptr);
    return b;
}
inline void note(const std::string& line) {
    State& s = state();
    std::lock_guard<std::mutex> hold(s.notes_lock);
    if (s.notes.size() < 64) s.notes.push_back(line);
}
inline std::string error_text() { return "(error " + std::to_string(GetLastError()) + ")"; }
// The lines for the log, for the game thread.
inline std::vector<std::string> notes() {
    State& s = state();
    std::lock_guard<std::mutex> hold(s.notes_lock);
    std::vector<std::string> out;
    out.swap(s.notes);
    return out;
}

// ---------------------------------------------------------------- files
inline bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Deletes one of the vault's own files, read-only or not (a copy takes the save's attributes). True: it is not there.
inline bool gone(const std::wstring& path) {
    if (!exists(path)) return true;
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    state().disk.del(path.c_str());
    return !exists(path);
}

// A file's size and FNV-1a hash. False when it is not there or cannot be read.
inline bool fingerprint(const std::wstring& path, uint64_t* size, uint64_t* hash) {
    const HANDLE h = state().disk.create(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    uint64_t n = 0, v = 1469598103934665603ULL;
    std::vector<unsigned char> buf(1 << 18);
    bool ok = true;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
            ok = false;
            break;
        }
        if (got == 0) break;
        for (DWORD i = 0; i < got; ++i) {
            v ^= buf[i];
            v *= 1099511628211ULL;
        }
        n += got;
    }
    CloseHandle(h);
    *size = n;
    *hash = v;
    return ok;
}

inline bool same_file(const std::wstring& path, uint64_t size, uint64_t hash) {
    uint64_t n = 0, v = 0;
    return fingerprint(path, &n, &v) && n == size && v == hash;
}

// `from` as `to`, whole or not at all: under a name of its own first, on the disk before it takes its place.
inline bool copy_whole(const std::wstring& from, const std::wstring& to, uint64_t size, uint64_t hash) {
    State& s = state();
    const std::wstring part = to + kPartSuffix;
    if (!gone(part)) return false;
    if (!s.disk.copy(from.c_str(), part.c_str(), TRUE)) {
        gone(part);
        return false;
    }
    SetFileAttributesW(part.c_str(), FILE_ATTRIBUTE_NORMAL);
    const HANDLE h = s.disk.create(part.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h);
        CloseHandle(h);
    }
    if (!same_file(part, size, hash) ||
        !s.disk.move_ex(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        gone(part);
        return false;
    }
    return true;
}

// The copy that is the only good save left takes a name of its own, which nothing here touches again.
inline std::wstring keep_copy(const std::wstring& copy) {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    wchar_t tag[40];
    swprintf_s(tag, L".kept-%08lx%08lx", t.dwHighDateTime, t.dwLowDateTime);
    const std::wstring kept = copy + tag;
    return state().disk.move_ex(copy.c_str(), kept.c_str(), MOVEFILE_WRITE_THROUGH) ? kept : copy;
}

inline std::wstring mark_name(const std::wstring& save) {
    uint64_t v = 1469598103934665603ULL;
    for (wchar_t c : save) {
        v ^= static_cast<uint64_t>(towlower(c));
        v *= 1099511628211ULL;
    }
    wchar_t name[64];
    swprintf_s(name, L"Local\\ptcer-freeplay-%016llx", static_cast<unsigned long long>(v));
    return name;
}
// The save a file belongs to: ER0000.ptc for ER0000.ptc.bak too.
inline std::wstring first_of(const std::wstring& path) {
    return ends_with(path, kSecondSuffix) ? path.substr(0, path.size() - (_countof(kSecondSuffix) - 1)) : path;
}

// (the lock held) Takes a real file in: from here on it is held, and its scratch file is ready. False: nothing of it is left.
inline bool take_in(State& s, const std::wstring& path) {
    Entry e;
    e.path = path;
    e.existed = exists(path);
    const std::wstring scratch = path + kScratchSuffix, copy = path + kCopySuffix;
    if (!gone(scratch)) {
        note("an old scratch file of " + shown(path) + " could not be deleted " + error_text());
        return false;
    }
    if (e.existed) {
        e.held = s.disk.create(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        const char* what = e.held == INVALID_HANDLE_VALUE                     ? "could not be held"
                           : !fingerprint(path, &e.size, &e.hash)             ? "could not be read"
                           : !copy_whole(path, copy, e.size, e.hash)          ? "could not be copied aside"
                           : !s.disk.copy(path.c_str(), scratch.c_str(), TRUE) ? "could not be copied for free play"
                                                                              : nullptr;
        if (what) {
            note("the save file " + shown(path) + " " + what + " " + error_text());
            gone(scratch);
            // (An unchanged save has no need of the copy: the file itself was only read.)
            gone(copy);
            if (e.held != INVALID_HANDLE_VALUE) CloseHandle(e.held);
            return false;
        }
        SetFileAttributesW(scratch.c_str(), FILE_ATTRIBUTE_NORMAL);
    }
    char b[128];
    std::snprintf(b, sizeof(b), " (%llu bytes, hash %016llx)", static_cast<unsigned long long>(e.size), static_cast<unsigned long long>(e.hash));
    note(shown(path) + " is behind the vault" + (e.existed ? std::string(b) : std::string(" (there is no such file yet)")));
    s.entries.push_back(std::move(e));
    return true;
}

// (the lock held) Not armed: what a run that ended in free play left beside this save (a crash, a closed window), once a run,
// at the game's first call on it.
inline void sweep(State& s, const std::wstring& path) {
    if (holds(s.swept, path)) return;
    if (const HANDLE other = OpenMutexW(SYNCHRONIZE, FALSE, mark_name(first_of(path)).c_str())) {
        CloseHandle(other);  // another game is in free play with this very save: those files are its own
        return;
    }
    s.swept.push_back(path);
    const std::wstring scratch = path + kScratchSuffix, copy = path + kCopySuffix;
    if (exists(scratch) && gone(scratch)) note("a scratch file left from an earlier free play was deleted (" + shown(scratch) + ")");
    gone(copy + kPartSuffix);
    gone(path + kPartSuffix);
    if (!exists(copy)) return;
    uint64_t size = 0, hash = 0;
    if (!fingerprint(copy, &size, &hash)) return;  // (another program reads it: the next start)
    if (!exists(path)) {
        // The game was ended between setting a changed file aside and putting the copy back.
        if (copy_whole(copy, path, size, hash)) {
            gone(copy);
            note("THE SAVE FILE " + shown(path) + " WAS GONE after a free play that did not end: its copy was put back");
        }
        return;
    }
    if (same_file(path, size, hash)) {
        gone(copy);
        note("the last free play did not end at the title screen; " + shown(path) + " is as it was before it");
        return;
    }
    note("the last free play did not end at the title screen, and " + shown(path) + " has changed since it began. It is left as it "
         "is; the copy from before that free play is " + shown(keep_copy(copy)));
}

// ---------------------------------------------------------------- the hooks
enum class Way { Through, Scratch, Refused };

// Where the game's call on `name` goes on.
inline Way way_of(LPCWSTR name, std::wstring* to) {
    if (!is_save(name)) return Way::Through;
    const DWORD error = GetLastError();
    State& s = state();
    const std::wstring full = full_path(name);
    std::unique_lock<std::mutex> hold(s.lock);
    if (!s.turned.wait_for(hold, std::chrono::seconds(kWaitSeconds), [&] { return s.phase.load() != Phase::Closing; })) {
        s.refused.fetch_add(1);
        return Way::Refused;
    }
    if (s.phase.load() == Phase::Open) {
        if (!holds(s.seen, full)) s.seen.push_back(full);
        sweep(s, full);
        SetLastError(error);
        return Way::Through;
    }
    bool in = false;
    for (const Entry& e : s.entries) in = in || same_path(e.path, full);
    if (!in && !take_in(s, full)) {
        s.refused.fetch_add(1);
        return Way::Refused;
    }
    s.redirected.fetch_add(1);
    *to = full + kScratchSuffix;
    SetLastError(error);
    return Way::Scratch;
}

inline BOOL refuse() {
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

inline HANDLE WINAPI hk_create(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition,
                               DWORD flags, HANDLE model) {
    std::wstring to;
    const Way way = way_of(name, &to);
    if (way == Way::Refused) return refuse(), INVALID_HANDLE_VALUE;
    return state().calls.create(way == Way::Scratch ? to.c_str() : name, access, share, security, disposition, flags, model);
}
inline BOOL WINAPI hk_delete(LPCWSTR name) {
    std::wstring to;
    const Way way = way_of(name, &to);
    if (way == Way::Refused) return refuse();
    return state().calls.del(way == Way::Scratch ? to.c_str() : name);
}
inline BOOL WINAPI hk_copy(LPCWSTR from, LPCWSTR to, BOOL keep) {
    std::wstring a, b;
    const Way way_a = way_of(from, &a), way_b = way_of(to, &b);
    if (way_a == Way::Refused || way_b == Way::Refused) return refuse();
    return state().calls.copy(way_a == Way::Scratch ? a.c_str() : from, way_b == Way::Scratch ? b.c_str() : to, keep);
}
inline BOOL WINAPI hk_move(LPCWSTR from, LPCWSTR to) {
    std::wstring a, b;
    const Way way_a = way_of(from, &a), way_b = way_of(to, &b);
    if (way_a == Way::Refused || way_b == Way::Refused) return refuse();
    return state().calls.move(way_a == Way::Scratch ? a.c_str() : from, way_b == Way::Scratch ? b.c_str() : to);
}
// (`to` null asks Windows for a delete at the next start.)
inline BOOL WINAPI hk_move_ex(LPCWSTR from, LPCWSTR to, DWORD flags) {
    std::wstring a, b;
    const Way way_a = way_of(from, &a), way_b = way_of(to, &b);
    if (way_a == Way::Refused || way_b == Way::Refused) return refuse();
    return state().calls.move_ex(way_a == Way::Scratch ? a.c_str() : from, way_b == Way::Scratch ? b.c_str() : to, flags);
}
inline BOOL WINAPI hk_set_attr(LPCWSTR name, DWORD attributes) {
    std::wstring to;
    const Way way = way_of(name, &to);
    if (way == Way::Refused) return refuse();
    return state().calls.set_attr(way == Way::Scratch ? to.c_str() : name, attributes);
}
inline DWORD WINAPI hk_get_attr(LPCWSTR name) {
    std::wstring to;
    const Way way = way_of(name, &to);
    if (way == Way::Refused) return refuse(), INVALID_FILE_ATTRIBUTES;
    return state().calls.get_attr(way == Way::Scratch ? to.c_str() : name);
}
inline BOOL WINAPI hk_get_attr_ex(LPCWSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID info) {
    std::wstring to;
    const Way way = way_of(name, &to);
    if (way == Way::Refused) return refuse();
    return state().calls.get_attr_ex(way == Way::Scratch ? to.c_str() : name, level, info);
}

// ---------------------------------------------------------------- arming
inline Phase phase() { return state().phase.load(std::memory_order_acquire); }
inline bool armed() { return phase() == Phase::Armed; }

// The game has named a save in this run (the vault knows what to hold).
inline bool knows_save() {
    State& s = state();
    std::lock_guard<std::mutex> hold(s.lock);
    return !s.seen.empty();
}

// When the save was last written (its newest file's time): a save the game was asked for shows here. 0: never.
inline uint64_t last_written() {
    State& s = state();
    std::vector<std::wstring> saves;
    {
        std::lock_guard<std::mutex> hold(s.lock);
        saves = s.seen;
    }
    uint64_t newest = 0;
    for (const std::wstring& p : saves) {
        WIN32_FILE_ATTRIBUTE_DATA d{};
        if (ends_with(p, kSecondSuffix) || !GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) continue;
        const uint64_t t = static_cast<uint64_t>(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime;
        if (t > newest) newest = t;
    }
    return newest;
}

// The game thread, in a moment in which the game saves nothing: from here on its calls on the save wait for close(), which
// must follow. False: the vault is not open, or no save is known.
inline bool begin_closing() {
    State& s = state();
    std::lock_guard<std::mutex> hold(s.lock);
    if (s.phase.load() != Phase::Open || s.seen.empty() || !s.calls.create) return false;
    s.phase.store(Phase::Closing);
    return true;
}

// Copies, holds, and arms. Any thread. False: it could not, nothing is left of it, and the game's calls go to the save again.
inline bool close() {
    State& s = state();
    bool ok = false;
    {
        std::lock_guard<std::mutex> hold(s.lock);
        if (s.phase.load() != Phase::Closing) return false;
        s.entries.clear();
        // The save before its second file, both of each.
        std::vector<std::wstring> all;
        for (const std::wstring& p : s.seen) {
            const std::wstring first = first_of(p);
            if (holds(all, first)) continue;
            all.push_back(first);
            all.push_back(first + kSecondSuffix);
        }
        // (What an earlier run left is looked after first: the copies made here take those names.)
        for (const std::wstring& p : all) sweep(s, p);
        s.mark = CreateMutexW(nullptr, FALSE, mark_name(all[0]).c_str());
        ok = s.mark && GetLastError() != ERROR_ALREADY_EXISTS;
        if (!ok) note("another game is in free play with this save");
        for (size_t i = 0; ok && i < all.size(); ++i) ok = take_in(s, all[i]);
        bool any = false;
        for (const Entry& e : s.entries) any = any || e.existed;
        if (ok && !any) {
            note("there is no save file yet");
            ok = false;
        }
        if (!ok) {
            for (const Entry& e : s.entries) {
                gone(e.path + kScratchSuffix);
                if (e.existed) gone(e.path + kCopySuffix);
                if (e.held != INVALID_HANDLE_VALUE) CloseHandle(e.held);
            }
            s.entries.clear();
            if (s.mark) CloseHandle(s.mark);
            s.mark = nullptr;
        }
        s.redirected.store(0);
        s.refused.store(0);
        s.phase.store(ok ? Phase::Armed : Phase::Open);
    }
    s.turned.notify_all();
    return ok;
}

// The vault is put away (the title screen): the real save is the game's again. Each real file is checked against what it was;
// one that changed is set aside and its copy put back. The scratch files and the copies go.
inline Report put_away() {
    State& s = state();
    Report r;
    std::lock_guard<std::mutex> hold(s.lock);
    if (s.phase.load() != Phase::Armed) return r;
    r.redirected = s.redirected.load();
    r.refused = s.refused.load();
    for (Entry& e : s.entries) {
        ++r.files;
        const std::wstring copy = e.path + kCopySuffix;
        uint64_t size = 0, hash = 0;
        const bool there = exists(e.path);
        const bool read = there && fingerprint(e.path, &size, &hash);
        if (e.held != INVALID_HANDLE_VALUE) CloseHandle(e.held);
        e.held = INVALID_HANDLE_VALUE;
        gone(e.path + kScratchSuffix);
        if (there && !read) {
            // That is no sign of a change, and a file that cannot be read is not one to move.
            ++r.unread;
            note("the save file " + shown(e.path) + " could not be read for the check after free play " + error_text() +
                 ": left as it is" + (e.existed ? "; the copy from before free play is " + shown(keep_copy(copy)) : std::string()));
            continue;
        }
        if (there == e.existed && (!there || (size == e.size && hash == e.hash))) {
            if (e.existed) gone(copy);
            continue;
        }
        ++r.changed;
        const std::wstring changed = e.path + kChangedSuffix;
        const bool aside = !there || (gone(changed) && s.disk.move_ex(e.path.c_str(), changed.c_str(), MOVEFILE_WRITE_THROUGH));
        // Only over a file that is out of the way: never a copy on top of a save that could not be set aside.
        const bool back = aside && e.existed && copy_whole(copy, e.path, e.size, e.hash);
        if (back) ++r.restored;
        std::string kept;
        if (back) gone(copy);
        else if (e.existed) kept = shown(keep_copy(copy));
        note("THE SAVE FILE CHANGED DURING FREE PLAY: " + shown(e.path) +
             (there ? (aside ? " was set aside as " + shown(changed) : std::string(" could not be set aside")) : std::string(" is gone")) +
             (back         ? ", and the copy from before free play was put back"
              : e.existed  ? ", and the copy from before free play is " + kept
                           : std::string(" (there was none before free play)")));
    }
    s.entries.clear();
    if (s.mark) CloseHandle(s.mark);
    s.mark = nullptr;
    s.phase.store(Phase::Open);
    return r;
}

}  // namespace coop::vault
