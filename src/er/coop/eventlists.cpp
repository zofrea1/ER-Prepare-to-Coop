// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "eventlists.h"

#include <algorithm>
#include <iterator>

namespace coop::eventlists {
namespace {

// The host's game alone runs these, wherever the players are. Two reasons:
//   The host decides them: the start of a journey, the endings, the changes of the whole land, its ways between the parts
//   of the story.
//   They read marks of the player beside the world's (what it has taken, its great runes, graces, gestures) and write the
//   world's flags from them. In a guest's game those marks are the guest's own: a friend who is further in the game would
//   move the host's people, in the host's save, by joining alone. The port's workspace has a tool that plays every script
//   for such a guest and finds them (er-port, tools/data/ownmarks.py).
constexpr uint32_t kHostsWorld[] = {
    700,      701,      707,                 // the start of a journey; the mark of a lap
    715,      716,      717,                 // "the host is in a castle"
    900,      901,      902,                 // Leyndell and Farum Azula become others
    910,      916,      920,                 // the host's own ways between the parts of the story
    921,                                     // the needle against the brand of the Three Fingers: it asks for the host's brand
    945,      950,                           // more of those ways
    1420,                                    // a gesture for a fall in the last fight: the host's mark of it is there for all
    // What the graces, items and people of an area start elsewhere; the festival at Redmane Castle; a talk's scene.
    3040, 3041, 3042, 3043, 3044, 3045, 3046, 3049, 3056, 3059, 3081, 3082, 3083, 3084, 3085, 3086, 3087, 3088,
    3089, 3090, 3091, 3092, 3093, 3094, 3095, 3096, 3097, 3098, 3099,
    // Where each of the story's people stands: one script a person, the last of the person's twenty numbers. And, from 4600
    // on, what they have to say next.
    3119, 3179, 3199, 3239, 3279, 3299, 3379, 3399, 3419, 3439, 3459, 3479, 3499, 3559, 3579, 3599, 3619, 3639,
    3659, 3679, 3699, 3719, 3739, 3759, 3779, 3799, 3819, 3839, 3859, 3879, 3899, 3919, 3959, 3979, 4059, 4079,
    4119, 4139, 4159, 4179, 4199, 4219, 4239, 4259, 4279, 4299, 4319, 4339, 4359, 4379, 4399, 4419, 4439, 4459,
    4479, 4499, 4519, 4579, 4600, 4601, 4602, 4603, 4604, 4606, 4607, 4608, 4609, 4611, 4612, 4613, 4614, 4615,
    4616, 4617, 4619, 4620, 4621, 4622, 4623, 4624, 4625, 4626, 4627, 4719, 4739, 4843, 4844, 4845, 4846, 4847,
    4849, 4850, 4851, 4852, 4853, 4854, 4930, 4931, 4932,
    6901,     6906,     6907,                // what a new journey takes along
    9440,
    60701,                                   // the gestures: each one the player has, the world has too, and the other way
    11002548, 11053707,
    11100030, 11100031,                      // the next journey begins, asked for at the grace of the Roundtable; after an ending
    11100791, 11100796, 11100797, 11103770, 11103772,
    11710100,                                // the ending chosen at Marika's figure
    13003711, 16003702, 16003707, 16003709, 16003743,
    19000100, 19000110, 19000120,            // the endings
    20010197,                                // Messmer's Kindling is used up once the tree has burned: a guest's own tree has not
    20010762, 20012144, 20012145,            // Enir-Ilim: the fight against Leda's people, begun at a sign
    21000711, 21010726, 31153710,
    34142550,                                // a wall that opens by itself for whoever holds what it asks for
    35002500,                                // the door of the Three Fingers: it decides how the story can end
    35002504,                                // as 34142550
    35003723, 35003725,
    1034500718, 1036533700, 1038503701, 1038513701, 1042363702,
    1045522500,                              // as 34142550
    1050383702, 1051563701, 2054390705,
};

// At the start of their map they forget how far a fight has come: right for who begins it, and wrong while a friend fights on.
// With each, the player's own mark that is on in that fight and in no other: these fights show no boss's bar.
constexpr Forgets kForgetsFight[] = {
    {20010738, 7630},                        // Enir-Ilim, Leda's people: who has stepped in, who has fallen, what was said
};

// Not on the list: 90005700, 90005701, 90005703 and 90005704, by which the world's people turn against whoever strikes them
// (people.h). Each asks for a blow of its own game's player, and puts its own game's copy of the person on the other side:
// every co-op player's game runs them, and the flags that they set tell the others.

// The same fault in scripts that write whoever's world it is. A guest's game runs them on, but
// what they would write into the world's flags is left out: the host's game works it out from the host's marks.
constexpr uint32_t kOwnMarks[] = {
    6911,                                    // takes the additional content's steed gear from who has not bought it, and shuts its chests
    11003710,                                // one of the story's people comes to a grace that the player has
    16003704,                                // Volcano Manor: how many of its requests the player has done
    20010741, 20010745, 20010761,            // Enir-Ilim: for a player who has won against Leda's people
    1039393701,                              // how much the player has bought there
    1039513700,                              // as 11003710
    1044363713,                              // as 1039393701
};

// Not here, and so as the game has it: its lessons on the screen (they need no session to wait for), and the doors of the
// colosseums (11002699, 11052699, 1042402656, 1047422601), which lead to the game's own online duels.
constexpr uint32_t kAlone[] = {
    711,        916,        930,        936,         // common: what stops in a session; the great lifts
    9005813,                                         // the white wall at the door of a beaten boss
    11002503,   11102620,   12022629,   12032500,   12032504,   12082848,   12092848,
    14002650,                                        // a waygate
    16002500,   16002570,   20010199,   21002500,   31002876,
    90005605,                                        // waygates
    90005645,   90005646,                            // the ways out of a dungeon
    90005795,                                        // the signs of the story's own people
    90005881,   90005883,                            // Evergaols
    91005600,                                        // the white walls at a dungeon's exit
    1033472610,                                      // the Four Belfries
    1035452600, 1035462600, 1035472200, 1036472600,
    1037422610, 1039422610,                          // waygates
    1039502575, 1039502576,                          // an Evergaol with its own events
    1040532700,                                      // a sign of the story's own people
    1042322510,                                      // a chest that carries off
    1042332575, 1042332576,                          // an Evergaol with its own events
    1042392300,                                      // a sign of the story's own people
    1043362510,                                      // a chest that carries off
    1047412300, 1048572300, 1048572320, 1049533710, 1051372598,
    2049440704, 2049442801, 2049472505, 2050432801,  // the first and the last but one: gaols
};

// Each boss's door has two events, one for the world's owner and one for its guests, who may go in once the fight is on.
// The owner's runs for our guests too, so that anybody can begin the fight; with both, one press would turn the player
// twice. What the guests' event sets besides (xx2806) is asked for only by scripts that see another's world.
// 12032840, Fia's champions: the owner has no wall there and just walks in, and so do our guests.
constexpr uint32_t kGuestsDoor[] = {9005801, 12032840, 22002830, 31002831};

// The wall of mist itself. A room that nobody has been in yet has none for the owner, who just walks in: the flag that somebody
// was there puts it up, with the button in it. A guest has it from the start and no button before that flag, so the first of us
// at a new boss stood before a wall that did not open until the host had come (seen on two PCs, 2026-12-27).
constexpr uint32_t kOwnersWall[] = {9005811, 9005812, 9005813, 12032842, 28002815, 31002832, 31002872};

// Count Ymir's cathedral: his owner has no door, because the fight begins from the throne inside. For the host too: a
// friend may have begun it.
constexpr uint32_t kLateDoor[] = {2051452841};

// They wait for the owner, by the game's own word for its kind: enemies hidden until somebody walks by, the first ride of a
// lift. Where the friends are apart nobody else would set them off.
// Not here: Gostoc's trap in Stormveil (10003731, 10003733, 10003734, 10003738). It is over when its player is outside, and a
// friend far away always is.
constexpr uint32_t kWaitsForOwner[] = {
    41002360,   42002330,                            // enemies in ambush in the Land of Shadow's dungeons
    90005502,   90015502,                            // a lift between two floors, for the first time
    1037512350,                                      // a boss in the open comes out
    1037532400, 1041382200,                          // wolves and others in ambush
    1041522300,                                      // a boss in the open comes out
    1042392200, 1045392281,                          // more in ambush
};

// A friend who is far away would send them off for everybody, in the moment they come.
// Not here: 2046402500, the first morning in the Land of Shadow. It stops the clock until its player has left the place; a
// player who has left and waits for a friend may have that map unloaded before the end, and the clock would stand for good.
constexpr uint32_t kUntilNobody[] = {
    // One of the story's people, called to help at a boss, to fight an invader or to duel, goes home. The game's own guests
    // end these scripts at their first lines; ours run them on, as if the world were theirs.
    13002660,   16002185,   20002199,   90005783,   90005785,   90005793,
    1252382600, 1252392600,                          // the same at Redmane's festival
    2044462550,                                      // as 13002660
};

// The way to the star that has fallen, once the lord of the festival is beaten.
constexpr uint32_t kAfterTheFight[] = {910};

constexpr float kFight = 60;  // a fight without a door of its own, an Evergaol
constexpr Scene kScenes[] = {
    {10002810, Where::Boss, 10002800, 0},            // Godrick begins (his wait is passed for the whole map: packet 31)
    {10002811, Where::Boss, 10002800, 0},            // Godrick's second part
    {10002860, Where::Near, 10000850, kFight},       // Margit appears
    {10003731, Where::Deed, 10009374, 0},            // Stormveil's trap room
    {11002800, Where::Boss, 11002800, 0},            // Morgott is beaten: the place to rise is at the throne
    {11002810, Where::Boss, 11002800, 0},            // Morgott begins
    {11052810, Where::Boss, 11052800, 0},            // Godfrey begins
    {11052810, Where::Boss, 11052801, 0},
    {11052811, Where::Boss, 11052800, 0},            // Hoarah Loux
    {12032850, Where::Near, 12032859, 200},          // Fia's dream ends; and it begins, in the same place
    {12032859, Where::Near, 12032859, 200},
    {12052810, Where::Boss, 12052800, 0},            // Mohg begins, also when he is hit from afar
    {12052810, Where::Boss, 12052801, 0},
    {12052810, Where::Near, 12050800, kFight},
    {13002811, Where::Boss, 13002800, 0},            // Maliketh, after the Beast Clergyman
    {14002800, Where::Boss, 14002800, 0},            // Rennala is beaten: back to the library
    {14002810, Where::Boss, 14002800, 0},            // Rennala begins, as Mohg
    {14002810, Where::Boss, 14002801, 0},
    {14002810, Where::Near, 14000801, kFight},
    {14002811, Where::Boss, 14002800, 0},            // Rennala's second part
    {15002810, Where::Boss, 15002800, 0},            // Malenia begins
    {15002811, Where::Boss, 15002800, 0},            // Malenia's
    {16002500, Where::Near, 16001501, 30},           // a lever and what it opens, for whoever is at it
    {16002811, Where::Boss, 16002801, 0},            // Rykard's (his script's own 16002800 is in no map)
    {16002811, Where::Near, 16000801, kFight},
    {16009000, Where::Deed, 16009213, 0},            // Volcano Manor: carried off after a talk
    {19002812, Where::Boss, 19002130, 0},            // the Elden Beast, 820 m below Radagon's ground: that ground, for the
                                                     // region of the door, 19002800, hangs in the air
    {20002810, Where::Boss, 20002800, 0},            // the Dancing Lion begins, for the first one behind the door
    {20002810, Where::Boss, 20002801, 0},
    {20012810, Where::Boss, 20012800, 0},            // the last boss of the Land of Shadow begins
    {20012811, Where::Boss, 20012800, 0},            // the last boss of the Land of Shadow
    {21002500, Where::In, 21002501, 0},              // the lever that lets the water out, as the script itself asks
    {21012810, Where::Boss, 21012800, 0},            // Messmer begins: with his door, for whoever is at it (he waits 64 m
    {21012810, Where::Near, 21011800, 10},           // away, and the scene carries them in), or as Mohg
    {21012810, Where::Near, 21010801, kFight},
    {21012811, Where::Boss, 21012800, 0},            // Messmer's
    {28002811, Where::Boss, 28002800, 0},            // Midra's
    {31003707, Where::Near, 31001700, 3},            // Murkwater Cave: Patches' chest, for whoever is at it
    {34142865, Where::Boss, 34142855, 0},            // the Fell Twins are beaten: back to the tower
    {90005880, Where::Goal, 0, kFight},              // an Evergaol is over
    {1038503703, Where::Deed, 1038519205, 0},        // taken along to Volcano Manor after a talk
    {1038513703, Where::Deed, 1038519205, 0},
    {1039502580, Where::Goal, 0, kFight},            // an Evergaol with its own event
    {1048572350, Where::Near, 1048572301, 120},      // Ordina: the seal is broken
    {1050383713, Where::Near, 1050380705, kFight},   // one of the story's people, after a talk
    {1051362220, Where::In, 1051362220, 0},          // Redmane Castle: the festival begins, for whoever is in the castle
    {1052522811, Where::Boss, 1052532800, 0},        // the Fire Giant's second part, for whoever came through one of the two
    {1052522811, Where::Boss, 1052532801, 0},        // walls of mist
    {2049442800, Where::Near, 2049442720, kFight},   // the gaols of the Land of Shadow
    {2050432800, Where::Near, 2050432810, kFight},
    {2051452600, Where::Near, 2051451600, 30},       // Count Ymir's bell, for whoever stands at it
};

template <size_t N>
bool in(const uint32_t (&list)[N], uint32_t event) {
    return std::binary_search(std::begin(list), std::end(list), event);
}

}  // namespace

bool keeps_world_answer(uint32_t event) { return in(kHostsWorld, event); }
bool writes_from_own_marks(uint32_t event) { return in(kOwnMarks, event); }
const Forgets* forgets_a_fight(size_t* count) {
    *count = std::size(kForgetsFight);
    return kForgetsFight;
}
// The menu of a grace. It asks whether it is the one before the forge of the Giants: there it offers the burning of the
// Erdtree and takes the player back to Farum Azula. And it asks for an ending seen (120) only to offer the next journey.
// Whoever sits at a grace (Melina). She offers the ride when the wall of Margit is passed (10000851) or a grace of one of four
// regions is lit (3062 to 3065) and she has not yet (10009655), and at once when the menu has told her so (10009656). And before the
// forge she asks whether we are ready (1054539215).
bool hidden_from_guests(uint32_t talk, uint32_t flag) {
    constexpr uint32_t kGrace = 1000, kMelina = 3000;
    if (talk != kGrace && talk != kMelina) return false;
    if (flag == 10000851 || (flag >= 3062 && flag <= 3065)) return true;
    return talk == kGrace ? flag == 1054532702 || flag == 120 || flag == 10009655 : flag == 10009656 || flag == 1054539215;
}
bool paints_the_face(uint32_t event) { return event == 1800 || event == 1801; }
bool counts_as_alone(uint32_t event) { return in(kAlone, event); }
bool guests_door(uint32_t event) { return in(kGuestsDoor, event); }
bool owners_wall(uint32_t event) { return in(kOwnersWall, event); }
bool late_door(uint32_t event) { return in(kLateDoor, event); }
bool waits_for_owner(uint32_t event) { return in(kWaitsForOwner, event); }
bool until_nobody(uint32_t event) { return in(kUntilNobody, event); }
bool after_the_fight(uint32_t event) { return in(kAfterTheFight, event); }
const Scene* scenes(size_t* count) {
    *count = std::size(kScenes);
    return kScenes;
}

}  // namespace coop::eventlists
