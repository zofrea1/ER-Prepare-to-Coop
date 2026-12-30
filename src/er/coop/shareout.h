// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: who runs which enemy, among many players. The owner of a block keeps for every player who bids for enemies of it a list
// of those bids (4E06D0): the handle, the bid, and a mark that the bid stands. To share the enemies out it settles each list with every
// later one (4D5EA0): for each bid of the first that stands it looks for the same enemy in the second, from the front, and one of the two
// bids goes: the lower one, and of two alike the one of the longer list. That is players x players x enemies x enemies; it was slow
// from sixteen players on in the other editions, where the same is done with other lists.
//
// A mark is all that changes, and no enemy's bids touch another's. So here each enemy's bids are gone through by themselves, in the
// game's order of the players: the same bids are left. er-port, tools-players/shareout_check.cpp runs it against the game's own code of the
// functions. Only with more than six lists; else the game does it.

#include "roomlogic.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace coop::shareout {

#pragma pack(push, 1)
struct Bid {
    uint32_t block, selector;  // the enemy's handle
    uint16_t bid;
    uint16_t marks;  // 1: it stands
};
#pragma pack(pop)
static_assert(sizeof(Bid) == 12);
struct Player {
    uint64_t id;
    uint64_t heap;
    Bid *first, *last;  // +10h, +18h: a vector's
    size_t size() const { return static_cast<size_t>(last - first); }
};
static_assert(offsetof(Player, first) == 0x10 && offsetof(Player, last) == 0x18);
struct Link {
    Link *next, *prev;
    Player* player;
};

// The rule for one enemy: x is a bid that stands, of the player `a`; y the first one that the later player `b` has for it.
inline void settle(Bid* x, const Player& a, Bid* y, const Player& b) {
    if (!(y->marks & 1) || !y->bid) return;
    if (y->bid > x->bid || (y->bid == x->bid && a.size() >= b.size())) x->marks &= 0xFFFE;
    else y->marks &= 0xFFFE;
}

// As the game does it.
inline void share_out_slow(Link* head) {
    for (Link* a = head->next; a != head; a = a->next) {
        for (Link* b = a->next; b != head; b = b->next) {
            if (!b->player) continue;
            for (Bid* x = a->player->first; x != a->player->last; ++x) {
                if (!(x->marks & 1)) continue;
                Bid* y = b->player->first;
                while (y != b->player->last && (y->block != x->block || y->selector != x->selector)) ++y;
                if (y != b->player->last) settle(x, *a->player, y, *b->player);
            }
        }
    }
}

class ShareOut {
public:
    int players = 0;
    size_t bids = 0;

    // False: nothing is done, the game shall do it.
    bool run(Link* head, int few = players::kGamePlayers) {
        lists_.clear();
        all_.clear();
        bids = 0;
        for (Link* l = head->next; l != head; l = l->next) {
            if (!l->player) return false;
            lists_.push_back(l->player);
            bids += l->player->size();
        }
        players = static_cast<int>(lists_.size());
        if (players <= few || bids >= kNone) return false;
        size_t room = 16;
        while (room < bids * 2) room *= 2;
        table_.assign(room, {});
        all_.reserve(bids);
        for (uint32_t who = 0; who < lists_.size(); ++who) {
            for (Bid* b = lists_[who]->first; b != lists_[who]->last; ++b) {
                Enemy& e = enemy(b->block, b->selector);
                const uint32_t at = static_cast<uint32_t>(all_.size());
                all_.push_back({b, who, kNone});
                if (e.first == kNone) e.first = at;
                else all_[e.last].next = at;
                e.last = at;
            }
        }
        for (const Enemy& e : table_) {
            if (e.first != kNone) settle_enemy(e.first);
        }
        return true;
    }

private:
    static constexpr uint32_t kNone = ~0u;
    struct One {
        Bid* bid;
        uint32_t who, next;
    };
    struct Enemy {
        uint32_t block = 0, selector = 0, first = kNone, last = kNone;
    };
    Enemy& enemy(uint32_t block, uint32_t selector) {
        uint64_t h = (uint64_t{block} << 32 | selector) * 0x9E3779B97F4A7C15ull;
        for (size_t at = (h ^= h >> 29) & (table_.size() - 1);; at = (at + 1) & (table_.size() - 1)) {
            Enemy& e = table_[at];
            if (e.first == kNone) e.block = block, e.selector = selector;
            if (e.block == block && e.selector == selector) return e;
        }
    }
    uint32_t behind(uint32_t at) const {  // the next player's first
        const uint32_t who = all_[at].who;
        while (at != kNone && all_[at].who == who) at = all_[at].next;
        return at;
    }
    void settle_enemy(uint32_t first) {
        for (uint32_t a = first, next; a != kNone; a = next) {
            next = behind(a);
            for (uint32_t b = next; b != kNone; b = behind(b)) {
                bool stands = false;
                for (uint32_t x = a; x != next; x = all_[x].next) {
                    if (!(all_[x].bid->marks & 1)) continue;
                    settle(all_[x].bid, *lists_[all_[a].who], all_[b].bid, *lists_[all_[b].who]);
                    stands = stands || (all_[x].bid->marks & 1);
                }
                if (!stands) break;
            }
        }
    }

    std::vector<Player*> lists_;
    std::vector<One> all_;
    std::vector<Enemy> table_;
};

}  // namespace coop::shareout
