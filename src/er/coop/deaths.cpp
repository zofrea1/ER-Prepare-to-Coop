// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: our own deaths in a session (deaths.h). Read in the game's code of 2.7.2.0.
//
// The game's death is a chain of steps: its start (CSDeathRestartEvent::Start, kDeathEvent), asked for in every frame while
// the character is dead until it has run once; then, on timers, the banner and the fade; and the reload
// (_SoloPlayDeath_WarpNextStageKick, kRespawnGo). rules.cpp has it take a lone player's way. Here it is held at two doors
// (doors.h), by not running the step yet: nothing of the game waits for either, the character lies there, or the screen is
// dark.
#include "deaths.h"

#include "aimemory.h"
#include "behavior.h"
#include "bodies.h"
#include "bossrooms.h"
#include "chrname.h"
#include "deadbook.h"
#include "doors.h"
#include "fallensave.h"
#include "flagstore.h"
#include "game.h"
#include "helpsigns.h"
#include "homeward.h"
#include "invaderfall.h"
#include "invaderside.h"
#include "leaving.h"
#include "log.h"
#include "overlay.h"
#include "owngraces.h"
#include "peek.h"
#include "rests.h"
#include "revive.h"
#include "rules.h"
#include "session.h"
#include "signfight.h"
#include "spectate.h"
#include "steam.h"
#include "takehome.h"
#include "team.h"
#include "typeatload.h"
#include "worldkeep.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <utility>
#include <vector>

namespace coop::deaths {

using namespace teamlogic;

namespace {

using coop::rules::state;
using coop::rules::together;
using coop::rules::together_as_guest;

// ---------------------------------------------------------------- our session's end
bool g_guest = false, g_arrived = false;  // a guest's session has begun; ... and we have come into the host's world
bool g_home = false;                      // ... and we are on the way out of it
bool g_rise = false;                      // the load that takes us away is to recover our character
bool g_take_hosts = false;                // the host's last grace is still to be taken
Doors g_doors;
OwnGraces g_own;

bool quitting() { return coop::game::quit_asked(); }
bool host_gone() {
    const int state = coop::game::session_state();
    return state != coop::game::kJoined && state != coop::game::kJoining;
}
// We play in the session, and stay in it: what happens to us is the team's business.
bool ours() { return together() && !g_home && !quitting(); }
// A load of the session, or the one that takes us home, is asked for or runs. (Not at the title: none comes there.)
bool leaves() {
    return (together() || g_home) && !quitting() && (coop::game::on_trip() || coop::game::loading());
}

// Nobody arrives dead, at home or where a trip goes: the load that takes us there recovers the character, as the reload after
// a death and the game's travel to a grace do (GameMan+B5Ah, read and cleared at a load's end). At the title no load follows,
// and the next character that is loaded there would get it. Our own needs nothing: its save has a mark of its own for the
// dead (hk_write_character).
void recover_at_load(bool yes) {
    g_rise = yes;
    coop::at<void __fastcall(bool)>(addr::kFullRecover)(yes);
}
void end_our_part(const char* why) {
    team::logic().going_home();  // (first of all the camera is ours again)
    if (g_doors.holds_death() || g_doors.holds_reload()) {
        LOG_INFO("[coop] Deaths: %s: our %s waits no longer%s", why, g_doors.holds_reload() ? "reload" : "death",
                 quitting() ? ", on the way to the title" : "");
    }
    g_doors.session_over(quitting());
    if (!g_guest || g_home) return;
    g_home = true;
    g_take_hosts = false;
    const uintptr_t chr = peek::player();
    if (g_arrived && !quitting() && chr && peek::health(chr, 1) <= 0) {
        LOG_INFO("[coop] Deaths: we go home dead: the load recovers us");
        recover_at_load(true);
    }
}
void write_graces(const Graces& g) {
    const uintptr_t gm = peek::global(addr::kGameMan);
    if (!gm) return;
    coop::write(gm + 0xB60, &g.respawn, sizeof(g.respawn));
    coop::write(gm + 0xB5F, &g.flag, sizeof(g.flag));
    coop::write(gm + 0xB6C, &g.last, sizeof(g.last));
}
Graces graces() {
    Graces g;
    if (const uintptr_t gm = peek::global(addr::kGameMan)) {
        g.respawn = peek::value<int32_t>(gm + 0xB60, 0);
        g.flag = peek::value<uint8_t>(gm + 0xB5F, 0);
        g.last = peek::value<uint32_t>(gm + 0xB6C, 0);
    }
    return g;
}
// The game asks where its next load goes: homeward.h. A mark, a place and a type as its own way home (59E490) sets them.
struct NextLoad {
    uintptr_t gm = peek::global(addr::kGameMan);
    bool visiting() const { return peek::value<uint8_t>(gm + 0xBCA, 0) != 0; }
    int protocol() const { return coop::game::protocol_state(); }
    bool marked() const { return peek::value<uint8_t>(gm + 0xB28, 0) != 0; }
    bool to_the_title() const { return quitting(); }
    uint32_t target() const { return peek::value<uint32_t>(gm + 0x14, 0xFFFFFFFF); }
    uint32_t own_map() const { return peek::value<uint32_t>(gm + 0xB00, 0xFFFFFFFF); }
    void mark() const { coop::at<void __fastcall(uint8_t)>(addr::kMarkWayHome)(0); }
    void no_other_place() const {  // (each of them would come before the mark)
        const uint8_t no = 0;
        const int32_t none = 0;
        coop::write(gm + 0xB5E, &no, sizeof(no));      // rise at the last grace
        coop::write(gm + 0xB64, &none, sizeof(none));  // ... at a stake
        coop::write(gm + 0xB68, &none, sizeof(none));  // a trip's place
        coop::write(gm + 0xB58, &no, sizeof(no));      // back out of a person's world: a place in the host's
        coop::write(gm + 0xB59, &no, sizeof(no));      // ... with the health we had there
    }
    void own_type() const {
        coop::at<void __fastcall(int32_t)>(addr::kNoteTypeAtLoad)(coop::at<int32_t __fastcall(uint8_t)>(addr::kTypeBefore)(0));
    }
    void set_target(uint32_t map) const {
        uint32_t out = 0;
        coop::at<uint32_t* __fastcall(uint32_t*, const uint32_t*)>(addr::kSetTargetMap)(&out, &map);
    }
};
bool g_hosts_place = false;  // the load that runs goes to a place in the host's world
uint32_t* __fastcall ask_target(uint32_t* out) {
    NextLoad next;
    if (next.gm) {
        const uint32_t was = next.target();
        if (send_home(next)) {
            LOG_INFO("[coop] Deaths: the host's session ended before our load began: we go home to %s, not to %s",
                     coop::game::map_name(next.own_map()).c_str(), coop::game::map_name(was).c_str());
        }
        g_hosts_place = g_guest && next.visiting() && next.protocol() == kTrip;
    }
    return coop::at<uint32_t* __fastcall(uint32_t*)>(addr::kTargetMap)(out);
}
// Each tick, and before a step of our death that the game runs first: the session may have ended a moment ago.
void see_the_end() {
    if (g_guest && g_arrived && !g_home) {
        if (quitting()) end_our_part("the player goes to the title");
        else if (host_gone()) end_our_part("the host's session is gone");
        else if (!together()) end_our_part("we leave");
    }
    const bool held = g_doors.holds_death() || g_doors.holds_reload();
    if (!ours() && (g_doors.waits() || (held && quitting()))) end_our_part("the session is over");

    OwnGraces::Now now;
    now.live = graces();
    now.own_world = coop::game::own_world();
    now.in_game = coop::game::in_game();
    now.loading = coop::game::loading();
    now.over = g_home || quitting() || host_gone();
    if (g_own.tick(now)) {
        LOG_INFO("[coop] Deaths: our own world's last grace (%d) is ours again, not %d%s", g_own.own().respawn, now.live.respawn,
                 now.own_world ? " (after the load)" : "");
        write_graces(g_own.own());
    }
    if (g_hosts_place && now.own_world && now.in_game && !now.loading) {
        g_hosts_place = false;
        LOG_ERROR("[coop] Deaths: the host's session ended as our load began: we are at home, but at a place of the host's world");
    }
    const uintptr_t chr = peek::player();
    if (!g_rise && leaves() && chr && peek::health(chr, 1) <= 0) {
        LOG_INFO("[coop] Deaths: we are dead as a load begins: it recovers us");
        recover_at_load(true);
    }
    // (the load has done it, or none comes; whoever is still dead waits for it)
    if (g_rise && (quitting() || (peek::health(chr, 0) > 0 && !leaves()))) recover_at_load(false);
}

// ---------------------------------------------------------------- our death as an invader
// The logic of the team has no part in it. The death goes the game's own way, home; of several invaders the fallen wait first.
struct InvaderEyes {
    bool can_show(uint64_t id) const { return coop::spectate::can_show(id); }
    void show(uint64_t id) const {
        LOG_INFO("[coop] Deaths: as an invader who has fallen we %s", id ? ("watch " + team::name(id)).c_str() : "watch nobody any more");
        coop::spectate::look_at(id);
        if (!id) coop::overlay::set_prompt({});  // (its name must not stand under the death's banner)
    }
    void waits(bool yes) const {
        LOG_INFO("[coop] Deaths: our death as an invader %s", yes ? "waits: another invader stands" : "goes on");
    }
} g_invader_eyes;
InvaderFall<InvaderEyes> g_invader_fall(g_invader_eyes);
bool invader_lies() {
    return coop::invaderside::here() && !quitting() && !coop::game::on_trip() && !coop::game::loading() && peek::health(peek::player(), 1) <= 0;
}

// ---------------------------------------------------------------- the two doors
struct Call {  // the game's last one
    uintptr_t script = 0, proxy = 0;
    uint8_t data[0x40] = {};
};
Call g_start_call, g_warp_call;
using coop::fallensave::Lies;
Lies g_lies = Lies::No;       // a host: our death has waited, and we lie dead still (for the save)
bool g_lies_said = false;
Reload g_how = Reload::None;  // while the reload's step runs: what it does with the world

using DeathFn = void(__fastcall*)(uintptr_t script, uintptr_t proxy, const uint8_t* data);
DeathFn g_start = nullptr;
bool g_dying = false;
void start_death(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    const auto begun = [proxy] { return (peek::value<uint32_t>(proxy + 0x88, 0) & 2) != 0; };
    const bool before = begun();
    g_start(script, proxy, data);
    if (!before && begun()) g_dying = true;
    if (!coop::game::persons_world()) return;
    LOG_INFO("[coop] Deaths: our death ends our visit to a person's world");
    if (!together_as_guest()) return;
    const uint8_t back[2] = {1, 1};  // (as event 4140, the host's fall, has it: else the way leads to our own world)
    coop::write(peek::ptr_at(script) + 0x44, back, sizeof(back));
}
void __fastcall hk_death(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    const uintptr_t at = reinterpret_cast<uintptr_t>(data);
    const uintptr_t events = peek::ptr_at(peek::global(addr::kCSEventMan) + 0x10);
    // The game's own three reasons to do nothing: it is on its way already, another player's death, a reload is asked for.
    const bool nothing = (peek::value<uint32_t>(proxy + 0x88, 0) & 2) != 0 || peek::value<uint8_t>(at, 0) != 0 ||
                         (events && peek::value<int>(events + 8, 0) > 0);
    if (nothing) return g_start(script, proxy, data);
    if (g_invader_fall.waits(invader_lies(), coop::session::invasion(), coop::steam::self(), coop::game::now())) return;
    see_the_end();
    const Doors::Start how = g_doors.death(team::logic(), peek::player(), ours(), leaves());
    if (how == Doors::Start::Runs) return start_death(script, proxy, data);
    if (how == Doors::Start::Never) return;  // (see_the_end has seen to the load)
    if (state().host) g_lies = coop::game::persons_world() ? Lies::AtSign : Lies::AtHome;
    g_start_call = {script, proxy};
    coop::read(at, g_start_call.data, sizeof(g_start_call.data));
}

using ReloadFn = void(__fastcall*)(uintptr_t script, uintptr_t proxy);
ReloadFn g_warp = nullptr;
bool g_starts_over = false;  // the load that follows is that of a world that starts over for everybody
void run_reload(Reload how, uintptr_t script, uintptr_t proxy) {
    g_how = how;
    g_starts_over = how == Reload::Over;
    g_warp(script, proxy);
    g_how = Reload::None;
}
void __fastcall hk_reload(uintptr_t script, uintptr_t proxy) {
    see_the_end();
    // (the way out of a person's world has no such step)
    const Reload how = g_doors.reload(team::logic(), peek::player(), ours() && !coop::game::persons_world());
    if (how != Reload::Wait) return run_reload(how, script, proxy);
    if (state().host && g_lies == Lies::No) g_lies = Lies::AtHome;
    g_warp_call = {script, proxy};
}

// ---------------------------------------------------------------- as what we come out of a load (typeatload.h)
void(__fastcall* g_type_at_load)(uintptr_t step) = nullptr;
void __fastcall hk_type_at_load(uintptr_t step) {
    const uintptr_t data = peek::global(addr::kGameDataMan), record = peek::ptr_at(data ? data + 8 : 0);
    if (record && !coop::game::sign_begins()) {  // (on the way into a sign's fight the game has the type, and asks no note)
        const int noted = peek::value<int>(data + 0x98, typeatload::kNoNote), type = peek::value<int>(record + 0x98, 0);
        const bool stays = together_as_guest() && coop::game::protocol_state() == coop::game::kProtocolTrip;
        const int note = typeatload::note(stays, coop::game::own_world(), noted, type);
        if (note != noted) {
            coop::write(data + 0x98, &note, sizeof(note));
            // (A guest's ordinary trip: 1 is noted where nothing was, and nothing changes.)
            if (note != type || noted != typeatload::kNoNote) {
                LOG_INFO("[coop] Deaths: the next world would have us as type %d: %s", noted == typeatload::kNoNote ? type : noted,
                         stays ? "we stay a guest" : "it is our own world");
            }
        }
    }
    // (The game gives the type of a sign's fight by the join type only in this state; else we would come in as ourselves.)
    if (coop::game::sign_begins() && coop::game::protocol_state() != coop::game::kProtocolTrip) {
        LOG_ERROR("[coop] Deaths: into a person's world without the state of a trip (%d): the game does not make us an invader there",
                 coop::game::protocol_state());
    }
    g_type_at_load(step);
}

// ---------------------------------------------------------------- what the reload keeps
// The reload's step empties the lists of the dead and the broken that GameMan carries over a load. With teammates in the
// world the host's game keeps them instead, as its own travel does. A guest's lists are not the world's: they are emptied,
// and the host and the blocks' owners say what is dead.
void(__fastcall* g_forget_world)(uintptr_t proxy) = nullptr;
bool g_world_kept = false;  // our last load took the world along, a death's or another
void __fastcall hk_forget_world(uintptr_t proxy) {
    g_world_kept = g_how == Reload::Keep && state().host;
    if (g_world_kept) {
        LOG_INFO("[coop] Deaths: the world's dead and broken stay as they are");
        coop::at<void __fastcall(bool)>(addr::kKeepWorld)(false);
        return;
    }
    g_forget_world(proxy);
}

// A lost boss fight starts from the beginning. How far it was stands in flags of the boss's block that last until a rest,
// and a visitor's load does not clear those. So the load that follows our death clears that block's; a game without the
// block loaded forgets them at once, since it may be the one that tells the next player who comes there.
// The game's function knows our own world's flags alone: in a guest's copy of the host's they stayed on, and what the boss's map had
// told of the last try was still true in the next (a monument where a spirit had been called said "already called"). So there they go
// too, as our load begins: the map's owner tells us of its flags during the load, and that word is newer.
std::vector<uint32_t> g_forget;  // blocks
void clear_copy(uint32_t block) {
    if (const int n = coop::flagstore::forget_the_moment_of(block)) {
        LOG_INFO("[coop] Deaths: %d flag(s) of the moment of %s put off in the host's world, as at home", n,
                 coop::game::map_name(block).c_str());
    }
}
void clear_block(uint32_t block) {
    const uintptr_t store = peek::global(addr::kEventNonActiveBlockManager);
    const uintptr_t flags = peek::global(addr::kCSEventFlagMan);
    if (!store || !flags) return;
    LOG_INFO("[coop] Deaths: %s forgets how far its boss fight was", coop::game::map_name(block).c_str());
    coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kDropFlagsOf)(store, &block);
    // (+7Ch: "keep them", on for a visitor and off for a host; the game's function would do nothing)
    const uint8_t keep = peek::value<uint8_t>(flags + 0x7C, 0), no = 0;
    if (keep) coop::write(flags + 0x7C, &no, 1);
    coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kClearVolatileOf)(flags, &block);
    if (keep) coop::write(flags + 0x7C, &keep, 1);
}
void(__fastcall* g_volatile_at_load)(uintptr_t flags) = nullptr;
void __fastcall hk_volatile_at_load(uintptr_t flags) {
    g_volatile_at_load(flags);
    if (const int n = coop::flagstore::forget_own_place()) {
        LOG_INFO("[flags] A load in another's world: %d flag(s) of where our player was put off, as at home", n);
    }
    if (std::exchange(g_starts_over, false) && together_as_guest()) coop::helpsigns::world_starts_over();
    std::vector<uint32_t> blocks;
    blocks.swap(g_forget);
    for (const uint32_t b : blocks) clear_block(b);
}

// ---------------------------------------------------------------- the runes
// They lie where the player fell, in the host's world too. The game puts a visitor's to the place they came from, and shows
// a visitor none.
bool __fastcall own_world_for_guests() {
    return together_as_guest() || coop::at<bool __fastcall()>(addr::kIsOwnWorld)();
}
void show_stain() {
    const uintptr_t stains = peek::ptr_at(peek::global(addr::kCSEventMan) + 0x80);
    const uintptr_t player = peek::player();
    if (stains && player) coop::at<void __fastcall(uintptr_t, uintptr_t, bool)>(addr::kPlaceStain)(stains, player, false);
}
uint64_t(__fastcall* g_show_stain)(uintptr_t proxy) = nullptr;
uint64_t __fastcall hk_show_stain(uintptr_t proxy) {
    if (!together_as_guest()) return g_show_stain(proxy);
    show_stain();
    return 1;
}

// For the log: the game keeps one place of lost runes, with the character, and takes it from world to world and into the save. A
// second death replaces it (a player's question, 2027-01-01: two deaths, and nothing to pick up).
void note_runes() {
    static int32_t said = -1;  // (-1: nothing lies anywhere; 0: a place without runes, which the game shows too)
    static uint32_t said_map = 0;
    coop::fallensave::Stain now;
    const uintptr_t stain = peek::ptr_at(peek::global(addr::kGameDataMan) + 0x48);
    if (!stain || !coop::game::in_game() || !coop::read(stain, &now, sizeof(now))) return;
    if (now.runes == said && (now.map == said_map || now.runes < 0)) return;
    said = now.runes, said_map = now.map;
    if (now.runes < 0) return LOG_INFO("[coop] Deaths: no lost runes of ours lie anywhere now");
    LOG_INFO("[coop] Deaths: %d lost runes of ours lie in %s at %.0f, %.0f, %.0f; what lay elsewhere before is gone", now.runes,
             coop::game::map_name(now.map).c_str(), now.pos[0], now.pos[1], now.pos[2]);
}

// ---------------------------------------------------------------- where a player rises
// GameMan: +B60h the last grace, +B5Fh its flag, +B6Ch the grace of the last rest or travel. A guest takes the host's
// at its arrival; from then on its own rests decide. Its own are put back for the way home (owngraces.h).
bool g_show = false;
DWORD g_tick_thread = 0;

// The save of a guest. The game writes a character with one function, and a guest's belongs to its own world: while it runs,
// our own three stand in GameMan, and nothing of a death or a trip in the host's world does (+B5Eh: rise at the last grace,
// +B64h: the stake chosen, +B68h: the place a trip goes to). The game then writes, as for any visitor, the place we left in
// our own world. Whoever lies dead gets the save's own mark for full health at the next load (GameDataMan+8Dh).
bool(__fastcall* g_write_character)(uintptr_t, void*, int, uint32_t*) = nullptr;

// The save of a host who lies dead and waits: fallensave.h.
struct FallenHost {
    uintptr_t gm, data = peek::global(addr::kGameDataMan), record = peek::ptr_at(data ? data + 8 : 0),
                  stain = peek::ptr_at(data ? data + 0x48 : 0);
    template <typename F>
    void each(coop::fallensave::Values& v, F&& f) const {
        f(data + 0x8C, v.recovers), f(data + 0x8D, v.whole), f(data + 0x50, v.stain_on);
        f(stain, v.stain);
        f(record + 0x6C, v.runes), f(record + 0x60, v.other), f(record + 0x94, v.coming);
        f(gm + 0xB5E, v.rises), f(gm + 0xB68, v.place);
    }
    bool read(coop::fallensave::Values* v) const {
        bool all = data && record && stain;
        if (all) each(*v, [&](uintptr_t at, auto& x) { all = coop::read(at, &x, sizeof(x)) && all; });
        return all;
    }
    void put(coop::fallensave::Values v) const {
        each(v, [](uintptr_t at, auto& x) { coop::write(at, &x, sizeof(x)); });
    }
    coop::fallensave::Ground ground() const {  // (656630, 6566A0, 6565B0)
        coop::fallensave::Ground g;
        const uintptr_t player = peek::player(), last = peek::ptr_at(player ? player + 0x5C8 : 0);
        g.known = last && coop::read(last + 0x4C, g.pos, sizeof(g.pos)) && coop::read(last + 0x58, &g.yaw, sizeof(g.yaw)) &&
                  coop::read(last + 0x5C, &g.map, sizeof(g.map)) && g.map != 0xFFFFFFFF;
        return g;
    }
};
bool write_fallen_host(uintptr_t gm, void* to, int room, uint32_t* written) {
    const FallenHost game{gm};
    coop::fallensave::Values live;
    if (!game.read(&live)) return g_write_character(gm, to, room, written);
    const Graces g = graces();
    const bool keeps = peek::value<uint8_t>(game.data + 0xD8, 0) != 0;
    const coop::fallensave::Values saved = coop::fallensave::to_save(g_lies, live, game.ground(), {g.respawn, g.flag != 0}, keeps);
    game.put(saved);
    const bool done = g_write_character(gm, to, room, written);
    game.put(live);
    if (!g_lies_said) {  // (the game saves often: a line for each death)
        g_lies_said = true;
        LOG_INFO("[coop] Deaths: our save%s has us %s", done ? "" : " (NOT written)",
                 g_lies == Lies::AtSign                ? "whole, beside the sign: a fall in there costs nothing"
                 : saved.runes == 0 && live.runes != 0 ? "at our last grace, the runes where we fell, as after any death"
                                                       : "at our last grace, as after any death");
    }
    return done;
}

bool __fastcall hk_write_character(uintptr_t gm, void* to, int room, uint32_t* written) {
    const coop::takehome::InSave as_at_the_end;
    const bool visiting = gm && peek::value<uint8_t>(gm + 0xBCA, 0) != 0;  // another player's world is loaded
    if (!g_own.guards(visiting) || gm != peek::global(addr::kGameMan)) {
        const bool lies = g_lies != Lies::No && gm && gm == peek::global(addr::kGameMan) && peek::health(peek::player(), 1) <= 0;
        return lies ? write_fallen_host(gm, to, room, written) : g_write_character(gm, to, room, written);
    }
    static bool told = false;
    if (!told && GetCurrentThreadId() != g_tick_thread) {
        told = true;
        LOG_ERROR("[coop] Deaths: a save is written on thread %lu, not on the game's own (%lu)", GetCurrentThreadId(), g_tick_thread);
    }
    struct Values {
        uint8_t rise = 0, flag = 0;
        int32_t respawn = 0, stake = 0, place = 0;
        uint32_t last = 0;
    };
    const auto put = [gm](const Values& v) {
        coop::write(gm + 0xB5E, &v.rise, sizeof(v.rise));
        coop::write(gm + 0xB5F, &v.flag, sizeof(v.flag));
        coop::write(gm + 0xB60, &v.respawn, sizeof(v.respawn));
        coop::write(gm + 0xB64, &v.stake, sizeof(v.stake));
        coop::write(gm + 0xB68, &v.place, sizeof(v.place));
        coop::write(gm + 0xB6C, &v.last, sizeof(v.last));
    };
    Values live, own;
    live.rise = peek::value<uint8_t>(gm + 0xB5E, 0);
    live.stake = peek::value<int32_t>(gm + 0xB64, 0);
    live.place = peek::value<int32_t>(gm + 0xB68, 0);
    const Graces now = graces();
    live.respawn = now.respawn, live.flag = now.flag, live.last = now.last;
    if (!visiting) own = live;  // (home already: a death or a trip there is our own)
    own.respawn = g_own.own().respawn, own.flag = g_own.own().flag, own.last = g_own.own().last;

    const uintptr_t data = peek::global(addr::kGameDataMan);
    const uint8_t whole = data ? peek::value<uint8_t>(data + 0x8D, 0) : 0, yes = 1;
    const bool dead = data && peek::health(peek::player(), 1) <= 0;
    put(own);
    if (dead) coop::write(data + 0x8D, &yes, sizeof(yes));
    const bool done = g_write_character(gm, to, room, written);
    if (dead) coop::write(data + 0x8D, &whole, sizeof(whole));
    put(live);
    // (The game saves often: a line when something is new.)
    static int32_t said_live = 0;
    static int said_how = -1;
    if (const int how = (done ? 1 : 0) | (dead ? 2 : 0); how != said_how || live.respawn != said_live) {
        said_how = how, said_live = live.respawn;
        LOG_INFO("[coop] Deaths: our save%s holds our own world's last grace %d, not %d%s", done ? "" : " (NOT written)",
                 own.respawn, live.respawn, dead ? "; dead here, whole at home" : "");
    }
    return done;
}

// ---------------------------------------------------------------- the others' bodies (bodies.h)
constexpr uintptr_t kSeen = 0x238;  // ChrIns+: float, how much of it is to be seen, as the motions say (1 all, 0 nothing)
constexpr int kDying = 17000, kDyingLast = 18999;  // the motions of a death (18002 stands at its end)
std::map<uint64_t, coop::bodies::Body> g_bodies;

coop::bodies::Copy copy_of(uintptr_t chr) {
    coop::bodies::Copy c;
    c.here = chr != 0;
    c.dead = coop::revive::marked_dead(chr);
    c.health = peek::health(chr, 0);
    c.faded = chr && peek::value<float>(chr + kSeen, 1.0f) <= 0.0f && coop::behavior::second_of(chr, kDying, kDyingLast) >= 0;
    return c;
}
// How this player is, by their own game's word. False: we do not know. An invader's game hears nothing of the team, but the
// session says as much.
bool how_they_are(uint64_t id, Phase* phase) {
    if (const Status* const s = team::logic().status(id)) {
        *phase = s->phase;
        return true;
    }
    if (!coop::invaderside::here()) return false;
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.id != id || !p.arrived) continue;
        *phase = p.down ? Phase::Fallen : p.loading || p.map == -1 ? Phase::Loading : Phase::Standing;
        return true;
    }
    return false;
}
void raise_the_others() {
    using coop::bodies::Step;
    if (!together() && !coop::invaderside::here()) return g_bodies.clear();
    if (!coop::game::in_game() || coop::game::world_gone()) return;
    for (const coop::game::SessionMember& m : coop::game::session_members()) {
        Phase phase = Phase::Loading;
        if (m.self || !how_they_are(m.id, &phase) || coop::signfight::apart(m.id)) continue;
        const uintptr_t chr = coop::game::player_of(m.id);
        const coop::bodies::Copy c = copy_of(chr);
        const Step step = g_bodies[m.id].next(phase == Phase::Standing, c, coop::game::now());
        if (step == Step::None) continue;
        const std::string who = team::name(m.id);
        if (step == Step::Lies) {
            LOG_INFO("[coop] Deaths: %s lies dead here (their game says: %s)", who.c_str(), teamlogic::phase_name(phase));
            continue;
        }
        if (step == Step::Show) {
            const int motion = coop::behavior::motion_now(chr);
            const bool did = coop::behavior::fire(chr, L"W_Idle");
            LOG_INFO("[coop] Deaths: %s stands here faded out by a death that our game has not seen (motion %d): %s", who.c_str(), motion,
                     did ? "shown again" : "NO GRAPH");
            continue;
        }
        if (step == Step::Stays) {
            LOG_ERROR("[coop] Deaths: %s was raised here and is dead all the same", who.c_str());
            continue;
        }
        // Where the body is, as the arena does it: their next packet takes it to where they are.
        alignas(16) float place[4] = {}, turn[4] = {};
        coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(chr, place);
        coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrTurn)(chr, turn);
        const float metres = peek::metres_between(chr, peek::player());
        const bool woke = coop::revive::wake(chr, place, turn);
        // Their game has ended their Rune Arc at the load; it does so in ours.
        if (const uintptr_t data = peek::ptr_at(chr + 0x580)) coop::at<void __fastcall(uintptr_t)>(addr::kEndRuneArc)(data);
        LOG_INFO("[coop] Deaths: %s stands again: their body here, %.0f m from us and with %d health, %s", who.c_str(), metres,
                 c.health, !woke ? "could not be raised" : coop::revive::marked_dead(chr) ? "is still marked dead" : "lives again");
    }
}

}  // namespace

// ---------------------------------------------------------------- bosses
uintptr_t chr_of(const Boss& b) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    if (!man || b.name == -1 || !coop::game::in_game() || coop::game::loading()) return 0;
    const uint32_t handle[2] = {b.selector, b.block};
    return coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kChrOfHandle)(man, handle);
}

uintptr_t chr_of_entity(uint32_t entity) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    if (!man || !entity || !coop::game::in_game() || coop::game::loading()) return 0;
    return coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kChrOfEntity)(man, &entity);
}
bossbars::Body body(uintptr_t chr) {
    bossbars::Body b;
    b.health = peek::health(chr, -1);
    b.most = peek::max_health(chr, 0);
    b.loaded = chr && b.health >= 0 && b.most > 0;
    b.off = (peek::value<uint8_t>(peek::ptr_at(chr ? chr + 0x10 : 0) + 0xA, 0) & 1) != 0;  // (mounts.cpp)
    return b;
}

bool boss_here(uint32_t entity, int32_t bar, Boss* b) {
    const uintptr_t chr = chr_of_entity(entity);
    const uint64_t name = chr && peek::health(chr, 0) > 0 ? peek::value<uint64_t>(chr + coop::chrname::kAt, ~uint64_t{0}) : ~uint64_t{0};
    if (!coop::chrname::valid(name)) return false;
    *b = {bar, coop::chrname::selector(name), coop::chrname::block(name)};
    return true;
}

// Alive and hurt; or whole, and its script still has it in the fight: then its bar is up, or soon will be. (A boss of the open world that is
// whole and that no script has begun with goes home by itself: to put the world back would only bring everybody's enemies
// back.)
bool fight_runs(const Fight& f, const Fight& bars) {
    return std::any_of(std::begin(f.boss), std::end(f.boss), [&](const Boss& b) {
        const uintptr_t chr = chr_of(b);
        const int health = peek::health(chr, 0);
        if (health <= 0) return false;
        Fight one;
        one.boss[0] = b;
        return health < peek::max_health(chr, 0) || (bars.shares(one) && coop::bossrooms::by_script(b));
    });
}
bool bosses_dead(const Fight& f) {
    int dead = 0;
    for (const Boss& b : f.boss) {
        const uintptr_t chr = chr_of(b);
        if (!chr) continue;
        if (peek::health(chr, 1) > 0) return false;
        ++dead;
    }
    return dead > 0;
}

void forget_fight(const Fight& f) {
    coop::deadbook::fight_lost(f);
    const Phase phase = team::logic().own().phase;
    std::vector<uint32_t> done;
    for (const Boss& b : f.boss) {
        // (one that nobody has hurt is not put back: it would go on where it was with the next who comes)
        if (b.name != -1) coop::aimemory::fight_lost(coop::chrname::name(b.selector, b.block));
        if (b.name == -1 || std::count(done.begin(), done.end(), b.block)) continue;
        done.push_back(b.block);
        if (down(phase) || phase == Phase::Loading) {
            if (!std::count(g_forget.begin(), g_forget.end(), b.block)) g_forget.push_back(b.block);
            if (phase == Phase::Loading) clear_copy(b.block);  // (our load has begun: load_begins has been; what the owner tells from now on is newer)
        } else if (!chr_of(b)) {
            clear_block(b.block);
            clear_copy(b.block);
        }
    }
}

// Both run at the next tick, not inside the logic's own functions.
void goes_on(Release) { g_doors.death_goes(); }
void reload_goes(Reload how) { g_doors.reload_goes(how); }

void session_begins(bool guest) {
    g_tick_thread = GetCurrentThreadId();
    g_guest = g_take_hosts = guest;
    g_own.begin(guest, graces());
    g_home = g_arrived = g_show = false;
    g_forget.clear();
    g_starts_over = false;
    g_bodies.clear();
}
void invasion_begins() {
    g_tick_thread = GetCurrentThreadId();
    g_own.begin(true, graces());
}
void invasion_ends() { g_own.end(); }
void load_ended() {
    if (!g_arrived) g_show = g_guest;  // (the arrival's load ran before we counted as a guest)
    g_arrived = true;
}
bool dying() { return g_dying; }
bool staying() { return ours() && (g_guest ? !host_gone() : coop::game::session_state() == coop::game::kHosting); }
void going_home() { end_our_part(quitting() ? "the player goes to the title" : "we leave"); }
void session_ends() {
    g_own.end();
    g_guest = g_home = g_arrived = g_show = g_take_hosts = false;
    g_forget.clear();
    g_starts_over = false;
    g_bodies.clear();
}

// The same for the loads that are no death (worldkeep.h).
void load_begins() {
    for (const uint32_t b : g_forget) clear_copy(b);
    if (g_how != Reload::None) return;  // (hk_forget_world has decided)
    g_world_kept = worldkeep::keeps(coop::deadbook::world());
    if (!g_world_kept) return;
    LOG_INFO("[coop] Deaths: our load takes the world's dead and broken along, as a guest's does");
    coop::at<void __fastcall(bool)>(addr::kKeepWorld)(false);
}
// What was taken along would lie there until some later load, long after a rest.
void no_load_came() {
    if (std::exchange(g_world_kept, false)) g_forget_world(0);
}

uint64_t invader_watches() { return g_invader_fall.shown(); }
std::vector<uint64_t> invader_choices() { return g_invader_fall.choices(coop::session::invasion(), coop::steam::self()); }
void invader_shows(int step) { g_invader_fall.next(step, coop::session::invasion(), coop::steam::self()); }

void tick() {
    g_invader_fall.tick(invader_lies(), coop::session::invasion(), coop::steam::self(), coop::game::now());
    see_the_end();  // (our own last grace is back before a reload that waited goes on)
    if (g_world_kept && coop::leaving::world_went_on() && state().host) {
        LOG_INFO("[coop] Deaths: the world went on while we chose where to rise: its dead and broken are taken along anew");
        coop::at<void __fastcall(bool)>(addr::kKeepWorld)(false);
    }
    const uintptr_t player = peek::player();
    if (peek::health(player, 1) > 0) g_lies = Lies::No, g_lies_said = g_dying = false;
    note_runes();
    switch (g_doors.next_death(player)) {
        case Doors::Next::Nothing: break;
        case Doors::Next::Gone: LOG_INFO("[coop] Deaths: our character is gone: the death that waited is over"); break;
        case Doors::Next::Go:
            if (leaves()) break;  // (a load has been asked for meanwhile: the game asks us again)
            if (peek::health(player, 0) > 0) {
                LOG_INFO("[coop] Deaths: we stand again: the death that waited does not go on");
                team::logic().load_ended();
            } else {
                start_death(g_start_call.script, g_start_call.proxy, g_start_call.data);
            }
            break;
    }
    Reload how = Reload::None;
    switch (g_doors.next_reload(player, &how)) {
        case Doors::Next::Nothing: break;
        case Doors::Next::Gone: LOG_INFO("[coop] Deaths: our character is gone: the reload that waited is over"); break;
        case Doors::Next::Go: run_reload(how, g_warp_call.script, g_warp_call.proxy); break;
    }

    int32_t respawn = 0;
    uint8_t flag = 0;
    if (g_take_hosts && g_arrived && ours() && team::host_respawn(&respawn, &flag)) {
        g_take_hosts = false;
        if (const uintptr_t gm = peek::global(addr::kGameMan)) {
            coop::write(gm + 0xB60, &respawn, sizeof(respawn));
            coop::write(gm + 0xB5F, &flag, sizeof(flag));
            LOG_INFO("[coop] Deaths: until our first rest here we rise at the host's last grace (%d, %u); our own is %d",
                     respawn, flag, g_own.own().respawn);
        }
    }
    if (g_show && together_as_guest() && team::logic().own().phase == Phase::Standing) {
        g_show = false;
        show_stain();
    }
    raise_the_others();
}

bool own_last_grace(uint32_t entity) {
    constexpr uint32_t kMark = 1000;  // both are kept as the grace's entity and this
    const Graces g = g_own.kept() ? g_own.own() : graces();
    return entity && (g.last == entity + kMark || static_cast<uint32_t>(g.respawn) == entity + kMark);
}

std::string report() {
    char s[200];
    const Graces g = graces();
    std::snprintf(s, sizeof(s), "death %s, reload %s, last grace %d (%u) %u, own %s %d, health %d",
                  g_doors.holds_death() ? "held" : "-", g_doors.holds_reload() ? "held" : "-", g.respawn, g.flag, g.last,
                  g_own.kept() ? "kept" : "-", g_own.own().respawn, peek::health(peek::player(), -1));
    return s;
}

int install() {
    using coop::rules::detour;
    using coop::rules::redirect;
    const void* own = reinterpret_cast<const void*>(&own_world_for_guests);
    int failed = 0;
    failed += !detour(addr::kDeathEvent, reinterpret_cast<void*>(&hk_death), reinterpret_cast<void**>(&g_start));
    failed += !detour(addr::kRespawnGo, reinterpret_cast<void*>(&hk_reload), reinterpret_cast<void**>(&g_warp));
    failed += !detour(addr::kTypeAtLoad, reinterpret_cast<void*>(&hk_type_at_load), reinterpret_cast<void**>(&g_type_at_load));
    failed += !detour(addr::kForgetWorld, reinterpret_cast<void*>(&hk_forget_world), reinterpret_cast<void**>(&g_forget_world));
    failed += !detour(addr::kVolatileAtLoad, reinterpret_cast<void*>(&hk_volatile_at_load),
                      reinterpret_cast<void**>(&g_volatile_at_load));
    failed += !detour(addr::kShowStain, reinterpret_cast<void*>(&hk_show_stain), reinterpret_cast<void**>(&g_show_stain));
    failed += !detour(addr::kWriteCharacter, reinterpret_cast<void*>(&hk_write_character),
                      reinterpret_cast<void**>(&g_write_character));
    failed += !redirect(addr::kAskStainWorld, addr::kIsOwnWorld, own);
    failed += !redirect(addr::kAskTarget, addr::kTargetMap, reinterpret_cast<const void*>(&ask_target));
    // The Stakes of Marika are offered to a guest as to the host.
    failed += !redirect(addr::kAskStakeWorld, addr::kIsOwnWorld, own);
    failed += !redirect(addr::kAskStakeSign, addr::kIsOwnWorld, own);
    return failed;
}

}  // namespace coop::deaths
