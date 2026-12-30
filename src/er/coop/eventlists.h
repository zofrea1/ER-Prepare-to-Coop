// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the map scripts' events that are an exception in a session of ours (ownworld.h), by their ids in the
// game's event files. No game code here: tests\er\ownworld_test.cpp compiles this alone, and tools\check_event_lists.py
// holds the lists against the event files.

#include <cstddef>
#include <cstdint>

namespace coop::eventlists {

// A guest's scripts run as in its own world. These alone still see that it is another's: what the host decides, and what
// works out the world's flags from the player's own marks.
bool keeps_world_answer(uint32_t event);
// The same for a script that does not ask whose world it is: what it writes into the world's flags is left out for a guest.
bool writes_from_own_marks(uint32_t event);
// Scripts that clear, at the start of their map, where a fight there stands. That is left out, for the host too, while a
// friend is in that fight.
struct Forgets {
    uint32_t event;
    uint32_t in_it;  // the player's own mark that is on while they are in the fight
};
const Forgets* forgets_a_fight(size_t* count);

// A flag that a talk script asks for and that a guest's game always answers with no: the talk then does not offer what is
// the host's alone: the burning, the next journey, and Melina's ride to the Roundtable. (For that the script waits which only the
// host's game runs, 945: it would carry the host off.)
bool hidden_from_guests(uint32_t talk, uint32_t flag);

// They wait for the marks of the player's own burns and eyes to change, and then paint the face. The marks of the host's world
// come with the arrival, and are no change of ours.
bool paints_the_face(uint32_t event);

// Ways that the game closes while more than one player is there (waygates, chests that carry off, Evergaols, the exits of
// dungeons, the walls at the door of a beaten boss, the signs of the story's people): open in a session of ours, for the
// host too.
bool counts_as_alone(uint32_t event);

// A boss's door as the game has it for guests: not for ours, who use the owner's.
bool guests_door(uint32_t event);
// The wall of mist at such a door: until its boss (the script's first parameter, his flag) is beaten, our guests have the owner's.
bool owners_wall(uint32_t event);
// One that is the only way in once the fight is on: for every player of a session of ours.
bool late_door(uint32_t event);

// Ambushes, and lifts not used yet, that wait for the owner of the world by its kind ("alive"): a phantom does not set them
// off. A guest of ours does.
bool waits_for_owner(uint32_t event);

// Over when the owner has gone away, "outside" or so many metres off: with us, when the last one of us has.
bool until_nobody(uint32_t event);

// The host's own way on that a friend's deed can set off while the host fights somewhere else: it begins when the host's
// fight is over.
bool after_the_fight(uint32_t event);

// Events that show a scene, carry the player off or move the place where it rises, when something happens that somebody
// else can have done. With the players apart that is for whoever is there, and for nobody else in the same map.
enum class Where : uint8_t {
    Boss,  // the player has stood in this region (behind a boss's door) since the last load
    In,    // the player stands in this region now
    Near,  // the player is that near to this character, region or thing
    Goal,  // the player is that near to where the event leads (an Evergaol's middle)
    Deed,  // the player's own game set this flag last. Not for an object's flag: each game that sees the chest opened sets it
};
struct Scene {
    uint32_t event;
    Where where;
    uint32_t id;
    float metres;
};
// Sorted by event; an event with several rows is for the player when one of them says so.
const Scene* scenes(size_t* count);

}  // namespace coop::eventlists
