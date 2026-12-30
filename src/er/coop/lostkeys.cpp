// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "lostkeys.h"

#include "flagstore.h"
#include "freelists.h"
#include "game.h"
#include "gifts.h"
#include "handout.h"
#include "items.h"
#include "lang.h"
#include "log.h"
#include "peek.h"
#include "session.h"
#include "text.h"

#include <algorithm>

namespace coop::lostkeys {
namespace {

#include "lostkeys.inc"

constexpr double kEvery = 0.5;   // seconds between two looks
constexpr double kSettle = 3.0;  // the player stands that long first: what came home with them is given before
constexpr size_t kAtOnce = 8;    // things in one of the game's pop-ups; it takes ten

double g_next = 0, g_stands_since = -1;
std::wstring g_who;         // whose look it is
int g_given = 0;            // in it
int g_before = 0;           // that were lost before the last gift: it must have become fewer
bool g_stopped = false;     // nothing more for this character in this run of the game

class OurGame final : public Game {
public:
    bool on(uint32_t flag) override { return flagstore::taken(flag) && !gifts::shut({flag}, &flagstore::taken); }
    int here(uint32_t goods) override {
        int box = 0;
        return items::count(static_cast<int32_t>(goods), &box) + box;
    }
    bool gives(uint32_t lot, uint8_t table, uint32_t goods) override {
        constexpr uintptr_t kThings = 0, kKinds = 0x20;  // ItemLotParam: eight of each
        constexpr int32_t kGoods = 1;
        struct {
            uint32_t id = 0xFFFFFFFF, kind = 0;
            uintptr_t row = 0;
        } at;
        // (the game counts its tables from 0, and has no row for a number that it does not know: 5585C0, D3F3C0)
        const handout::Table games = table == kMapLot ? handout::Table::Map : handout::Table::Enemy;
        coop::at<void* __fastcall(void*, uint32_t, uint8_t, int)>(addr::kLotRow)(&at, lot, static_cast<uint8_t>(games), -1);
        for (uintptr_t i = 0; at.row && i < 8; ++i) {
            if (peek::value<uint32_t>(at.row + kThings + 4 * i, 0) == goods && peek::value(at.row + kKinds + 4 * i, 0) == kGoods) return true;
        }
        return false;
    }
};

bool at_home() {
    return !freeplay::lists_are_aside() && !session::guest() && !session::invader() && flagstore::visiting() == 0 && !game::persons_world() && handout::can_take() &&
           !handout::waits();
}

std::string list(const std::vector<Lost>& things) {
    std::string s;
    for (const Lost& l : things) s += (s.empty() ? "" : ", ") + std::to_string(l.goods) + (l.number > 1 ? " x" + std::to_string(l.number) : "");
    return s;
}
void say_used(Game& game) {
    std::string s;
    for (const Used& u : used_up(game)) {
        s += (s.empty() ? "" : ", ") + std::to_string(u.goods) + ": " + std::to_string(u.got) + " got, " + std::to_string(u.here) + " here";
    }
    if (!s.empty()) LOG_INFO("[world] Key things that are used up (which of them a visit lost nobody can tell): %s", s.c_str());
}

void look(Game& game) {
    const std::vector<Lost> things = all_lost(game);
    if (things.empty()) {
        say_used(game);
        LOG_INFO("[world] Key things: looked for what a visit had lost: %d came back", g_given);
        if (g_given) text::show(TR(L"What you lost on earlier visits is back in your inventory"));
        flagstore::mark_taken(kLooked, nullptr);
        g_stopped = true;
        return;
    }
    int number = 0;
    for (const Lost& l : things) number += l.number;
    if (g_before && number >= g_before) {
        LOG_ERROR("[world] Key things: what was given did not reach the bag; still lost: %s", list(things).c_str());
        g_stopped = true;
        return;
    }
    if (!lots_are_the_games(game)) {
        LOG_INFO("[world] Key things: another mod has changed the item lots, so nobody can tell what a visit has lost. Not given: %s",
                 list(things).c_str());
        g_stopped = true;
        return;
    }
    std::vector<Lost> now(things.begin(), things.begin() + std::min(things.size(), kAtOnce));
    std::vector<items::Thing> give;
    for (const Lost& l : now) give.push_back({static_cast<int32_t>(l.goods), l.number});
    if (!items::give(give)) {
        LOG_INFO("[world] Key things: the bag has no room for what a visit has lost: %s", list(now).c_str());
        g_stopped = true;  // until the next start
        return;
    }
    g_before = number;
    for (const Lost& l : now) g_given += l.number;
    LOG_INFO("[world] Key things that a visit had lost, back in the bag: %s", list(now).c_str());
}

}  // namespace

int lost(const Thing& t, const Flag* flags, Game& game) {
    const Flag* const gone = flags + t.first + t.marks;
    if (std::any_of(gone, gone + t.gone, [&game](const Flag& f) { return game.on(f.flag); })) return 0;
    const auto got = std::count_if(flags + t.first, gone, [&game](const Flag& f) { return game.on(f.flag); });
    return got ? std::max(0, std::min<int>(static_cast<int>(got), t.most) - game.here(t.goods)) : 0;
}

bool lots_are_the_games(Game& game) {
    return std::all_of(std::begin(kSure), std::end(kSure), [&game](const Thing& t) {
        return std::all_of(kFlags + t.first, kFlags + t.first + t.marks,
                           [&](const Flag& f) { return !f.table || game.gives(f.lot, f.table, t.goods); });
    });
}

std::vector<Lost> all_lost(Game& game) {
    std::vector<Lost> out;
    for (const Thing& t : kSure) {
        if (const int n = lost(t, kFlags, game)) out.push_back({t.goods, n});
    }
    return out;
}

std::vector<Used> used_up(Game& game) {
    std::vector<Used> out;
    for (const Thing& t : kUsedUp) {
        const Flag* const first = kFlags + t.first;
        const auto got = static_cast<int>(std::count_if(first, first + t.marks, [&game](const Flag& f) { return game.on(f.flag); }));
        const int here = got ? game.here(t.goods) : 0;
        if (got > here) out.push_back({t.goods, got, here});
    }
    return out;
}

void tick() {
    const double now = game::now();
    if (now < g_next) return;
    g_next = now + kEvery;
    if (!at_home()) {
        g_stands_since = -1;
        return;
    }
    if (g_stands_since < 0) g_stands_since = now;
    if (now - g_stands_since < kSettle) return;
    if (const std::wstring who = game::own_character(); who != g_who) {
        g_who = who;
        g_given = g_before = 0;
        g_stopped = false;
    }
    if (g_stopped || flagstore::taken(kLooked)) return;
    OurGame ours;
    look(ours);
}

void command(const std::vector<std::string>& words) {
    if (words.size() == 2 && words[1] == "again") {
        flagstore::mark_taken(kLooked, nullptr, false);
        g_who.clear();
        LOG_INFO("[cmd] lostkeys: this character is looked at once more, standing at home");
        return;
    }
    OurGame ours;
    const std::vector<Lost> things = all_lost(ours);
    LOG_INFO("[cmd] lostkeys: %s; lost: %s; the item lots are %s", flagstore::taken(kLooked) ? "looked at already" : "not looked at yet",
             things.empty() ? "nothing" : list(things).c_str(), lots_are_the_games(ours) ? "the game's" : "CHANGED");
    say_used(ours);
}

}  // namespace coop::lostkeys
