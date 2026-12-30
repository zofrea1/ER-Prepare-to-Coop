// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: whether the Death Knell may take us somewhere now, and which way it goes. No game code: knell.cpp gives it the
// game, tests/er_knell_test.h a made-up one.

#include <cstdint>

namespace coop::knell {

// Why not. In the order in which they are looked at.
enum class No : uint8_t {
    None,       // nothing is in the way
    NoSession,  // alone, or we are leaving
    NotHere,    // no character that stands in the world: a load, a trip, the title
    Down,       // we have fallen
    BossFight,
    Invader,  // we are in the fight with one
    NoPlace,   // the place is none
    NoGround,  // nothing to stand on is there: a sign whose ground is gone, or a test that asks for the warp in place
    // ... and right before the trip: something has our body, or the world is being put back
    Resting,    // at a grace
    Resetting,  // a rest's reset of the world is under way
    OffGround,  // on a ladder, falling, or on the way into the saddle
    Item        // the game says no to the item: a talk, an effect, or it is not carried any more
};
inline const char* no_name(No n) {
    static const char* const kNames[] = {"nothing is in the way", "no session", "we do not stand in the world", "we have fallen",
                                         "a boss fight", "an invader is near", "no such place", "no ground is loaded there",
                                         "we sit at a grace", "the world is being put back after a rest",
                                         "a ladder, a fall or the way into the saddle", "the item cannot be used now"};
    return kNames[static_cast<int>(n)];
}

struct Situation {
    bool together = false;  // in a session of ours that nobody is leaving
    bool standing = false;  // our character is in a loaded world, and no trip runs
    bool down = false, boss_fight = false;
    bool combat = false;    // the map's own lock. The Knell does not ask for it: road()
    bool invaded = false;   // in the fight with an invader: who is in it does not travel (session::no_travel)
};
inline No refusal(const Situation& s) {
    if (!s.together) return No::NoSession;
    if (!s.standing) return No::NotHere;
    if (s.down) return No::Down;
    if (s.boss_fight) return No::BossFight;
    if (s.invaded) return No::Invader;
    return No::None;
}
// The Knell knows no combat, as in the other editions (the user, 2026-12-26). The game's lock is its battle music, and that plays
// also for who only stands near a friend's fight. What keeps the bell from being a free way out of a fight: any hit ends the
// view and the way (knellview.h, knellask.h), and it leads to nobody in a boss fight.

// A trip of one's own can begin by the game's own rule: what its map asks, and what our session adds to it. For the item of the
// game's that travels (multiuse.h), not for the Knell.
inline bool road(const Situation& s) { return refusal(s) == No::None && !s.combat; }

// What has our character's body, or the world, in the moment of the trip. The warp in place ends no action: it would set us
// down elsewhere, still climbing. A load in the first frames of a rest's reset would take the dead of before the rest along.
// Not asked at the ring: between the item's use and the trip there is the view, and the question to the other game.
struct Body {
    bool resting = false, resetting = false, off_ground = false, item_refused = false;
    bool thrown = false;  // the Knell itself has thrown us up (knellask.h): off the ground by that, and the item is behind us
};
inline No refusal(const Body& b) {
    if (b.resting) return No::Resting;
    if (b.resetting) return No::Resetting;
    if (b.off_ground && !b.thrown) return No::OffGround;
    if (b.item_refused && !b.thrown) return No::Item;
    return No::None;
}
// It is over in a moment, by itself or by the player: whoever has an answer already may wait for it.
inline bool passes(No n) { return n == No::Resetting || n == No::OffGround; }

enum class Way : uint8_t {
    Best,     // in place when that is possible, else a load
    InPlace,  // our character is put there, as the game's scripts do it
    Load,     // the world is loaded with us there; the session stays
};
struct Ground {
    bool known = false;    // the block is in this world now, loaded, and there is something to stand on
    bool mounted = false;  // we sit on Torrent: a load gets us off
    float at[3] = {};      // where one stands there, in this world
    bool nothing = false;  // a summon sign's place: the block is loaded, and there is nothing to stand on (any more)
};
struct Went {
    No no = No::None;
    Way way = Way::Best;
    bool began = false;
};

// What a trip would be now. Nothing is done yet.
struct Plan {
    No no = No::None;
    Way way = Way::Load;  // InPlace or Load
    Ground there;         // InPlace
};
// The game: Situation situation(); Body body(); bool is_place(const P&); Ground ground(const P&); void put(const Ground&, const P&);
// bool own_world(); void keep_world(); bool load(const P&).
template <class G, class P>
Plan plan(const G& g, const P& to, Way way = Way::Best) {
    Plan p;
    p.no = refusal(g.situation());
    if (p.no == No::None) p.no = refusal(g.body());
    if (p.no == No::None && !g.is_place(to)) p.no = No::NoPlace;
    if (p.no != No::None || way == Way::Load) return p;
    p.there = g.ground(to);
    const bool can = p.there.known && !p.there.mounted;
    // (nothing there: a load would set us down in the air)
    if (p.there.nothing || (way == Way::InPlace && !can)) p.no = No::NoGround;
    if (can) p.way = Way::InPlace;
    return p;
}
template <class G, class P>
Went go(G& g, const P& to, Way way = Way::Best) {
    const Plan p = plan(g, to, way);
    Went w;
    w.no = p.no;
    w.way = p.way;
    if (p.no != No::None) return w;
    if (p.way == Way::InPlace) {
        g.put(p.there, to);
        w.began = true;
        return w;
    }
    // A load asked for in this way starts our own world over, as a death does. Nobody has rested, so its dead and broken go
    // along. In another player's world they are the host's to tell.
    if (g.own_world()) g.keep_world();
    w.began = g.load(to);
    return w;
}

}  // namespace coop::knell
