// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The story's invaders for a session's friends (intruders.h). Read in the game's code of 2.7.2.0: the common script 90005790 asks for
// its own player's place and calls 2003[25], which leaves the sign (60BA50, 6FD3A0). 6F3D70 shuts every sign for a guest. The types
// of an invader answer themselves (6FEDB0 calls 6F8DB0); 6FF710 brings them ten seconds later and tells the others (packet 32).
// 6FD3A0 leaves no sign where one of the same character stands (6FB650).
#include "intruders.h"

#include "../addr.h"
#include "../protocol.h"
#include "flagstore.h"
#include "game.h"
#include "helpsigns.h"
#include "hook.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "team.h"

#include "log.h"

#include <cstring>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace coop::intruders {
namespace {

namespace proto = coop::protocol;

#pragma pack(push, 1)
struct IntruderMsg {
    proto::Header h;
    uint8_t type;
    uint32_t entity, region, on, off, map;
    uint8_t bounds;
};
#pragma pack(pop)
static_assert(sizeof(IntruderMsg) == 5 + 1 + 20 + 1, "IntruderMsg on the wire");

struct Request {
    uint64_t from = 0;
    Call call;
};
std::mutex g_lock;             // the script's step asks, our tick sends
std::vector<Call> g_asked;     // a friend's: by our script, not sent yet
Asks g_asks;                   // ... and what the host has heard
std::vector<Request> g_heard;  // the host's
enum class Said : uint8_t { Asked, Dead, No, Far };
std::set<std::pair<uint32_t, Said>> g_said;  // for the log: what has been said about whom

bool first_time(uint32_t entity, Said what) {
    const std::lock_guard<std::mutex> hold(g_lock);
    return g_said.insert({entity, what}).second;
}
bool is_on(uint32_t flag) {
    bool on = false;
    return flagstore::get(flag, &on) && on;
}

using PlaceFn = void __fastcall(uintptr_t signs, uint8_t type, const uint32_t* entity, const uint32_t* region, uint32_t on, uint32_t map,
                                uint32_t off, uint8_t bounds);
// The host's game, for its own script and for a friend's. True: this has called them.
bool place(uintptr_t signs, uint8_t type, const uint32_t* entity, const uint32_t* region, uint32_t on, uint32_t map, uint32_t off,
           uint8_t bounds) {
    const bool was = helpsigns::called(*entity);
    if (helpsigns::clear_dead_sign(*entity) && first_time(*entity, Said::Dead)) {
        LOG_INFO("[coop] Intruders: a sign of %u stood here and called nobody: it is gone, a new one is left", *entity);
    }
    coop::at<PlaceFn>(addr::kPlaceNpcSign)(signs, type, entity, region, on, map, off, bounds);
    return !was && helpsigns::called(*entity);
}
void __fastcall hk_placed(uintptr_t signs, uint8_t type, const uint32_t* entity, const uint32_t* region, uint32_t on, uint32_t map,
                          uint32_t off, uint8_t bounds) {
    if (invades(type) && rules::together() && rules::state().host) {
        if (place(signs, type, entity, region, on, map, off, bounds)) {
            LOG_INFO("[coop] Intruders: our own script calls %u (type %02X): on the way", *entity, type);
        }
        return;
    }
    coop::at<PlaceFn>(addr::kPlaceNpcSign)(signs, type, entity, region, on, map, off, bounds);
    if (!invades(type) || !rules::at_hosts()) return;
    const Call c{type, *entity, *region, on, off, map, static_cast<uint8_t>(bounds != 0)};
    const std::lock_guard<std::mutex> hold(g_lock);
    if (g_asked.size() < 8) g_asked.push_back(c);
}

// ---------------------------------------------------------------- a friend's game
void ask_the_host() {
    std::vector<Call> asked;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        asked.swap(g_asked);
    }
    for (const Call& c : asked) {
        if (!rules::at_hosts() || !sound(c) || !g_asks.due(c.entity, coop::game::now())) continue;
        const IntruderMsg m{{proto::kMagic, proto::kIntruder}, c.type, c.entity, c.region, c.on, c.off, c.map, c.bounds};
        const bool sent = coop::session::send(coop::session::host_id(), &m, sizeof(m));
        if (!first_time(c.entity, Said::Asked)) continue;
        LOG_INFO("[coop] Intruders: %u comes in where we are: the host's game is asked%s", c.entity, sent ? "" : " (nobody to ask)");
    }
}

// ---------------------------------------------------------------- the host's game
void answer(const Request& r) {
    const Call& c = r.call;
    const uintptr_t man = peek::global(addr::kCSEventMan), signs = man ? peek::ptr_at(man + 0x60) : 0;
    Asked a;
    a.standing = signs && coop::game::standing() && !coop::game::on_trip() && !coop::game::persons_world() && !coop::game::sign_begins();
    if (a.standing) {
        a.here = helpsigns::called(c.entity) || is_on(c.on) || is_on(c.off);
        a.loaded = helpsigns::loaded(c.entity) && coop::at<uintptr_t __fastcall(const uint32_t*)>(addr::kRegionOfEntity)(&c.region);
    }
    const Do what = next(a);
    if (what == Do::Nothing) return;
    const bool comes = what == Do::Call && place(signs, c.type, &c.entity, &c.region, c.on, c.map, c.off, c.bounds);
    if (!comes && !first_time(c.entity, what == Do::Call ? Said::No : Said::Far)) return;
    LOG_INFO("[coop] Intruders: %s is where %u comes in (type %02X): %s", team::name(r.from).c_str(), c.entity, c.type,
             comes               ? "on the way"
             : what == Do::Call ? "the game says no"
                                 : "not loaded here, we are too far away");
}

void on_begin(coop::session::Role, uint32_t) {
    const std::lock_guard<std::mutex> hold(g_lock);
    g_asked.clear();
    g_asks.clear();
    g_heard.clear();
    g_said.clear();
}
void on_message(uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
    IntruderMsg m;
    if (size != sizeof(m) || !rules::state().host) return;
    std::memcpy(&m, data, sizeof(m));
    const Call c{m.type, m.entity, m.region, m.on, m.off, m.map, m.bounds};
    if (sound(c) && g_heard.size() < 16) g_heard.push_back({from, c});
}
void on_end() { on_begin(coop::session::Role::None, 0); }

}  // namespace

void tick() {
    ask_the_host();
    std::vector<Request> heard;
    heard.swap(g_heard);
    if (!rules::together() || !rules::state().host) return;
    for (const Request& r : heard) answer(r);
}

int install() {
    coop::session::Part part;
    part.name = "the story's invaders";
    part.first = part.last = proto::kIntruder;
    part.begin = &on_begin;
    part.message = &on_message;
    part.end = &on_end;
    coop::session::add_part(part);
    return !rules::redirect(addr::kInvaderSignPlaced, addr::kPlaceNpcSign, reinterpret_cast<const void*>(&hk_placed));
}

}  // namespace coop::intruders
