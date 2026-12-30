// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: what an invasion asks the game (game.h): where an invader may appear near our own character, how far apart two
// places are, whether anybody can be invaded here. Read in 2.7.2.0's code, NOT seen in the game yet. The game's own search
// (kInvadePoint) runs in the game of whoever is asked and looks around that player's own character; it is the search behind
// its own invasions (CSBreakInAllowJob) and behind "another place" (packet 64).
#include "game.h"

#include "../addr.h"
#include "blockowners.h"
#include "invasion.h"
#include "log.h"
#include "peek.h"
#include "session.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>
#include <vector>

namespace coop::game {

namespace {

constexpr uint8_t kKindInvader = 1;     // the row of the Bloody Finger in the game's table of roles (3B18230)
constexpr uintptr_t kRegionNow = 0xE8;  // CSFieldArea: the play region of our own character
constexpr float kLeast = 10;            // PlayRegionParam's, the same in nearly every row
constexpr uint32_t kRuneArc = 0x40000000 | 190;

struct InvadeAt {  // kInvadePoint's
    uint32_t block = 0xFFFFFFFF;
    float pos[3] = {};
    float angle = 0;
    int32_t unknown = -1;
};
static_assert(sizeof(InvadeAt) == 24, "the game's place of an invader");

Place place_of(const InvadeAt& p) {
    Place at;
    at.map = p.block;
    for (int i = 0; i < 3; ++i) at.pos[i] = p.pos[i];
    at.angle = p.angle;
    return at;
}
bool open_tile(uint32_t block) { return block >> 24 == 60 || block >> 24 == 61; }

// A place of a block in this game's world now.
bool in_world(const Place& p, float to[4]) {
    alignas(16) const float in[4] = {p.pos[0], p.pos[1], p.pos[2], 1.0f};
    to[3] = 1.0f;
    return p.map != 0xFFFFFFFF && coop::at<bool __fastcall(float*, const float*, const uint32_t*)>(addr::kBlockToWorld)(to, in, &p.map);
}

// The play region of a place, as the game's own search asks: a volume's first, then the floor's.
int32_t region_at(const float world[4], uint32_t block) {
    const uintptr_t field = peek::global(addr::kFieldArea), volumes = peek::global(addr::kCSPlayRegionPointMan);
    const uintptr_t volume = volumes ? coop::at<uintptr_t __fastcall(uintptr_t, const float*)>(addr::kRegionVolume)(volumes, world) : 0;
    int32_t of_volume = -1, region = 0;
    if (volume) coop::at<int32_t* __fastcall(uintptr_t, int32_t*)>(addr::kRegionOfVolume)(volume, &of_volume);
    if (field) coop::at<int32_t* __fastcall(uintptr_t, int32_t*, const float*, const uint32_t*, int32_t)>(addr::kRegionAt)(field, &region, world, &block, of_volume);
    return region;
}

// The points of our own map, and of the eight tiles around it.
std::vector<uint32_t> maps_around(uint32_t block) {
    if (!open_tile(block)) return {block};
    std::vector<uint32_t> out;
    const int x = block >> 16 & 0xFF, z = block >> 8 & 0xFF;
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dz = -1; dz <= 1; ++dz) {
            if (x + dx < 0 || z + dz < 0 || x + dx > 0xFF || z + dz > 0xFF) continue;
            out.push_back((block & 0xFF0000FF) | static_cast<uint32_t>(x + dx) << 16 | static_cast<uint32_t>(z + dz) << 8);
        }
    }
    return out;
}

// The game's spots without its question whether a boss of the region lives: of the four nearest one by chance, as many as
// the game itself draws from. (Its own order goes by the way to that boss.)
bool any_spot(Place* out) {
    const uintptr_t points = peek::global(addr::kCSAutoInvadePoint), field = peek::global(addr::kFieldArea);
    const int32_t here = field ? peek::value<int32_t>(field + kRegionNow, -1) : -1;
    Place own;
    alignas(16) float me[4] = {}, there[4] = {};
    if (!points || !own_place(&own) || !in_world(own, me)) return false;
    std::vector<std::pair<float, Place>> near_us;
    int seen = 0;
    for (uint32_t block : maps_around(own.map)) {
        const uintptr_t list = coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kInvadePointsOf)(points, &block);
        const int n = list ? peek::value<int32_t>(list, 0) : 0;
        const uintptr_t first = list ? peek::ptr_at(list + 8) : 0;
        for (int i = 0; first && i < n && i < 1024; ++i) {
            InvadeAt p;
            p.block = block;
            if (!coop::read(first + static_cast<uintptr_t>(i) * 16, p.pos, 16)) break;
            const Place at = place_of(p);
            if (!in_world(at, there)) continue;
            const float m = std::hypot(there[0] - me[0], there[2] - me[2]);
            ++seen;
            if (m >= kLeast && m <= invasion::kSpotMost && region_at(there, block) == here) near_us.push_back({m, at});
        }
    }
    LOG_INFO("[coop] Game: the invasion spots around us, whatever their bosses: %d, %zu of them near us in region %d", seen, near_us.size(), here);
    if (near_us.empty()) return false;
    std::sort(near_us.begin(), near_us.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    static std::mt19937 random{std::random_device{}()};
    *out = near_us[std::uniform_int_distribution<size_t>(0, std::min<size_t>(near_us.size(), 4) - 1)(random)].second;
    return true;
}

}  // namespace

bool down() {
    const uintptr_t me = peek::player();
    return me && peek::health(me, 1) <= 0;
}

bool in_combat() {
    const uintptr_t sound = peek::global(addr::kCSSound);
    return !sound || coop::at<bool __fastcall(uintptr_t)>(addr::kInCombat)(sound);
}

uint32_t own_region() {
    const uintptr_t field = peek::global(addr::kFieldArea);
    const uint32_t region = field ? peek::value<uint32_t>(field + kRegionNow, 0) : 0;
    return region == 0xFFFFFFFF ? 0 : region;
}
bool invaders_may_come(uint32_t region) {
    return region && coop::at<bool __fastcall(const uint32_t*)>(addr::kRegionInvaded)(&region);
}
bool invaders_may_come() { return invaders_may_come(own_region()); }

bool invasion_spot(bool whatever_boss, Place* out) {
    if (!peek::player()) return false;
    if (whatever_boss) return any_spot(out);
    const uintptr_t search = peek::ptr_at(peek::global(addr::kCSNetMan) + 0xA8);
    if (!search) return false;
    InvadeAt found;
    const InvadeAt none;
    const bool is = coop::at<bool __fastcall(uintptr_t, InvadeAt*, const uint8_t*, const InvadeAt*, void*)>(addr::kInvadePoint)(
        search + 0x70, &found, &kKindInvader, &none, nullptr);
    if (!is || found.block == 0xFFFFFFFF) return false;
    *out = place_of(found);
    return true;
}

float metres(const Place& a, const Place& b) {
    alignas(16) float one[4] = {}, other[4] = {};
    if (!in_world(a, one) || !in_world(b, other)) return -1;
    return std::sqrt((one[0] - other[0]) * (one[0] - other[0]) + (one[1] - other[1]) * (one[1] - other[1]) +
                     (one[2] - other[2]) * (one[2] - other[2]));
}

// The host's lists ([CSSessionManager+30h]; read in C96130 and C977A0): +8 a map from the block to its owner, +38h a list of the
// players, each with a set of the blocks they have loaded. All are the standard library's: a tree's node has its left, its
// parent and its right, at +19h whether it is the head, then what it holds.
namespace {
constexpr size_t kMostNodes = blockowners::kOurs;
template <typename Visit>
void walk(uintptr_t head, Visit&& visit) {
    const uintptr_t root = head ? peek::ptr_at(head + 8) : 0;
    std::vector<uintptr_t> open{root};
    for (size_t seen = 0; !open.empty() && seen < kMostNodes;) {
        const uintptr_t node = open.back();
        open.pop_back();
        if (!node || peek::value<uint8_t>(node + 0x19, 1) != 0) continue;
        ++seen;
        visit(node);
        open.push_back(peek::ptr_at(node));
        open.push_back(peek::ptr_at(node + 0x10));
    }
}
uintptr_t owners() {
    const uintptr_t session = peek::global(addr::kCSSessionManager);
    return session && session_state() == kHosting ? peek::ptr_at(session + 0x30) : 0;
}
}  // namespace

std::vector<invasion::Held> blocks_of(uint64_t owner) {
    std::vector<invasion::Held> out;
    const uintptr_t lists = owners();
    if (!lists || !owner) return out;
    walk(peek::ptr_at(lists + 8), [&](uintptr_t node) {
        if (peek::value<uint64_t>(node + 0x28, 0) == owner) out.push_back({peek::value<uint32_t>(node + 0x20, 0), {}});
    });
    const uintptr_t end = out.empty() ? 0 : peek::ptr_at(lists + 0x38);
    uintptr_t player = end ? peek::ptr_at(end) : 0;
    for (int i = 0; player && player != end && i < session::kMaxSessionPlayers; ++i, player = peek::ptr_at(player)) {
        const uint64_t id = peek::value<uint64_t>(player + 0x10, 0);
        walk(peek::ptr_at(player + 0x20), [&](uintptr_t node) {
            const uint32_t block = peek::value<uint32_t>(node + 0x1C, 0);
            for (invasion::Held& h : out) {
                if (h.block == block && id != owner) h.loaded_by.push_back(id);
            }
        });
    }
    return out;
}

bool give_block(uint32_t block, uint64_t to) {
    const uintptr_t lists = owners();
    if (!lists) return false;
    coop::at<void __fastcall(uintptr_t, const uint64_t*, const uint32_t*, uint64_t)>(addr::kSetBlockOwner)(lists, &to, &block, 0);
    uint64_t is = 0;
    coop::at<uint64_t* __fastcall(uintptr_t, uint64_t*, const uint32_t*)>(addr::kGetBlockOwner)(peek::global(addr::kCSSessionManager), &is, &block);
    return is == to;
}

// As the game's own invader does it (5F3950): held in the others' games, then the load. The rise after it ends the hold.
bool move_to(const Place& to) {
    if (session_state() != kJoined || own_world() || to.map == 0xFFFFFFFF || !in_game() || loading() || on_trip()) return false;
    uint8_t unused[8] = {};
    coop::at<void __fastcall(void*, uint8_t)>(addr::kSendHeld)(unused, 1);
    if (reload_to(to)) return true;
    coop::at<void __fastcall(void*, uint8_t)>(addr::kSendHeld)(unused, 0);
    return false;
}

bool give_rune_arcs(int n) {
    const uintptr_t man = peek::global(addr::kMapItemMan);
    if (!man || n <= 0) return false;
    const struct {
        uint32_t count, item;
        int32_t number, durability, gem;
    } list = {1, kRuneArc, n, -1, -1};
    int32_t from[4] = {};
    coop::at<void __fastcall(uintptr_t, const void*, int32_t*, int)>(addr::kItemGive)(man, &list, from, 0);
    return true;
}

}  // namespace coop::game
