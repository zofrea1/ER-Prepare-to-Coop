// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the ten Evergaols, and the one gaol of the Land of Shadow that works like them.
//
// The stone's script (90005881) sets a flag, "somebody goes in", and carries the player who pressed into the ring, with a load.
// The ring's script (90005882) finds the flag on in that load, builds the fight and takes the flag off. The game sends it to
// everybody and saves it: it knows no second player at a stone. With several players each has their own way in, and the flag
// speaks of one player alone. As a flag of the world it would begin the fight for whoever loads the place in those seconds,
// and a link that is lost in them would leave it on in the host's save.
//
// So the flags of the way in are each game's own (flagtable's kMachine: no packet of another game changes them), and here:
//   - the copies that the game makes of the host's flags on a visit leave them as they were;
//   - one that is on though our own player has not pressed the stone is put off: an old save, a host's.
//   - they are the ring's alone: whoever is taken elsewhere, by a travel or a death, leaves them off behind them, or the ring's
//     sky, the boss's bar and its music would come along.
// Whoever presses goes in, one after the other, and all fight the same boss. Once it is dead, the stone lets nobody in.
//
// The gaol has no stone. Dryleaf Dane stands before it, and whoever answers him with his gesture is carried in (2049442801). The
// game means it as a duel for one: only somebody without a session can answer, as only they can press a stone. Here it is as with
// the stones, but nobody is asked: a friend beside him stays, and can answer for themselves, for in their game he stands there
// still. The answer is a flag of the moment, and each game's own too: as one of the world it carried in everybody who had the map
// loaded; and a guest who had fallen in there again, since a visitor's flags of the moment outlast a load and a rest.
//
// The ring is no other place: its boss, its wall and its sky are there for whoever its script (90005882) has taken in. That script
// ends when the map is loaded, since the flag is off then. It runs again because the way in ends as a rest does: with the whole
// world put back, and all scripts begun anew. With a friend in there that must not be: the boss would be whole again and gone
// from them. Then the scripts of this one ring begin anew, in the game of who comes in and nowhere else: the boss stands before
// them as the others have him, hurt as he is. WayIn below sees to it that nobody is left kneeling, whatever comes between.
//
// No game code here: tests\er\rings_test.cpp compiles this alone; tools\check_event_lists.py holds the table against the
// game's event files.

#include <cstddef>
#include <cstdint>
#include <mutex>

namespace coop::rings {

struct Ring {
    uint32_t boss;      // the ring's boss is dead: a flag of the world like any other's
    uint32_t going_in;  // saved
    uint32_t inside;    // of the moment, as the next one
    uint32_t boss_out;  // the boss stands before us, and its music plays
    uint32_t chr;       // the boss himself, by his number in the map's data
    int32_t bar;        // the name on his bar
    bool kneels;        // who goes in kneels at the stone, until the ring's script has them stand up
    uint32_t answered;  // of the moment: a talk sets it, and its script takes our player in; 0: a stone
};
constexpr size_t kRings = 11;
const Ring* rings();
const Ring* of_boss(uint32_t boss);  // by its boss's flag, null: none

// The ring that this script lets a player into, or whose stone it lights: its boss's flag. `args`: the event's own parameters.
// 0: none of these scripts.
uint32_t boss_behind(uint32_t event, const uint8_t* args, size_t size);
// This script asks whether our player goes into that ring: it begins anew when somebody does.
bool asks_way_in(uint32_t event, const uint8_t* args, size_t size, const Ring& ring);

// The flags in use, as our game has them.
struct Flags {
    virtual ~Flags() = default;
    virtual int get(uint32_t flag) = 0;  // 1 on, 0 off, -1: no such block now
    virtual void put(uint32_t flag, bool on, const char* why) = 0;
};

class OwnWay {
public:
    explicit OwnWay(Flags* flags) : flags_(flags) {}
    // Our own game's code changed it, `by_script`: while a script ran; on any thread. (The game itself carries what is of the
    // moment from a friend's game to the host's, in packet 22: nobody but the ring's script says that we are in there.)
    void set_here(uint32_t flag, bool on, bool by_script);
    // The game writes a copy of the host's flags over those in use: right before, right after.
    void copy_comes();
    void copy_came();
    void other_flags();  // from now on another world's flags are in use, or our own again
    void tick();         // each frame

    // The numbers of rings, -1 for none. The one whose stone our player has pressed and whose script has not taken them in yet;
    // the one they are in.
    int on_the_way();
    int asked_for();  // as on_the_way(), whatever has become of the flag: until the script has taken them in, or they are free
    int inside();
    bool beaten(int ring);  // its boss is
    // Its scripts are about to begin anew, and shall take our player in. A rest takes back what is of the moment; in a visitor's
    // game it does not, so that is done here: "inside" is the new script's word from now on.
    void takes_in(int ring);
    void lets_go(int ring);   // our player is not in there, and nobody takes them in any more
    void load_begins();       // our player is taken elsewhere
    void load_seen();         // a load runs: they are in no ring any more. (Also alone, where the game keeps the flags by itself.)

private:
    enum Of : int { GoingIn, Answered, Inside, BossOut, kOfOurs };
    bool ours(size_t ring, Of which);
    void ours(size_t ring, Of which, bool on);
    void asks_for(int ring);
    void off(size_t ring, const char* why);
    Flags* flags_;
    std::mutex lock_;
    bool ours_[kRings][kOfOurs] = {};  // on, and our own game has done it
    int asked_for_ = -1;
    bool before_[kRings][2] = {};
};

// Our player goes into a ring, or is in one while all scripts of the world begin anew: a moment later they are in there, or stand
// free outside.
class WayIn {
public:
    struct Game {
        virtual ~Game() = default;
        virtual int inside() = 0;               // as OwnWay's, and the next one
        virtual int asked_for() = 0;
        virtual bool beaten(int ring) = 0;
        virtual void takes_in(int ring) = 0;
        virtual void begin_anew(int ring) = 0;  // the scripts of this ring alone
        virtual void lets_go(int ring) = 0;     // ... and a kneeling player stands up
        virtual bool kneels() = 0;              // our player is in the motion of the way in, which holds until another is asked for
        virtual void stand_up() = 0;
        virtual void log(int ring, const char* what) = 0;
    };
    static constexpr double kTakes = 1;    // the script takes them in at its first or second frame
    static constexpr double kStands = 1;   // in the ring its script asks for the rise at once
    static constexpr double kLeaves = 20;  // from the boss's end on: the ring's script carries them out after 7 seconds

    explicit WayIn(Game& game) : g_(game) {}
    // The way in has come to its end: the game wants the world put back for it. A friend's reset may have come before it: then
    // our player is in the ring already, or that reset is about to take them in.
    void pressed();
    void world_put_back(double now);  // it is, now
    void goes_on();                   // it is not, or nobody has answered: they come in all the same
    void load_begins() { *this = WayIn(g_); }
    void tick(bool resetting, double now);
    int waits_for() const { return ring_; }

private:
    WayIn& operator=(const WayIn& o) {
        ring_ = o.ring_, since_ = o.since_, won_since_ = o.won_since_, due_ = o.due_, again_ = o.again_, in_since_ = o.in_since_;
        return *this;
    }
    void anew(double now);
    Game& g_;
    int ring_ = -1;
    double since_ = -1;      // the scripts have begun anew; -1: not yet
    double won_since_ = -1;  // in a ring whose boss is beaten
    double in_since_ = -1;   // taken in, or asked to stand up again: they are to be on their feet a moment later
    bool due_ = false, again_ = false;
};

// The way in keeps the picture black until the characters nearest to our player are there, as a rest does. A rest gives up after
// 10 seconds, the way in never does: where nothing was put back, one of them that is not to come held it for good (seen on two
// PCs, 2026-12-27: the second one into a fight, black for minutes while its boss struck them).
struct BlackWait {
    static constexpr float kMost = 10;  // seconds: the rest's own
    static bool over(bool put_back, float waited) { return !put_back || waited >= kMost; }
};

}  // namespace coop::rings
