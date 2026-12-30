// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The host's book of the dead by itself (deadbook.h): the game's form in and out, byte by byte; who does not belong in it; and
// the boss fights, won, lost and left. Whole sessions with it: er_worldkeep_test.h.

#include "../src/er/coop/deadbook.h"

#include <cstdio>

namespace deadbook_test {

using namespace coop::deadbook;
using coop::teamlogic::Boss;
using coop::teamlogic::Fight;

inline uint32_t at(const std::vector<uint8_t>& v, size_t i) {
    uint32_t x = 0xBADBAD;
    if (i * 4 + 4 <= v.size()) std::memcpy(&x, v.data() + i * 4, 4);
    return x;
}

inline int run() {
    int failed = 0;
    const auto is = [&](bool ok, const char* what) {
        if (!ok) std::printf("  the book of the dead: %s\n", what), ++failed;
    };
    constexpr uint32_t kCamp = 0x3C2C2300, kCave = 0x1F0F0000;  // m60_44_35_00, m31_15_00_00
    constexpr uint32_t kOne = 0x10000000;                       // a character's number begins so
    const auto enemy = [&](uint32_t block, uint32_t n) { return Book::Death{block, kOne + n, n, 22, true, false}; };
    const auto word = [&](uint32_t n, uint32_t what) { return word_of(kOne + n) | what; };
    const auto lies = [&](const std::vector<uint8_t>& block, uint32_t n) {
        for (size_t i = 4; i * 4 < Book::length(block); ++i) {
            if (at(block, i) & kDead && number_of(at(block, i)) == kOne + n) return true;
        }
        return false;
    };

    // The game's form.
    is(word_of(0x10000066) == 0x40000198 && number_of(0x40000199) == 0x10000066, "a number is not the game's word for it");
    Book b;
    is(b.block(kCamp).empty() && Book::list({}).size() == 32 && at(Book::list({}), 5) == 0xFFFFFFFF, "nothing to say is not an empty list");
    b.fell(enemy(kCamp, 0x66), 1);
    b.fell(enemy(kCamp, 0x1A), 2);
    b.fell(enemy(kCamp, 0x66), 3);                              // told of by both owners
    b.fell({kCamp, 0x66, 0x66, 22, true, false}, 3);            // no character of a map
    b.fell({kNoBlock, kOne + 1, 1, 22, true, false}, 3);
    is(b.dead(kCamp) == 2 && b.all() == 2 && b.blocks() == 1, "two have fallen");
    const std::vector<uint8_t> one = b.block(kCamp);
    is(one.size() == 32 && at(one, 0) == 0x43425343 && at(one, 1) == kCamp && at(one, 2) == 32 && at(one, 3) == (22u << 14 | 2) &&
           at(one, 4) == 0x40000199 && at(one, 5) == 0x40000069 && at(one, 6) == 0 && at(one, 7) == 0,
       "a block is not in the game's form");
    is(Book::length(one) == 24, "what the game is to read of a block");
    std::vector<uint8_t> list = Book::list(one);
    is(list.size() == 64 && at(list, 0) == 0x20524843 && at(list, 1) == 0x21042700 && at(list, 4) == 0x43425343 && at(list, 12) == 0x43425343 &&
           at(list, 13) == 0xFFFFFFFF && at(list, 14) == 0,
       "a list is not in the game's form");

    // With what the game's own memory has: one more, one that is without its things, and one that is nothing.
    const std::vector<uint8_t> more = b.block(kCamp, 30, {word(0x1A, kDead | kTaken), word(2, kDead), word(3, kTaken), word(4, 0)});
    is(at(more, 3) == (30u << 14 | 4) && lies(more, 0x66) && lies(more, 0x1A) && lies(more, 2) && !lies(more, 3) && !lies(more, 4), "the two together");
    b.had(kCamp, 22, std::vector<uint32_t>{word(0x66, kDead | kTaken), word(9, kDead)}.data(), 2);
    is(at(b.block(kCamp), 4) == 0x4000019B && b.dead(kCamp) == 2, "what our player has had of the dead");

    // A game's list that is none, or is broken.
    is(b.correct_list(list.data(), list.size()) == 0 && b.correct_list(list.data(), 8) < 0 && b.correct_list(nullptr, 64) < 0, "it reads what is no list");
    list[24] = list[25] = 0xFF;  // the block's size
    is(b.correct_list(list.data(), list.size()) < 0, "a block longer than its list");

    // A boss, and an old corpse that a script lays down: packet 45 says 0 runes. Their scripts know what is to be with them at each
    // load, by a flag: a night's rider at the next dusk, somebody who came to invade, a chief whose brother lives.
    Book c;
    c.fell({kCave, kOne + 5, 5, 40, false, false}, 1);
    is(!c.dead(kCave) && c.block(kCave).empty() && c.fallen(kCave, 5, 0), "a boss or a script's corpse is laid down by us");

    // The two chiefs of the Coastal Cave (5 and 6), their helper (7), and who fell on the way to them (1).
    const auto bars = [&](std::initializer_list<uint32_t> places) {
        Fight f;
        int i = 0;
        for (const uint32_t p : places) f.boss[i++] = Boss{904130000, 0x10000000 | p, kCave};
        return f;
    };
    enum class End { Lost, Left, Won, Again };
    for (const End end : {End::Lost, End::Left, End::Won, End::Again}) {
        Book book;
        Arenas fights;
        book.fell(enemy(kCave, 1), 10);
        for (double t = 100; t < 130; t += 1) fights.fought(bars({5, 6}), true, t);
        book.fell({kCave, kOne + 5, 5, 40, false, false}, 130);
        book.fell(enemy(kCave, 7), 131);
        for (double t = 130; t < 160; t += 1) fights.fought(bars({6}), t < 150, t);
        std::optional<Arenas::Arena> a;
        double now = 160;
        if (end == End::Lost) {
            a = fights.lost(bars({6}));
            fights.fought(bars({6}), false, 161);  // (their partner lies there a moment longer)
        }
        if (end == End::Won) book.fell({kCave, kOne + 6, 6, 40, false, false}, 160);
        if (end == End::Again) {  // no bar for a while, in a scene, and the fight goes on
            for (double t = 200; t < 220; t += 1) fights.fought(bars({6}), true, t);
            is(!fights.over(now = 220), "a fight without a bar for a moment is over");
        }
        if (end != End::Lost) {
            is(!fights.over(now + Arenas::kGone - 2), "a fight is over too soon");
            a = fights.over(now + Arenas::kGone);
        }
        is(a && !fights.over(1e9), "a fight's end is not seen once");
        if (!a) continue;
        is(a->won(book) == (end == End::Won), "who has won");
        if (!a->won(book)) is(a->rise(&book) == 2, "both, the chief and the helper, stand again");
        // The game's own memory has all of them, if the host was near.
        std::vector<uint32_t> memory = {word(1, kDead), word(5, kDead | kTaken), word(7, kDead)};
        const std::vector<uint8_t> said = book.block(kCave, 40, memory);
        const bool stand = end != End::Won;
        is(lies(said, 1) && lies(said, 5) != stand && lies(said, 7) != stand, "who lies there when the next one comes in");
        is(book.correct(kCave, memory.data(), memory.size()) == (stand ? 2 : 0) && says(memory[0]) && says(memory[1]) != stand, "the game's memory");
        std::vector<uint8_t> along = Book::list(Book{}.block(kCave, 40, {word(1, kDead), word(5, kDead), word(7, kDead)}));
        is(book.correct_list(along.data(), along.size()) == (stand ? 2 : 0) && (at(along, 9) & kDead) == (stand ? 0u : 1u), "what a load takes along");
        if (!stand) continue;
        // The next try: whoever falls now lies there again.
        book.fell(enemy(kCave, 7), 500);
        is(lies(book.block(kCave), 7) && !book.fallen(kCave, 5, 0), "a second death after a lost fight");
    }
    {  // Another boss's fight elsewhere has nothing to do with it.
        Arenas fights;
        fights.fought(bars({5}), true, 1);
        Fight other = bars({5});
        other.boss[0].block = kCamp;
        is(!fights.lost(other) && !fights.lost(Fight{}) && fights.lost(bars({5})), "the wrong fight is lost");
    }

    // The size: a thousand maps, and more dead than a map has room for.
    Book many;
    for (uint32_t i = 0; i < Book::kMostBlocks; ++i) many.fell(enemy(0x3C000000 | i << 8, 1), i);
    is(many.blocks() == Book::kMostBlocks && !many.dropped(), "a thousand maps");
    many.fell(enemy(0x3C000000, 2), 5000);  // (the oldest, and somebody has just fallen there)
    many.fell(enemy(kCave, 1), 5001);
    is(many.blocks() == Book::kMostBlocks && many.dropped() == 1 && many.dead(0x3C000000) == 2 && !many.dead(0x3C000100) && many.dead(kCave) == 1,
       "not the oldest map has gone");
    Book full;
    for (uint32_t i = 0; i < kMostRoom + 5; ++i) full.fell({kCamp, kOne + i, i, 3, true, false}, 1);
    is(full.dead(kCamp) == static_cast<int>(kMostRoom) && full.dropped() == 5 && at(full.block(kCamp), 3) == (kMostRoom << 14 | kMostRoom),
       "more dead than the game would take");
    many.clear();
    is(!many.blocks() && !many.all() && !many.dropped(), "cleared");
    return failed;
}

}  // namespace deadbook_test
