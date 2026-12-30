// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// See guestshare.h. Read in 2.7.2.0's code, NOT seen in the game yet.
#include "guestshare.h"

#include "game.h"
#include "log.h"
#include "ownworld.h"
#include "peek.h"
#include "rules.h"

namespace coop::guestshare {
namespace {

// (rules::together() begins with the arrival; the first load into the host's world is before that.)
Who who() {
    const rules::State& s = rules::state();
    return {ownworld::guest(), s.active && s.host, game::persons_world()};
}

bool __fastcall flasks_of_visitor(uintptr_t party) {
    const bool game = coop::at<bool __fastcall(uintptr_t)>(addr::kPartyAway)(party);
    const bool half = half_of_flasks(who(), game);
    if (game) LOG_INFO("[coop] Flasks after this load: %s", half ? "the game's half, for a visitor" : "all of them, as at home");
    return half;
}

// The bag's lists of key things: the own one, the one that counts, and where that one has its number.
constexpr uintptr_t kOwnKeys = 0x160 + 0x18, kKeys = 0x160 + 0x48, kKeysNumber = 0x160 + 0x50;

bool __fastcall keys_for_visit(uintptr_t bag, bool visit) {
    if (!own_keys(who())) return coop::at<bool __fastcall(uintptr_t, bool)>(addr::kKeysForVisit)(bag, visit);
    const bool done = coop::at<bool __fastcall(uintptr_t)>(addr::kKeysOwn)(bag);
    const uintptr_t own = peek::ptr_at(bag + kOwnKeys);
    if (!own || peek::ptr_at(bag + kKeys) != own) {
        LOG_ERROR("[coop] Key things: the bag's own list does NOT count in this visit: what is got now would be lost");
    } else {
        LOG_INFO("[coop] Key things: our own list counts in this visit, with %d in it", peek::value<int>(peek::ptr_at(bag + kKeysNumber), -1));
    }
    return done;
}

using ChargesFn = void(__fastcall)(int* red, int* blue, int row, const int* type, const uint8_t* kind, const int* joined, bool, bool);
void __fastcall charges_for_enemy(int* red, int* blue, int row, const int* type, const uint8_t* kind, const int* joined, bool a, bool b) {
    const auto game = coop::at<ChargesFn>(addr::kFlaskCharges);
    game(red, blue, row, type, kind, joined, a, b);
    const Who w = who();
    if (!as_host(w)) return;
    const int hosts_type = 0;
    int hosts_red = 0, hosts_blue = 0;
    game(&hosts_red, &hosts_blue, row, &hosts_type, kind, joined, a, b);
    *red = charges(w, *red, hosts_red);
    *blue = charges(w, *blue, hosts_blue);
}

int(__fastcall* g_pay_row)(uint8_t kind, bool host) = nullptr;
int __fastcall hk_pay_row(uint8_t kind, bool host) {
    return paid_as_host(who(), kind) ? g_pay_row(0, true) : g_pay_row(kind, host);
}

}  // namespace

int install() {
    int failed = 0;
    failed += !rules::redirect(addr::kAskKeysForVisit, addr::kKeysForVisit, reinterpret_cast<const void*>(&keys_for_visit));
    failed += !rules::redirect(addr::kFlaskShare, addr::kPartyAway, reinterpret_cast<const void*>(&flasks_of_visitor));
    failed += !rules::redirect(addr::kChargesOfOne, addr::kFlaskCharges, reinterpret_cast<const void*>(&charges_for_enemy));
    failed += !rules::redirect(addr::kChargesOfGroup, addr::kFlaskCharges, reinterpret_cast<const void*>(&charges_for_enemy));
    failed += !rules::detour(addr::kKillPayRow, reinterpret_cast<void*>(&hk_pay_row), reinterpret_cast<void**>(&g_pay_row));
    return failed;
}

}  // namespace coop::guestshare
