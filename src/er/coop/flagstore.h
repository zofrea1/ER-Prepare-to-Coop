// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the game's event flags in memory (CSEventFlagMan), read and written for the co-op, and the one hook on the
// function that sets them (Dark Souls III's before_set_flag / after_set_flag / apply_remote_flag in rules.cpp).
//
// The game keeps the flags in blocks of 1000, and a tree says where a block is: in the pool of our own world, which is
// what the save file holds, or, on a visit, in a second store with the host's values. Which of the two a write reaches is
// decided by the tree at that moment. A flag of the host's world written while the tree points at the pool goes into the
// guest's save for good. So a flag that comes from another game is written in one place only, Received::write, and
// that place refuses unless everything it can check says that the write goes where it belongs. Nothing else in the co-op
// calls the game's function for such a flag (tests\er\build_flag_test.bat looks for it in the sources). The other way
// round, what a guest takes home of a visit (takehome.h), there is one place too: write_home.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace coop::flagstore {

enum class Place : uint8_t { None, Own, Visited };

enum class By : uint8_t { Talk, Object, Other };  // a talk of this player's; a door, a lever; a script or the engine
// A flag that the game's code changed, after it did.
struct Changed {
    uint32_t flag;
    bool on;
    uint8_t packet;    // the game's own packet that brought it, 0x1A or 0x22; 0: our own game did it
    bool to_everyone;  // the caller asks for a packet (22 on a guest)
    Place place;       // where it was written
    By by;
    uint32_t talk;  // By::Talk: the script's number, 106016000 for t106016000 (0: not read)
};
using OnChanged = void (*)(const Changed& change);
// Asked for each flag of the game's own packets 1A and 22: true: the packet's value is not taken.
//   1A: what another game's script sets for everybody.
//   22: what a guest's or an invader's game sets of the moment, in a map whose owner it is. Only the host's game takes it, and
//       only while it has not loaded that map: the host's flags are all there is of it once nobody stands there any more.
using LeaveOut = bool (*)(uint32_t flag, bool on, uint8_t packet);
// Asked before the game's own code sets a flag (no packet, not Received::write): true: it is not set.
using Refuse = bool (*)(uint32_t flag, bool on);
// The game's own code is about to set a flag of the visited world, also to the value it has: on the thread that does it.
struct Setting {
    uint32_t flag;
    bool on;
    bool was;
    By by;
};
using OnSetting = void (*)(const Setting& setting);
// The script of a talk whose command runs in this moment, on this thread (106016000 for t106016000); 0: none, or not read.
uint32_t talk_at_work();
// The hooks on the game's two functions. `on_changed` runs on the thread that set the flag, right after, and only when
// the value became another one; never for what Received::write writes. False: not in (nothing is changed then).
// `on_setting` runs before the value is written; not for a packet's, for what was refused, or for what write_home writes.
bool install(OnChanged on_changed, LeaveOut leave_out, Refuse refuse, OnSetting on_setting = nullptr);

bool there();        // the game has made its flag manager
bool persons();      // ... a person's of the story, in a fight that began at a sign: a guest's state 2
// Whose flags are in use (kFlagsVisiting): 0 our own, 1 the visited world's, 2 persons(), -1: no manager. 3: alone in a fight as to
// Ensha's (join type -27): flags of the moment of its own, all that last are our own.
int visiting();
bool a_host();       // the game itself says that it hosts a session (a friend's last change can come when it no longer does)
bool a_guest();      // the game itself says that it is a guest in a session (at the end of a visit that is over before the flags change back)
bool get_block(uint32_t block, uint8_t* bytes, Place* place = nullptr);  // 125 bytes; false: no such block
bool get(uint32_t flag, bool* on);
// The value in the visited world (false: no visit, no such block, or the block is our own world's in this visit), and in our
// own, which can be read at any time.
bool get_visited(uint32_t flag, bool* on);
bool get_home(uint32_t flag, bool* on);
// The blocks (flag / 1000) named in the data of packets 10 and 43.
std::vector<uint32_t> blocks_of_packet(const void* data, uint32_t size);
// From now on these blocks are our own world's, on a visit too. Returns how many were not.
int make_own(const uint32_t* blocks, size_t count);

// What this player takes once (the flag of an item lot), read and marked in our own world from inside a visit, whatever
// block the flag lies in: most lie in blocks that make_own has put back, but the great runes' and some others in the
// middle of the host's. Where the mark is no flag of the world's story, the visited world gets it too, for its scripts.
bool taken(uint32_t flag);
void mark_taken(uint32_t flag, const void* name, bool on = true);

// An ending or the next journey (20 to 24, 30) that this player's own game asked for in a session and that waited until
// the player is alone (endings.cpp): asked for again, as a script does it. Nothing else, and only while the flags in use are
// our own world's. False: refused.
bool ask_for_ending(uint32_t flag);
// The player's yes to the next journey (3001), from which the Roundtable's script asks for it at each load: off again, in
// our own world's flags alone. True: it was on and is off now.
bool take_back_yes();

// A guest's own world takes what the guest did or saw in the host's (takehome.cpp, by homerules.h): into our own world's
// flags from inside a visit, as the game does it for what a player takes. Only the kinds of flags that can go home, only
// while the visited world's are in use, on the main thread, and never where a Received lives. The host hears nothing of it.
// Read back: when the own world does not have the value then, or the visited one lost its own, that is the alarm below,
// and nothing is written home any more. The player's own marks lie in blocks that stay their own in a visit: there is one value. False: not written, `why` says it.
bool write_home(uint32_t flag, bool on, const char** why);

// The mark of a grace on this player's map (homegraces.h), on when they touched it or sat down at it in a visit, off when it
// may not stay: in our own world, whose block it lies in on a visit too, and nowhere else. Nobody hears of it. Read back,
// as above. False: not written, `why` says it.
bool set_grace(uint32_t flag, bool on, const char** why);

// Our own world's flag. While our character is written for a save it is for the save alone (takehome::InSave, which puts it back in
// the same call); else only at home, for what the game's own scripts did not count there. Nobody hears of it, and nothing of ours
// takes it for a change. Read back. False: it is as it was.
bool set_in_save(uint32_t flag, bool on);

// A flag of this game alone (flagtable's kMachine), in the flags in use: put back as our own game had it (rings.h). Nobody
// hears of it. False: refused, or the game has no such block now.
bool set_alone(uint32_t flag, bool on);

// A load of a visitor, where the game clears the flags of the moment at home (5D2E90) and keeps a visitor's (+7Ch): puts off the ones
// that say where this player is (flagtable's of_own_place). Else whoever leaves the Roundtable has every grace be its table for as long
// as they are a guest; and whoever comes to Farum Azula while a friend is with Placidusax could not lie down there (the tester, 2026-12-28).
// - No script of the map has run yet: at the Roundtable, at the Forge the flag is on again right after.
// - The owner's word on the map that we come to is in already (packet 43 is waited for in WorldResWait, this is InitAnim). So nothing
//   else of the moment may go here: what the owner has just told would be lost.
// How many were on. 0 also for a host, at home, and in the world of one of the game's people.
int forget_own_place();

// A rest in a session (rests.h), which every game does for itself. The game's (5D2B70) clears every flag of the moment, but in our own
// world's store only: at a guest's an ambush that had been sprung stayed so, while at the host's it lay in wait again. This does the
// same in the visited world's, for whoever visits, right behind the game's: every flag that is not saved, whosever it is.
// - The scripts begin anew in the same frame, and set what they set. (What a talk asks for in every frame, that this is the Roundtable
//   for one, is never seen off: the talks have had their turn in that frame, and the script has its own before the next.)
// - Nobody hears of it: every game does it.
// How many were on. 0 also for a host, at home, and in the world of one of the game's people, where nobody rests.
int forget_the_moment();
// The same for one map alone, after a boss fight that was lost there: how far it was stands in such flags.
int forget_the_moment_of(uint32_t map);

// One of the flags of a number that a script counts in (counts.h), in the flags in use: our own world's, or on a visit the
// host's. Nobody hears of it: every game puts its own right. False: refused, or the game has no such block now.
bool set_counted(uint32_t flag, bool on);

// One of the flags that Gurranq's healing writes (gurranq.h), in our own world and in no visit. Nobody hears of it: it is asked
// for without a session. False: refused.
bool set_healed(uint32_t flag, bool on);

// A flag of the moment that belongs to whoever owns the map (flagtable's kOwner: a helper is called, or has gone home), in the
// session's world: the visited one of a friend, the host's own (helpsigns.h). Nobody hears of it. False: refused, or the game has no
// such block now.
bool set_owners(uint32_t flag, bool on);

// "The fight is on", for whoever has come late to a boss without a wall of mist (fightplace.h), in the flags in use. Its own game's
// music script waits for it. Nobody hears of it: in theirs it is on. False: refused, or the game has no such block now.
bool say_fight_is_on(uint32_t flag);

// In the world of one of the game's people: that the foe has fallen, where no script comes to say it (signway::says_foe_fell).
// In the flags of that world alone, which are gone with it. False: refused.
bool say_foe_fell(uint32_t flag);

// While one of these lives, flags that came from another game may be written; on the game's main thread, for the
// length of one message. In diagnostics builds the pool of our own world is compared before and after on a visit: a
// difference that the game itself did not make is an alarm, and from then on every write is refused.
class Received {
public:
    // The host writes into its own world, a guest into the visited one. Fight: a guest who has gone along into the fight
    // against Leda's people, into that world's empty store, and only the flags that say who fights (signway.h).
    enum class As { Host, Guest, Fight };
    explicit Received(As as);
    ~Received();
    Received(const Received&) = delete;
    Received& operator=(const Received&) = delete;
    // False: refused, and `why` says so.
    bool write(uint32_t flag, bool on);
    const char* why() const { return why_; }

private:
    const char* check(uint32_t flag) const;
    As as_;
    const char* why_ = "";
    std::vector<uintptr_t> visited_;  // the visited store's buffers, sorted
};
bool alarm();  // our own world's flags changed under a write that was not for them

// Diagnostics builds alone: the proof of a crash (28 December 2026, 5FA741; flagstore.cpp, "our own world from inside a visit"). A
// thread beside the scripts asks for a flag in our own world 5000 times a second, by the game's function (way 1), which changes the
// tree each time, or by ours (2), and a second one looks up the flag's block and its neighbours all the time, as a script does,
// and counts what goes wrong. Way 1 crashes the game. 0: stop. False: not begun, `why` says it.
bool stress(int way, uint32_t flag, const char** why);
void stress_report();
// At home, where the tree says itself where our own world keeps each block: how many of them we would look for elsewhere. -1: not at home.
int homes_not_as_the_tree(int* blocks);

}  // namespace coop::flagstore
