// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "ownid.h"

#include "../addr.h"
#include "blockowners.h"
#include "game.h"
#include "log.h"
#include "peek.h"

namespace coop::ownid {

namespace {

using OwnIdFn = void*(uintptr_t, uint64_t*);  // both of the game's functions hand their second argument back
OwnIdFn* g_own_id = nullptr;

// CSSessionManager: its library, and the object that knows the blocks' owners, with the sizes of its two lists.
constexpr uintptr_t kLibrary = 0x60, kOwners = 0x30, kOwned = 0x10, kOurs = 0x28;

void* hk_own_id(uintptr_t users, uint64_t* out) {
    void* const r = g_own_id(users, out);
    if (*out != 0 || game::session_state() == game::kNoSession) return r;
    const uintptr_t session = peek::global(addr::kCSSessionManager);
    if (peek::ptr_at(session ? session + kLibrary : 0)) coop::at<OwnIdFn>(addr::kLibraryOwnId)(session + kLibrary, out);
    return r;
}

}  // namespace

Blocks blocks() {
    const uintptr_t session = peek::global(addr::kCSSessionManager), owners = peek::ptr_at(session ? session + kOwners : 0);
    return {peek::value<int>(owners ? owners + kOwned : 0, -1), peek::value<int>(owners ? owners + kOurs : 0, -1)};
}

bool install() {
    g_own_id = reinterpret_cast<OwnIdFn*>(addr::detour(addr::kOwnUserId, reinterpret_cast<void*>(&hk_own_id)));
    return g_own_id != nullptr;
}

void tick() {
    static double since = 0;  // since when we have stood in the session's world
    static bool told = false;
    const int state = game::session_state();
    const bool host = state == game::kHosting;
    if (!(host || state == game::kJoined) || game::on_trip() || !game::standing()) {
        since = 0;
        told = false;
        return;
    }
    if (!since) since = game::now();
    static bool many = false;
    if (!many && blocks().owned > static_cast<int>(blockowners::kGames)) {
        many = true;
        LOG_INFO("[coop] Game: %d blocks of the map have an owner, more than the game has room for by itself (%u)", blocks().owned, blockowners::kGames);
    }
    if (told || game::now() - since < 1.0) return;
    told = true;
    const Blocks b = blocks();
    if (b.owned > 0) {
        LOG_INFO("[coop] Game: %d blocks of the map have an owner, %d of them we", b.owned, b.ours);
    } else {
        LOG_ERROR("[coop] Game: no block of the map has an owner (%d, %d): %s", b.owned, b.ours,
                  host ? "nobody would run the enemies of our world" : "the host has told us none");
    }
}

}  // namespace coop::ownid
