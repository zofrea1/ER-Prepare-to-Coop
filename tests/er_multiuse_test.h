// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The items that the game allows to nobody while others are there (multiuse.h), with the map's rules as the Knell has them
// (knellway.h).
#include "../src/er/coop/knellway.h"
#include "../src/er/coop/multiuse.h"

#include <cstdio>
#include <initializer_list>

namespace multiuse_test {

using namespace coop::multiuse;
using coop::knell::Situation;

inline int g_failed = 0;
inline void check(bool ok, const char* what) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED: %s\n", what);
}

inline int run() {
    constexpr int32_t kNeedle = 2190;
    constexpr int kInvader = 2;
    Situation free;
    free.together = free.standing = true;
    check(with_others(kMedal, true, {true, road(free)}), "nothing is in the way: the medal can be used");
    struct {
        bool Situation::*what;
        bool value;
        const char* name;
    } const no[] = {{&Situation::together, false, "no session of ours"}, {&Situation::standing, false, "a load"},
                    {&Situation::down, true, "fallen"},                  {&Situation::boss_fight, true, "a boss fight"},
                    {&Situation::combat, true, "combat"},                {&Situation::invaded, true, "an invader is near"}};
    for (const auto& n : no) {
        Situation s = free;
        s.*n.what = n.value;
        const Here h{true, road(s)};
        check(!with_others(kMedal, true, h), n.name);
        check(with_others(kMedal, false, h), "another player's motion is that player's game's to refuse");
        check(with_others(kMemory, true, h), "the Memory of Grace asks for no road");
    }
    for (const int32_t goods : {kMemory, kMedal}) {
        check(by_type(goods, kGuest, {true, true}), "a guest may");
        check(!by_type(goods, kInvader, {true, true}), "an invader may not");
        const Here away{false, true};
        check(!with_others(goods, true, away) && !with_others(goods, false, away) && !by_type(goods, kGuest, away),
              "not in the world of one of the story's people, nor in a session that is not ours");
    }
    check(!with_others(kNeedle, true, {true, true}) && !by_type(kNeedle, kGuest, {true, true}), "Miquella's Needle stays shut");
    return g_failed;
}

}  // namespace multiuse_test
