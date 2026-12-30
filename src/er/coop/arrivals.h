// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how a player appears after a load.
//
// For ourselves. After every load the game has us rise (InGameStart, 59A690): in our own world with motion 63000, some two
// seconds, in another's with the motion of the summoned, 63010 or 63020, four to six. Both ask one byte first, "this arrival has
// no motion" (GameMan+BF4h, which the game's own script warps set, and one load uses up), and with it on the end of the motion
// comes at once, with all that hangs on it. In a session a travel is such a load: we stand, and may move. The summoned one's
// motion stays where the base game means it: at the way into a world (a join, a sign), for an invader, and with the Death Knell.
//
// For the others. They see the light of that motion, and hear it, where a player appears after a travel: effect 30320, which
// brings its own sound (WarpEffects). Where they set out from there is one too, while their character stands there still.
//
// No game code: arrivals.cpp gives it the game, tests/er_arrivals_test.h plays it.

#include "visible.h"

#include <cstdint>

namespace coop::arrivals {

// ---------------------------------------------------------------- our own load
struct Load {
    bool together = false;  // host or co-op guest of a session
    bool arrived = false;   // ... and in its world already: this is not the way in
    bool person = false;    // into the world of one of the story's people (signfight.h)
    bool knell = false;     // with the Death Knell, or to a sign: knell.cpp has its motion
    bool guest = false;
    bool home = false;      // the way home out of another's world
};
// No motion of the game's.
inline bool plain(const Load& l) {
    if (l.home) return true;
    if (!l.together || !l.arrived || l.person) return false;
    return !l.knell || !l.guest;  // (a guest's Knell uses the game's; a host's would only be in the way of ours)
}
// The others are to show our light: no motion brings one.
inline bool light_for_us(const Load& l) { return plain(l) && !l.home && !l.knell; }

// ---------------------------------------------------------------- another player
// What they say of themselves.
struct Word {
    bool trip = false;     // a load of theirs has begun and is not over. (`loading` alone is also somebody in no block for a moment.)
    bool loading = false;  // they stand in no loaded world, or are on the way into this one
    bool light = false;    // light_for_us, of theirs: told a moment after the load has begun
    bool dead = false;
};
// What our game has of them.
struct Look {
    bool here = true;   // we are in a loaded world
    bool seen = false;  // their character is in it, and not out of sight (visible.h)
    bool there = false;  // ... and stands where they say they are
    bool far = false;    // where they say they are is kFar from us, or more
    visible::Where place = visible::Where::Unknown;
};
// Somebody goes from here or comes. Each travel of theirs has one of both, with a light or with the reason why there is none.
enum class Why : uint8_t {
    Light,      // there is one
    Unseen,     // they were not to be seen here
    Fallen,     // the body of who has fallen just goes
    OwnMotion,  // a load, but no travel (a Death Knell, a sign): the game's motion has its light
    WeLoad,     // our own load takes them out of sight, or brought them back
    Elsewhere,  // they are where nothing is loaded here
    NoWord,     // their character went, and no word of a load came
    First,      // the way into this world has its own
    OnFoot,     // they have come back without a load
    Missed,     // we stood later than they did
    Never,      // their character has not come
    Far,        // ... and need not: the game does not move it so far away from us, and nobody sees it
    TravelsOn,  // the next travel began before
    kCount
};
struct News {
    enum What : uint8_t { None, Goes, Comes };
    What what = None;
    Why why = Why::Light;
};

// A character stays in our world while its player loads, standing still, and is moved to the new place, if it is near enough: it
// goes and comes by their word, not by being made anew.
class Other {
public:
    // Our own load was over so long after they stood: we have missed it. And so long the word of their load may come after their
    // character has gone, and the word that it is a travel after that.
    static constexpr double kJustNow = 1;
    // A travel whose character has not come to us so long after they stood is one that we cannot see.
    static constexpr double kNeverCame = 20;

    // Each frame. One piece of news at a time; the next frame has the next.
    News next(const Word& w, const Look& l, double now) {
        const bool away = w.trip || w.loading;
        if (!l.here) ours_ = now;
        if (!away && !trip_) dead_ = w.dead;
        if (!away && !stands_) stood_ = now;
        stands_ = !away;
        if (w.trip && !trip_) {
            trip_ = true;
            light_ = told_ = false;
            began_ = now;
            if (coming_) return comes(Why::TravelsOn, false);
        }
        if (w.trip && w.light) light_ = true;
        if (trip_ && !away) {
            trip_ = false;
            coming_ = told_ || light_;  // (else nothing came of it, and they have not been away)
        }
        return l.here ? look(l, now) : we_load();
    }
    // They were last told to be here.
    bool here() const { return here_ || gone_ >= 0; }

private:
    News we_load() {
        if (!here() && (told_ || !trip_)) return {};
        return goes(Why::WeLoad);
    }
    News look(const Look& l, double now) {
        if (here_ && !l.seen) here_ = false, gone_ = now;
        if (!told_) {
            if (!here()) return goes(Why::Unseen);
            if (light_) return goes(dead_ ? Why::Fallen : Why::Light);
            if (now - began_ > kJustNow) return goes(Why::OwnMotion);
            if (trip_) return {};
            told_ = true;
        }
        if (gone_ >= 0) {
            const bool elsewhere = l.place == visible::Where::Nowhere;
            if (elsewhere || now - gone_ > kJustNow) return goes(elsewhere ? Why::Elsewhere : Why::NoWord);
            if (l.seen) here_ = true, gone_ = -1;  // (made anew)
            return {};
        }
        if (here_ || !stands_) return {};
        if (coming_ && l.place == visible::Where::Nowhere) return comes(Why::Elsewhere, false);
        if (l.seen && l.place == visible::Where::Known && (l.there || !coming_)) {
            const bool ours = ours_ > stood_ + kJustNow;
            return comes(coming_ ? ours ? Why::Missed : light_ ? Why::Light : Why::OwnMotion : ours ? Why::WeLoad : first_ ? Why::First : Why::OnFoot, true);
        }
        if (coming_ && now - (ours_ > stood_ ? ours_ : stood_) > kNeverCame) {
            // (from one far place to another: their character stands at the first one still, and comes with their next travel to us)
            return l.seen && l.far ? comes(Why::Far, true) : comes(Why::Never, false);
        }
        return {};
    }
    News goes(Why why) {
        here_ = false;
        gone_ = -1;
        told_ = true;
        return {News::Goes, why};
    }
    News comes(Why why, bool here) {
        here_ = here;
        coming_ = false;
        if (here) first_ = false;
        return {News::Comes, why};
    }

    bool stands_ = false, trip_ = false, light_ = false, dead_ = false;
    bool told_ = true;  // the begin of their load has had its news
    bool here_ = false, coming_ = false, first_ = true;
    double stood_ = -1e9, ours_ = -1e9, began_ = 0;
    double gone_ = -1;  // their character is gone since, and nothing has been told yet
};

// ---------------------------------------------------------------- in the game
constexpr double kArrival = 5;    // seconds: the motion's own
constexpr double kDeparture = 1;  // ... and longer, as long as their character still stands there
constexpr float kThere = 10;      // metres: their word of where they are is a second old at most
// Metres. Seen on two PCs, 2026-12-25: from 1142 to 775 and back the character stayed where it was; to 423 it came from 1142, and
// from 422 it went to 775. Where between the two the game's own limit lies is not known; only the log's word hangs on it.
constexpr float kFar = 500;

// WarpEffects: the light and the sound of the others. Any thread.
void configure(bool lights);
// After dearxan. False: a hook did not go in, and the game's motions stay.
bool install();
// Game thread, every frame, before late.cpp, which says when a friend's character is in our world.
void tick();
void appears(uint64_t id, uintptr_t chr);
// For what we tell the others (protocol.h, kInfoTravels).
bool light_for_us();
bool command(const char* what);  // a test's: "arrival" or "departure", where we stand

}  // namespace coop::arrivals
