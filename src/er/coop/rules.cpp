// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: who is sent home, and when not (rules.h). Read in the game's code of 2.7.2.0 (er-port/map-sess.md section 6,
// session-design.md section 8); the names of the script functions are the game's own.
//
// The game's multiplayer scripts ask one question at every parting of the ways: what is my character? Type 0 is a player in
// their own world, a white phantom goes home after the boss, after a death and when the host falls. A co-op guest of ours
// has the phantom's type, and keeps it: the other games see it in every packet, and hits and teams depend on it. So the
// answer is changed at the calls that decide about going home, one by one (kAsk... in addresses.txt), and nowhere else.
// Answering "type 0" only while the four handlers run would not do: the end of a boss is six steps, each started by a timer
// of the one before, and a death is as many.
#include "rules.h"

#include "aimemory.h"
#include "arrivals.h"
#include "blossoms.h"
#include "bossbars.h"
#include "bossmusic.h"
#include "deaths.h"
#include "discovery.h"
#include "fightend.h"
#include "game.h"
#include "graceitem.h"
#include "guestshare.h"
#include "helpsigns.h"
#include "intruders.h"
#include "invaderside.h"
#include "late.h"
#include "leavings.h"
#include "log.h"
#include "mounts.h"
#include "parries.h"
#include "peek.h"
#include "rests.h"
#include "runearc.h"
#include "rulescmd.h"
#include "runnercmd.h"
#include "runners.h"
#include "samespot.h"
#include "scaling.h"
#include "session.h"
#include "severer.h"
#include "blockworlds.h"
#include "deadbook.h"
#include "signfight.h"
#include "summoned.h"
#include "team.h"
#include "unread.h"
#include "visible.h"

#include <intrin.h>

namespace coop::rules {

namespace {

State g_state;

// ---------------------------------------------------------------- what is my character?
bool ask(const addr::Site& site, uintptr_t proxy) { return coop::at<bool __fastcall(uintptr_t)>(site)(proxy); }

// "Is it type 0, a player in their own world?" At these calls a co-op guest is one: the boss's end with its banner, its runes
// and no way home; a death with the way back to the last grace; the message about another player's death.
// In the world of one of the story's people (signfight.h) nobody is (at_hosts): there the game's own answers hold.
bool __fastcall own_world_player(uintptr_t proxy) { return at_hosts() || ask(addr::kAskOwn, proxy); }
// The end of a boss fight asks in several steps, up to fifteen seconds after the victory. What began as a player's end goes on
// as one when the guest leaves meanwhile (fightend.h): there the answers hold until our own world stands.
constexpr uintptr_t kScriptBits = 0x88;  // of the scripts' proxy
bool guest_in_fight_end() { return coop::session::guest() && !coop::game::own_world() && !coop::game::persons_world(); }
bool __fastcall own_world_player_step(uintptr_t proxy) {
    if (!guest_in_fight_end()) return ask(addr::kAskOwn, proxy);
    return fightend::own_world_player(peek::value<uint32_t>(proxy + kScriptBits, 0));
}
// The first of the steps (BlockClear2) runs in every game that has the place loaded, for the living and the dead: there the
// boss counts as beaten.
bool __fastcall own_world_player_boss_beaten(uintptr_t proxy) {
    LOG_INFO("[coop] Rules: the game ends a boss fight");
    team::logic().boss_beaten();
    blossoms::boss_beaten();
    return guest_in_fight_end() || ask(addr::kAskOwn, proxy);
}
// The same end locks the session (nobody comes in any more) and kicks who is still arriving: the game ends the session eight
// seconds later. Ours goes on, so it stays open.
void __fastcall lock_session(uintptr_t proxy) {
    if (!together()) return coop::at<void __fastcall(uintptr_t)>(addr::kLockSession)(proxy);
    LOG_INFO("[coop] Rules: a boss's end would lock the session: it stays open");
}
// ... and here the game gives the boss's runes (GetBlockClearBonus, seven seconds later; one of the two calls runs).
bool __fastcall own_world_player_boss_paid(uintptr_t proxy) {
    team::logic().boss_paid();
    return own_world_player(proxy);
}
// "Is it a white phantom?" At these calls a co-op guest is none: no leaving motion, no goodbye, no reload home.
bool __fastcall white_phantom(uintptr_t proxy) { return !at_hosts() && ask(addr::kAskGuest, proxy); }
bool __fastcall white_phantom_step(uintptr_t proxy) {
    return guest_in_fight_end() ? fightend::white_phantom() : ask(addr::kAskGuest, proxy);
}
// "Are we two or more?" At our own death: the host's would send everybody home (event 4000).
bool __fastcall party_at_death(uintptr_t proxy) { return !together() && ask(addr::kAskParty, proxy); }

// ---------------------------------------------------------------- the leaves
// The scripts' own leave: eight seconds after a boss (BlockClear2_3Leave), three after one that was beaten alone
// (SoloBlockClear), out of a boss's area. Ours never goes through here: session.cpp calls the session's leave itself.
void(__fastcall* g_script_leave)() = nullptr;
void __fastcall hk_script_leave() {
    if (!together()) return g_script_leave();
    LOG_INFO("[coop] Rules: the game's scripts wanted to end the session (from eldenring.exe+%zX): it stays",
             reinterpret_cast<size_t>(_ReturnAddress()) - coop::image());
}

// The session is over, by our leave or the host's end: the game looks whether a way home has begun, and begins one if not.
using RoomGoneFn = void(__fastcall*)(uintptr_t script, uintptr_t proxy);
RoomGoneFn g_room_gone = nullptr;
void __fastcall hk_room_gone(uintptr_t script, uintptr_t proxy) {
    if (guest_in_fight_end()) {
        const uint32_t bits = peek::value<uint32_t>(proxy + kScriptBits, 0), then = fightend::session_over(bits, deaths::dying());
        if (then != bits && coop::write(proxy + kScriptBits, &then, sizeof(then))) {
            LOG_INFO("[coop] Rules: the session is over while a boss fight ends (the scripts' bits %X): the way home begins now", bits);
        }
    }
    g_room_gone(script, proxy);
}

using ScriptFn = void(__fastcall*)(uintptr_t script, uintptr_t proxy, const uint8_t* data);

// Event 4000: the host has died. The phantoms would fail their mission and go home. Our hosts do not send it.
ScriptFn g_host_dead = nullptr;
void __fastcall hk_host_dead(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    if (!together_as_guest() && !invaderside::here()) return g_host_dead(script, proxy, data);
    LOG_INFO("[coop] Rules: event 4000, the host died: nobody goes home");
    // The session's own note of it (packet 1D) would close the session at the next chance.
    if (const uintptr_t man = peek::global(addr::kCSSessionManager)) {
        const uint8_t no = 0;
        coop::write(man + 0x1F, &no, 1);
    }
}

// Events 4113 and 4112: another player has left the boss's area, or a boss's area is cleared. For a phantom both mean: home.
// The data's first byte is 1 when the event comes from another game. For an invader of ours they mean nothing at all, and to the
// host in a person's world (signfight.h) an event of the world outside means as little.
ScriptFn g_leave_area = nullptr, g_cleared_area = nullptr;
bool not_for_us(const uint8_t* data) {
    if (invaderside::here()) return true;
    const bool from_another = peek::value<uint8_t>(reinterpret_cast<uintptr_t>(data), 0) == 1;
    return from_another && together() && (g_state.guest || coop::game::persons_world());
}
void __fastcall hk_leave_area(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    if (!not_for_us(data)) return g_leave_area(script, proxy, data);
    LOG_INFO("[coop] Rules: event 4113, the host left the boss's area: we stay");
}
void __fastcall hk_cleared_area(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    if (!not_for_us(data)) return g_cleared_area(script, proxy, data);
    LOG_INFO("[coop] Rules: event 4112, a boss's area is cleared: we stay");
}

// ---------------------------------------------------------------- what leads out of a session
// The Finger Severer: our own leave, with the goodbye to the others. A guest goes home; a host, who comes here only by
// severer.cpp's answers, closes the world.
ScriptFn g_leave_item = nullptr;
void __fastcall hk_leave_item(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    if (!together()) return g_leave_item(script, proxy, data);
    LOG_INFO("[coop] Rules: the item that leaves the session was used: %s", g_state.guest ? "we go home" : "our world closes");
    coop::session::leave();
}
// An effect of the way back (stateInfo 23, 58EF90; not the Memory of Grace's, which is graceitem.cpp's): in a session the game
// tells the others that we leave (event 4063), and leaves; the leave is hk_script_leave's. What is left is the game's own way
// to the grace: a trip.
bool __fastcall tell_leave_by_item(uintptr_t proxy, uint32_t event, uint32_t a, uint32_t b) {
    if (!together()) {
        return coop::at<bool __fastcall(uintptr_t, uint32_t, uint32_t, uint32_t)>(addr::kScriptTell)(proxy, event, a, b);
    }
    LOG_INFO("[coop] Rules: an effect takes us back to the last grace: we go there, and stay in the session");
    return true;
}

// Each player's own game pays it a boss's runes (BlockClear2 puts them aside, GetBlockClearBonus gives them), but with
// others there a host gets only 75 percent of them and a guest 25. In our session everybody gets them all.
int(__fastcall* g_runes_for)(uintptr_t, float, bool) = nullptr;
int __fastcall hk_runes_for(uintptr_t player, float runes, bool boss) {
    const int game = g_runes_for(player, runes, boss);
    if (!boss || !g_state.active || g_state.invader) return game;
    int all = static_cast<int>(runes);
    if (runes - static_cast<float>(all) > 5e-6f) ++all;  // (rounded as the game does it)
    if (all != game) LOG_INFO("[coop] Rules: the boss's runes in full: %d (the game would give %d)", all, game);
    return all;
}

}  // namespace

State& state() { return g_state; }
bool together() { return g_state.active && !g_state.invader && !g_state.leaving && !g_state.closing; }
bool together_as_guest() { return together() && g_state.guest; }
bool at_hosts() { return together_as_guest() && !coop::game::persons_world(); }

bool redirect(const addr::Site& call, const addr::Site& target, const void* fn) {
    if (addr::matches(call) && coop::redirect_call(call, target, fn)) return true;
    LOG_ERROR("[coop] Rules: %s was not changed: %s", call.name,
              addr::matches(call) ? coop::last_error() : "the game's code there is not the expected one");
    return false;
}
bool detour(const addr::Site& site, void* hook, void** original) {
    *original = addr::detour(site, hook);
    if (*original) return true;
    LOG_ERROR("[coop] Rules: %s was not hooked: %s", site.name, coop::last_error());
    return false;
}
bool mid_hook(const addr::Site& site, coop::MidFn fn) {
    if (addr::mid_hook(site, fn)) return true;
    LOG_ERROR("[coop] Rules: %s was not hooked: %s", site.name, coop::last_error());
    return false;
}

int install() {
    int failed = 0;
    const addr::Site* const own[] = {&addr::kAskOwnField, &addr::kAskOwnDeath, &addr::kAskOwnTold, &addr::kAskOwnRunes};
    const addr::Site* const own_steps[] = {&addr::kAskOwnSteps, &addr::kAskOwnSteps2, &addr::kAskOwnDone};
    const addr::Site* const guest_steps[] = {&addr::kAskGuestLeave, &addr::kAskGuestSteps, &addr::kAskGuestTell, &addr::kAskGuestDone,
                                             &addr::kAskGuestMotion};
    for (const addr::Site* s : own) failed += !redirect(*s, addr::kAskOwn, reinterpret_cast<const void*>(&own_world_player));
    for (const addr::Site* s : own_steps) failed += !redirect(*s, addr::kAskOwn, reinterpret_cast<const void*>(&own_world_player_step));
    for (const addr::Site* s : guest_steps) failed += !redirect(*s, addr::kAskGuest, reinterpret_cast<const void*>(&white_phantom_step));
    failed += !redirect(addr::kAskGuestDeath, addr::kAskGuest, reinterpret_cast<const void*>(&white_phantom));
    failed += !redirect(addr::kAskOwnBanner, addr::kAskOwn, reinterpret_cast<const void*>(&own_world_player_boss_beaten));
    failed += !redirect(addr::kAskOwnBonus, addr::kAskOwn, reinterpret_cast<const void*>(&own_world_player_boss_paid));
    failed += !redirect(addr::kAskOwnBonus2, addr::kAskOwn, reinterpret_cast<const void*>(&own_world_player_boss_paid));
    failed += !redirect(addr::kBossLocksSession, addr::kLockSession, reinterpret_cast<const void*>(&lock_session));
    failed += !redirect(addr::kAskPartyDeath, addr::kAskParty, reinterpret_cast<const void*>(&party_at_death));
    failed += !redirect(addr::kAskReviveTell, addr::kScriptTell, reinterpret_cast<const void*>(&tell_leave_by_item));

    failed += !detour(addr::kScriptLeave, reinterpret_cast<void*>(&hk_script_leave), reinterpret_cast<void**>(&g_script_leave));
    failed += !detour(addr::kRoomGone, reinterpret_cast<void*>(&hk_room_gone), reinterpret_cast<void**>(&g_room_gone));
    failed += !detour(addr::kHostDead, reinterpret_cast<void*>(&hk_host_dead), reinterpret_cast<void**>(&g_host_dead));
    failed += !detour(addr::kHostLeaveArea, reinterpret_cast<void*>(&hk_leave_area), reinterpret_cast<void**>(&g_leave_area));
    failed += !detour(addr::kClearedBossArea, reinterpret_cast<void*>(&hk_cleared_area),
                      reinterpret_cast<void**>(&g_cleared_area));
    failed += !detour(addr::kOnLeaveMagic, reinterpret_cast<void*>(&hk_leave_item), reinterpret_cast<void**>(&g_leave_item));
    failed += !detour(addr::kRunesFor, reinterpret_cast<void*>(&hk_runes_for), reinterpret_cast<void**>(&g_runes_for));
    failed += deaths::install();
    failed += rests::install();
    failed += unread::install();
    failed += scaling::install();
    failed += severer::install();
    failed += !discovery::install();
    failed += invaderside::install();
    failed += graceitem::install();
    failed += blockworlds::install();
    failed += deadbook::install();
    failed += signfight::install();
    failed += summoned::install();
    failed += helpsigns::install();
    failed += intruders::install();
    failed += guestshare::install();
    failed += !parries::install();
    failed += !arrivals::install();
    samespot::install();
    team::install();
    mounts::install();
    aimemory::install();
    runners::install();
    runnercmd::install();  // diagnostics builds
    runearc::install();
    bossmusic::install();
    bossbars::install();
    if (!failed) LOG_INFO("[coop] Rules: deaths, boss fights, rests and the way home are the co-op's");
    return failed;
}

void tick() {
    rulescmd::tick();
    team::tick();
    scaling::tick();
    discovery::tick();
    visible::tick();
    mounts::tick();
    aimemory::tick();
    runners::tick();
    arrivals::tick();
    late::tick();
    unread::tick();
    parries::tick();
    samespot::tick();
    leavings::tick();
    invaderside::tick();
    graceitem::tick();
    runearc::tick();
    bossmusic::tick();
    bossbars::tick();
    summoned::tick();
    helpsigns::tick();
    intruders::tick();
    signfight::tick();
}
void set_guest_world_events(bool) {}

}  // namespace coop::rules
