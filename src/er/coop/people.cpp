// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// See people.h. Read in 2.7.2.0's code and data.
#include "people.h"

#include "game.h"
#include "hook.h"
#include "log.h"
#include "once.h"
#include "ownworld.h"
#include "peek.h"
#include "rules.h"
#include "session.h"

namespace coop::people {

namespace {

constexpr uintptr_t kType = 0x68, kTeam = 0x6C;  // of a character

// Asked in the constructors of the map's characters, and nowhere else. From the host's welcome on a guest is at home here:
// that is before the load that makes the people of the host's world.
bool __fastcall hk_away(uintptr_t world) {
    if (ownworld::guest() && !game::persons_world()) {
        LOG_FIRST("[coop] The world's people: one of the host's world is made for us as at home");
        return false;
    }
    return coop::at<bool __fastcall(uintptr_t)>(addr::kAwayFromHome)(world);
}

// The game gives a player's character its team with its type (3F7840), at each load and at the way in. It is put right here
// a frame later: the only two other places that write it are a script's and a copy's.
void put_on_hosts_side(uintptr_t chr, bool own) {
    const int32_t type = peek::value<int32_t>(chr + kType, -1);
    const uint8_t team = peek::value<uint8_t>(chr + kTeam, 0);
    const uint8_t want = team_for(type, team, false);
    if (want == team || !coop::write(chr + kTeam, &want, sizeof(want))) return;
    LOG_INFO("[coop] The world's people: %s character stands on the host's side now", own ? "our" : "a guest's");
}

}  // namespace

void install() {
    const auto in = [](const addr::Site& call) {
        if (addr::matches(call) && coop::redirect_call(call, addr::kAwayFromHome, reinterpret_cast<const void*>(&hk_away))) return true;
        LOG_ERROR("[coop] The world's people: %s (eldenring.exe+%X) is not the expected game code", call.name, static_cast<unsigned>(call.rva));
        return false;
    };
    const bool made = in(addr::kPersonMade), human = in(addr::kPersonMadeHuman);
    if (made && human) LOG_INFO("[coop] The people of the host's world are to be people for a co-op guest, not ghosts");
}

void tick() {
    // In every co-op player's game: whether a blow counts is asked in the striker's and in the one's who is struck, and whom
    // an enemy goes for in the game that runs it.
    if (!rules::together() || game::persons_world()) return;
    if (const uintptr_t own = peek::player()) put_on_hosts_side(own, true);
    for (const session::PeerInfo& p : session::peers()) {
        if (p.invader) continue;
        if (const uintptr_t chr = game::player_of(p.id)) put_on_hosts_side(chr, false);
    }
}

}  // namespace coop::people
