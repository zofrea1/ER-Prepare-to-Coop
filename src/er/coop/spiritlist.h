// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The game's own lists of living spirits, one for each player who has called some (spirits' manager+78h, a std::map by the
// caller's player number). Our number is 0 alone and 1 as a host, and each frame the game takes out every list whose number
// no player has: all that are out would be gone when the session begins, and again when it ends. So our list takes the new
// number first. spirits.cpp calls this; the offline test (tests/er_spirit_test.cpp) builds such a map of its own.

#include <cstddef>
#include <cstdint>

namespace coop::spiritlist {

struct Element {  // of a std::list; there is more behind these
    Element* next;
    Element* prev;
    uintptr_t chr;
};
struct Node {  // of the std::map; its first one is the end, whose parent is the root
    Node* left;
    Node* parent;
    Node* right;
    uint8_t color, nil, pad[6];
    int32_t number;
    uint32_t pad2;
    void* allocator;  // from here on the std::list
    Element* ends;
    uint64_t count;
};
static_assert(offsetof(Element, chr) == 0x10 && offsetof(Node, nil) == 0x19 && offsetof(Node, number) == 0x20 &&
              offsetof(Node, allocator) == 0x28 && offsetof(Node, ends) == 0x30 && offsetof(Node, count) == 0x38);

constexpr int kAlone = 0, kHost = 1;
// The two changes at which the world and all in it stay. A guest gets another number (2 and more) and loads the host's world.
inline bool stays(int from, int to) { return (from == kAlone && to == kHost) || (from == kHost && to == kAlone); }

inline Node* find(Node* end, int number) {
    for (Node* n = end->parent; !n->nil; n = n->number < number ? n->right : n->left) {
        if (n->number == number) return n;
    }
    return nullptr;
}

// How many go with us to the new number; -1: the lists are not what we expect, and stay as they are. `ours(chr)`: a spirit of
// our own. No number lies between 0 and 1, so a list may take the other's place in the map.
template <class Ours>
int move(Node* end, int from, int to, Ours ours) {
    if (!stays(from, to)) return 0;
    Node* const old = find(end, from);
    if (!old || !old->count) return 0;
    uint64_t seen = 0;
    for (const Element* e = old->ends->next; e != old->ends; e = e->next) {
        if (++seen > old->count || !ours(e->chr)) return -1;
    }
    if (seen != old->count) return -1;
    Node* const now = find(end, to);
    if (!now) {
        old->number = to;
        return static_cast<int>(seen);
    }
    if (now->allocator != old->allocator) return -1;
    Element *const first = old->ends->next, *const last = old->ends->prev, *const before = now->ends->prev;
    before->next = first;
    first->prev = before;
    last->next = now->ends;
    now->ends->prev = last;
    old->ends->next = old->ends->prev = old->ends;
    now->count += seen;
    old->count = 0;
    return static_cast<int>(seen);
}

}  // namespace coop::spiritlist
