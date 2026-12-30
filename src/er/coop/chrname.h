// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a character's name, the same in every game of a session. No game code: tests/er_aimemory_test.h.
//
// ChrIns+8 has it as the game itself looks one up (508CD0): u32 selector, u32 block. The selector's highest four bits are 1 for a
// character, then 8 for its set and 20 for its place in it (62FAF0, 62FA80). ChrIns+70h has another one, for the game's packets:
// u32 block, u32 selector, and there the selector has no 1, 8 bits for the set and 11 for the place. Margit in Stormveil:
//     +8  10000018 0A000000      +70h  0A000000 00000018
// By the second one the game finds nobody. Our messages, and all that looks somebody up, have the first.

#include <cstdint>

namespace coop::chrname {

constexpr uintptr_t kAt = 0x08, kPacketsAt = 0x70;  // ChrIns+

constexpr uint32_t selector(uint64_t name) { return static_cast<uint32_t>(name); }
constexpr uint32_t block(uint64_t name) { return static_cast<uint32_t>(name >> 32); }
constexpr uint64_t name(uint32_t selector, uint32_t block) { return uint64_t{block} << 32 | selector; }
// It names a character (508BFA to 508C13). A player too.
constexpr bool valid(uint64_t name) { return selector(name) != 0xFFFFFFFF && selector(name) >> 28 == 1; }

// Whether what we do for enemies reaches any at all: it once reached none in a whole evening, and no line said so.
class Check {
public:
    static constexpr double kNobody = 30, kSilent = 60;  // seconds (after a slow load the enemies had no block yet for over 5 s, seen 2026-12-27)
    static constexpr int kFight = 5;                    // so many attacks make a fight
    enum class Say { Nothing, Nobody, Silent };

    // `loaded`: enemies that stand here; `known`: those of them that the game finds by their names.
    Say seen(int loaded, int known, double now) {
        if (!loaded || known) return since_nobody_ = -1, Say::Nothing;
        return due(&since_nobody_, &said_nobody_, kNobody, now) ? Say::Nobody : Say::Nothing;
    }
    // `acts`: one that we run has just begun an attack. `others`: somebody is in the session to be told. `told`: messages so far.
    Say told(bool acts, bool others, uint32_t told, double now) {
        const bool begins = acts && !acting_;
        acting_ = acts;
        if (told != told_ || !others) return told_ = told, since_act_ = -1, acts_ = 0, Say::Nothing;
        if (begins) ++acts_;
        // (One attack and then nothing, or a scene in which the world stands still, is no fight: seen 2026-12-25.)
        if (acts_ < kFight) return Say::Nothing;
        return due(&since_act_, &said_silent_, kSilent, now) ? Say::Silent : Say::Nothing;
    }
    void clear() { *this = Check{}; }

private:
    static bool due(double* since, bool* said, double after, double now) {
        if (*since < 0) *since = now;
        if (*said || now - *since < after) return false;
        return *said = true;
    }
    double since_nobody_ = -1, since_act_ = -1;
    uint32_t told_ = 0;
    int acts_ = 0;
    bool acting_ = false, said_nobody_ = false, said_silent_ = false;
};

}  // namespace coop::chrname
