// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "taken.h"

#include "../addr.h"
#include "flagstore.h"
#include "hook.h"
#include "log.h"
#include "ownworld.h"
#include "worldflags.h"

#include <cstdint>

namespace coop::taken {
namespace {

thread_local bool t_from_packet = false;  // kTakeLot runs because the host's game said so

// The roll of a lot asks first whether this kind of character may have it: by the game's data a white phantom gets nothing of
// 5,317 of the 5,592 treasures and rewards, nor of 261 special drops of enemies. They are not even laid out in a guest's
// game. A guest of ours is a player like the host, and has all of it.
bool __fastcall hk_lot_for(const void* lot, const int* type) {
    static constexpr int kPlayerAtHome = 0;
    using Fn = bool(__fastcall*)(const void*, const int*);
    return coop::at<std::remove_pointer_t<Fn>>(addr::kLotFor)(lot, ownworld::guest() ? &kPlayerAtHome : type);
}

// Then whether its flag is on: then there is nothing to have.
bool __fastcall hk_lot_taken(uintptr_t man, const uint32_t* flag, const void* name) {
    if (ownworld::guest()) return flagstore::taken(*flag);
    using Fn = bool(__fastcall*)(uintptr_t, const uint32_t*, const void*);
    return coop::at<std::remove_pointer_t<Fn>>(addr::kIsEventFlag)(man, flag, name);
}

// kTakeLot: "is this our own world?", before it marks what was taken.
bool __fastcall hk_own_world() {
    if (ownworld::guest() && !t_from_packet) return true;
    using Fn = bool(__fastcall*)();
    return coop::at<std::remove_pointer_t<Fn>>(addr::kOwnWorld)();
}

// In a fight at a sign the host is a visitor as well (signfight.h): the script that pays in there (Leda's sword, 20012146) would
// mark it in that person's world alone, which is gone a moment later.
void __fastcall hk_mark(uintptr_t man, const uint32_t* flag, uint8_t on, const void* name, uint8_t everyone, uint64_t a6,
                        uint64_t a7) {
    if ((ownworld::guest() || worldflags::host_in_there()) && on) {
        LOG_INFO("[world] Lot flag %u: taken by us, in our own world too", *flag);
        flagstore::mark_taken(*flag, name);
        return;
    }
    using Fn = void(__fastcall*)(uintptr_t, const uint32_t*, uint8_t, const void*, uint8_t, uint64_t, uint64_t);
    coop::at<std::remove_pointer_t<Fn>>(addr::kSetEventFlag)(man, flag, on, name, everyone, a6, a7);
}

void __fastcall hk_gone(uintptr_t man, uint32_t item, bool with_flag) {
    t_from_packet = true;
    using Fn = void(__fastcall*)(uintptr_t, uint32_t, bool);
    coop::at<std::remove_pointer_t<Fn>>(addr::kTakeLot)(man, item, with_flag);
    t_from_packet = false;
}

bool redirect(const addr::Site& site, const addr::Site& target, const void* fn) {
    if (addr::matches(site) && coop::redirect_call(site, target, fn)) return true;
    LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return false;
}

}  // namespace

bool install() {
    // The packet's first: with the others alone, what the host took would be marked as ours.
    const bool ok = redirect(addr::kTakeLotForAll, addr::kTakeLot, reinterpret_cast<const void*>(&hk_gone)) &&
                    redirect(addr::kLotForAsk1, addr::kLotFor, reinterpret_cast<const void*>(&hk_lot_for)) &&
                    redirect(addr::kLotForAsk2, addr::kLotFor, reinterpret_cast<const void*>(&hk_lot_for)) &&
                    redirect(addr::kLotTakenAsk1, addr::kIsEventFlag, reinterpret_cast<const void*>(&hk_lot_taken)) &&
                    redirect(addr::kLotTakenAsk2, addr::kIsEventFlag, reinterpret_cast<const void*>(&hk_lot_taken)) &&
                    redirect(addr::kTakeLotMark, addr::kSetEventFlag, reinterpret_cast<const void*>(&hk_mark)) &&
                    redirect(addr::kRewardMark, addr::kSetEventFlag, reinterpret_cast<const void*>(&hk_mark)) &&
                    redirect(addr::kTakeLotOwn1, addr::kOwnWorld, reinterpret_cast<const void*>(&hk_own_world)) &&
                    redirect(addr::kTakeLotOwn2, addr::kOwnWorld, reinterpret_cast<const void*>(&hk_own_world));
    if (ok) LOG_INFO("[world] What a guest takes is taken in its own world too: in");
    return ok;
}

}  // namespace coop::taken
