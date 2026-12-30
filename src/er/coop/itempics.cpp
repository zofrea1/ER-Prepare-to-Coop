// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The pictures of our own items (itempics.h). Read in the game's code of 2.7.2.0 (er-port/items-design.md): the names (73ECD0,
// 73E600), the lookups (D670D0, D69610, D80140) and the loader (B85260).
#include "itempics.h"

#include "../addr.h"
#include "hook.h"
#include "peek.h"

#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>

namespace coop::itempics {

namespace {

// CS::ScaleformTexRepository+98h, the map of the sheets' cells: how many it holds. The game's menus cannot be drawn before
// their sheets are there, so from then on it loads textures.
constexpr uintptr_t kCells = 0x98 + 0x10;
constexpr uintptr_t kTexture = 0x78;  // a file of the TexRepository's: its texture

bool g_done = false;
int g_loaded = 0, g_all = 0;

// The files, in memory of their own that is never given back: the game's loader may write to them, as to its own, and may
// still read them after the call.
const uint8_t* resource(size_t* size) {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<const wchar_t*>(&resource), &self);
    const HRSRC res = FindResourceW(self, L"ITEM_ICONS", MAKEINTRESOURCEW(10));  // RCDATA
    const HGLOBAL mem = res ? LoadResource(self, res) : nullptr;
    *size = res ? SizeofResource(self, res) : 0;
    const void* const from = mem ? LockResource(mem) : nullptr;
    void* const to = from && *size ? VirtualAlloc(nullptr, *size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) : nullptr;
    if (to) std::memcpy(to, from, *size);
    return static_cast<const uint8_t*>(to);
}

bool texture(const wchar_t* name) {
    const uintptr_t textures = peek::global(addr::kTexRepository);
    if (!textures) return false;
    const uintptr_t file = coop::at<uintptr_t __fastcall(uintptr_t, const wchar_t*)>(addr::kTextureByName)(textures, name);
    return file && peek::ptr_at(file + kTexture);
}

// A file with two textures: with so few the game makes them in the call (B859B0), not on its worker threads.
bool load(uintptr_t files, const wchar_t* name, const uint8_t* tpf, size_t size) {
    __try {
        return coop::at<uintptr_t __fastcall(uintptr_t, const wchar_t*, const void*, uint64_t, uint8_t, int)>(
                   addr::kTpfFromMemory)(files, name, tpf, size, 0, 0) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LOG_ERROR("[coop] Items: a picture could not be loaded: exception %08lX", GetExceptionCode());
        return false;
    }
}

}  // namespace

bool known(uint32_t number) {
    wchar_t small[32], large[32];
    swprintf_s(small, L"MENU_ItemIcon_%05u", number);
    swprintf_s(large, L"MENU_Knowledge_%05u", number);
    return texture(small) && texture(large);
}

void tick() {
    if (g_done) return;
    const uintptr_t menu = peek::global(addr::kMenuTexRepository), files = peek::global(addr::kTpfRepository);
    if (!menu || !files || !peek::value<uint64_t>(menu + kCells, 0)) return;
    g_done = true;
    size_t size = 0;
    const uint8_t* const data = resource(&size);
    g_all = pictures(data, size);
    for (int i = 0; i < g_all; ++i) {
        const Picture p = picture(data, i);
        wchar_t name[32];
        swprintf_s(name, L"PTC_Item_%05u", p.number);
        if (!load(files, name, data + p.at, p.size)) break;  // the next one would fail as this one did
        g_loaded += known(p.number);
    }
    if (g_all && g_loaded == g_all) {
        LOG_INFO("[coop] Items: their %d pictures are in", g_all);
    } else {
        LOG_ERROR("[coop] Items: %d of %d pictures are in; an item without one shows none", g_loaded, g_all);
    }
}

std::string report() {
    char s[64];
    std::snprintf(s, sizeof(s), "%s, %d of %d", g_done ? "loaded" : "not loaded yet", g_loaded, g_all);
    return s;
}

}  // namespace coop::itempics
