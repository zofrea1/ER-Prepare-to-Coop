// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "talkrules.h"

#include "flagtable.h"

#include <algorithm>
#include <iterator>

namespace coop::talkrules {
namespace {

struct Wares {
    uint32_t talk, first, last;  // the things
    uint32_t flag;               // of the first; the others' follow in the same order
};
struct Things {
    uint32_t talk, first, last;
};
#include "talkpays.inc"

constexpr uint32_t kTheEnding = 607001900, kGrace = 1000, kMelina = 3000;
constexpr double kEnds = 0.5;  // seconds: a talk asks in every frame

template <class T, size_t N>
const T* find(const T (&rows)[N], uint32_t talk, uint32_t item) {
    const auto it = std::find_if(std::begin(rows), std::end(rows),
                                 [=](const T& r) { return r.talk == talk && item >= r.first && item <= r.last; });
    return it == std::end(rows) ? nullptr : &*it;
}

}  // namespace

bool open_to_guests(uint32_t talk) { return talk != kTheEnding; }

Pay pays(uint32_t talk, uint32_t item, uint32_t* flag) {
    *flag = 0;
    if (const Wares* const w = find(kWares, talk, item)) {
        *flag = w->flag + (item - w->first);
        return Pay::Wares;
    }
    return find(kOwnUse, talk, item) ? Pay::Own : find(kStays, talk, item) ? Pay::Stays : Pay::Story;
}

bool opens_wares(uint32_t flag) {
    return std::any_of(std::begin(kWares), std::end(kWares),
                       [flag](const Wares& w) { return flag >= w.flag && flag - w.flag <= w.last - w.first; });
}

void Settled::another(uint32_t talk, uint32_t flag, double now) {
    // What is remembered of a talk, and new wares, move nobody.
    if (talk == kGrace || talk == kMelina || !flagtable::lasting_world(flag) || opens_wares(flag)) return;
    at_[talk] = now;
}
bool Settled::ends(uint32_t talk, double now) const {
    const auto it = at_.find(talk);
    return it != at_.end() && now - it->second < kEnds;
}

}  // namespace coop::talkrules
