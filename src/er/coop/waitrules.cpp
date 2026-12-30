// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "waitrules.h"

#include <algorithm>
#include <iterator>

namespace coop::waitrules {
namespace {

constexpr Row kRows[] = {
#include "ownwaits.inc"
};

const Row* first_of(uint32_t event) {
    return std::lower_bound(std::begin(kRows), std::end(kRows), event, [](const Row& r, uint32_t e) { return r.event < e; });
}
bool has(uint32_t event, Kind kind) {
    for (const Row* r = first_of(event); r != std::end(kRows) && r->event == event; ++r) {
        if (r->kind == kind) return true;
    }
    return false;
}

}  // namespace

const Row* rows(size_t* count) {
    *count = std::size(kRows);
    return kRows;
}

Kind at(uint32_t event, uint32_t line) {
    for (const Row* r = first_of(event); r != std::end(kRows) && r->event == event; ++r) {
        if (r->line == line) return r->kind;
    }
    return Kind::Shared;
}

bool as_phantom(uint32_t event, uint32_t who) { return another(who) && has(event, Kind::Phantom); }

void Doers::released(uint64_t script, uint32_t event, uint32_t who) {
    if (another(who) && has(event, Kind::Stays)) {
        who_[script] = {event, who};
    } else {
        who_.erase(script);
    }
}

uint32_t Doers::passed(uint64_t script, uint32_t event, uint32_t line) {
    const auto it = who_.find(script);
    if (it == who_.end()) return 0;
    if (it->second.event == event && at(event, line) == Kind::Stays) return it->second.who;
    who_.erase(it);
    return 0;
}

}  // namespace coop::waitrules
