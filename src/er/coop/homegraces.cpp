// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "homegraces.h"

#include <algorithm>
#include <iterator>

namespace coop::homegraces {
namespace {

#include "homegraces.inc"

}  // namespace

const Row* rows(size_t* count) {
    *count = std::size(kRows);
    return kRows;
}

const Row* row(uint32_t flag) {
    const Row* const at = std::lower_bound(std::begin(kRows), std::end(kRows), flag, [](const Row& r, uint32_t f) { return r.flag < f; });
    return at != std::end(kRows) && at->flag == flag ? at : nullptr;
}

Answer ask(uint32_t flag, const std::function<bool(uint32_t flag, bool* on)>& home, std::string* why) {
    const Row* const r = row(flag);
    if (!r) return Answer::Stays;
    Answer answer = Answer::Stays;
    for (const uint32_t need : {r->boss, r->place}) {
        if (!need) continue;
        bool on = false;
        if (!home(need, &on)) {
            *why = std::to_string(need) + " cannot be read at home";
            return Answer::Unknown;
        }
        if (on || answer == Answer::GoesOff) continue;
        *why = need == r->boss ? "it is in the room of a boss who is not beaten at home (" + std::to_string(need) + ")"
                               : "its place is not open yet at home (" + std::to_string(need) + ")";
        answer = Answer::GoesOff;
    }
    return answer;
}

bool shut(uint32_t flag, const std::function<bool(uint32_t flag, bool* on)>& world) {
    const Row* const r = row(flag);
    bool beaten = false;
    // (A boss's flag is a map's 800 to 899. Ranni's chamber asks for her story there, and is nobody's room.)
    return r && r->boss % 1000 >= 800 && world(r->boss, &beaten) && !beaten;
}

}  // namespace coop::homegraces
