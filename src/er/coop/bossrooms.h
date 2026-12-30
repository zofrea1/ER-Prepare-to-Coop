// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: which of the bosses whose bars are up we are really fighting.
//
// A boss's bar alone does not say it. In a dungeon it comes up in the game of everybody who has the boss loaded, also for
// one who stands before the fog door: the script waits for one player in the room, and the end of that wait goes to all. A
// field boss's bar comes up when it fights any of the team, however far away (the game's test, DB6320, goes by the enemy's
// target and by no distance). So this file asks where the player is:
//   a room      has our player stood in the region behind the boss's door since the last load? The scripts' own region.
//               Whoever walks in later is in from then on. A scene that carries the player elsewhere in the fight, with a
//               load or without, changes nothing; our own death does.
//               That region is a small box, and who is set down in the hall by a load or by the Death Knell never stands in it.
//               They count as come in when a teammate who stands in this boss's fight is in the same hall. Every hall has a play
//               region of its own, which the game never lets an invader into (two of them have a second floor far below, in the
//               same one: fightplace.h). Only who has been set down is asked, and only
//               until they leave that region: that a hall's floor ends at its fog is not shown for each of them, and to wait
//               right before the fog is common.
//   the field   for a boss of the open world without a fog door: nearer than 70 metres; out again beyond 120. The game's
//               own two distances for a field boss that asks for one (event 2052400202).
// No game code here: tests\er_team_test.cpp compiles it alone, and tools\check_boss_rooms.py holds the table against the
// event files.
#include "teamlogic.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace coop::bossrooms {

struct Room {
    int32_t name;        // the bar's name, which tells the form
    uint32_t region[2];  // stood in one of these ...
    float metres;        // ... or as near as this; 0: no matter
};
const Room* rooms(size_t* count);
// A script of the map begins this boss's fight, and it goes on until the scripts begin anew, whoever is still there. The
// others of the open world notice a player, and go home by themselves when nobody is left.
bool by_script(const teamlogic::Boss& boss);
// One of these bosses is fought by a script of its map (by_script): whoever comes from elsewhere into its hall has not come by its
// door. The others count whoever is near them.
bool in_a_hall(const teamlogic::Fight& fight);
// Is in this boss's fight and stands. (Not who has fallen in it and watches, nor who is on the way in: two who have been set down
// there would hold each other in a fight that nobody is in.)
inline bool stands_in_fight(const teamlogic::Status& s, const teamlogic::Boss& boss) {
    for (const teamlogic::Boss& b : s.fight.boss) {
        if (b.same(boss)) return s.phase == teamlogic::Phase::Standing;
    }
    return false;
}

struct Eyes;
// Our player is within the field's distance of one of these bosses, who is of the open world and has no fog door. The bar of such a
// one is up only while he fights (common event 90005870): out of it, this is all that tells who is still there.
bool beside(const teamlogic::Fight& fight, Eyes& eyes);

constexpr float kFieldNear = 70, kLeaves = 50;  // (a distance is left kLeaves metres farther out than it is reached)

struct Eyes {
    virtual ~Eyes() = default;
    virtual bool stands_in(uint32_t region) = 0;              // our player, now
    virtual float metres_to(const teamlogic::Boss& boss) = 0;  // below 0: the boss is not loaded here
    virtual void log(const char* what, const teamlogic::Boss& boss) = 0;
    virtual uint32_t region() = 0;           // the play region our player stands in, 0: not known (that is no place)
    virtual bool is_hall(uint32_t region) = 0;  // the game never lets an invader in there
    // A co-op player who stands, and is in this boss's fight, is in this region and on our floor of it. (Never for an invader, or in a person's world.)
    virtual bool fought_beside(const teamlogic::Boss& boss, uint32_t region) = 0;
    virtual uint32_t ground() = 0;                    // ground_at, for our player
    virtual void set_down_in(uint32_t region) = 0;    // we count as in this room now, and have not come by its door
};

// A boss who waits far from his door: our player may be set down on his ground (a save loaded there, a teammate's session, the
// Death Knell) long before his fight begins, when nothing else says it. The region of his door, or 0. Only the Fire Giant is so:
// 200 m from one of his two walls and 160 m from the other. The game has a play region of its own for his ground, but it reaches
// out behind the second wall, as far as a place where players rise again: so our player is to be on the inner side of both.
uint32_t ground_at(uint32_t play_region, uint32_t map, const float pos[3]);

class Rooms {
public:
    explicit Rooms(Eyes& eyes) : eyes_(eyes) {}
    // Each tick while our character stands in the world: `map` is where, `bars` what the screen shows. The bosses of these
    // that we fight. `now`: seconds.
    teamlogic::Fight ours(const teamlogic::Fight& bars, uint32_t map, double now = 0);
    // Have we stood in the room of the fight whose flag this is (31032805: the regions 3103280_)? Yes for a room that the
    // table does not know.
    bool came_in(uint32_t fight) const;
    // A load begins: `fighting`, we are alive and in a fight. It goes on where the load takes us, if its boss is there. The Grafted
    // Scion's is not: his script carries the beaten player off alive, and leaves his bar up. So a bar from before the load whose
    // boss has not been loaded for kGone counts no longer.
    void load_begins(bool fighting);
    // Our player has been put somewhere else without a load.
    void set_down();
    // The script that begins this boss's fight has found our player near him, and asks for no region: that is his room.
    void in_room(const teamlogic::Boss& boss);
    // A boss's scene has been shown to us. It may put us down past the region of his door (Messmer's does): this one.
    void in_room(uint32_t region) { stood_.insert(region); }
    // The region we are set down in counts once it has stayed the same for so long: at first it may still be the last one's.
    static constexpr double kSettles = 1;
    static constexpr double kGone = 10;

private:
    bool inside(const teamlogic::Boss& boss);
    void come_in_beside(const teamlogic::Fight& bars, double now);
    struct Seen {
        teamlogic::Boss boss;
        bool in = false, told = false;
        bool carried = false;  // from before a load, and its boss has not been here since
        double since = -1;     // ... which we have seen from then on
    };
    bool gone(Seen* s, double now);
    Eyes& eyes_;
    std::set<uint32_t> stood_;  // the regions of the table that we have stood in
    std::set<uint32_t> here_;   // those of the map we are in
    uint32_t map_ = 0;
    std::vector<Seen> seen_;    // the bosses whose bars are up
    enum class Landing : uint8_t { None, Settles, InHall } landing_ = Landing::None;
    uint32_t landed_ = 0;   // the region we have been set down in
    double landed_at_ = -1;  // since when it is that one, below 0: not asked yet
};

}  // namespace coop::bossrooms
