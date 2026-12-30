// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The game's own crash at a start (startfault.h): its loop over the lines of a text (1211C20) as read in 2.7.2.0, with the
// real strtok, over made-up texts in a block of memory with the next block's header behind them; with the mend and without.

#include "../src/er/startfault.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace startfault_test {

using startfault::Ended;

// A heap block that holds a text, what is behind it, and the end of the memory. Counts what is written.
struct Block {
    std::vector<char> bytes;
    uint32_t size = 0;
    bool readable = true, writable = true;
    mutable int writes = 0;
    mutable uintptr_t wrote = 0;

    Block(const std::string& text, const std::string& behind) : bytes(text.begin(), text.end()), size(static_cast<uint32_t>(text.size())) {
        bytes.insert(bytes.end(), behind.begin(), behind.end());
        bytes.push_back(0);
    }
    uintptr_t at() const { return reinterpret_cast<uintptr_t>(bytes.data()); }
    bool inside(uintptr_t a, size_t n) const { return a >= at() && a + n <= at() + bytes.size(); }
    bool read(uintptr_t a, void* out, size_t n) const {
        if (!readable || !inside(a, n)) return false;
        std::memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    }
    bool write(uintptr_t a, const void* in, size_t n) const {
        if (!writable || !inside(a, n)) return false;
        ++writes;
        wrote = a;
        std::memcpy(reinterpret_cast<void*>(a), in, n);
        return true;
    }
    std::string behind() const { return std::string(bytes.begin() + size, bytes.end() - 1); }
};

#pragma warning(push)
#pragma warning(disable : 4996)  // strtok itself is what is tested
// 1211C20: the lines that its parser gets. The size is asked only once strtok has given the line.
inline std::vector<std::string> lines(Block* b) {
    std::vector<std::string> got;
    char* const text = b->bytes.data();
    for (char* p = std::strtok(text, "\n"); p;) {
        const size_t n = std::strlen(p);
        bool skip = *p == '#' || *p == ';';
        if (!skip) {
            skip = true;
            for (size_t i = 0; skip && i < n && p < text + b->size; ++i) skip = std::isspace(static_cast<unsigned char>(p[i])) != 0;
        }
        if (!skip) got.push_back(p);
        p = std::strtok(nullptr, skip ? "\r\n" : "\n");
    }
    return got;
}
#pragma warning(pop)

// The header behind the text: its first word is the address of the heap's end, with a flag in it.
inline std::string header(uint64_t end, const std::string& spare = "") {
    return spare + std::string(reinterpret_cast<const char*>(&end), sizeof(end)) + std::string(8, '\0');
}

struct Seen {
    bool harmed, harmed_mended, same_lines, foretold;
};
inline Seen play(const std::string& text, const std::string& behind) {
    Block game(text, behind), ours(text, behind);
    const Ended e = startfault::end_text(ours, ours.at(), ours.size);
    const std::vector<std::string> a = lines(&game), b = lines(&ours);
    const bool harmed = game.behind() != behind;
    return {harmed, ours.behind() != behind, a == b && !a.empty(),
            e.what == Ended::Mended && e.last == '\n' && e.hit == harmed && ours.writes == 1 && ours.wrote == ours.at() + ours.size - 1};
}

const char kData[] = "0041;FIRST LETTER;Lu\n0042;SECOND LETTER;Lu\n# a remark\n\n0043;THIRD LETTER;Lu\n";
const char kRemark[] = "0028; 0029; o # one\n0029; 0028; c # other\n\n# EOF\n";

// Both crashes as they were, and a start like any other.
inline bool as_seen() {
    const uint64_t today = 0x7FF40AB4FFF2, before = 0x7FF4540AFFF2, other = 0x7FF41CB4FFF2, carriage = 0x7FF40DB4FFF2;
    Block game(kData, header(today));
    if (lines(&game).size() != 3 || game.behind() != header(0x7FF400B4FFF2)) return false;
    const auto good = [](const Seen& s, bool harmed) { return s.harmed == harmed && !s.harmed_mended && s.same_lines && s.foretold; };
    return good(play(kData, header(today)), true) && good(play(kData, header(before)), true) && good(play(kData, header(other)), false) &&
           // after a remark the next line may end in 0Dh as well, and spare bytes at the block's end do not help
           good(play(kData, header(carriage)), false) && good(play(kRemark, header(carriage)), true) &&
           good(play(kRemark, header(today, "xy")), true) && good(play(kRemark, header(today, std::string(2, '\0'))), false) &&
           // line ends right behind the text are stepped over
           good(play(kData, header(0x7FF41CB4FF0A)), false) && good(play(kData, header(0x7FF40AB4FF0A)), true);
}

// Anything else than what the files have always been is left alone.
inline bool left_alone() {
    const std::string behind = header(0x7FF40AB4FFF2);
    const auto alone = [&](Block b, uintptr_t text, uint32_t size, Ended::What what, uint8_t last) {
        const std::vector<char> before = b.bytes;
        const Ended e = startfault::end_text(b, text ? b.at() : 0, size);
        return e.what == what && e.last == last && !e.hit && b.writes == 0 && b.bytes == before;
    };
    Block data(kData, behind), open("0041;LETTER", behind), ended(std::string("0041;LETTER\n\0", 13), behind), shut(kData, behind), fixed(kData, behind);
    shut.readable = false;
    fixed.writable = false;
    const Ended e = startfault::end_text(fixed, fixed.at(), fixed.size);
    return alone(data, 0, data.size, Ended::NotThere, 0) && alone(data, 1, 0, Ended::NotThere, 0) &&
           alone(data, 1, data.size + 100, Ended::Unreadable, 0) && alone(shut, 1, shut.size, Ended::Unreadable, 0) &&
           alone(open, 1, open.size, Ended::OtherEnd, 'R') && alone(ended, 1, ended.size, Ended::OtherEnd, 0) &&
           e.what == Ended::NotWritten && fixed.behind() == behind;
}

// Every place of the heap that Windows can give (the two bytes that change), and random texts with random bytes behind them.
inline bool everywhere(int* harmed) {
    for (uint64_t mid = 0; mid < 0x10000; ++mid) {
        const Seen s = play("0041;A\n", header(0x7FF40000FFF2 | mid << 16));
        *harmed += s.harmed;
        if (s.harmed_mended || !s.same_lines || !s.foretold) return false;
    }
    int random_harmed = 0;
    std::mt19937 r(7);
    static const char kLetters[] = "\n\n\r\t #;01AB";
    for (int i = 0; i < 40000; ++i) {
        std::string text = "0;first\n", behind;
        const bool carriage = i % 4 == 0;
        for (unsigned n = r() % 40; n; --n) {
            const char c = kLetters[r() % (sizeof(kLetters) - 1)];
            text += c == '\r' && !carriage ? 'C' : c;
        }
        text += '\n';
        for (unsigned n = r() % 12; n; --n) behind += r() % 3 ? kLetters[r() % (sizeof(kLetters) - 1)] : static_cast<char>(r());
        const Seen s = play(text, behind);
        random_harmed += s.harmed;
        if (s.harmed_mended || !s.same_lines || (!s.foretold && text.find('\r') == std::string::npos)) return false;
    }
    return random_harmed > 500;
}

inline int run() {  // how many failed
    int harmed = 0;
    const bool all = everywhere(&harmed);
    return !as_seen() + !left_alone() + !(all && harmed == 510);  // 1 start in 128
}

}  // namespace startfault_test
