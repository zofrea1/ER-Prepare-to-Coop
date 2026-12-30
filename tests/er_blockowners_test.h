// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Six players far apart, and who owns the blocks of the map (src/er/coop/blockowners.h). The host's lists are played as the
// game has them: C96130 and C97A40 (a block is loaded or not any more), C977A0 (who is next), C96BB0 (the owner is written),
// C965F0 (a player leaves); the number of blocks that may have an owner is read out of the changed instruction.

#include "../src/er/coop/blockowners.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <vector>

namespace blockowners_test {

using Block = uint32_t;
struct Host {
    size_t room;
    std::map<Block, int> owner;
    std::vector<std::pair<int, std::set<Block>>> loaded;  // the players in the order in which they came

    std::set<Block>* of(int player) {
        for (auto& p : loaded) {
            if (p.first == player) return &p.second;
        }
        return nullptr;
    }
    int next(Block b) {
        const auto was = owner.find(b);
        for (auto& p : loaded) {
            if ((was == owner.end() || p.first != was->second) && p.second.count(b)) return p.first;
        }
        return 0;
    }
    void write(Block b, int player) {
        if (!player) {
            owner.erase(b);
        } else if (owner.size() < room) {  // the game asks this before it looks whether the block is in the list
            owner[b] = player;
        }
    }
    void load(int player, Block b) {
        std::set<Block>& set = *of(player);
        if (set.size() < 128) set.insert(b);
        if (!owner.count(b)) write(b, player);
    }
    void unload(int player, Block b) {
        of(player)->erase(b);
        const auto o = owner.find(b);
        if (o != owner.end() && o->second == player) write(b, next(b));
    }
    void leave(int player) {
        std::vector<std::pair<Block, int>> then;
        for (const auto& o : owner) {
            if (o.second == player) then.push_back({o.first, next(o.first)});
        }
        for (const auto& t : then) write(t.first, t.second);
        for (size_t i = 0; i < loaded.size(); ++i) {
            if (loaded[i].first == player) loaded.erase(loaded.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    // Blocks that somebody has loaded and that nobody runs who has them.
    int dead() {
        int n = 0;
        std::set<Block> all;
        for (const auto& p : loaded) all.insert(p.second.begin(), p.second.end());
        for (const Block b : all) {
            const auto o = owner.find(b);
            n += o == owner.end() || !of(o->second) || !of(o->second)->count(b);
        }
        return n;
    }
};

// What stands in the open around a player: 25 blocks, the most that our logs have.
std::set<Block> around(int x, int z) {
    std::set<Block> s;
    for (int i = -2; i <= 2; ++i) {
        for (int k = -2; k <= 2; ++k) s.insert(static_cast<Block>((x + i) << 16 | (z + k)));
    }
    return s;
}
void walk(Host& h, int player, const std::set<Block>& to) {
    const std::set<Block> from = *h.of(player);
    for (const Block b : from) {
        if (!to.count(b)) h.unload(player, b);
    }
    for (const Block b : to) {
        if (!from.count(b)) h.load(player, b);
    }
}

// Six players roam a map of 60 by 60 tiles, meet and part, and one leaves and comes back now and then. The most blocks with an
// owner, and the most that nobody ran.
struct Result {
    size_t owned = 0;
    int dead = 0;
};
Result roam(size_t room, unsigned seed) {
    std::mt19937 random(seed);
    Host h{room, {}, {}};
    int x[7] = {}, z[7] = {};
    Result r;
    for (int p = 1; p <= 6; ++p) {
        h.loaded.push_back({p, {}});
        x[p] = 10 + 20 * (p % 3), z[p] = 10 + 30 * (p % 2);
        walk(h, p, around(x[p], z[p]));
    }
    for (int step = 0; step < 2000; ++step) {
        const int p = 1 + static_cast<int>(random() % 6);
        if (p != 1 && random() % 100 == 0) {
            h.leave(p);
            h.loaded.push_back({p, {}});
            const int to = 1 + static_cast<int>(random() % 6);  // back at a friend's side
            x[p] = x[to], z[p] = z[to];
        } else {
            x[p] = std::min(57, std::max(2, x[p] + static_cast<int>(random() % 3) - 1));
            z[p] = std::min(57, std::max(2, z[p] + static_cast<int>(random() % 3) - 1));
        }
        walk(h, p, around(x[p], z[p]));
        r.owned = std::max(r.owned, h.owner.size());
        r.dead = std::max(r.dead, h.dead());
    }
    return r;
}

int run() {
    using namespace coop::blockowners;
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok) std::printf("[%s] ", what), ++failed;
    };
    const uint8_t games[] = {0x48, 0x81, 0x7B, 0x10, 0x80, 0x00, 0x00, 0x00};
    const size_t room = number_in(kCode);
    check(number_in(games) == kGames && sizeof(kCode) == sizeof(games) && std::equal(games, games + 4, kCode), "the instruction");
    check(room >= 6 * 128, "as many as six players may have loaded");

    // With the game's own room: six apart, and the last ones have blocks that nobody runs.
    const auto six = [](size_t most) {
        Host h{most, {}, {}};
        for (int p = 1; p <= 6; ++p) {
            h.loaded.push_back({p, {}});
            walk(h, p, around(20 * p, 10));
        }
        return h;
    };
    Host full = six(kGames);
    check(full.owner.size() == 128 && full.dead() == 22, "the game's own room is too small for six apart");
    // ... and a friend's block is not handed on: the sixth stands beside the fifth, who then goes away. The list is gone through by
    // the number of the block, so those on this side come before the ones that make room.
    walk(full, 6, around(100, 10));
    check(full.dead() == 0 && full.owner.size() == 125, "five places fit");
    walk(full, 6, around(99, 10));
    check(full.dead() == 2 && full.owner.size() == 128, "one step on they do not");
    full.leave(5);
    check(full.dead() == 22, "in a full list nothing is handed on");

    Host ours = six(room);
    check(ours.owner.size() == 150 && ours.dead() == 0, "six apart, each block has its owner");
    walk(ours, 6, around(99, 10));
    ours.leave(5);
    check(ours.dead() == 0, "and is handed on");
    size_t most = 0;
    int games_dead = 0;
    for (unsigned seed = 1; seed <= 20; ++seed) {
        const Result r = roam(room, seed);
        most = std::max(most, r.owned);
        check(r.dead == 0, "a block without anybody who runs it");
        games_dead += roam(kGames, seed).dead > 0;
    }
    check(most > kGames && games_dead > 0, "the roaming would not have filled the game's room");
    std::printf("(up to %zu blocks) ", most);
    return failed;
}

}  // namespace blockowners_test
