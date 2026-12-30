// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/homeward.h: every kind of load of a guest's, with the host's session ending before it is asked
// for, before it begins, or not at all. The game here is a model of what was read in 2.7.2.0: the fields of GameMan, who sets
// them (a grace's travel 596470, a death's reload 5A89A0 with 595BF0, a load to a place 67BED0 with 67BE20, the way home
// 59E490), which world a load makes (AF40A0) and where it puts the character (AFE740).
#include "../src/er/coop/homeward.h"

#include <cstdint>
#include <cstdio>
#include <initializer_list>

namespace home_test {

constexpr uint32_t kNone = 0xFFFFFFFF;
constexpr uint32_t kOwnMap = 0x3C2A2400, kFriendsMap = 0x3C343A00, kGraceMap = 0x0B0A0000;
constexpr int kOwnPlace = 1, kFriendsPlace = 2;  // (a grace or a stake stands for its own place, by its number)
constexpr int kHostsGrace = 11102950, kStake = 11102951;
constexpr uint32_t kSignMap = 0x14010000;  // where we stood in the host's world when a fight began at a sign
constexpr int kSignPlace = 3;
constexpr uint32_t map_of(int) { return kGraceMap; }

struct GameMan {
    uint32_t target = kNone;                  // +14h
    int grace = 0;                            // +3Ch
    uint32_t own_map = kNone;                 // +B00h, with the place at +B04h
    int own_place = 0;
    bool home = false, npc_home = false;      // +B28h, +B58h: back home; back into the host's world, from a person's
    uint32_t sign_map = kNone;                // +B2Ch, with the place at +B30h
    int sign_place = 0;
    bool npc_health = false;                  // +B59h
    bool rise = false;                        // +B5Eh
    int last_grace = 0, stake = 0, trip = 0;  // +B60h, +B64h, +B68h
    bool placed = false;                      // +CB0h, with the place at +C90h
    int place = 0;
    int kind = 0;                             // +BCAh
};
struct Arrival {
    bool loads = false;
    int kind = 0, place = 0, type = 0;
    uint32_t map = kNone;
};

struct Game {
    GameMan m;
    int state = 6;        // the session's protocol state
    int type = 0;         // our character's
    int type_before = 0;  // [3D75410]+4
    int type_at_load = -1;
    bool title = false, mended = true;

    // homeward.h's view of it
    bool visiting() const { return m.kind != 0; }
    int protocol() const { return state; }
    bool marked() const { return m.home; }
    bool to_the_title() const { return title; }
    uint32_t target() const { return m.target; }
    uint32_t own_map() const { return m.own_map; }
    void mark() { m.home = true; }
    void no_other_place() { m.rise = m.npc_home = m.npc_health = false, m.stake = m.trip = 0; }
    void own_type() { type_at_load = type_before; }
    void set_target(uint32_t map) { m.target = map; }

    void joins() {
        m.own_map = kOwnMap, m.own_place = kOwnPlace;
        type_before = type;
        type = 1;
        m.kind = 1;
        m.last_grace = kHostsGrace;
    }
    void into_the_fight() {
        m.sign_map = kSignMap, m.sign_place = kSignPlace;
        m.kind = 2;
    }
    void back_from_the_fight() {  // 5A5E30
        m.npc_home = m.npc_health = true;
        own_target();
        type_at_load = 1;
    }
    void travels(int grace) {
        m.target = map_of(grace);
        m.trip = 0;
        m.grace = m.last_grace = grace;
    }
    void own_target() {  // 595BF0
        if (m.home) {
            m.target = m.own_map;
        } else if (m.npc_home) {
            m.target = m.sign_map;
        } else {
            m.target = map_of(m.last_grace);
            m.trip = 0;
            m.rise = true;
        }
    }
    void dies(bool at_stake) {
        m.stake = at_stake ? kStake : 0;
        own_target();
    }
    void knell() {
        m.target = kFriendsMap;
        m.place = kFriendsPlace;
        m.placed = true;
    }
    void goes_home() {
        m.home = true;
        own_target();
        type_at_load = type_before;
    }
    Arrival load() {
        if (mended) coop::deaths::send_home(*this);
        Arrival a;
        if (m.target == kNone) return a;  // (the title)
        a.loads = true;
        a.map = m.target;
        m.kind = state == 4 || (state == 7 && m.npc_home) ? 1 : state == 7 ? m.kind : 0;
        if (type_at_load != -1) type = type_at_load;
        type_at_load = -1;
        a.kind = m.kind;
        a.type = type;
        if (m.rise) {
            a.place = m.stake ? m.stake : m.last_grace;
            m.stake = 0;
        } else if (m.trip) {
            a.place = m.trip;
        } else if (m.home) {
            a.place = m.own_place;
        } else if (m.npc_home) {
            a.place = m.sign_place;
        } else {
            a.place = m.placed ? m.place : m.grace;
        }
        m.target = kNone, m.grace = 0;
        m.rise = m.home = m.npc_home = m.placed = false;
        m.trip = 0;
        state = state == 7 ? 6 : 0;
        return a;
    }
};

enum class Load { Travel, Death, Stake, Knell, Fight, Home };
enum class End { Never, BeforeAsked, BeforeBegun };

inline const char* name(Load l) {
    static const char* const kNames[] = {"a travel to a grace", "a death's reload", "a death's reload at a stake", "the Death Knell's load",
                                         "the way back out of a fight at a sign",
                                         "the game's way home"};
    return kNames[static_cast<int>(l)];
}

inline Arrival visit(Load what, End when, bool mended, Game* left = nullptr) {
    Game g;
    g.mended = mended;
    g.joins();
    g.state = 6;
    if (when == End::BeforeAsked || what == Load::Home) g.state = 0;
    const bool trip = g.state == 6;  // (our own: a load in a session is one)
    switch (what) {
        case Load::Travel: g.travels(kHostsGrace); break;
        case Load::Death: g.dies(false); break;
        case Load::Stake: g.dies(true); break;
        case Load::Knell: g.knell(); break;
        case Load::Fight: g.into_the_fight(), g.back_from_the_fight(); break;
        case Load::Home: g.goes_home(); break;
    }
    if (trip) g.state = when == End::Never ? 7 : 0;
    const Arrival a = g.load();
    if (left) *left = g;
    return a;
}

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what, Load l) {
        if (!ok && ++failed <= 12) std::printf("FAILED: %s: %s\n", name(l), what);
    };
    for (const Load l : {Load::Travel, Load::Death, Load::Stake, Load::Knell, Load::Fight, Load::Home}) {
        for (const End e : {End::Never, End::BeforeAsked, End::BeforeBegun}) {
            Game after;
            const Arrival a = visit(l, e, true, &after);
            if (e == End::Never && l != Load::Home) {
                const int place = l == Load::Knell   ? kFriendsPlace
                                  : l == Load::Fight ? kSignPlace
                                  : l == Load::Stake ? kStake
                                                     : kHostsGrace;
                check(a.loads && a.kind == 1 && a.type == 1 && a.place == place, "in the session it goes where it was to go", l);
                continue;
            }
            check(a.loads && a.kind == 0, "a visit that is over ends in our own world", l);
            check(a.map == kOwnMap && a.place == kOwnPlace, "... where we came from", l);
            check(a.type == 0, "... as ourselves", l);
            check(!after.m.npc_health, "... with nothing left of a fight's way back", l);
            // The next death at home, with no stake near: nothing of the visit may send it anywhere.
            after.m.last_grace = 5;  // (our own is back: owngraces.h)
            after.own_target();
            check(after.load().place == 5, "the next death at home rises at our own last grace", l);
        }
    }
    // What it is for: without it, the same end leaves us at a place of the host's world, as a visitor.
    for (const Load l : {Load::Travel, Load::Death, Load::Stake, Load::Knell, Load::Fight}) {
        const Arrival a = visit(l, End::BeforeBegun, false);
        check(a.kind == 0 && a.place != kOwnPlace && a.type == 1, "the model has the fault that is mended", l);
    }
    {   // The title: no load is asked for, or the player has asked for it. Nothing is touched.
        for (const bool asked : {false, true}) {
            Game g;
            g.joins();
            g.state = 0;
            g.title = asked;
            if (asked) g.travels(kHostsGrace);
            const GameMan was = g.m;
            const bool sent = coop::deaths::send_home(g);
            check(!sent && !g.m.home && g.m.target == was.target && g.type_at_load == -1, "nothing on the way to the title", Load::Home);
        }
    }
    // Our own world, a join, a trip: the game's own business.
    for (const int kind : {0, 1, 2}) {
        for (const int state : {0, 1, 4, 5, 6, 7}) {
            Game g;
            g.joins();
            g.m.kind = kind;
            g.state = state;
            g.travels(kHostsGrace);
            const bool sent = coop::deaths::send_home(g);
            check(sent == (kind != 0 && state != 4 && state != 7), "who is sent home", Load::Travel);
        }
    }
    {   // no place of our own is known: better the wrong place than none
        Game g;
        g.joins();
        g.m.own_map = kNone;
        g.state = 0;
        g.knell();
        check(!coop::deaths::send_home(g) && g.m.target == kFriendsMap, "no place of our own", Load::Knell);
    }
    return failed;
}

}  // namespace home_test
