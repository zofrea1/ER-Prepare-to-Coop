// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the pictures of our own items (tools/item_icons/pack_er.py packs them into item_icons.bin, a resource of this
// DLL). The game asks for an item's pictures by name, MENU_ItemIcon_NNNNN and MENU_Knowledge_NNNNN, and looks among the
// textures it has loaded when no sheet and no file of its own has the name. So ours only have to be loaded, by the game's own
// loader for a texture file in memory: no hook, no file, nothing of the game's changed.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace coop::itempics {

// item_icons.bin: "PTCE", version, how many; then for each its number, where its file begins and how long it is.
struct Picture {
    uint32_t number = 0, at = 0, size = 0;
};
constexpr size_t kHead = 12;
// How many pictures the data holds, 0 when it is not what it should be.
inline int pictures(const uint8_t* data, size_t size) {
    uint32_t head[2] = {};
    if (!data || size < kHead || std::memcmp(data, "PTCE", 4) != 0) return 0;
    std::memcpy(head, data + 4, sizeof(head));
    if (head[0] != 1 || head[1] > 64 || kHead + head[1] * sizeof(Picture) > size) return 0;
    for (uint32_t i = 0; i < head[1]; ++i) {
        Picture p;
        std::memcpy(&p, data + kHead + i * sizeof(p), sizeof(p));
        if (p.at > size || p.size > size - p.at || p.size < 16 || p.at % 16 || std::memcmp(data + p.at, "TPF", 4) != 0) return 0;
    }
    return static_cast<int>(head[1]);
}
inline Picture picture(const uint8_t* data, int i) {
    Picture p;
    std::memcpy(&p, data + kHead + static_cast<size_t>(i) * sizeof(p), sizeof(p));
    return p;
}

// Each frame, the game's main thread: loads them once, as soon as the game has loaded its menus' own.
void tick();
// The game knows both pictures with this number.
bool known(uint32_t number);
std::string report();

}  // namespace coop::itempics
