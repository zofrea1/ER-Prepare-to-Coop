// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/stuckuse.h: the Memory of Grace chosen in the bag by somebody who falls, and by somebody who
// stands, with every way it can end.
#include "../src/er/coop/stuckuse.h"

#include <cstdio>
#include <random>

namespace graceitem_test {

using coop::graceitem::StuckUse;
using Do = StuckUse::Do;
using Question = StuckUse::Question;

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) ++failed, std::printf("FAILED (the Memory of Grace): %s\n", what);
    };
    const StuckUse::Now waits{true, true, true, Question::None}, air{true, false, true, Question::None};
    StuckUse::Now ground = air, open = air, yes = air, gone = air;
    ground.air = false;
    open.question = Question::Open;
    yes.question = Question::Yes;
    gone.can = false;
    {
        StuckUse u;
        check(u.next(air) == Do::Nothing && u.idle(), "nothing was chosen");
        u.chosen();
        check(u.next(waits) == Do::Nothing && u.next(waits) == Do::Nothing && !u.idle(), "the choice waits for a motion");
        check(u.next(air) == Do::Ask, "none came: we ask");
        check(u.next(open) == Do::Nothing && u.next(open) == Do::Nothing, "the question is open");
        check(u.next(yes) == Do::Take && u.idle(), "yes");
        check(u.next(yes) == Do::Nothing, "once");
        u.chosen();
        u.next(air);
        u.next(open);
        check(u.next(air) == Do::No && u.idle(), "no");
        u.chosen();
        u.next(air);
        check(u.next(gone) == Do::Close && u.idle(), "dead, or in a load: the question goes too");
        u.chosen();
        u.next(air);
        open.air = false;
        check(u.next(open) == Do::Nothing, "landed meanwhile: it is still open");
        yes.air = false;
        check(u.next(yes) == Do::Take, "... and a yes is one");
        u.chosen();
        check(u.next(waits) == Do::Nothing && u.next(ground) == Do::Nothing && u.idle(), "on the ground it is the game's");
        u.chosen();
        check(u.next(open) == Do::Nothing && u.idle(), "the game has asked by itself");
        u.chosen();
        check(u.next(gone) == Do::Nothing && u.idle(), "dead before anything came of it");
    }
    // Whatever comes: the effect only after a question of ours, one for each, and nothing for ever.
    std::mt19937 rng(1);
    const auto one_in = [&](int n) { return std::uniform_int_distribution<int>(1, n)(rng) == 1; };
    StuckUse u;
    bool asked = false;
    for (int i = 0; i < 200000; ++i) {
        if (one_in(5)) u.chosen();
        const StuckUse::Now n{!one_in(20), one_in(2), one_in(2), static_cast<Question>(std::uniform_int_distribution<int>(0, 3)(rng))};
        const Do what = u.next(n);
        if (what == Do::Ask) {
            check(!asked && n.can && n.air, "asked twice, or on the ground");
            asked = true;
        } else if (what != Do::Nothing) {
            check(asked && u.idle(), "an answer without a question");
            check(what != Do::Take || (n.can && n.question == Question::Yes), "the effect without a yes");
            asked = false;
        }
        check(asked != u.idle() || !asked, "a question is forgotten");
        if (failed > 5) break;
    }
    return failed;
}

}  // namespace graceitem_test
