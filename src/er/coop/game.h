// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the game's own session and its loads, for session.cpp (the addresses: addr.h; what they are: the game's
// code of 2.7.2.0). Everything here runs on the game's main thread, from the co-op's tick, unless it says otherwise.
//
// The game's session manager holds two numbers. The session state (+Ch): whether there is a session, and whose. The
// protocol state (+10h): how far the join or the load is; 6 is "in the session". Its state 7 is the game's own "loading,
// and the session stays": the state every load of ours takes here (a trip, below).

#include "invasion.h"

#include <cstdint>
#include <string>
#include <vector>

namespace coop::game {

double now();  // seconds, from one clock for the whole co-op session

enum SessionState : int {
    kNoSession = 0, kCreating = 1, kCreateFailed = 2, kHosting = 3, kJoining = 4, kJoinFailed = 5, kJoined = 6, kLeaving = 7
};
constexpr int kProtocolArrival = 4;  // a guest's: the load into the host's world is asked for (5: it runs)
constexpr int kProtocolIn = 6;
constexpr int kProtocolTrip = 7;

// A place as the game keeps it: the map block and the position within it. The angle is the character's, in radians.
struct Place {
    uint32_t map = 0xFFFFFFFF;  // area << 24 | gridX << 16 | gridZ << 8 | index
    float pos[3] = {};
    float angle = 0;
};
std::string map_name(uint32_t map);  // "m60_42_36_00"

// ---------------------------------------------------------------- the character and the world
bool in_game();    // our character exists
bool loading();    // a load runs, or is asked for
bool world_gone();  // ... and the old world is gone or stands still: not yet while we choose between a stake and a grace (leaving.h)
bool standing();   // in_game and in a block, no load, and the game counts us as in the session (or there is none)
bool own_world();  // the loaded world is our own
// A fight begun at a sign (signfight.h), as the game's party record has it.
constexpr int kNoSign = 0, kSignAsked = 1, kSignLoads = 2, kSignThere = 3;  // there: the world of one of the story's people
int sign_step();
bool sign_begins();  // asked for, or on the way into it
// We are in there, or in the load that takes us there and has left the host's world: the flags in use are that person's.
bool persons_world();
bool quit_asked();  // the player quits: to the title, or to the desktop
bool own_place(Place* out);
std::string weather_awaited();  // the weather that holds a load up, in words; "" for none
// The grace we rested at or travelled to last: its entity, the number the game's own travel takes. 0: none.
uint32_t last_grace();
std::wstring own_name();
std::wstring own_character();  // whose save this is: the place in the save file and the name. Empty: not known
int own_level();

// What two games must have in common to play together. False while the game has not loaded it (the map list: no world).
bool regulation(uint32_t* version, uint8_t hash[32]);
bool map_list(uint8_t hash[32], int* maps);

// ---------------------------------------------------------------- the session
struct SessionMember {
    uint64_t id = 0;
    bool host = false, self = false;
    bool arriving = false;  // its load into this world is not over
};
bool session_manager();  // the game has made it
int session_state();
int protocol_state();
std::vector<SessionMember> session_members();
bool session_member(uint64_t id, SessionMember* out);
// As the host: the highest place a player has in the session, 0 for ourselves alone (roomlogic.h).
int last_place();
// Another player's character in our world (its PlayerIns), 0 when it has none here.
uintptr_t player_of(uint64_t id);

// The state is 0 or a failed one: a session of `max` players is made; kCreating, then kHosting.
bool create_session(int max);
// The hosted session's invitation (the Steam lobby the game made for it): 8 bytes.
bool invitation(uint8_t out[8]);
// Into the world the invitation leads to, at `at`: as a friend (kind 0, character type 1, join type -1), or as an invader
// (kind 1, 15 and -3: the Bloody Finger). The game does the rest: kJoining, kJoined, the load, kProtocolIn. False, or a
// join that fails later: undo_join().
bool join_session(const uint8_t invitation[8], const Place& at, int max, bool invader);
// A join that ended before its load: the session dropped, and what the join wrote into the game taken back.
void undo_join();
// Our own leave: the host's ends the session for all, a guest's takes it home (the game loads its own world).
void leave_session();
// The load of our own world that the game asks for five seconds after its session has ended in another player's (a timer of
// its scripts), asked for by us: session.cpp, when the game does not. False: not now, or the game has not taken it.
bool ask_way_home();
bool fallen();       // our character lies dead
bool scene_plays();  // a cutscene: the scripts' timers stand still
bool way_home_counted();       // its timer is there, or the scripts stand still and may yet begin it. Else nothing will come
std::string way_home_state();  // for the log: what the game's own way home waits for
// A visitor's own game has begun its way home: the host is gone from it, or it was sent away. True before the game's count
// of players changes, and until the load; our session may hear of the end up to a second later.
bool way_home_begun();
// A session that is only being made, that failed, or that the game does not get out of: dropped at once.
void abort_session();
void send_away(uint64_t id);  // a host's: out of the session

// ---------------------------------------------------------------- invasions
bool down();              // our character is dead
bool in_combat();         // the map's own lock
bool invaders_may_come();  // the game knows invasions where our character stands (not in the Roundtable Hold, for one)
bool invaders_may_come(uint32_t region);  // ... and in this play region, by this world's flags of now
// The play region our character stands in (PlayRegionParam), 0: not known. Every boss's hall has one of its own, by a volume of the
// map or by its floor, and the game never lets an invader into it; before most fog doors a small volume has the outside's.
uint32_t own_region();
// One of the game's invasion spots near our own character: the game's search among those of the loaded maps in our play
// region, farther along the way than we are and 10 to 80 metres off; has it no two of those, any of the region, however far.
// It finds none in a region of the open world whose bosses are dead; `whatever_boss`: they do not matter.
bool invasion_spot(bool whatever_boss, Place* out);
float metres(const Place& a, const Place& b);  // below 0: not known in this world
// An invader's own load to another place of this world, and the others' games are told as the game's own way tells them.
bool move_to(const Place& to);
bool give_rune_arcs(int n);
// As the host: the blocks of the map that this player owns, each with everybody who has it loaded; and another owner for one.
std::vector<invasion::Held> blocks_of(uint64_t owner);
bool give_block(uint32_t block, uint64_t to);

// ---------------------------------------------------------------- trips
// A load of ours that keeps the session, whoever asked for it: map travel, a grace, a warp, a death. The game leaves its
// session for such a load in another player's world, or takes everyone along; with protocol state 7 and no waiting for the
// others it does neither. The hooks on the game's reload (and on its own "load together") set that state, and the watch in
// tick() sees to it that it ends.
//
// What a host at state 7 can miss, read in the game's code: nothing that is asked for once. The receive loop reads the
// early messages in every state; the others it does not read, and they stay queued in the session library, in order,
// until state 6. Early are both halves of the blocks' owners (packet 35: taken by the owner object each frame, also in a
// load) and the joiner's side of a join (packet A is put on a list in state 7 and answered, with everything a joiner
// waits for, when the state is 6 again; packet 77 the same way). One hole is left: a member who joins while no world is
// loaded at all is sent away by the game (it needs FieldArea). So the session lets nobody in during a trip
// (session.cpp: the knock waits), and a guest that is on its way in tries once more when its host sets out.
enum class TripEnd {
    Arrived,    // the load is over and we stand in the world
    NotLoaded,  // no load came of it: the session goes on where we were
    Lost,       // the title, or a load that failed: the session cannot go on
    GaveUp,     // three minutes without an end
    Gone,       // the session ended meanwhile
};
struct Rules {
    // A session of ours is up and nobody has asked to leave it: loads are trips, and the game's own leaves that only make
    // sense in its own multiplayer do nothing.
    bool (*keep)() = nullptr;
    // A trip begins, before the game does anything for it. `grace`: where it goes when it is a travel to a grace (the map,
    // a grace's menu, travel_to_grace), else 0.
    void (*trip_begins)(uint32_t grace) = nullptr;
    void (*trip_ends)(TripEnd how, double seconds) = nullptr;
};
void set_rules(const Rules& rules);
bool on_trip();
// The game's own travel to a grace, from anywhere. False: not now (no character, a load). The caller has made sure that
// the player is not in combat.
bool travel_to_grace(uint32_t grace);
// A load of the loaded world with the character put at a place of ours. For the Death Knell and the Vigil Soapstone.
bool reload_to(const Place& to);

// ---------------------------------------------------------------- install
// After dearxan has run (Arxan keeps nearly all of this code encrypted before). False: the co-op stays off (why()); a site
// with other bytes than expected is named, and none of the patches is left half done.
bool install();
const char* why();
void tick();
void log_state();  // for the test commands

}  // namespace coop::game
