// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "gifts.h"

#include <algorithm>
#include <iterator>

namespace coop::gifts {
namespace {

struct Mark {
    uint32_t gesture, flag;
};
struct Sides {
    uint32_t ours;              // two flags of ours, this and the next: that the one side is shut, or the other
    uint32_t one[3], other[3];  // the marks of the two sides' rewards; 0: no more
};
#include "gifts.inc"

constexpr uint32_t kGameShuts = 400174;  // Alexander's end puts the other side's mark on by itself (13003711)

uint32_t ours(uint32_t row, int side) { return kSides[row].ours + static_cast<uint32_t>(side); }
const auto& marks_of(uint32_t row, int side) {
    if (side) return kSides[row].other;
    return kSides[row].one;
}
bool any_on(uint32_t row, int side, bool (*on)(uint32_t)) {
    const auto& marks = marks_of(row, side);
    return std::any_of(std::begin(marks), std::end(marks), [on](uint32_t m) { return m && on(m); });
}
bool is_shut(uint32_t row, int side, bool (*on)(uint32_t)) {
    if (!any_on(row, 1 - side, on)) return false;  // our flag is an older journey's
    // Alexander: the game itself puts his other mark on, but for a player whose first one is on by us.
    return on(ours(row, side)) || (side == 1 && kSides[row].one[0] == kGameShuts && !on(ours(row, 0)));
}
bool has_of(uint32_t row, int side, bool (*on)(uint32_t)) { return any_on(row, side, on) && !is_shut(row, side, on); }
bool is_of(const std::vector<uint32_t>& marks, uint32_t row, int side) {
    const auto& of = marks_of(row, side);
    return std::any_of(std::begin(of), std::end(of), [&marks](uint32_t m) { return m && std::count(marks.begin(), marks.end(), m); });
}

}  // namespace

bool told(uint32_t event) { return std::binary_search(std::begin(kTold), std::end(kTold), event); }

uint32_t gesture_mark(uint32_t gesture) {
    const auto* const at = std::lower_bound(std::begin(kMarks), std::end(kMarks), gesture,
                                            [](const Mark& m, uint32_t g) { return m.gesture < g; });
    return at != std::end(kMarks) && at->gesture == gesture ? at->flag : 0;
}

bool fought(uint32_t mark, uint32_t* other) {
    constexpr uint32_t kWith = 7610, kAgainst = 7611;
    *other = mark == kWith ? kAgainst : kWith;
    return mark == kWith || mark == kAgainst;
}

bool shut(const std::vector<uint32_t>& marks, bool (*on)(uint32_t mark)) {
    for (uint32_t i = 0; i < std::size(kSides); ++i) {
        for (const int side : {0, 1}) {
            if (is_of(marks, i, side) && is_shut(i, side, on)) return true;
        }
    }
    return false;
}

bool other_side(const std::vector<uint32_t>& marks, bool (*on)(uint32_t mark)) {
    for (uint32_t i = 0; i < std::size(kSides); ++i) {
        for (const int side : {0, 1}) {
            if (is_of(marks, i, side) && (is_shut(i, side, on) || (has_of(i, 1 - side, on) && !has_of(i, side, on)))) return true;
        }
    }
    return false;
}

std::vector<Shut> to_shut(bool (*on)(uint32_t mark)) {
    std::vector<Shut> out;
    for (uint32_t i = 0; i < std::size(kSides); ++i) {
        for (const int side : {0, 1}) {
            if (!has_of(i, side, on) || has_of(i, 1 - side, on) || is_shut(i, 1 - side, on)) continue;
            if (on(ours(i, side))) out.push_back({ours(i, side), false});  // of an older journey
            out.push_back({ours(i, 1 - side), true});
            for (const uint32_t m : marks_of(i, 1 - side)) {
                if (m && !on(m) && !std::count(std::begin(kLeftAlone), std::end(kLeftAlone), m)) out.push_back({m, true});
            }
            break;
        }
    }
    return out;
}

bool Owed::add(const Gift& gift) {
    const auto same = [&gift](const Gift& g) { return g.kind == gift.kind && g.id == gift.id; };
    if (!gift.id || std::any_of(list_.begin(), list_.end(), same)) return false;
    list_.push_back(gift);
    return true;
}

Owed::Step Owed::step(Game& game) {
    if (list_.empty() || !game.stands()) return {};
    const Gift gift = list_.front();
    list_.erase(list_.begin());
    if (game.has(gift)) return {Done::Had, gift};
    if (game.excluded(gift)) return {Done::Excluded, gift};
    game.give(gift);
    return {game.has(gift) ? Done::Given : Done::Failed, gift};
}

}  // namespace coop::gifts
