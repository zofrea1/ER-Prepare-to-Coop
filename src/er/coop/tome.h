// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The Ominous Tome: who among the co-op players of a world may harm whom, as in the other editions. The host turns its pages: allies
// cannot harm each other; they can, and nobody locks on to an ally; the host against the guests; everybody against everybody. In
// free play the world has no rules of its own to change: there the Tome raises and lowers its owner's hand, and two whose hands are
// up are foes to each other and to nobody else.
//
// Nothing of the game is asked in here (tests/er/items_test.cpp). session.cpp carries the rule and the hands from game to game,
// invaderside.cpp answers the game's two questions by them: may this blow touch, and are these two foes.

#include <cstdint>

namespace coop::tome {

enum class Rule : uint8_t { Peace, Harm, HostAlone, All };
constexpr int kRules = 4;
constexpr Rule next(Rule r) { return static_cast<Rule>((static_cast<int>(r) + 1) % kRules); }

struct Law {
    bool free = false;  // a free play world: the hands count
    Rule rule = Rule::Peace;
    bool hand = false;  // ours is up
    // Whether any two could harm each other here at all.
    constexpr bool any() const { return free ? hand : rule != Rule::Peace; }
};
struct Ally {  // a co-op player of the world
    bool host = false, hand = false;
};
enum class Between : uint8_t { Friends, Harm, Foes };  // Harm: a blow counts, and that is all
constexpr Between between(const Law& law, const Ally& a, const Ally& b) {
    if (law.free) return a.hand && b.hand ? Between::Foes : Between::Friends;
    switch (law.rule) {
        case Rule::Harm: return Between::Harm;
        case Rule::HostAlone: return a.host != b.host ? Between::Foes : Between::Friends;
        case Rule::All: return Between::Foes;
        default: return Between::Friends;
    }
}

}  // namespace coop::tome
