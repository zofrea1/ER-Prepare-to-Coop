// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a fight that goes on in another place, and somebody who comes late to it.
//
// Two bosses are fought in two places of one map, far below each other: Rennala, whose moon rises 993 m under her library, and
// Radagon, 818 m over the Elden Beast. Only the scene between the two forms leads down, for whoever is there when it plays. In the
// game by itself everybody is. Of ours, somebody may come through the mist, or before the Fractured Marika, when the scene is long
// over: they stood in an empty hall beside the first body, in the fight by all that the game asks for (the region, and the play region
// too: both floors of each hall have the same), and nothing took them to it (seen by the tester with the Elden Beast, 2026-12-27).
//
// So whoever is in such a fight, by the bar and the room, but not in its place, while a teammate fights him there, is set down where
// the scene puts those who do not own the world. After the first form's script has gone past its wait, whose lines come before; it may
// wait for a place that they have walked past, so not for ever.
// Once. If they are still not there after it, once more through a load. A scene that is still to come here, or plays, is no reason: the
// second bar comes up behind it. (It does not come up at all where our game has not loaded that body. Then the first one's stands there,
// dead: that is taken for the same, only after a longer time on our feet, for the scene may be about to begin here.)
// And his mind: with it switched off here he stands like a statue in our game, for a copy takes no places and no motions then
// (enemies.h). Each game's own scripts switch it off at the start of the map. The Elden Beast's is put on again by the scene's script,
// in every game; Rennala's by the first form's, for who stands right behind the mist with the fight's flag on: never for one who was set
// down in the hall (seen by the tester: she stood for four minutes), nor after a load that ends down there. So whoever is down there gets
// it switched on. No script switches it off again as long as either fight lasts.
//
// When nobody fights down there any more, nothing is done, and whoever is still up there is not in that fight: else the last one who
// has fallen below would wait for them. So the fight starts over, for everybody.
//
// And the flag that says "the fight is on" (the third of the music script's own numbers). It is put on at the wall of mist, by whoever
// goes through; Radagon has none, and the script that begins his fight has done it before a late one's own music script puts it
// off again, as it does at each start of the map. So it is put on here.
//
// No game code: team.cpp gives it the game, tests\er\fightstart_test.cpp a made-up one. tools\check_boss_rooms.py holds the table
// against the event files and the maps, and names every fight that would need a row.
#include "teamlogic.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>

namespace coop::fightplace {

struct Goes {
    int32_t first, second;  // the names on the bars
    uint32_t won, fight;    // flags: he is beaten (it has the number of the second one's body in the map); the fight is on
    uint32_t script;        // the first form's
    uint32_t area;          // where the scene of the second one puts whoever does not own the world. The same in numbers:
    uint32_t map;
    float pos[3];
    float degrees;
};
inline constexpr Goes kGoes[] = {
    {902030000, 902030001, 14000800, 14002805, 14002810, 14002806, 0x0E000000, {54.617f, -838.718f, -36.415f}, -128.1f},   // Rennala
    {902190000, 902200000, 19000800, 19002805, 19002810, 19002813, 0x13000000, {203.485f, -719.985f, -658.867f}, -24.7f},  // the Elden Beast
};

// No hall is as high as this, and no two floors that share a play region are as near to each other.
constexpr float kFloor = 100;
inline bool in_the_open(uint32_t map) { return map >> 24 == 60 || map >> 24 == 61; }
// Two places of one play region: are they on the same floor? (Heights in two blocks can be compared in the open world only.)
inline bool one_floor(uint32_t map, float height, uint32_t other_map, float other_height) {
    if (map != other_map && !(in_the_open(map) && in_the_open(other_map))) return true;
    return std::fabs(height - other_height) < kFloor;
}

enum class Took : uint8_t { No, InPlace, Load };
struct Eyes {
    virtual ~Eyes() = default;
    virtual double now() = 0;
    virtual bool flag(uint32_t flag) = 0;
    virtual bool free() = 0;                  // our player lives and stands, no scene plays and no load runs
    virtual bool there(const Goes& g) = 0;    // our player is on that floor (or it is not known where)
    virtual bool spent(const teamlogic::Boss& boss) = 0;  // bossbars.h
    virtual bool fought_there(const Goes& g) = 0;  // a teammate stands in the fight with the second form, on that floor
    virtual Took take(const Goes& g, bool load) = 0;  // sets us down; `load`: not in place
    virtual void fight_is_on(uint32_t flag) = 0;      // puts it on in our own game
    virtual bool mindless(const Goes& g) = 0;         // the second one's body is here, alive and not hidden, its mind switched off
    virtual void mind_on(const Goes& g) = 0;          // switches it on in our own game
    virtual void log(const char* what, int32_t bar) = 0;
};

class Follow {
public:
    explicit Follow(Eyes& eyes) : eyes_(eyes) {}
    void passed(uint32_t script);  // the script that begins a form has gone past its wait here
    void begins_anew();  // all scripts of the world
    void load_begins();
    // Each frame in a session of ours: the bars that the screen shows, and the bosses that we fight by our room (bossrooms.h). Takes out
    // of these who is fought elsewhere, unless we are about to be there.
    void tick(const teamlogic::Fight& bars, teamlogic::Fight* ours);
    bool loads() const { return own_load_; }  // the load that comes is ours, into the fight

    static constexpr double kAfter = 1, kNotPassed = 5, kNoBar = 10, kAgain = 0.5, kArrives = 5, kFlagOff = 3, kMindless = 1;  // seconds
    static constexpr int kTries = 2;

private:
    void flags(const teamlogic::Fight& ours, double now);
    void mind(const Goes* here, double now);
    Eyes& eyes_;
    std::set<uint32_t> passed_;
    double since_ = -1, next_ = 0;  // since when we are in a fight that goes on elsewhere, below 0: we are not
    int tries_ = 0;
    bool own_load_ = false;
    double mindless_since_ = -1;
    double off_since_[sizeof(kGoes) / sizeof(kGoes[0])] = {-1, -1};
};

}  // namespace coop::fightplace
