// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "flagtable.h"

#include <algorithm>
#include <iterator>
#include <vector>

namespace coop::flagtable {
namespace {

struct Run {
    uint32_t first;
    uint16_t count;
    uint8_t kind;  // a Group; 0x80: the game tells everyone
};
constexpr uint8_t kGameSends = 0x80;
constexpr Run kRuns[] = {
#include "flagtable.inc"
};

#include "talkmoment.inc"

bool world_group(uint8_t g) { return (g >= kWorldStays && g <= kWorldNpcStep) || g == kWorldHosts; }

int digit(uint32_t flag) { return static_cast<int>(flag / 1000 % 10); }
bool of_a_map(uint32_t flag) { return flag >= 10000000; }

struct Blocks {
    std::vector<uint32_t> world, own, pulses, witnessed;
};
const Blocks& blocks() {
    static const Blocks b = [] {
        Blocks out;
        std::vector<uint32_t> other;
        const auto add = [](std::vector<uint32_t>* v, uint32_t block) {
            if (v->empty() || v->back() != block) v->push_back(block);  // the runs ascend
        };
        for (const Run& r : kRuns) {
            const uint8_t g = r.kind & 0x7F;
            for (uint32_t i = 0; g == kPulse && i < r.count; ++i) out.pulses.push_back(r.first + i);
            for (uint32_t i = 0; g == kWorldWitnessed && i < r.count; ++i) out.witnessed.push_back(r.first + i);
            for (uint32_t block = r.first / kFlagsPerBlock; block <= (r.first + r.count - 1) / kFlagsPerBlock; ++block) {
                if (world_group(g) || g == kTalk) add(&out.world, block);
                // Those the game takes from the host with a visit (5D1AF0), though they may hold a player's own flags.
                const bool lost = (block >= 10000 && block % 10 == 7) || (block >= 100 && block < 600) ||
                                  (block >= 700 && block < 1000);
                if (lost) add(g == kOwn ? &out.own : &other, block);
            }
        }
        const auto has_other = [&other](uint32_t block) {
            return std::binary_search(other.begin(), other.end(), block);
        };
        out.own.erase(std::remove_if(out.own.begin(), out.own.end(), has_other), out.own.end());
        return out;
    }();
    return b;
}

}  // namespace

const char* name(Group g) {
    static const char* const kNames[] = {"unknown", "world, stays", "world, own deed", "world, witnessed",
                                         "world, NPC step", "of the moment", "own", "talk", "machine", "owner", "ending",
                                         "call", "world, the host's alone"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == kGroups);
    return g < kGroups ? kNames[g] : "?";
}

Entry of(uint32_t flag) {
    const Run* const end = kRuns + sizeof(kRuns) / sizeof(kRuns[0]);
    const Run* r = std::upper_bound(kRuns, end, flag, [](uint32_t f, const Run& x) { return f < x.first; });
    if (r == kRuns) return {};
    --r;
    if (flag - r->first >= r->count) return {};
    return {static_cast<Group>(r->kind & 0x7F), (r->kind & kGameSends) != 0};
}

bool lasting_world(uint32_t flag) {
    const Group g = of(flag).group;
    if (g != kUnknown) return world_group(g);
    if (!of_a_map(flag)) return false;
    const int d = digit(flag);
    return d == 0 || d == 1 || d == 4 || d == 8;
}

bool shared(uint32_t flag) { return lasting_world(flag) || of(flag).group == kTalk; }

bool saved(uint32_t flag) {
    if (!of_a_map(flag)) return flag / 1000 != 5;
    const int d = digit(flag);
    return d != 2 && d != 3 && d != 5;
}

const uint32_t* world_blocks(size_t* count) {
    *count = blocks().world.size();
    return blocks().world.data();
}

const uint32_t* pulses(size_t* count) {
    *count = blocks().pulses.size();
    return blocks().pulses.data();
}

bool told_moment(uint32_t flag) { return std::binary_search(std::begin(kTold), std::end(kTold), flag); }
bool told_by_scripts(uint32_t flag) { return std::binary_search(std::begin(kScriptsToo), std::end(kScriptsToo), flag); }
const uint32_t* of_own_place(size_t* count) {
    // Every flag of the moment that the talks t000001000 and t000003000 read, but three that a person's scripts wait for. And
    // 13002834, Placidusax's.
    static constexpr uint32_t kThese[] = {
        11002740,   11002741,   11002742,   11002743,   11002744,   11002745,   11102790,   12012710,   12012711,   12012712,
        12012713,   13002834,   35002730,   35002731,   35002732,   35002733,   1036482710, 1037512700, 1037522700, 1038502710,
        1038502711, 1038512700, 1039512710, 1039512711, 1042372700, 1042372701, 1042372702, 1042372703, 1043342700, 1043502700,
        1043532710, 1046382700, 1046382701, 1051532700, 1052532710, 1052542700, 1052562700, 1054532702, 1054532703, 1054552700,
        1054552701,
    };
    *count = std::size(kThese);
    return kThese;
}
bool goes_along(uint32_t flag) {
    constexpr uint32_t kThese[] = {105, 110, 111, 112, 302, 330, 9410, 9411, 9413, 9440};
    return std::binary_search(std::begin(kThese), std::end(kThese), flag);
}
const uint32_t* witnessed(size_t* count) {
    *count = blocks().witnessed.size();
    return blocks().witnessed.data();
}

const uint32_t* own_blocks(size_t* count) {
    *count = blocks().own.size();
    return blocks().own.data();
}

}  // namespace coop::flagtable
