// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The dead of a shared world through the loads of its players: the games' own steps as read in 2.7.2.0 (what each remembers of
// the blocks it has not loaded, how far away it still listens, who answers for a block, what a load empties and puts back),
// with worldkeep.h where a load of the host's begins and the host's book (deadbook.h). The blocks stand in a row. A load is one
// step here: what is asked while the host itself loads is not in it.

#include "../src/er/coop/deadbook.h"
#include "../src/er/coop/worldkeep.h"

#include <cstdio>
#include <random>
#include <set>
#include <utility>
#include <vector>

namespace worldkeep_test {

using namespace coop::worldkeep;

constexpr int kBlocks = 7, kEnemies = 3, kPlayers = 4, kHost = 0;
using Dead = std::set<int>;  // block * kEnemies + enemy

struct Game {
    bool here = false;
    int block = 0;    // the one it has loaded
    Dead lie;         // ... and who is dead in there
    Dead remembered;  // of the blocks that it has not loaded
    bool keeps(int b) const { return b >= block - 1 && b <= block + 1; }  // 61F710: one beyond the loaded one
};

enum class With { Nothing, Travel, Book };  // as the game is; with what a travel takes along; and with the host's book as well

struct World {
    With with;
    coop::deadbook::Book book;
    Game g[kPlayers];
    int owner[kBlocks];
    Dead fallen;  // as it should be: everybody who fell since the last rest
    Dead before;  // those of them who fell while the host was still alone: the game's own memory has them, as far as it reaches
    bool resetting = false;  // the host's game has begun with a rest, and its memory is still that of before it
    long loads = 0, laid = 0;
    int wrong = 0;

    explicit World(With w) : with(w) {
        for (int& o : owner) o = -1;
        g[kHost].here = true;
        load_block(kHost, 0);
    }
    int others() const {
        int n = 0;
        for (int p = 1; p < kPlayers; ++p) n += g[p].here;
        return n;
    }
    static Dead in_block(const Dead& all, int block) {
        Dead d;
        for (const int e : all) {
            if (e / kEnemies == block) d.insert(e);
        }
        return d;
    }
    static void forget(Dead* all, int block) {
        for (const int e : in_block(*all, block)) all->erase(e);
    }
    // The host's book.
    static uint32_t block_name(int b) { return 0x3C000000u | static_cast<uint32_t>(b) << 8; }
    bool open() const {
        Now n;
        n.host = n.own_world = true;
        n.others = others();
        return with == With::Book && coop::worldkeep::book(n) == Book::Open;
    }
    Dead read(int b) const {
        Dead d;
        if (!open()) return d;
        const std::vector<uint8_t> data = book.block(block_name(b));
        for (size_t at = sizeof(coop::deadbook::Head); at < coop::deadbook::Book::length(data); at += 4) {
            uint32_t word = 0;
            std::memcpy(&word, data.data() + at, 4);
            d.insert(static_cast<int>(coop::deadbook::number_of(word) & 0xFFFFFFF));
        }
        return d;
    }
    // 6362C0 -> 515150: the loaded blocks have changed.
    void forget_the_far(int p) {
        for (int b = 0; b < kBlocks; ++b) {
            if (!g[p].keeps(b)) forget(&g[p].remembered, b);
        }
        // Alone the game's rule is all there is.
        if (p == kHost && !others()) as_the_host_has_it();
    }
    void as_the_host_has_it() {
        fallen = g[kHost].remembered;
        fallen.insert(g[kHost].lie.begin(), g[kHost].lie.end());
        before.clear();
    }
    // Somebody has come or gone (deadbook.cpp, tick).
    void count_the_others(bool was_open) {
        if (open() == was_open) return;
        book.clear();
        if (!others()) as_the_host_has_it();
        else before = fallen;
    }
    // 514C40, and the block's next owner.
    void leave_block(int p, bool remembers) {
        Game& game = g[p];
        if (remembers) game.remembered.insert(game.lie.begin(), game.lie.end());
        if (owner[game.block] == p) {
            owner[game.block] = -1;
            for (int q = 0; q < kPlayers; ++q) {
                if (q != p && g[q].here && g[q].block == game.block) owner[game.block] = q;
            }
        }
        game.lie.clear();
        game.block = -1;
    }
    // 517B40, packets 35 and 43.
    void load_block(int p, int block) {
        Game& game = g[p];
        game.block = block;
        game.lie = in_block(game.remembered, block);
        forget(&game.remembered, block);
        const Dead written = read(block);
        if (p == kHost) game.lie.insert(written.begin(), written.end());
        if (owner[block] < 0) {
            owner[block] = p;
            const Dead told = p == kHost ? Dead{} : written.empty() ? in_block(g[kHost].remembered, block) : written;  // (none: the answer says nothing)
            game.lie.insert(told.begin(), told.end());
        } else {
            game.lie = g[owner[block]].lie;
        }
    }
    void look(int p) {
        ++loads;
        laid += static_cast<long>(g[p].lie.size());
        for (int e = g[p].block * kEnemies; e < (g[p].block + 1) * kEnemies; ++e) {
            wrong += g[p].lie.count(e) != fallen.count(e) && !before.count(e);
        }
    }

    void walk(int p, int to) {
        if (to == g[p].block) return;
        leave_block(p, true);
        load_block(p, to);
        forget_the_far(p);
        look(p);
    }
    // Packet 45: who has the block loaded sees it, who is near enough notes it.
    void kill(int p, int enemy) {
        const int e = g[p].block * kEnemies + enemy;
        fallen.insert(e);
        before.erase(e);
        for (Game& game : g) {
            if (!game.here) continue;
            if (game.block == g[p].block) game.lie.insert(e);
            else if (game.keeps(g[p].block)) game.remembered.insert(e);
        }
        if (!open()) return;
        const uint32_t place = static_cast<uint32_t>(e % kEnemies);
        book.fell({block_name(g[p].block), 0x10000000u + static_cast<uint32_t>(e), place, kEnemies, true, g[kHost].block == g[p].block}, 0);
    }
    void rest() {  // 5F48C0 in every game
        fallen.clear();
        before.clear();
        book.clear();
        for (Game& game : g) game.lie.clear();
        for (int p = 1; p < kPlayers; ++p) g[p].remembered.clear();
        resetting = true;
    }
    void rest_ends() {
        if (std::exchange(resetting, false)) g[kHost].remembered.clear();
    }
    // Any load but a death that starts the world over. `scene`: a warp for which the game takes the world along by itself.
    void load(int p, int to, bool scene) {
        const bool alone = p == kHost && !others();
        Dead taken;
        bool kept = false;
        if (p == kHost) {
            Now n;
            n.host = n.own_world = true;
            n.resetting = resetting;
            n.others = others();
            kept = scene || (with != With::Nothing && keeps(n));
            if (kept) {
                taken = g[p].remembered;
                taken.insert(g[p].lie.begin(), g[p].lie.end());
            }
            if (!kept) book.clear();
        }
        leave_block(p, false);
        g[p].remembered.clear();
        if (p == kHost) resetting = false;
        if (alone && !kept) fallen.clear(), before.clear();  // as the game has it
        load_block(p, to);
        const Dead there = in_block(taken, to);  // 50D490
        g[p].lie.insert(there.begin(), there.end());
        forget(&taken, to);
        g[p].remembered = taken;
        forget_the_far(p);
        look(p);
    }
    void join(int p) {
        const bool was_open = open();
        g[p] = Game{};
        g[p].here = true;
        count_the_others(was_open);
        load_block(p, g[kHost].block);
        look(p);
    }
    void leave(int p) {
        const bool was_open = open();
        leave_block(p, false);
        g[p] = Game{};
        count_the_others(was_open);
        if (!others()) as_the_host_has_it();
    }
};

inline int play(unsigned seed, With with, long* loads, long* laid) {
    std::mt19937 random(seed);
    const auto below = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    World w(with);
    for (int i = 0; i < 300; ++i) {
        const int p = below(kPlayers), what = below(20);
        if (what != 0 || p != kHost) w.rest_ends();  // (else the very next thing comes while it still runs)
        if (!w.g[p].here) {
            if (what < 4) w.rest_ends(), w.join(p);
        } else if (what < 8) {
            w.kill(p, below(kEnemies));
        } else if (what < 13) {
            w.walk(p, below(kBlocks));
        } else if (what < 17 || what == 0) {
            w.load(p, below(kBlocks), false);
        } else if (what == 17) {
            if (p != kHost) w.leave(p);
        } else if (what == 18) {
            w.rest();
            if (below(2)) w.load(kHost, below(kBlocks), false);  // the travel right behind it
        } else {
            w.load(p, below(kBlocks), p == kHost);
        }
    }
    *loads += w.loads;
    *laid += w.laid;
    return w.wrong;
}

// As played on two PCs on 27 December 2026: the guest clears a camp and travels away, and somebody comes there again.
inline int scenes() {
    int failed = 0;
    for (const With with : {With::Travel, With::Book}) {
        for (const int host_at : {1, 6}) {        // one block beside the camp, or far away
            for (int comes = 0; comes < 3; ++comes) {  // the guest again; the host by a travel; the guest after a travel of the host's elsewhere
                World w(with);
                w.join(1);
                w.walk(kHost, host_at);
                w.load(1, 2, false);
                for (int e = 0; e < kEnemies; ++e) w.kill(1, e);
                w.load(1, 4, false);
                if (comes == 2) w.load(kHost, 5, false);
                w.load(comes == 1 ? kHost : 1, 2, false);
                const size_t lie = w.g[comes == 1 ? kHost : 1].lie.size();
                const bool stand = with == With::Travel && host_at == 6;  // (seen)
                const bool ends_far = with == With::Travel && comes == 2;  // the host has gone far from the camp meanwhile
                if ((lie == kEnemies) != !(stand || ends_far)) {
                    std::printf("  the dead: scene %d, the host at %d, %s: %zu of %d lie\n", comes, host_at,
                                with == With::Book ? "with the book" : "without it", lie, kEnemies);
                    ++failed;
                }
                w.rest();
                w.rest_ends();
                w.load(1, 4, false);
                w.load(1, 2, false);
                if (!w.g[1].lie.empty()) std::printf("  the dead: they lie after a rest\n"), ++failed;
            }
        }
    }
    return failed;
}

inline int run(int runs, unsigned seed, long* loads, long* laid) {
    int failed = 0, without[2] = {};
    long other[2] = {};
    for (int i = 0; i < runs * 20; ++i) {
        const int wrong = play(seed + static_cast<unsigned>(i), With::Book, loads, laid);
        if (wrong && ++failed <= 5) std::printf("  the dead: seed %u: %d loads found others dead than those who fell\n", seed + static_cast<unsigned>(i), wrong);
        without[0] += play(seed + static_cast<unsigned>(i), With::Nothing, &other[0], &other[1]);
        without[1] += play(seed + static_cast<unsigned>(i), With::Travel, &other[0], &other[1]);
    }
    if (!without[0] || !without[1]) std::printf("  the dead: without the mends nothing goes wrong: this test shows nothing\n"), ++failed;
    failed += scenes();
    // The loads that are not to take it along, each by itself.
    const Now ours = {true, true, false, false, 1};
    const auto but = [&](auto change) {
        Now n = ours;
        change(n);
        return keeps(n);
    };
    const bool never = but([](Now& n) { n.host = false; }) || but([](Now& n) { n.own_world = false; }) || but([](Now& n) { n.death = true; }) ||
                       but([](Now& n) { n.resetting = true; }) || but([](Now& n) { n.others = 0; });
    if (!keeps(ours) || never) std::printf("  the dead: the rule itself\n"), ++failed;
    const auto book_but = [&](auto change) {
        Now n = ours;
        change(n);
        return coop::worldkeep::book(n);
    };
    if (coop::worldkeep::book(ours) != Book::Open || book_but([](Now& n) { n.host = false; }) != Book::Closed ||
        book_but([](Now& n) { n.others = 0; }) != Book::Closed || book_but([](Now& n) { n.own_world = false; }) != Book::Aside ||
        book_but([](Now& n) { n.resetting = true; }) != Book::Open) {
        std::printf("  the dead: when the book is open\n"), ++failed;
    }
    return failed;
}

}  // namespace worldkeep_test
