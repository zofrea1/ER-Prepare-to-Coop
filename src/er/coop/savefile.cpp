// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "savefile.h"

#include "../addr.h"
#include "core/imports.h"
#include "firststart.h"
#include "hook.h"
#include "savecopy.h"
#include "startlog.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <mutex>

// See savefile.h. Elden Ring (addresses: addr.h; DS3's in brackets):
//   - The save directory: 0xE11BE0 (0xEA52E0) builds L"%s/EldenRing/%s/" from %APPDATA% and the Steam id.
//   - The name: 0xE71F0E (0x8153B0) makes the save's SLContentFormat (constructor 0x240C740, which sets the extension
//     L".sl2", length 4, in its wide string at +0xD8 through the string's assign kWideAssign) and then gives it the prefix
//     L"ER" at kSaveFormatSite, rax = the format. The mid-hook there assigns our extension through the same assign, after
//     checking the string still holds ".sl2". The wide string is Remastered's again: text (or its pointer) at +8, length
//     +0x18, capacity +0x20 (DS3's: +0 / +0x10 / +0x18). The game's other SLContentFormat (made at 0x2412355) keeps its
//     own extension.
//   - The second file: L"%s.bak" of the save's name, made with CopyFileW (0x2414960; also 0x2414C80 and 0x24153F0), which
//     Dark Souls III does not have: CopyFileW is one of the guard's calls here, and has to be there.
//   - The game has no ISteamRemoteStorage in it: no Steam Cloud calls of its own to follow.

namespace coop::savefile {

namespace {

const char* g_why = "";
wchar_t g_ext[20] = {};  // ".ptc"
size_t g_ext_len = 0;
char g_ext_name[20] = {};
bool g_guard = false;
bool g_named = false;
std::atomic<int> g_redirected{0};
std::atomic<int> g_passed{0};
std::atomic<int> g_told{0};

// ---------------------------------------------------------------- the guard (layer 1)
constexpr size_t kPath = 1024;

// The game's save: the path's last part begins with "ER" and holds ".sl2". `out` gets the path with the co-op's
// extension in its place. A path that is too long for `out` is not ours to change (the game's are short).
bool redirect(const wchar_t* path, wchar_t* out) {
    if (!path) return false;
    const size_t len = std::wcslen(path);
    if (len < 6 || len + g_ext_len >= kPath) return false;
    const wchar_t* name = path + len;
    while (name > path && name[-1] != L'\\' && name[-1] != L'/' && name[-1] != L':') --name;
    if (_wcsnicmp(name, L"ER", 2) != 0) return false;
    const wchar_t* dot = nullptr;
    for (const wchar_t* p = name; p[0]; ++p) {
        if (_wcsnicmp(p, L".sl2", 4) == 0) {
            dot = p;
            break;
        }
    }
    if (!dot) return false;
    const size_t head = static_cast<size_t>(dot - path);
    std::wmemcpy(out, path, head);
    std::wmemcpy(out + head, g_ext, g_ext_len);
    wcscpy_s(out + head + g_ext_len, kPath - head - g_ext_len, dot + 4);
    return true;
}

bool mentions_save(const wchar_t* path) {
    if (!path) return false;
    for (const wchar_t* p = path; p[0]; ++p) {
        if (p[0] == L'.' && _wcsnicmp(p, L".sl2", 4) == 0) return true;
    }
    return false;
}

// The co-op's save itself, by its name: ER*.ptc with nothing after it (not a search's pattern).
bool is_our_save(const wchar_t* path) {
    if (!path) return false;
    const size_t len = std::wcslen(path);
    if (len <= g_ext_len || _wcsicmp(path + len - g_ext_len, g_ext) != 0 || std::wcspbrk(path, L"*")) return false;
    const wchar_t* name = path + len;
    while (name > path && name[-1] != L'\\' && name[-1] != L'/' && name[-1] != L':') --name;
    return _wcsnicmp(name, L"ER", 2) == 0;
}

// The save or a file the game keeps beside it under its name (ER0000.ptc.bak).
bool is_our_file(const wchar_t* path) {
    if (!path) return false;
    const wchar_t* name = path + std::wcslen(path);
    while (name > path && name[-1] != L'\\' && name[-1] != L'/' && name[-1] != L':') --name;
    if (_wcsnicmp(name, L"ER", 2) != 0) return false;
    for (const wchar_t* p = name; p[0]; ++p) {
        if (_wcsnicmp(p, g_ext, g_ext_len) == 0 && (!p[g_ext_len] || p[g_ext_len] == L'.')) return true;
    }
    return false;
}

// The game's first call on its save, whatever it is: before that call goes on, on the game's own thread, the save is
// copied (savecopy.h). Another thread's call on the save waits for it.
const wchar_t* copied(const wchar_t* path) {
    static std::once_flag once;
    if (is_our_save(path)) {
        const DWORD error = GetLastError();
        std::call_once(once, [path] {
            coop::firststart::before_the_save();
            try {
                coop::savecopy::allow_writing(path);
                coop::savecopy::make(path);
            } catch (...) {  // (no memory for it) never into the game
                coop::startlog::error("[coop] Save copies: no copy could be made (out of memory)");
            }
        });
        SetLastError(error);
    }
    return path;
}

// TestGraphicsConfig: the file that stands for GraphicsConfig.xml in this run; empty in every other.
wchar_t g_graphics[kPath] = {};

bool is_graphics_config(const wchar_t* path) {
    if (!path) return false;
    constexpr const wchar_t* kName = L"GraphicsConfig.xml";
    const size_t len = std::wcslen(path), n = std::wcslen(kName);
    return len > n && _wcsicmp(path + len - n, kName) == 0 && (path[len - n - 1] == L'\\' || path[len - n - 1] == L'/');
}

// A path for the log. The save's folder is named after the player's Steam id, and logs are sent to others: it is not told.
struct Shown {
    wchar_t text[kPath];
    explicit Shown(const wchar_t* path) {
        size_t out = 0;
        for (size_t i = 0; path && path[i] && out + 16 < kPath;) {
            size_t digits = 0;
            while (path[i + digits] >= L'0' && path[i + digits] <= L'9') ++digits;
            if (digits >= 15) {
                wcscpy_s(text + out, kPath - out, L"<number>");
                out += 8;
                i += digits;
            } else {
                for (const size_t end = i + (digits ? digits : 1); i < end; ++i) text[out++] = path[i];
            }
        }
        text[out] = 0;
    }
};

// The path a call goes on with: the co-op's file for the game's save; the caller's own otherwise (logged when it is
// another .sl2 path, the first eight).
const wchar_t* path_for(const char* api, const wchar_t* path, wchar_t* buffer) {
    if (g_graphics[0] && is_graphics_config(path)) {
        static std::atomic<int> told{0};
        if (told.fetch_add(1) == 0) coop::startlog::info("[coop] TestGraphicsConfig: the game's %s of %ls goes to %ls", api, Shown(path).text, g_graphics);
        return g_graphics;
    }
    if (redirect(path, buffer)) {
        if (g_redirected.fetch_add(1) == 0) {
            coop::startlog::info("[coop] Save guard: the game's %s of its save goes to the co-op's file: %ls", api, Shown(buffer).text);
        }
        return copied(buffer);
    }
    if (mentions_save(path)) {
        g_passed.fetch_add(1);
        if (g_told.fetch_add(1) < 8) {
            coop::startlog::error("[coop] SAVE GUARD: the game's %s of %ls is NOT the save's expected name and was let "
                                  "through as it is",
                                  api, Shown(path).text);
        }
    }
    return copied(path);
}

void widen(const char* in, wchar_t* out, size_t size) {
    out[0] = 0;
    if (in) MultiByteToWideChar(CP_ACP, 0, in, -1, out, static_cast<int>(size));
    out[size - 1] = 0;
}

using CreateFileWFn = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using CreateFileAFn = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using DeleteFileWFn = BOOL(WINAPI*)(LPCWSTR);
using MoveFileWFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR);
using MoveFileExWFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR, DWORD);
using CopyFileWFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR, BOOL);
using SetAttrWFn = BOOL(WINAPI*)(LPCWSTR, DWORD);
using GetAttrWFn = DWORD(WINAPI*)(LPCWSTR);
using GetAttrExWFn = BOOL(WINAPI*)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
using FindFirstWFn = HANDLE(WINAPI*)(LPCWSTR, LPWIN32_FIND_DATAW);
using FindFirstExWFn = HANDLE(WINAPI*)(LPCWSTR, FINDEX_INFO_LEVELS, LPVOID, FINDEX_SEARCH_OPS, LPVOID, DWORD);
CreateFileWFn g_create_w = nullptr;
CreateFileAFn g_create_a = nullptr;
DeleteFileWFn g_delete_w = nullptr;
MoveFileWFn g_move_w = nullptr;
MoveFileExWFn g_move_ex_w = nullptr;
CopyFileWFn g_copy_w = nullptr;
SetAttrWFn g_set_attr_w = nullptr;
GetAttrWFn g_attr_w = nullptr;
GetAttrExWFn g_attr_ex_w = nullptr;
FindFirstWFn g_find_w = nullptr;
FindFirstExWFn g_find_ex_w = nullptr;

HANDLE WINAPI hk_create_w(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                          DWORD flags, HANDLE templ) {
    wchar_t buffer[kPath];
    return g_create_w(path_for("CreateFileW", name, buffer), access, share, sa, disposition, flags, templ);
}
HANDLE WINAPI hk_create_a(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                          DWORD flags, HANDLE templ) {
    // The game's one ANSI open: only the save's name is taken over, the game's or the co-op's own (free play's vault
    // stands behind the wide open), and then opened by its wide name.
    if (name && std::strlen(name) < kPath - 32) {
        wchar_t wide[kPath], buffer[kPath];
        widen(name, wide, kPath);
        const wchar_t* path = path_for("CreateFileA", wide, buffer);
        if ((path == buffer || path == g_graphics || is_our_file(path)) && g_create_w) return g_create_w(path, access, share, sa, disposition, flags, templ);
    }
    return g_create_a(name, access, share, sa, disposition, flags, templ);
}
BOOL WINAPI hk_delete_w(LPCWSTR name) {
    wchar_t buffer[kPath];
    return g_delete_w(path_for("DeleteFileW", name, buffer));
}
BOOL WINAPI hk_move_w(LPCWSTR from, LPCWSTR to) {
    wchar_t a[kPath], b[kPath];
    return g_move_w(path_for("MoveFileW", from, a), path_for("MoveFileW", to, b));
}
BOOL WINAPI hk_move_ex_w(LPCWSTR from, LPCWSTR to, DWORD flags) {
    wchar_t a[kPath], b[kPath];
    return g_move_ex_w(path_for("MoveFileExW", from, a), to ? path_for("MoveFileExW", to, b) : nullptr, flags);
}
BOOL WINAPI hk_copy_w(LPCWSTR from, LPCWSTR to, BOOL keep) {
    wchar_t a[kPath], b[kPath];
    return g_copy_w(path_for("CopyFileW", from, a), path_for("CopyFileW", to, b), keep);
}
BOOL WINAPI hk_set_attr_w(LPCWSTR name, DWORD attributes) {
    wchar_t buffer[kPath];
    return g_set_attr_w(path_for("SetFileAttributesW", name, buffer), attributes);
}
DWORD WINAPI hk_attr_w(LPCWSTR name) {
    wchar_t buffer[kPath];
    return g_attr_w(path_for("GetFileAttributesW", name, buffer));
}
BOOL WINAPI hk_attr_ex_w(LPCWSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID info) {
    wchar_t buffer[kPath];
    return g_attr_ex_w(path_for("GetFileAttributesExW", name, buffer), level, info);
}
HANDLE WINAPI hk_find_w(LPCWSTR name, LPWIN32_FIND_DATAW data) {
    wchar_t buffer[kPath];
    return g_find_w(path_for("FindFirstFileW", name, buffer), data);
}
HANDLE WINAPI hk_find_ex_w(LPCWSTR name, FINDEX_INFO_LEVELS level, LPVOID data, FINDEX_SEARCH_OPS op, LPVOID filter,
                           DWORD flags) {
    wchar_t buffer[kPath];
    return g_find_ex_w(path_for("FindFirstFileExW", name, buffer), level, data, op, filter, flags);
}

struct Swap {
    const char* name;
    void* hook;
    void** original;
    bool needed;  // the save cannot be kept apart without it
    uintptr_t slot;
    uintptr_t old;
};

template <class Fn>
Swap swap_of(const char* name, Fn hook, Fn* original, bool needed) {
    return {name, reinterpret_cast<void*>(hook), reinterpret_cast<void**>(original), needed, 0, 0};
}

// ---------------------------------------------------------------- the name (layer 2)
constexpr uintptr_t kFormatExtension = 0xD8;  // the wide string: +8 text (or its pointer), +0x18 length, +0x20 capacity

void on_save_format(coop::Regs& r) {
    const uintptr_t str = r.rax + kFormatExtension;
    uint64_t len = 0, cap = 0;
    wchar_t now[4] = {};
    if (!coop::read(str + 0x18, &len) || !coop::read(str + 0x20, &cap) || len != 4 || cap >= 8 ||
        !coop::read(str + 8, now, sizeof(now)) || std::wmemcmp(now, L".sl2", 4) != 0) {
        coop::startlog::error("[coop] Save file: the save's name is not the expected one here; the save guard alone "
                              "keeps the co-op's file apart");
        return;
    }
    reinterpret_cast<void* (*)(uintptr_t, const wchar_t*, size_t)>(coop::image() + addr::kWideAssign)(str, g_ext, g_ext_len);
    g_named = true;
    coop::startlog::info("[coop] Save file: the game's save is ER0000.%s now", g_ext_name);
}

}  // namespace

uintptr_t import_slot(const char* dll, const char* name) { return core::import_slot(dll, name); }

void test_graphics_config(const char* path) {
    if (path && path[0]) MultiByteToWideChar(CP_UTF8, 0, path, -1, g_graphics, static_cast<int>(kPath) - 1);
}

bool install_guard(const char* ext) {
    g_why = "";
    if (g_guard) return true;
    if (!ext) ext = "";
    // The game's own save, or that of Yui's co-op mod (co2), is never the co-op's: a changed game must not write them.
    // Names that only begin so are none either: Windows finds *.sl2x under *.sl2 too (its short names), and Steam's cloud
    // takes *.sl2.
    if (!ext[0] || _strnicmp(ext, "sl2", 3) == 0 || _strnicmp(ext, "co2", 3) == 0) {
        coop::startlog::error("[coop] Save file: SaveFileExtension = %s is another save's (sl2: your normal game's; co2: "
                              "that of Yui's co-op mod) or none: ptc is used instead", ext[0] ? ext : "(empty)");
        ext = "ptc";
    }
    const size_t n = std::strlen(ext);
    if (n > 15) {
        g_why = "SaveFileExtension is longer than 15 characters";
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        const char c = ext[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-')) {
            g_why = "SaveFileExtension holds a character that is not a letter, a digit, - or _";
            return false;
        }
    }
    strcpy_s(g_ext_name, ext);
    swprintf_s(g_ext, L".%hs", ext);
    g_ext_len = std::wcslen(g_ext);

    Swap swaps[] = {
        swap_of("CreateFileW", &hk_create_w, &g_create_w, true),
        swap_of("CreateFileA", &hk_create_a, &g_create_a, false),
        swap_of("DeleteFileW", &hk_delete_w, &g_delete_w, false),
        swap_of("MoveFileW", &hk_move_w, &g_move_w, false),
        swap_of("MoveFileExW", &hk_move_ex_w, &g_move_ex_w, false),
        swap_of("CopyFileW", &hk_copy_w, &g_copy_w, true),
        swap_of("SetFileAttributesW", &hk_set_attr_w, &g_set_attr_w, false),
        swap_of("GetFileAttributesW", &hk_attr_w, &g_attr_w, false),
        swap_of("GetFileAttributesExW", &hk_attr_ex_w, &g_attr_ex_w, false),
        swap_of("FindFirstFileW", &hk_find_w, &g_find_w, false),
        swap_of("FindFirstFileExW", &hk_find_ex_w, &g_find_ex_w, false),
    };
    // All found first, so a refusal changes nothing.
    for (Swap& s : swaps) {
        s.slot = import_slot("KERNEL32.dll", s.name);
        if (s.slot && !coop::read_ptr(s.slot, &s.old)) s.slot = 0;
        if (s.slot) *s.original = reinterpret_cast<void*>(s.old);
        if (!s.slot && s.needed) {
            static char why[96];
            _snprintf_s(why, _TRUNCATE, "the game's import of %s was not found", s.name);
            g_why = why;
            return false;
        }
    }
    int done = 0, absent = 0;
    for (Swap& s : swaps) {
        if (!s.slot) {
            ++absent;
            continue;
        }
        if (!coop::swap_pointer_abs(s.slot, s.old, s.hook)) {
            // Back to the game's own, in the reverse order.
            static char why[200];
            _snprintf_s(why, _TRUNCATE, "the game's import of %s could not be changed (%s)", s.name, coop::last_error());
            for (Swap* u = &s; u-- > swaps;) {
                if (u->slot) coop::swap_pointer_abs(u->slot, reinterpret_cast<uintptr_t>(u->hook),
                                                    reinterpret_cast<const void*>(u->old));
            }
            g_why = why;
            return false;
        }
        ++done;
    }
    g_guard = true;
    coop::startlog::info("[coop] Save guard: ARMED in DllMain (%d of the game's file calls watched, %d not imported): "
                         "ER0000.sl2 is never opened, the co-op's save is ER0000.%s",
                         done, absent, g_ext_name);
    return true;
}

bool behind_guard(FileCalls* calls) {
    if (!g_guard || !g_create_w || !g_delete_w || !g_copy_w) return false;
    calls->create_w = reinterpret_cast<void*>(g_create_w);
    calls->move_w = reinterpret_cast<void*>(g_move_w);
    calls->move_ex_w = reinterpret_cast<void*>(g_move_ex_w);
    calls->delete_w = reinterpret_cast<void*>(g_delete_w);
    calls->copy_w = reinterpret_cast<void*>(g_copy_w);
    calls->set_attr_w = reinterpret_cast<void*>(g_set_attr_w);
    calls->get_attr_w = reinterpret_cast<void*>(g_attr_w);
    calls->get_attr_ex_w = reinterpret_cast<void*>(g_attr_ex_w);
    return true;
}

bool put_behind(const FileCalls& calls) {
    FileCalls now;
    if (!behind_guard(&now) || !calls.create_w || !calls.move_w || !calls.move_ex_w || !calls.delete_w || !calls.copy_w ||
        !calls.set_attr_w || !calls.get_attr_w || !calls.get_attr_ex_w) {
        return false;
    }
    // One pointer each, read once by a call: whichever it finds, the old or the new, is whole. (Not one the game does not
    // import: nothing calls it, and the new function has nothing to go on to.)
    const auto put = [](auto* slot, void* fn) {
        if (*slot) InterlockedExchangePointer(reinterpret_cast<void* volatile*>(slot), fn);
    };
    put(&g_create_w, calls.create_w);
    put(&g_move_w, calls.move_w);
    put(&g_move_ex_w, calls.move_ex_w);
    put(&g_delete_w, calls.delete_w);
    put(&g_copy_w, calls.copy_w);
    put(&g_set_attr_w, calls.set_attr_w);
    put(&g_attr_w, calls.get_attr_w);
    put(&g_attr_ex_w, calls.get_attr_ex_w);
    return true;
}

bool install_name() {
    g_why = "";
    if (!g_guard) return true;  // no guard: the co-op does not start (extension.cpp), the name stays the game's
    if (!addr::matches(addr::kWideAssign)) {
        g_why = "the game's string code is not the expected one";
        return false;
    }
    if (!addr::mid_hook(addr::kSaveFormatSite, &on_save_format)) {
        static char why[200];
        _snprintf_s(why, _TRUNCATE, "the save name code does not match this build (%s)", coop::last_error());
        g_why = why;
        return false;
    }
    return true;
}

const char* why() { return g_why; }
bool own_file() { return g_guard; }
const char* extension() { return g_ext_name; }
int redirected() { return g_redirected.load(); }
int passed() { return g_passed.load(); }

std::string report() {
    if (!g_guard) return "Save file: ER0000.sl2, the game's own (the save guard is not in).";
    std::string text = std::string("Save file: ER0000.") + g_ext_name + " (co-op characters are kept apart from ER0000.sl2";
    text += g_named ? "; named by the game itself" : "; through the save guard";
    char counts[96];
    _snprintf_s(counts, _TRUNCATE, ", %d file calls redirected, %d other .sl2 paths let through).", g_redirected.load(),
                g_passed.load());
    return text + counts;
}

}  // namespace coop::savefile
