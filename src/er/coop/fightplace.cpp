// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: whoever comes late to a fight that goes on in another place (fightplace.h).
#include "fightplace.h"

#include <algorithm>
#include <iterator>

namespace coop::fightplace {
namespace {

using teamlogic::Boss;
using teamlogic::Fight;

const Boss* bar_of(const Fight& f, int32_t name) {
    const auto b = std::find_if(std::begin(f.boss), std::end(f.boss), [name](const Boss& one) { return one.name == name; });
    return b == std::end(f.boss) ? nullptr : b;
}

}  // namespace

void Follow::passed(uint32_t script) {
    if (std::any_of(std::begin(kGoes), std::end(kGoes), [script](const Goes& g) { return g.script == script; })) passed_.insert(script);
}
void Follow::begins_anew() {
    passed_.clear();
    since_ = -1;
    next_ = 0;
    tries_ = 0;
    mindless_since_ = -1;
    std::fill(std::begin(off_since_), std::end(off_since_), -1.0);
}
void Follow::load_begins() {
    const int tries = own_load_ ? tries_ : 0;
    begins_anew();
    tries_ = tries;
    own_load_ = false;
}

void Follow::flags(const Fight& ours, double now) {
    for (size_t i = 0; i < std::size(kGoes); ++i) {
        const Goes& g = kGoes[i];
        double& since = off_since_[i];
        if ((!bar_of(ours, g.first) && !bar_of(ours, g.second)) || eyes_.flag(g.won) || eyes_.flag(g.fight)) {
            since = -1;
        } else if (since < 0) {
            since = now;  // (at a fight's beginning the game does it itself, some frames behind the bar)
        } else if (now - since >= kFlagOff) {
            since = now;
            eyes_.fight_is_on(g.fight);
        }
    }
}

// `here`: his fight, when we are where he is fought.
void Follow::mind(const Goes* here, double now) {
    if (!here || !eyes_.mindless(*here)) {
        mindless_since_ = -1;
    } else if (mindless_since_ < 0) {
        mindless_since_ = now;  // (the scene's own lines may be at work)
    } else if (now - mindless_since_ >= kMindless) {
        mindless_since_ = now;
        eyes_.mind_on(*here);
    }
}

void Follow::tick(const Fight& bars, Fight* ours) {
    const double now = eyes_.now();
    flags(*ours, now);
    const Goes* g = nullptr;
    bool second = false;
    for (const Goes& one : kGoes) {
        const Boss* const first = bar_of(bars, one.first);
        second = bar_of(bars, one.second) && bar_of(*ours, one.second);
        if (!second && !(first && bar_of(*ours, one.first) && eyes_.spent(*first))) continue;
        if (!eyes_.flag(one.won)) g = &one;
        break;
    }
    const bool here = g && eyes_.there(*g);
    mind(here ? g : nullptr, now);
    if (here) {
        if (since_ >= 0) eyes_.log("we are where he is fought", g->second);
        if (second) tries_ = kTries;  // whoever has been there is not taken again
        g = nullptr;
    }
    if (!g || tries_ >= kTries || !eyes_.fought_there(*g)) {
        since_ = -1;
        for (Boss& b : ours->boss) {
            if (g && b.name == g->second) b = Boss{};
        }
        return;
    }
    const bool free = eyes_.free();
    if (since_ < 0 || (!second && !free)) {
        if (since_ < 0) eyes_.log(second ? "we come late: his fight goes on in another place" : "he lies here, and is fought in another place", g->second);
        since_ = now;
    }
    const double wait = !second ? kNoBar : passed_.count(g->script) ? kAfter : kNotPassed;
    if (now - since_ < wait || now < next_ || !free) return;
    const Took how = eyes_.take(*g, tries_ > 0);
    next_ = now + (how == Took::No ? kAgain : kArrives);
    if (how == Took::No) return;
    ++tries_;
    own_load_ = how == Took::Load;
}

}  // namespace coop::fightplace
