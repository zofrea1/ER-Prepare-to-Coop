// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/fightend.h: a boss falls, and a guest of ours leaves at any time around it, or the host closes the
// world. The game here is a model of its scripts as read in 2.7.2.0: the bits of the proxy (+88h), the end of a boss fight
// (BlockClear2 598260, _1 598910, _2 598AA0, _3 598B70, SoloBlockClear 59FAD0, GetBlockClearBonus 59A330), the end of the session
// (OnRoomDisappeared 5A0FF0) with its five seconds (59E490), and what a load does to them (g_Initialize 5A9410). A death: its
// start asks each frame, bit 2 keeps it from running twice (59FB63), and some seconds later it asks for the load.
#include "../src/er/coop/fightend.h"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace fightend_test {

namespace fe = coop::fightend;

struct Scripts {  // times in milliseconds
    enum class Step { One, Two, Three, Solo, Bonus, Home, Rise };
    struct Wait {
        int at;
        Step step;
    };
    std::vector<Wait> waits;
    uint32_t bits = 0x400;  // (as in the log)
    int now = 0, runes_aside = 0, paid = 0, load_at = -1, asks = 0, first_ask = -1;
    bool session = true, home = false, told = false, dead = false, dying = false;
    int deaths = 0, homes = 0;

    void wait(int ms, Step s) { waits.push_back({now + ms, s}); }
    void ask_load() {
        if (++asks == 1) first_ask = now;
        if (load_at < 0) load_at = now + 500;  // the scripts run on until the load has begun
    }
    void boss_falls() {
        if (home) return;
        runes_aside = 1000;
        bits |= 0xB;  // (the first step: rules.cpp answers "a player in their own world", always)
        wait(5000, Step::One);
        wait(7000, Step::Bonus);
    }
    void session_ends() {
        session = false;
        bits = fe::session_over(bits, dying);
        if (bits & 1) return;
        ++homes;
        wait(5000, Step::Home);
        bits |= 1;
    }
    void run(Step s) {
        const bool own = fe::own_world_player(bits), white = fe::white_phantom();
        switch (s) {
            case Step::One:
                if (session && (own || white)) wait(2000, Step::Two);
                if (!session && own) wait(3000, Step::Solo);
                if (!session && !own && white) wait(8000, Step::Three);
                break;
            case Step::Two:
                told = told || white;
                wait(8000, Step::Three);
                break;
            case Step::Three:
                if (own || white) bits &= ~3u;
                if (white) ask_load();
                break;
            case Step::Solo:
                if (bits & 8) bits &= ~0xBu;
                break;
            case Step::Bonus: pay(); break;
            case Step::Home: ask_load(); break;
            case Step::Rise: bits |= 1, ask_load(); break;
        }
    }
    void pay() {
        paid += runes_aside;
        runes_aside = 0;
    }
    void frame(int ms) {
        now = ms;
        if (load_at >= 0 && now >= load_at) {
            home = !session;
            load_at = -1;
            bits = 0;
            dead = dying = false;
            waits.clear();
            pay();
        }
        for (size_t i = 0; i < waits.size();) {
            if (waits[i].at > now) {
                ++i;
                continue;
            }
            const Step s = waits[i].step;
            waits.erase(waits.begin() + static_cast<std::ptrdiff_t>(i));
            run(s);
        }
        if (dead && !home && !(bits & 2)) {
            bits |= 2;
            dying = true;
            ++deaths;
            wait(4000, Step::Rise);
        }
    }
};

inline int run() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what, int at) {
        if (ok) return;
        if (++failed <= 5) std::printf("    a session's end %d ms after the boss: %s\n", at, what);
    };
    constexpr int kFalls = 10000;
    for (int after = -4900; after <= 30000; after += 100) {
        Scripts g;
        for (int ms = 0; ms <= 60000; ms += 20) {
            g.frame(ms);
            if (ms == kFalls) g.boss_falls();
            if (ms == kFalls + after) g.session_ends();
            // Bit 1 stays until the load: no second way home begins, and game.cpp's way_home_begun() is right. (A boss that falls
            // on the way sets bit 2 beside it.)
            if (!g.session && !g.home) check((g.bits & 1) && (after < 0 || fe::way_home_begun(g.bits)), "the mark of the way home", after);
            if (!g.session && !g.home && g.asks == 0) {
                check(ms <= kFalls + after + 5000, "no way home after five seconds", after);
                if (ms > kFalls + after + 5000) break;
            }
        }
        check(g.home && g.first_ask == kFalls + after + 5000, "home as at any other time", after);
        check(g.asks == 1, "one way home", after);
        check(g.paid == 1000, "the boss's runes, once", after);
        check(!g.told, "no word of a phantom's leave", after);
    }
    {   // who stays, stays; and leaves later as ever
        Scripts g;
        for (int ms = 0; ms <= 60000; ms += 20) {
            g.frame(ms);
            if (ms == kFalls) g.boss_falls();
            check(!fe::way_home_begun(g.bits), "nobody goes home who stays", -1);
        }
        check(!g.home && g.asks == 0 && g.paid == 1000 && !(g.bits & 3), "the fight's end is over", -1);
    }
    // A guest dies, long after a boss (bit 8 stands still) or without one, and the session ends at any time around it: one death,
    // one way home, and nobody waits longer for it.
    for (const bool a_boss : {false, true}) {
        for (int after = -4000; after <= 4400; after += 20) {
            Scripts g;
            const int dies = 40000, ends = dies + after;
            for (int ms = 0; ms <= 60000; ms += 20) {
                g.frame(ms);
                if (a_boss && ms == 10000) g.boss_falls();
                if (ms == dies && !g.home) g.dead = true;
                if (ms == ends) g.session_ends();
            }
            check(g.home && g.deaths == 1 && g.homes <= 1, a_boss ? "a death after a boss, once" : "a death, once", after);
            check(g.first_ask <= (after < 0 ? ends + 5000 : dies + 4100), "a death's load is not late", after);
        }
    }
    {   // the bits are the boss's, and the player falls before the session is over: the death begins when they are given back
        Scripts g;
        for (int ms = 0; ms <= 60000; ms += 20) {
            g.frame(ms);
            if (ms == kFalls) g.boss_falls();
            if (ms == kFalls + 1000) g.dead = true;
            if (ms == kFalls + 2000) check(g.deaths == 0, "no death while the fight ends", 2000), g.session_ends();
        }
        check(g.home && g.deaths == 1 && g.homes == 1 && g.paid == 1000, "who falls while the fight ends is home as well", 2000);
    }
    // What is no fight's end stays as it is: a way home that has begun is not begun again, and a death goes on.
    check(fe::session_over(0x401, false) == 0x401 && fe::session_over(0x400, false) == 0x400 && fe::session_over(0x40B, false) == 0x400 &&
              fe::session_over(0x403, false) == 0x403 && fe::session_over(0x402, false) == 0x402 && fe::session_over(0x40B, true) == 0x40B,
          "the bits", -1);
    return failed;
}

}  // namespace fightend_test
