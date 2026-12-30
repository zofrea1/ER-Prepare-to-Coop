// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// How a co-op guest is drawn (look.h). Both hooks are single calls, and both run wherever the game updates characters or
// the screen, possibly on several threads at once: they only read what they are given.
#include "look.h"

#include "../addr.h"
#include "hook.h"

#include "log.h"
#include "once.h"

#include <cstddef>
#include <cstdint>

namespace coop::look {

namespace {

// What the game hands around as a character's role: the row's number and the row.
struct Role {
    int32_t id;
    int32_t pad;
    const uint8_t* row;
};
static_assert(offsetof(Role, row) == 8);

// The last question of a character's colour (CS::ChrIns, vtable +4D0h), after an effect's colour and an NPC's own have been
// asked. The host's row answers -1: no colour. A guest of ours gets the host's answer.
int32_t __fastcall colour_of_role(const Role* role, uint32_t rank) {
    if (cooperator_row(role->id)) {
        LOG_FIRST("[coop] A co-op guest is drawn in their own colours (the game's row %d)", role->id);
        return -1;
    }
    return coop::at<int32_t __fastcall(const Role*, uint32_t)>(addr::kRoleColour)(role, rank);
}

// The title over a name. The game's own function makes an empty line when it is given no character.
void* __fastcall title_of(void* out, uintptr_t chr) {
    if (chr && no_title(*reinterpret_cast<const int32_t*>(chr + 0x68))) {
        // (+118h: is it a player? An NPC of these types may have a title of its own.)
        const uintptr_t vtable = *reinterpret_cast<const uintptr_t*>(chr);
        if (reinterpret_cast<bool(__fastcall*)(uintptr_t)>(*reinterpret_cast<const uintptr_t*>(vtable + 0x118))(chr)) {
            LOG_FIRST("[coop] A player's name is shown without its title");
            chr = 0;
        }
    }
    return coop::at<void* __fastcall(void*, uintptr_t)>(addr::kRoleTitle)(out, chr);
}

bool redirect(const addr::Site& call, const addr::Site& target, const void* fn) {
    if (addr::matches(call) && coop::redirect_call(call, target, fn)) return true;
    LOG_ERROR("[coop] The guests' look: %s (eldenring.exe+%X) is not the expected game code", call.name, static_cast<unsigned>(call.rva));
    return false;
}

}  // namespace

void install() {
    if (kGuestsOwnColours) {
        const bool in = redirect(addr::kRoleColourCall, addr::kRoleColour, reinterpret_cast<const void*>(&colour_of_role));
        LOG_INFO("[coop] Co-op guests are to be drawn %s", in ? "in their own colours" : "golden, as in the game");
    }
    if (kNameAlone) {
        const bool head = redirect(addr::kRoleTitleHead, addr::kRoleTitle, reinterpret_cast<const void*>(&title_of));
        const bool bar = redirect(addr::kRoleTitleBar, addr::kRoleTitle, reinterpret_cast<const void*>(&title_of));
        if (head && bar) LOG_INFO("[coop] Over a player's head the name is to stand alone");
    }
}

}  // namespace coop::look
