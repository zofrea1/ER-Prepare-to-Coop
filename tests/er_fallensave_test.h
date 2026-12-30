// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The save of a host who lies dead and waits (fallensave.h), and what the game's load makes of it (AFD940, 595BF0, 25E1C0).
#include "../src/er/coop/fallensave.h"

#include <cstdio>
#include <cstring>

namespace fallensave_test {

using namespace coop::fallensave;

constexpr int kAtTheGrace = 1, kAtAPlace = 2, kWhereSaved = 3;
struct Home {  // the player after the load
    bool alive;
    int rises, place, runes, lying;
};
inline Home load(const Values& saved) {
    Home h{};
    h.alive = saved.recovers || saved.whole;  // (the health that was written is 0)
    h.rises = saved.rises ? kAtTheGrace : saved.place ? kAtAPlace : kWhereSaved;
    h.place = saved.place;
    h.runes = saved.runes;
    h.lying = saved.stain.runes;
    return h;
}

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("FAILED: a fallen host's save: %s\n", what);
    };
    Values live{};
    live.stain_on = 77;
    live.stain.runes = 500;  // lost before, elsewhere
    live.stain.map = 0x0A000000;
    live.runes = 4268;
    live.other = 3;
    live.coming = 12.7f;
    Ground ground;
    ground.known = true;
    ground.pos[0] = 1, ground.pos[1] = 2, ground.pos[2] = 3;
    ground.yaw = 0.5f;
    ground.map = 0x3C2A2400;
    const Grace grace{1042362950, true};
    const auto same = [](const Values& a, const Values& b) { return std::memcmp(&a, &b, sizeof(Values)) == 0; };

    check(same(to_save(Lies::No, live, ground, grace, false), live), "whoever does not wait: as the game has it");
    check(!load(live).alive, "(the model: without a mark nobody wakes up)");

    const Home sign = load(to_save(Lies::AtSign, live, ground, grace, false));
    check(sign.alive && sign.rises == kWhereSaved, "at a sign: whole, beside the sign");
    check(sign.runes == 4268 && sign.lying == 500, "at a sign: no rune is lost, and none that lay already");

    const Values paid = to_save(Lies::AtHome, live, ground, grace, false);
    const Home home = load(paid);
    check(home.alive && home.rises == kAtTheGrace, "a boss fight: whole, at the last grace");
    check(home.runes == 0 && home.lying == 4280 && paid.stain.other == 3 && paid.other == 0 && paid.coming == 0,
          "a boss fight: the runes lie, all of them, once");
    check(paid.stain.map == ground.map && paid.stain.pos[1] == 2 && paid.stain.angles[1] == 0.5f && paid.stain_on == -1,
          "... where the player fell");

    Values done = live;  // the game's own last step has run: the runes lie there already
    done.recovers = 1;
    done.stain.runes = 4268;
    done.runes = 0;
    check(same(to_save(Lies::AtHome, done, ground, grace, false), done), "the price is not taken twice");

    const Home kept = load(to_save(Lies::AtHome, live, ground, grace, true));
    check(kept.alive && kept.runes == 4268 && kept.lying == 500, "an effect that spares the runes spares them");
    const Home place = load(to_save(Lies::AtHome, live, ground, {1042361970 + 1000, false}, false));
    check(place.rises == kAtAPlace && place.place == 1042361970 - 970, "a last place that is no grace");
    ground.known = false;
    const Home nowhere = load(to_save(Lies::AtHome, live, ground, grace, false));
    check(nowhere.alive && nowhere.runes == 4268, "without ground nothing is laid into the void");
    return failed;
}

}  // namespace fallensave_test
