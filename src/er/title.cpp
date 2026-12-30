// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The title logo (title.h). It is a cell of SB_Title_01, a texture of menu/hi and menu/low 01_common.tpf. The game unpacks
// such a file into memory and makes its textures one by one; for each it sets up a builder (GXBS::GXCGTextureBuilder_TPF)
// with the file and the texture's number. There, before the first texture is made, our blocks go over the game's in the
// unpacked file, provided the game's are the ones we know. title_logo.bin (a resource of this DLL) holds them and says how it
// is laid out: tools/build_title_er.py.
#include "title.h"

#include "addr.h"
#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>

namespace {

constexpr wchar_t kName[] = L"SB_Title_01";
constexpr uint32_t kWide = 4096, kHigh = 2048, kBlock = 16;  // the texture: BC7, one level
constexpr uint32_t kPixels = 148;                            // of a DDS with the DX10 header
constexpr uint32_t kRow = kWide / 4 * kBlock;

#pragma pack(push, 1)
struct Logo {
    char magic[4];
    uint32_t version, textures, blocks;
    uint64_t hash[2];       // of the game's blocks under ours: the hi set's, the low set's
    uint16_t x, y[2], wide, high, zero;
    // then a bit for each block that is ours, row by row, and those blocks
};
struct TpfHead {
    char magic[4];
    uint32_t size, textures, flags;
};
struct TpfEntry {
    uint32_t at, size, format, name, zero;
};
#pragma pack(pop)

const Logo* g_logo = nullptr;
void* (*g_builder)(void*, uint8_t*, uint32_t, void*, void*, uint32_t) = nullptr;
std::atomic<bool> g_shown{false}, g_other{false};  // for the log

const Logo* load() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<const wchar_t*>(&load), &self);
    const HRSRC res = FindResourceW(self, L"TITLE_LOGO", MAKEINTRESOURCEW(10));  // RCDATA
    const HGLOBAL mem = res ? LoadResource(self, res) : nullptr;
    const auto* l = static_cast<const Logo*>(mem ? LockResource(mem) : nullptr);
    const size_t size = res ? SizeofResource(self, res) : 0;
    if (!l || size < sizeof(Logo) || std::memcmp(l->magic, "PTCT", 4) != 0 || l->version != 2) return nullptr;
    const bool fits = (l->x + l->wide) * 4u <= kWide && (l->y[0] + l->high) * 4u <= kHigh && (l->y[1] + l->high) * 4u <= kHigh;
    const size_t bits = static_cast<size_t>((l->wide + 7) / 8) * l->high;
    return fits && size == sizeof(Logo) + bits + static_cast<size_t>(l->blocks) * kBlock ? l : nullptr;
}

// FNV-1a 64 over 8-byte words, as the tool's (tools/bc3patch.py).
uint64_t hash(const uint8_t* blocks, uint32_t y) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint32_t r = 0; r < g_logo->high; ++r) {
        const uint8_t* const row = blocks + (y + r) * kRow + g_logo->x * kBlock;
        for (uint32_t i = 0; i < g_logo->wide * kBlock; i += 8) {
            uint64_t w;
            std::memcpy(&w, row + i, 8);
            h = (h ^ w) * 0x100000001B3ull;
        }
    }
    return h;
}

// Lays our blocks over the game's; with `look`, only says whether they lie there already.
bool lay(uint8_t* blocks, uint32_t y, bool look) {
    const auto* bits = reinterpret_cast<const uint8_t*>(g_logo + 1);
    const size_t stride = (g_logo->wide + 7) / 8;
    const uint8_t* ours = bits + stride * g_logo->high;
    for (uint32_t r = 0; r < g_logo->high; ++r, bits += stride) {
        uint8_t* const row = blocks + (y + r) * kRow + g_logo->x * kBlock;
        for (uint32_t c = 0; c < g_logo->wide; ++c) {
            if (!(bits[c / 8] >> (c % 8) & 1)) continue;
            if (!look) {
                std::memcpy(row + c * kBlock, ours, kBlock);
            } else if (std::memcmp(row + c * kBlock, ours, kBlock) != 0) {
                return false;
            }
            ours += kBlock;
        }
    }
    return true;
}

// The logo's texture in an unpacked file, or null.
uint8_t* blocks_in(uint8_t* tpf, uint32_t size) {
    const auto* head = reinterpret_cast<const TpfHead*>(tpf);
    if (size < sizeof(TpfHead) || std::memcmp(head->magic, "TPF", 4) != 0 || head->textures != g_logo->textures) return nullptr;
    const auto* e = reinterpret_cast<const TpfEntry*>(head + 1);
    if (size < sizeof(TpfHead) + head->textures * sizeof(TpfEntry)) return nullptr;
    for (uint32_t i = 0; i < head->textures; ++i, ++e) {
        if (e->size != kPixels + kRow * (kHigh / 4) || e->at > size || e->size > size - e->at) continue;
        if (e->name > size - sizeof(kName) || std::memcmp(tpf + e->name, kName, sizeof(kName)) != 0) continue;
        return tpf + e->at + kPixels;
    }
    return nullptr;
}

// 1: ours lie there now; 0: another file, or they did already; -1: the file with the logo, but not the picture we know;
// -2: an exception.
int change(uint8_t* tpf, uint32_t size) {
    __try {
        uint8_t* const blocks = tpf ? blocks_in(tpf, size) : nullptr;
        if (!blocks) return 0;
        for (const uint32_t y : g_logo->y) {
            if (lay(blocks, y, true)) return 0;
        }
        for (int i = 0; i < 2; ++i) {
            if (hash(blocks, g_logo->y[i]) != g_logo->hash[i]) continue;
            lay(blocks, g_logo->y[i], false);
            return 1;
        }
        return -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

void* hk_builder(void* self, uint8_t* tpf, uint32_t size, void* a, void* b, uint32_t number) {
    const int r = change(tpf, size);
    if (r == 1 && !g_shown.exchange(true)) LOG_INFO("[coop] Title: the logo reads PREPARE TO CO-OP EDITION");
    if (r < 0 && !g_other.exchange(true)) {
        LOG_ERROR("[coop] Title: %s; the game shows its own logo", r == -1 ? "the game's picture is another one" : "an exception");
    }
    return g_builder(self, tpf, size, a, b, number);
}

}  // namespace

void title_install_early() {
    g_logo = load();
    if (!g_logo) {
        LOG_ERROR("[coop] Title: its picture is missing in this DLL; the game shows its own logo");
        return;
    }
    g_builder = reinterpret_cast<decltype(g_builder)>(addr::detour(addr::kTextureFile, reinterpret_cast<void*>(&hk_builder)));
    if (!g_builder) LOG_ERROR("[coop] Title: the hook did not go in; the game shows its own logo");
}
