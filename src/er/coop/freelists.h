// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the co-op owes the player's character and keeps in memory only (gifts on their way, a boss's runes, Rune
// Arcs, what fell where somebody died). The save has none of it, and in free play the character is the same one in the same
// place of the save, so no module could tell the two apart. So each hands its lists over here, once, at its install: they
// are put by when free play begins (session.cpp, before the first message of its world), and come back at the title screen,
// over whatever free play left there. A list that is not here goes from the one into the other: every new one belongs here.
//
// Header-only, so that the modules' tests need nothing more. The game's main thread.

#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

namespace coop::freeplay {

struct Kept {
    const char* what;
    void (*aside)();
    void (*back)();
};
struct Lists {
    std::vector<Kept> all;
    bool aside = false;
    bool armed = false;  // the vault is, since they were put by
};
inline Lists& lists() {
    static Lists l;
    return l;
}

inline void keeps(const Kept& list) { lists().all.push_back(list); }

struct NoLock {
    void lock() {}
    void unlock() {}
};
inline NoLock g_no_lock;

// keep<g_list>("what") or keep<g_list, g_lock>("what"): a variable at namespace scope is put by as a whole, and is as at the
// game's start meanwhile. (T: made anew by default, and movable.)
template <auto& Var, auto& Lock = g_no_lock>
void keep(const char* what) {
    using T = std::remove_reference_t<decltype(Var)>;
    using L = std::remove_reference_t<decltype(Lock)>;
    static T by{};
    keeps({what,
           [] {
               const std::lock_guard<L> hold(Lock);
               by = std::move(Var);
               Var = T{};
           },
           [] {
               const std::lock_guard<L> hold(Lock);
               Var = std::move(by);
               by = T{};
           }});
}

inline void lists_aside() {
    if (lists().aside) return;
    lists().aside = true;
    lists().armed = false;
    for (const Kept& k : lists().all) k.aside();
}
inline void lists_back() {
    if (!lists().aside) return;
    lists().aside = false;
    for (const Kept& k : lists().all) k.back();
}
// Free play is on, or about to be: the character in memory is not the one to mend, and nothing is owed to it from home.
inline bool lists_are_aside() { return lists().aside; }
// ... and the vault is not armed yet: what the character got now would be in the player's own save.
inline bool nothing_comes_yet() { return lists().aside && !lists().armed; }

}  // namespace coop::freeplay
