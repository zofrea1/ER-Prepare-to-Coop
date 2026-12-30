// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a boss fight counts from the press at the mist on, not from the boss's bar.
//
// A rest puts all scripts of the world back to their beginning, also the one that is about to wake the boss: whoever goes
// through the mist at that moment stands before a boss who never wakes, and the flag that says that somebody is through is off
// again (seen on two PCs, 2026-12-25: a walk of 3.2 seconds, and the bar 0.3 seconds after it). So the bosses are added to our
// fight before their bars are up, by what the game's scripts themselves say:
//   the walk     our own game has passed the wait for the button in the script of a wall of mist (9005800 and its like). Until
//                that script is at its beginning again: that is the walk, and up to three seconds for a player who does not come
//                through. Behind a few walls (Start::deep) the boss waits for more: until that has happened, but kDeep at most.
//   the trigger  a script that raises a boss's bar has passed the wait that it begins the fight with, by itself or because
//                another player's game has. Until the bar is up, the script has ended or begun anew, or kToBar is over. Whether
//                we are in that fight is said by the room (bossrooms.h), as for the bar itself.
// Standing in a room is no sign: a boss who never begins would hold up everybody's rest, and one who is beaten too. A beaten
// boss's script ends before its trigger, and its wall of mist is gone.
// Who comes late: the first form's script passes its trigger when a later form is fought already. That begins nothing. And whoever
// is still on the way to such a fight is on the way to that form, also before its bar is up in their game.
// A field boss needs no line: his script waits for nothing but his own fight, and passes that again after a rest.
// No game code here: tests\er_fightstart_test.cpp compiles it alone. The tables are tools\make_er_fightstarts.py's.
#include "teamlogic.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace coop::fightstart {

struct Start {
    uint32_t event;
    uint16_t line[3];  // the waits that begin the fight; 0: no more
    uint32_t won;      // the flag for a boss who is beaten
    struct {
        uint32_t chr;  // his number in the map's data; 0: no more
        int32_t bar;   // the name on his bar
    } boss[3];
    float near;  // it begins too when our player is as near as that to the first of them (metres); 0: it does not
    bool deep;   // it waits for more than somebody who has come through the mist
    bool bar;    // false: this form is fought without a bar, until he falls (Midra's first)
};
struct Door {
    uint32_t event;
    uint16_t line;            // the wait for the button
    uint32_t won, region;     // of the boss behind it; where the walk ends. Below 100: the script's own parameter that stands there
    uint32_t inside;          // who stands in this region is let past without the button, and again and again (Ymir's); 0: nobody
};
const Start* starts(size_t* count);
const Door* doors(size_t* count);
bool watched(uint32_t event, uint32_t line);
// The scripts of one fight are its forms, in the table's order. Is `shown` the bar of a later form than this script's `bar`?
bool later_form(uint32_t event, int32_t bar, int32_t shown);
// The bosses with this name on their bar: `fn(chr, won)`, until one says true.
template <class Fn>
bool any_named(int32_t bar, Fn fn) {
    size_t n = 0;
    const Start* const all = starts(&n);
    for (size_t i = 0; i < n; ++i) {
        for (const auto& one : all[i].boss) {
            if (one.chr && one.bar == bar && fn(one.chr, all[i].won)) return true;
        }
    }
    return false;
}

struct Eyes {
    virtual ~Eyes() = default;
    virtual double now() = 0;
    virtual bool scene() = 0;  // a cutscene plays: the scripts stand still
    virtual bool flag(uint32_t flag) = 0;
    virtual uint32_t parameter(uintptr_t script, uint32_t at) = 0;
    // The line that this running script goes on with (while it waits: the one after its wait), -1: it has ended.
    virtual int next_line(uintptr_t script, uint32_t event) = 0;
    virtual bool boss(uint32_t chr, int32_t bar, teamlogic::Boss* b) = 0;  // false: not loaded here, or dead
    virtual bool spent(uint32_t chr) = 0;  // his form is over (bossbars.h): dead, nearly, or hurt and switched off
    virtual float metres_to(const teamlogic::Boss& boss) = 0;               // below 0: not loaded
    virtual bool stands_in(uint32_t region) = 0;                            // our player
    virtual void in_room(const teamlogic::Boss& boss) = 0;                  // we are where he is fought (bossrooms.h)
    virtual void log(const char* what, int32_t bar) = 0;
};

class Starts {
public:
    explicit Starts(Eyes& eyes) : eyes_(eyes) {}
    // A script goes past this wait: `own`, our game itself has passed it, else another player's packet lets it past.
    void passed(uintptr_t script, uint32_t event, uint32_t line, bool own);
    void begins_anew();  // the world is put back
    void load_begins(bool fighting);  // `fighting`: we are alive and in a fight, so the load is a scene of it (or the Memory of Grace)
    // Each tick that our world is there; `bars`: what the screen shows.
    void tick(const teamlogic::Fight& bars);
    teamlogic::Fight with_begun(const teamlogic::Fight& bars) const;  // ... and those whose fight has begun
    void on_the_way(const teamlogic::Fight& bars, teamlogic::Fight* f) const;  // adds whom we are walking to

    static constexpr double kTurn = 0.5;   // a script that has passed a wait goes on within that time
    static constexpr double kToBar = 30;   // (without scenes. The longest that the scripts wait there is 11 seconds)
    static constexpr double kWalk = 15;    // (without scenes. The longest is 13: into the fight of Fia's champions)
    static constexpr double kThrough = 1;  // from the end of the walk to the trigger
    static constexpr double kDeep = 120;   // the same behind a wall with more before the boss

private:
    struct Begun {
        const Start* start;
        uintptr_t script;
        uint32_t line;
        double at, spent;
    };
    struct Walk {
        uintptr_t script = 0;  // 0: none
        uint32_t event = 0, line = 0, won = 0, region = 0;
        double at = 0, ended = -1;
        bool through = false;
    };
    const char* over(Begun& b, const teamlogic::Fight& bars);  // why; null: it goes on
    const char* walk_over(const teamlogic::Fight& bars);
    bool back(uintptr_t script, uint32_t event, uint32_t line, double at, bool* ended);
    std::vector<teamlogic::Boss> behind(uint32_t won, const teamlogic::Fight& bars) const;
    Eyes& eyes_;
    std::vector<Begun> begun_;
    Walk walk_;
    teamlogic::Fight bars_;  // what the screen showed in the last tick
    double last_ = -1, looked_ = -1e9;
    bool look_ = false;  // this tick asks where the scripts are: not each one
};

}  // namespace coop::fightstart
