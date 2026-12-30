// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// A guest's flasks, charges, pay and key things (guestshare.h) against the game's own sums (AFD940, 261490, 6605A0, 714A30, read in
// 2.7.2.0).
#include "../src/er/coop/guestshare.h"

#include <cstdio>
#include <map>

namespace guestshare_test {

using namespace coop::guestshare;

struct Flasks {
    int red_most = 9, blue_most = 5;  // the split that the player chose
    int red = 9, blue = 5;
    float share = 1.0f;
    int most(int n) const { return static_cast<int>(static_cast<float>(n) * share); }
    void load(const Who& w, bool visitor) {  // sets the share, and takes what is above it
        share = half_of_flasks(w, visitor) ? 0.5f : 1.0f;
        red = std::min(red, most(red_most)), blue = std::min(blue, most(blue_most));
    }
    void rest() { red = most(red_most), blue = most(blue_most); }
    bool are(int r, int b) const { return red == r && blue == b; }
};

// The bag's key things: what is got, asked for and taken is always the list that counts (24CFD0, 24C560, 247160); a save holds the
// own one (714EB0).
struct Keys {
    std::map<int, int> own{{8951, 1}, {8000, 3}, {191, 1}, {9500, 5}}, visit;
    std::map<int, int>* counts = &own;
    static bool key_item(int goods) { return goods >= 8000 && goods < 9500; }
    void load(const Who& w, bool visitor) {
        if (!visitor || own_keys(w)) {
            counts = &own;
            return;
        }
        visit.clear();
        for (const auto& [goods, n] : own) if (!key_item(goods)) visit[goods] = n;
        counts = &visit;
    }
    int has(int goods) const { return counts->count(goods) ? counts->at(goods) : 0; }
    void get(int goods) { ++(*counts)[goods]; }
    void hand_over(int goods) { if (has(goods)) --(*counts)[goods]; }
    int saved(int goods) const { return own.count(goods) ? own.at(goods) : 0; }
};

inline int g_failed = 0;
inline void check(bool ok, const char* what) {
    if (ok) return;
    ++g_failed;
    std::printf("  guest's share: %s\n", what);
}

inline int run() {
    g_failed = 0;
    const Who alone{}, guest{true, false, false}, host{false, true, false};
    const Who guest_there{true, false, true}, host_there{false, true, true}, alone_there{false, false, true};
    const Who invader{};  // (neither host nor guest)

    Flasks f;
    f.load(guest, true);
    check(f.are(9, 5), "after the join");
    f.red = 4, f.blue = 0;
    f.load(guest, true);
    check(f.are(4, 0), "a trip gives none and takes none");
    f.rest();
    check(f.are(9, 5), "after a rest");
    f.red = 0, f.load(guest, true), f.rest();
    check(f.are(9, 5), "after a death");
    f.load(guest_there, true), f.rest();
    check(f.are(9, 5), "a guest in a fight at a sign");
    f.load(guest, false);
    check(f.are(9, 5), "at home again");

    Flasks h;
    h.load(host, false);
    check(h.are(9, 5), "the host");
    h.load(host_there, true);
    check(h.are(9, 5), "the host in a fight at a sign");

    Flasks i;
    i.load(invader, true);
    check(i.are(4, 2), "an invader has the game's half");
    Flasks a;
    a.load(alone_there, true);
    check(a.are(4, 2), "who is alone at a sign, without a session, has the game's half");
    a.load(alone, false), a.rest();
    check(a.are(9, 5), "alone at home");

    // The key things, got and handed over; `saved` at any moment is what a game that is closed, or crashes, comes back with.
    for (const Who& w : {guest, guest_there, host_there}) {
        Keys k;
        k.load(w, true);
        check(k.has(8951) == 1 && k.has(8000) == 3 && k.has(191) == 1 && k.has(9500) == 5, "the own key things count in a visit");
        k.get(8920), k.get(8000), k.get(192), k.get(9500);
        check(k.saved(8920) == 1 && k.saved(8000) == 4 && k.saved(192) == 1 && k.saved(9500) == 6, "what is got is saved from that moment on");
        k.hand_over(8951);
        check(k.has(8951) == 0 && k.saved(8951) == 0, "what is handed over is gone, here and at home");
        k.load(w, true);  // (into a person's world and back)
        check(k.has(8920) == 1 && k.has(8951) == 0, "another load in the visit");
        k.load(alone, false);
        check(k.has(8920) == 1 && k.has(8000) == 4 && k.has(8951) == 0 && k.has(192) == 1 && k.has(9500) == 6, "at home again: each once");
    }
    for (const Who& w : {invader, alone_there}) {
        Keys k;
        k.load(w, true);
        check(k.has(8951) == 0 && k.has(191) == 1 && k.has(9500) == 5, "an invader, and who is alone, have the game's list");
        k.load(alone, false);
        check(k.has(8951) == 1 && k.has(8000) == 3, "and their own after it");
    }

    check(charges(guest, 0, 3) == 3 && charges(guest, 1, 2) == 2, "charges for a group as the host's");
    check(charges(guest, 2, 0) == 2, "never less than the game gives");
    check(charges(host, 3, 7) == 3 && charges(invader, 1, 3) == 1 && charges(guest_there, 1, 3) == 1,
          "the others' charges are the game's");
    check(paid_as_host(guest, kPhantom), "a guest is paid as the host");
    check(!paid_as_host(guest, 15) && !paid_as_host(guest_there, kPhantom) && !paid_as_host(invader, 15) && !paid_as_host(host, 0),
          "nobody else is");
    return g_failed;
}

}  // namespace guestshare_test
