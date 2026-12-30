// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// System > Quit Game in a Prepare to Co-op session (menuquit.h). The game's own question is asked first in each of the
// five places; only its "yes, in multiplayer" becomes "no", and only for a host alone in an open world.
#include "menuquit.h"

#include "../addr.h"
#include "hook.h"
#include "log.h"
#include "session.h"

#include <atomic>

namespace coop::menuquit {
namespace {

using CanFn = bool(__fastcall*)();
using AskFn = bool(__fastcall*)(void* party);
CanFn g_game_can = nullptr;     // kQuitGameCan's own code
CanFn g_desktop_can = nullptr;  // kQuitDesktopCan's
CanFn g_grey = nullptr;         // kQuitGrey's
std::atomic<int> g_answered{0};
int g_said = 0;  // what the log last said (the game's thread): 1 open, we host and are alone; 2 grey by the game's rule

// The game's answer to "in multiplayer?", and ours in its place.
bool multiplayer(bool game) {
    if (!game) {
        g_said = 0;
        return false;
    }
    const bool ours = session::in_session() && !session::with_others();
    if (ours) g_answered.fetch_add(1, std::memory_order_relaxed);
    if (g_said != (ours ? 1 : 2)) {
        g_said = ours ? 1 : 2;
        LOG_INFO(ours ? "[coop] System > Quit Game: open, nobody else is in our world"
                      : "[coop] System > Quit Game: grey by the game's rule, in multiplayer");
    }
    return !ours;
}

bool __fastcall hk_game_can() { return !multiplayer(!g_game_can()); }
bool __fastcall hk_desktop_can() { return !multiplayer(!g_desktop_can()); }
bool __fastcall hk_grey() { return multiplayer(g_grey()); }

bool pressed(void* party, const char* item) {
    const bool game = coop::at<bool __fastcall(void*)>(addr::kPartyOrGuests)(party);
    const bool said = multiplayer(game);
    if (game && !said) LOG_INFO("[coop] System > %s was chosen in our session: the game asks its question", item);
    return said;
}
bool __fastcall ask_game(void* party) { return pressed(party, "Quit Game"); }
bool __fastcall ask_desktop(void* party) { return pressed(party, "Return to Desktop"); }

bool detour(const addr::Site& site, CanFn hook, CanFn* own) {
    *own = reinterpret_cast<CanFn>(addr::detour(site, reinterpret_cast<void*>(hook)));
    if (*own) return true;
    LOG_ERROR("[coop] System > Quit Game: %s was not hooked: %s", site.name, coop::last_error());
    return false;
}
bool redirect(const addr::Site& call, AskFn fn) {
    if (coop::redirect_call(call, addr::kPartyOrGuests, reinterpret_cast<const void*>(fn))) return true;
    LOG_ERROR("[coop] System > Quit Game: %s was not changed: %s", call.name, coop::last_error());
    return false;
}

}  // namespace

bool install() {
    // All or none: an item that looks open but does nothing when it is chosen would be worse than the game's rule.
    for (const addr::Site* site : {&addr::kQuitGameGo, &addr::kQuitDesktopGo, &addr::kQuitGameCan,
                                   &addr::kQuitDesktopCan, &addr::kQuitGrey}) {
        if (addr::matches(*site)) continue;
        LOG_ERROR("[coop] System > Quit Game keeps the game's rule: the code at %s is not the expected one", site->name);
        return false;
    }
    // The press first and the grey last, so that a failure on the way leaves the items grey.
    if (!redirect(addr::kQuitGameGo, &ask_game) || !redirect(addr::kQuitDesktopGo, &ask_desktop) ||
        !detour(addr::kQuitGameCan, &hk_game_can, &g_game_can) ||
        !detour(addr::kQuitDesktopCan, &hk_desktop_can, &g_desktop_can) || !detour(addr::kQuitGrey, &hk_grey, &g_grey)) {
        return false;
    }
    LOG_INFO("[coop] System > Quit Game: both items are open to a host whose open world has nobody else in it");
    return true;
}

int answered() { return g_answered.load(std::memory_order_relaxed); }

}  // namespace coop::menuquit
