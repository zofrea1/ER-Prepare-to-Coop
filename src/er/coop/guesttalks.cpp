// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "guesttalks.h"

#include "../addr.h"
#include "flagstore.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "ownworld.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "takehome.h"
#include "talkrules.h"

namespace coop::guesttalks {
namespace {

using ItemTakeFn = void __fastcall(uint32_t kind, uint32_t thing, int count);
constexpr uint32_t kThing = 0x0FFFFFFF;

talkrules::Purse g_purse;
talkrules::Settled g_settled;

// "Am I a client": rdi the talk's environment, r12b the answer. A co-op guest hears no. (A grace and seven others ask "is multiplayer in
// progress" as well: mapscreen.cpp and rests.cpp.)
void on_client(coop::Regs& r) {
    uint32_t talk = 0;
    if (!rules::together_as_guest() || !coop::read32(r.rdi + 0x10, &talk) || !talkrules::open_to_guests(talk)) return;
    r.r12 &= ~static_cast<uintptr_t>(0xFF);
    coop::jump(r, coop::va(addr::kTalkIsClient) + addr::kTalkIsClient.size);
}

// A talk gives the player so many of a thing, or takes them (less than 0).
void __fastcall hk_takes(uint32_t kind, uint32_t thing, int count) {
    if (count < 0 && ownworld::guest()) {
        const uint32_t talk = flagstore::talk_at_work(), item = kind | (thing & kThing);
        if (!takehome::pays(talk, item)) {
            g_purse.keep(item, -count);
            LOG_INFO("[world] Talk t%09u has what it wants (%u, kind %u, %d of it), and it stays in our bag: it would be lost at home", talk,
                     thing, kind >> 28, -count);
            return;
        }
        LOG_INFO("[world] Talk t%09u takes %u, kind %u, %d of it", talk, thing, kind >> 28, -count);
    }
    coop::at<ItemTakeFn>(addr::kItemTake)(kind, thing, count);
}

// A talk script asks how many of a thing the player has: r12d, [rsp+58h] the thing with its kind, ebx not 0 for the chest.
void on_counts(coop::Regs& r) {
    if (g_purse.empty() || !ownworld::guest() || static_cast<uint32_t>(r.rbx)) return;
    uint32_t item = 0;
    if (!coop::read32(r.rsp + 0x58, &item)) return;
    r.r12 = static_cast<uint32_t>(g_purse.left(item, static_cast<int>(static_cast<uint32_t>(r.r12))));
}

void part_begin(coop::session::Role, uint32_t) {
    g_purse.clear();
    g_settled.clear();
}

}  // namespace

bool install() {
    if (!addr::matches(addr::kTalkTakesCall) ||
        !coop::redirect_call(addr::kTalkTakesCall, addr::kItemTake, reinterpret_cast<const void*>(&hk_takes)) ||
        !addr::mid_hook(addr::kTalkCounts, &on_counts) || !addr::mid_hook(addr::kTalkIsClient, &on_client)) {
        LOG_ERROR("[world] HOOK NOT IN: the guests' talks (what one takes, what it hears of our bag, or whether we may talk): %s", coop::last_error());
        return false;
    }
    coop::session::Part part;
    part.name = "a guest's talks";
    part.begin = &part_begin;
    coop::session::add_part(part);
    LOG_INFO("[world] The talks are open to guests, and what they take counts at home too: in");
    return true;
}

void another(uint32_t talk, uint32_t flag) { g_settled.another(talk, flag, coop::game::now()); }
bool ends(uint32_t talk) { return g_settled.ends(talk, coop::game::now()); }

}  // namespace coop::guesttalks
