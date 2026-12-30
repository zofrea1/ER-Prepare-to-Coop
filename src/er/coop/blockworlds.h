// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: who owns a block of the map while somebody is in a fight at a sign (signfight.h).
//
// Each block that somebody has loaded has one owner (blockowners.h). That one's game says how much health its enemies have,
// who of them is dead, and what a player gets who loads it. In a fight at a sign the same block is there twice: the host fights
// Ensha in the dark Roundtable Hold, and a friend stands in the ordinary one, where the same character is, unseen. The game
// knows no such thing: whoever starts such a fight is alone, or everybody goes along. So with the friend as the owner Ensha
// had full health again after each blow, and could not be killed (seen on 26 December 2026).
//
// So a block of such a world is written into the lists of the owners under a number of its own. The lists are trees by number
// and nobody reads more out of it. Each world has its owners then, chosen by the game itself, for any number of players on both
// sides. Every way into the lists is one call: what goes in there gets the block's number in its world, and what comes out,
// or goes to another game that waits for the block, has the map's own.
// What the two worlds tell each other about their enemies is kept apart in rests.cpp.

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace coop::blockworlds {

constexpr uint32_t kApart = 0x80000000;  // (a block's number begins with its area, 61 at most)
constexpr uint32_t kNone = 0;

inline uint32_t plain(uint32_t number) { return number == 0xFFFFFFFF ? number : number & ~kApart; }

// The blocks that our game has loaded in such a world. Asked by whatever thread decides over an enemy; written by the game's
// loads. A block is noted when it comes in and stays so until it goes, whatever world we are in by then. (tests\er_blocks_test.h)
class Loaded {
public:
    static constexpr size_t kMost = 128;  // as many as the game lets one player have

    bool add(uint32_t block) {
        if (block == kNone || block == 0xFFFFFFFF || has(block)) return true;
        for (auto& b : blocks_) {
            uint32_t free = kNone;
            if (b.compare_exchange_strong(free, block)) return ++count_, true;
        }
        return false;
    }
    void take(uint32_t block) {
        if (block == kNone) return;
        for (auto& b : blocks_) {
            uint32_t is = block;
            if (b.compare_exchange_strong(is, kNone)) --count_;
        }
    }
    bool has(uint32_t block) const {
        if (!count_.load(std::memory_order_acquire) || block == kNone) return false;
        for (const auto& b : blocks_) {
            if (b.load(std::memory_order_relaxed) == block) return true;
        }
        return false;
    }
    int count() const { return count_; }

    // The block's number in the lists of the owners.
    uint32_t listed(uint32_t block) const { return has(block) ? block | kApart : block; }
    // A number out of the lists: our block, or kNone when it is one of the other world.
    uint32_t ours(uint32_t number) const {
        if (number == 0xFFFFFFFF) return number;
        const uint32_t block = plain(number);
        return ((number & kApart) != 0) == has(block) ? block : kNone;
    }

private:
    std::atomic<uint32_t> blocks_[kMost]{};
    std::atomic<int> count_{0};
};

int install();  // from rules::install. Returns how many of its calls did not go in; each is named in the log

}  // namespace coop::blockworlds
