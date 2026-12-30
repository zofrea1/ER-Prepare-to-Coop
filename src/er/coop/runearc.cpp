// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "runearc.h"

#include "game.h"
#include "goodsrow.h"
#include "log.h"
#include "rules.h"
#include "sessionpart.h"

#include <atomic>

namespace coop::runearc {
namespace {

constexpr int kArcs[] = {190, 2002120, 2002130};  // EquipParamGoods: the arc, and the two Irises, which light a Great Rune too
constexpr int kFriend = 1;     // a character's type: a white phantom, as what our guests are here

bool g_in = false;
std::atomic<bool> g_session{false};  // a session of ours is up, or we are on the way into one
double g_next = 0;

bool games_answer(const int* type) { return coop::at<bool __fastcall(const int*)>(addr::kTypeIsLive)(type); }
bool __fastcall is_live(const int* type) { return games_answer(type) || (g_session && *type == kFriend); }
// Whoever falls in a fight that began at a sign (signfight.h) keeps the Rune Arc, as the game has it for a player alone there.
bool __fastcall loses_it(const int* type) { return coop::game::persons_world() ? games_answer(type) : is_live(type); }

void on_begin(coop::session::Role, uint32_t) { g_session = true; }
void on_end() { g_session = false; }

}  // namespace

void install() {
    // (the loss at death first: never a rune that lights and cannot go out)
    if (!coop::rules::redirect(addr::kAskRuneLost, addr::kTypeIsLive, reinterpret_cast<const void*>(&loses_it)) ||
        !coop::rules::redirect(addr::kAskRuneLit, addr::kTypeIsLive, reinterpret_cast<const void*>(&is_live))) {
        LOG_ERROR("[coop] Rune Arc: guests stay without their Great Runes");
        return;
    }
    coop::session::Part part;
    part.name = "Great Runes";
    part.invaders = true;  // (an invader's game shows the guests' runes, too)
    part.begin = &on_begin;
    part.end = &on_end;
    coop::session::add_part(part);
    g_in = true;
}

void tick() {
    if (!g_in || !g_session || !coop::game::in_game()) return;
    const double now = coop::game::now();
    if (now < g_next) return;
    g_next = now + 1.0;
    for (const int id : kArcs) {
        if (!coop::goodsrow::allow(coop::goodsrow::row_of(id), coop::goodsrow::kByGuest)) continue;
        LOG_INFO("[coop] Rune Arc: a guest can use the item %d in our session", id);
    }
}

}  // namespace coop::runearc
