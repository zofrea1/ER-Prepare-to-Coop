// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what a player who loads a block is told about it, when the one who tells it has not put the world back yet
// (rests.cpp); without the game, so that the offline test (tests/er_blocks_test.h) runs this very code.
//
// Read in the game's code of 2.7.2.0. A game that loads a block says so to the host (packet 35). Two answer (packet 43):
//  - The host, unasked: nobody had the block -> the player owns it now, and the host tells all it knows, out of its stores of
//    unloaded blocks (CA2280); somebody has it -> the lasting flags alone (CA20E0), and its owner's part too if that is the
//    host (CA2450). It does so in a load as well: 35, 36, 42 and 43 are packets a loading game still handles.
//  - Another owner, asked with packet 42: the dead, the enemies' states, the broken objects, the flags that last until a rest.
// The block waits until both have told their part (the game knows by the two kinds of flags). When its owner changes
// meanwhile, the game asks again (kAskBlockAgain).
//
// A rest is done by each game for itself (teamlogic.h), and a game that loads does it after its load. So a guest can rest,
// walk on and be told the dead of before the rest. Dropping that answer would lose the host's lasting flags with it. So what
// is old is taken out of it, and:
//  - Nobody else owns the block: its flags until the next rest are ours to say. Ours go in, and the block is complete at once.
//    Nothing is missing: whoever died since our rest was told to us too, wherever we were.
//  - Another player owns it: it goes on waiting, and that player is asked again once their world is as new as ours.
//
// A load waits for its blocks, and nobody puts the world back in a load. So two loads can wait for each other for ever: ours
// has begun in the middle of a reset, so our word that this one is done waits for the end of the load; the owner of a block
// loads as well, has an older world, and needs a block of ours. Hence the net, Blocks::anew: when both have loaded for so
// long, the block begins anew here. Nothing is lost: the owner puts it back too, as soon as their load is over.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace coop::rests {

enum class Told : uint8_t {
    AsItIs,  // nothing of a world is in it (the host's lasting flags alone)
    Whole,   // the old parts are out, our own flags are in: the block is complete
    Waits,   // the old parts are out: its owner is to be asked again
    Broken,  // not an answer as the game makes them
};

// A packet 43: the block; the kept dungeon groups (their number, then they); then five parts, each its size and its bytes.
struct BlockAnswer {
    enum { Dead, States, Objects, UntilRest, Lasting, Parts };
    uint32_t block = 0;
    int head = 0;  // up to the first part
    int at[Parts] = {};
    uint32_t size[Parts] = {};

    bool read(const uint8_t* p, int length) {
        int i = 0;
        const auto word = [&](uint32_t* to) {
            if (length - i < 4) return false;
            std::memcpy(to, p + i, 4);
            i += 4;
            return true;
        };
        uint32_t groups = 0;
        if (!word(&block) || !word(&groups) || groups > 0x20 || static_cast<uint32_t>(length - i) < groups * 4) return false;
        head = i += static_cast<int>(groups * 4);
        for (int k = 0; k < Parts; ++k) {
            if (!word(&size[k]) || static_cast<uint32_t>(length - i) < size[k]) return false;
            at[k] = i;
            i += static_cast<int>(size[k]);
        }
        return i == length;
    }
};

// The answer of a player whose world is older than ours; `length` becomes the new one. `ours`: nobody else owns the block.
// own_flags(to, room): writes our own flags that last until a rest, returns their size, 0 when there are none or no room.
template <class OwnFlags>
Told take_old_out(uint8_t* p, int* length, int room, bool ours, OwnFlags own_flags) {
    BlockAnswer a;
    if (!a.read(p, *length)) return Told::Broken;
    if (!a.size[a.Dead] && !a.size[a.States] && !a.size[a.Objects] && !a.size[a.UntilRest]) return Told::AsItIs;
    const std::vector<uint8_t> lasting(p + a.at[a.Lasting], p + a.at[a.Lasting] + a.size[a.Lasting]);
    int i = a.head;
    const auto word = [&](uint32_t v) {
        std::memcpy(p + i, &v, 4);
        i += 4;
    };
    word(0);  // the dead
    word(0);  // the enemies' states
    word(0);  // the objects
    // (without the lasting flags it is an owner's answer, whatever we know of the owners yet)
    uint32_t own = 0;
    if (ours && !lasting.empty()) {
        own = static_cast<uint32_t>(std::max(0, own_flags(p + i + 4, room - i - 8 - static_cast<int>(lasting.size()))));
    }
    word(own);
    i += static_cast<int>(own);
    word(static_cast<uint32_t>(lasting.size()));
    if (!lasting.empty()) std::memcpy(p + i, lasting.data(), lasting.size());
    *length = i + static_cast<int>(lasting.size());
    return own ? Told::Whole : Told::Waits;
}

// Our blocks, and what older worlds have told about them. owner_of(block): who owns it, 0 nobody.
class Blocks {
public:
    // Seconds. A load of 40 is only a slow one (a Steam Deck's takes 20 and more). Whoever says nothing at all is let go by
    // the session, after 15 seconds and in a load after 60: their blocks get another owner then.
    static constexpr double kBothLoad = 45;

    // An answer has come from a player whose world is older than ours (take_old_out).
    template <class OwnerOf, class OwnFlags>
    Told hear(uint8_t* p, int* length, int room, uint64_t self, OwnerOf owner_of, OwnFlags own_flags) {
        uint32_t block = 0xFFFFFFFF;
        if (*length >= 4) std::memcpy(&block, p, 4);
        const uint64_t owner = owner_of(block);
        const bool ours = !owner || owner == self;
        const Told told = take_old_out(p, length, room, ours, [&](uint8_t* to, int left) { return own_flags(block, to, left); });
        if (told == Told::Waits && !ours && !waits_for_owner(block)) {
            BlockAnswer a;
            a.read(p, *length);
            blocks_.push_back({block, 0, 0, {p, p + a.head}});
        }
        return told;
    }
    bool waits_for_owner(uint32_t block) const {
        return std::any_of(blocks_.begin(), blocks_.end(), [&](const Waiting& w) { return w.block == block; });
    }
    // Before each round of answers: the owners whose world is as new as ours now are asked. A block that is ours meanwhile is
    // the game's own business: it has asked again by itself. One that is not loaded any more, or complete, is left alone by
    // the game's own question. both_load(owner): we load, and they do.
    template <class OwnerOf, class Stale, class BothLoad, class Ask>
    void ask(uint64_t self, double now, OwnerOf owner_of, Stale stale, BothLoad both_load, Ask send) {
        blocks_.erase(std::remove_if(blocks_.begin(), blocks_.end(),
                                     [&](Waiting& w) {
                                         const uint64_t owner = owner_of(w.block);
                                         if (!owner || owner == self) return true;
                                         if (stale(owner)) {
                                             if (w.owner != owner || !both_load(owner)) w.since = now;
                                             w.owner = owner;
                                             return false;
                                         }
                                         send(owner, w.block);
                                         return true;
                                     }),
                      blocks_.end());
    }
    // The net, after ask(): a block whose owner and we have both loaded for too long. `to` gets an answer that says what the
    // owner would after their reset: nothing is dead, moved or broken, and the flags that last until a rest are ours.
    struct Anew {
        int size = 0;  // of the answer. 0: none is due, or (with an owner) our game has no flags to give, and we try again later
        uint32_t block = 0;
        uint64_t owner = 0;
        double waited = 0;
    };
    template <class OwnFlags>
    Anew anew(uint8_t* to, int room, double now, OwnFlags own_flags) {
        const auto w = std::find_if(blocks_.begin(), blocks_.end(),
                                    [&](const Waiting& one) { return one.owner && now - one.since >= kBothLoad; });
        if (w == blocks_.end()) return {};
        Anew a{0, w->block, w->owner, now - w->since};
        w->since = now;
        const int head = static_cast<int>(w->head.size()), rest = BlockAnswer::Parts * 4;
        if (room < head + rest) return a;
        std::memset(to + head, 0, static_cast<size_t>(rest));
        std::memcpy(to, w->head.data(), w->head.size());
        const int at = head + BlockAnswer::UntilRest * 4;  // (the parts before it are empty)
        const uint32_t own = static_cast<uint32_t>(std::max(0, own_flags(w->block, to + at + 4, room - head - rest)));
        if (!own) return a;
        std::memcpy(to + at, &own, 4);
        std::memset(to + at + 4 + own, 0, 4);  // the lasting flags: the host's to tell
        a.size = head + rest + static_cast<int>(own);
        blocks_.erase(w);
        return a;
    }

private:
    struct Waiting {
        uint32_t block;
        uint64_t owner;             // who was asked for it last, 0: ask() has not seen it yet
        double since;               // ... and since when both of us load
        std::vector<uint8_t> head;  // of their answer: the block and the kept dungeon groups
    };
    std::vector<Waiting> blocks_;
};

}  // namespace coop::rests
