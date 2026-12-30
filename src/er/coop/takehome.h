// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what a co-op guest did or saw in the host's world goes into the guest's own world, at the moment it happens.
// homerules.h decides, flagstore::write_home writes; this file puts the two to the game: who set a flag, where the player
// stands, what both worlds say. It is the guest's own save, so:
//
//   - only from the arrival (the guest stands in the host's world) until it goes home, and only for a co-op guest;
//   - only on the game's main thread; what another thread sets is left alone;
//   - nothing where something cannot be read, and nothing more in the whole run once a write did not do what it should;
//   - each write is a line in the log: [home] FLAG on: why.
//
// The hidden test key TestNoHomeWrites = 1 turns the writing off alone: the rules run and say in the log what they would do.
//
// Everything here runs on the main thread, under no lock of worldflags.cpp's: what is decided while that lock is held
// waits for write_out().
//
// When the visit ends, handout.h shuts the other side of every reward that this player has.

#include "flagstore.h"
#include "flagsync.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace coop::takehome {

// `mirror`: the host's value as its messages gave it, for a flag that the visited store does not have now. `at_first`: it was
// on in the host's world when we came, or that is not known yet. Both take no lock: asked on the main thread.
void set_up(bool (*mirror)(uint32_t flag, bool* on), bool (*at_first)(uint32_t flag));
void no_writes(bool yes);  // TestNoHomeWrites

// The guest stands in the host's world: after the arrival, and again after each trip. A boss that fell while it loaded, or a
// person who died, was in no message, only in the copy: what is on now and was not before the guest came is asked like one that
// goes on now.
void begin();
// Our own world is open to others, or not any more. Whoever of the story's people dies in it from now on: the others get, own
// marks permitting, what our player has had from them, before the others came too. Nobody can give it any more.
void hosting(bool yes);
void changed_in_ours(uint32_t flag, bool on);  // in our own world, while it is open. On any thread
void end();    // it goes home, or the session is over in any other way; once more when it is at home
bool on();

// This game's own code is about to set a flag of the visited world, also to the value it has.
// After the visit's end only what the player has just paid for counts.
void ours(const flagstore::Setting& s, const flagsync::Writer& writer);
// Whether the player may give this script what it takes (homerules.h).
bool may_pay(uint32_t event);
// A talk takes that thing out of the player's bag (talkrules.h). True: it may, for it counts at home too; what opens wares is
// written there already. False: it stays in the bag.
bool pays(uint32_t talk, uint32_t item);
// The victory over Leda's people (homerules::kLedaIsBeaten) is about to go into this player's own flags, in the host's fight.
// The script's own write is to be stopped: the home rules write it, after what must be there before it.
void leda_is_beaten();
// This own mark of a fight would kill somebody at home (homerules::killed_by_mark), and that would shut a way there that has not
// been gone yet: it is not to go into this player's own flags now. After the visit's end too: a friend stands in the host's fight
// for some seconds more when the session is over. On any thread; another than the main one does not know yet what waits to be
// written home.
bool shuts_a_way(uint32_t mark);
// The host's message says that a flag of its world has changed, and what changed it. Before it is written here.
void others(uint32_t flag, bool on, const flagsync::Writer& writer);
// The own flag of something that a boss or an enemy leaves has gone on in our own world: this player has been paid, in this
// frame. On the main thread. What waits for it goes home now; without this call within a second.
void look_again(uint32_t flag);
// The player touched the grace with this mark on the map, or sat down at it: it is lit for them from the next frame on, here
// and at home, whoever lit it in the host's world and when. On any thread.
void grace(uint32_t flag);
// Another co-op player of the session has lit the grace with this mark: it is lit for us too, whether we host or visit. For a guest
// it counts like one that they touched, at the visit's end too. False: not now (a load, a fight at a sign), to be asked again. On
// the main thread; nobody hears of it.
bool lit_by_another(uint32_t flag);
// A flag of our own world has changed during a visit, by whatever part of the game: a grace among them is remembered. At the
// visit's end the graces that were lit in it are asked for (homegraces.h), and those that may not stay go off again.
void own_changed(uint32_t flag, bool on);
// While this lives our own world is as it would be if the visit ended now: around the game's write of our character, on the main
// thread. The game saves in the middle of a visit too, and at System > Quit Game and at Return to Desktop it saves before the visit
// is over: a save made then had the graces lit that go off at its end, and the other side's reward still to be had. After a crash
// or Alt+F4 such a save is all there is. What the rules still hold back is not in it, on purpose: the deed waits for what it pays.
// And whoever has died in the visit and left something that this player has not got yet lives in it, with all that followed from the
// death undone (Rules::not_in_save): the person and their things are both still at home.
// In a fight that began at a sign the save is as the game makes it.
class InSave {
public:
    InSave();
    ~InSave();
    InSave(const InSave&) = delete;
    InSave& operator=(const InSave&) = delete;

private:
    std::vector<std::pair<uint32_t, bool>> back_;  // as it was
};
void tick();  // once a frame, on the main thread
// A frame, or a message, begins or is over.
void boundary();
// What the rules have decided goes into our own world. Once a frame too: a write that could not be made in a load is made
// after it.
void write_out();
bool writes_nothing();  // no_writes is on

}  // namespace coop::takehome
