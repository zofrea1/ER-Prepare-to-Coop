// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Torrent, seen by the others: what our game has to do to its copy of a teammate's horse. No game code:
// mounts.cpp gives it the game, tests/er_mount_test.h a made-up one.
//
// The game's own packets carry a rider: the horse's place, its animation, "mounts" and "is off", the whistle's effect, its
// health. What they do not do is switch the copy on when its owner calls it, and what comes while somebody loads is lost. So
// every game also says how its own horse is, as a state. A word that is news is acted on at once; for the rest the game's own
// packets have two seconds, so that a mount and a dismount look as the game makes them.

#include "roomlogic.h"

#include <cstdint>

namespace coop::mounts {

enum class Horse : uint8_t { None = 0, Out = 1, Dead = 2 };
struct Word {
    Horse horse = Horse::None;
    bool ridden = false;
};
inline bool operator==(const Word& a, const Word& b) { return a.horse == b.horse && a.ridden == b.ridden; }

// The teammate's horse in our game.
struct Copy {
    bool here = false;    // the teammate's character and the horse are in our world
    bool shown = false;   // switched on, and not on its way out
    bool dead = false;
    bool ridden = false;  // its rider sits on it, or will as soon as both can be seen
    bool waits = false;   // ... will, and is held back unseen until then
    bool ready = false;   // both are in the world: who is seated now sits at once
};

enum class Step : uint8_t {
    None,
    Show,    // the horse is switched on where its rider stands; a dead one lives again
    Seat,    // ... and its rider sits on it at once
    Unseat,  // the rider is off at once
    Hide,    // it vanishes, as when its rider sends it away
    LetGo,   // the rider has waited too long for the horse: they are drawn on foot
};

constexpr double kPatience = 2.0;  // seconds for the game's own packets
// Who sits, or waits to sit, at our first look after our own load (or after they came) does so by old data and not by a packet
// that is ahead of our word: somebody who had got off meanwhile stood unseen for the whole patience (round 4: 2.06 s). In the
// first seconds that is not waited for. A ride that began since then has the whole patience, always: a real rider would be
// taken out of the saddle whenever our word is late (review 8, 2).
constexpr double kFresh = 3.0;
constexpr double kPatienceFresh = 0.5;
constexpr double kTakenOff = 4.0;  // after we took somebody out of the saddle: a word that says they ride is acted on at once
// A rider who is to sit down is held back by the game until the horse is in the world too, however long that takes: not moved,
// and not drawn when they have only just come, or in the riding pose in the air when they were drawn before (round 8a: 7.75 and
// 2.51 s). The horse is there in a few frames, but for the first time after a load (its files) or when something is wrong with
// it. So nobody is held for longer than this: they are drawn on foot, and sit down as soon as the horse is there. Its few
// frames (3 to 7 were measured) are more than that for a slow game.
constexpr double kHeldMost = 0.3;
constexpr int kHeldFrames = 8;

// One for each teammate.
class Follower {
public:
    Step next(const Word& said, const Copy& copy, double now) {
        if (!copy.here) {
            *this = Follower{};
            return Step::None;
        }
        const bool first = !here_;
        if (first) came_ = now;
        old_ride_ = copy.ridden && (first || old_ride_);
        here_ = true;
        if (said.horse == Horse::Out && last_ != Horse::Out) news_ = true;
        if (said.horse != Horse::Out) news_ = false;
        last_ = said.horse;

        if (!copy.waits || copy.ready) held_ = -1;
        else if (held_ < 0) held_ = now, held_frames_ = 0;
        else if (++held_frames_ >= kHeldFrames && now - held_ >= kHeldMost) {
            held_ = -1;
            waits_ = Step::None;
            let_go_ = true;
            taken_off_ = now;
            return Step::LetGo;
        }
        const Step want = wanted(said, copy);
        if (copy.ridden || !said.ridden) let_go_ = false;
        // Seen riding again: from here on a word that says so may be an old one, and they have got off (review 10, 4).
        if (copy.ridden) taken_off_ = -1;
        if (want == Step::Seat && let_go_ && !copy.ready) return Step::None;
        if (want == Step::None) {
            waits_ = Step::None;
            if (copy.shown && !copy.dead) news_ = false;
            return Step::None;
        }
        // It was called, or we have only just come: at once. The packet that it has died or was sent away may be here before the
        // word that says so, and then the last word is old: that waits.
        // Nor does old data wait: what the game knew of the teammate at our own load puts them into a saddle they have left.
        // Somebody we took out of a saddle too early, or let go, sits down with the word or with the horse.
        const bool back = said.ridden && (let_go_ || (taken_off_ >= 0 && now - taken_off_ < kTakenOff));
        const bool at_once = ((news_ || back) && (want == Step::Show || want == Step::Seat)) || (first && want == Step::Unseat);
        if (!at_once) {
            if (waits_ != want) {
                waits_ = want;
                since_ = now;
            }
            if (now - since_ < (want == Step::Unseat && old_ride_ && now - came_ < kFresh ? kPatienceFresh : kPatience)) return Step::None;
        }
        waits_ = Step::None;
        news_ = false;
        taken_off_ = want == Step::Unseat ? now : -1;
        // (somebody who comes while the teammate rides sees them in the saddle)
        return want == Step::Show && (first || back) && said.ridden && !copy.ridden ? Step::Seat : want;
    }
    // They ride, and are drawn on foot until the horse is there.
    bool let_go() const { return let_go_; }

private:
    static Step wanted(const Word& said, const Copy& copy) {
        if (said.horse == Horse::Out) {
            if (!copy.shown || copy.dead) return Step::Show;
            if (said.ridden != copy.ridden) return said.ridden ? Step::Seat : Step::Unseat;
            return Step::None;
        }
        if (copy.ridden) return Step::Unseat;
        // (a horse that has died: its health tells that, and its body stays as long as its owner's)
        return said.horse == Horse::None && copy.shown ? Step::Hide : Step::None;
    }

    bool here_ = false;
    bool news_ = false;  // the horse was called, and we have not shown it yet
    Horse last_ = Horse::None;
    bool let_go_ = false, old_ride_ = false;
    Step waits_ = Step::None;
    double since_ = 0, came_ = 0, held_ = -1, taken_off_ = -1;
    int held_frames_ = 0;
};

// A rider in the riding pose with no horse under them. The game made them so at our own load, out of what it knew of them, and
// they have been on foot since: their game sends a pose when it changes, and somebody who stands there changes nothing until
// their first step. `on_foot`: by their word, and here nothing carries them nor will. True, once: they stand up.
constexpr int kSaddlePose = 100000;  // c0000's idle in the saddle
class OnNothing {
public:
    // What the Follower had done, every time. Whom we have taken out of the saddle no packet of the game's stands up: nothing is
    // waited for, whether they were seen in it or held back. Told again soon, too: one who was held back until this frame may
    // not have heard it.
    void after(Step step, double now) {
        if (step == Step::Unseat || step == Step::LetGo) soon_ = now + 1.0, again_ = now;
    }
    bool next(bool on_foot, bool sits, double now) {
        if (!on_foot || !sits) {
            since_ = -1;
            return false;
        }
        if (since_ < 0) since_ = now;
        if (now <= soon_ ? now < again_ : now - since_ < kPatience) return false;
        since_ = now;
        again_ = now + 0.25;
        return true;
    }

private:
    double since_ = -1, soon_ = -1, again_ = -1;
};

// A teammate's figure that stays away from where their game says they are. In the user's session of 12-26 every place told for the
// last three minutes was a jump, from about when they got off at the bridge: the figure goes where its horse is, so it was still
// bound to one, and no rule above saw it: they ask for the teammate's own horse, by its handle. What binds them now is taken off
// whichever horse it is; a ride that is true begins again by the rules above. All else is only told, for the log.
class Astray {
public:
    static constexpr float kFar = 3, kFarRiding = 10;  // metres on the ground
    static constexpr double kLong = 2.0;
    enum class Does : uint8_t { Nothing, Tell, TakeOff };
    struct Look {
        bool counts = false;  // the figure is moved in every frame, and a place came just now
        float metres = 0;     // from the figure to that place, along the ground
        bool rides = false;   // by their word
        bool bound = false;   // the figure is on a horse, whosever
        bool to_theirs = false;  // ... and it is theirs
    };
    Does next(const Look& l, double now) {
        if (!l.counts || l.metres < (l.rides ? kFarRiding : kFar)) {
            since_ = -1;
            return Does::Nothing;
        }
        if (since_ < 0) since_ = now;
        if (now - since_ < kLong) return Does::Nothing;
        since_ = now;
        return l.bound && !(l.rides && l.to_theirs) ? Does::TakeOff : Does::Tell;
    }

private:
    double since_ = -1;
};

// Whom we have let go is drawn on foot, and their game goes on to say where they are: in the saddle. There they stood in the air
// (round 8b). So they are put on the ground under it, as long as that is no farther down than a saddle is high: with a horse
// that leaps or falls they are in the air as well.
constexpr float kNoFloor = -1e9f, kSaddleLeast = 0.3f, kSaddleMost = 3.0f;
inline float on_floor(float y, float floor) { return y > floor + kSaddleLeast && y < floor + kSaddleMost ? floor : y; }

// Whose game runs the horse of this player, by its place in the session, and decides its health: its rider's. (Where the horse
// stands in the players' second character set: roomlogic.h, horse_place.)
// The game says: its health is the session's host's; and who runs it is shared out as for an enemy: every 5 s each game bids
// for it, the host gives it to the highest bid every 3 s, near or far counts and not whose horse it is. Until a game has heard
// that somebody runs it, it keeps the horse out of the world (3F8800, 509D10): 1.5 to 8 s after a whistle (ten in round 8a),
// and the host's game was given a guest's horse (the word went to 3). So for these slots both questions to that table (4DB860
// "somebody", 4DB7C0 "we"; nothing else reads it) have the answer that is true, in every game alike, whatever is shared out.
// `own_slot`: our own horse's, below 0 none.
constexpr int kHorseSlots = players::kMaxPlayers;
inline bool horse_is_ours(int slot, int own_slot) { return own_slot >= 0 && slot == own_slot; }

// The horses that somebody runs, a bit for each slot: the teammate is here and says that it is out. Nobody does any more when
// they load, leave, or send it away; whoever has the slot next says so anew.
static_assert(kHorseSlots <= 64);
inline uint64_t with_rider(uint64_t slots, int slot, const Word& said) {
    return slot >= 0 && slot < kHorseSlots && said.horse == Horse::Out ? slots | uint64_t{1} << slot : slots;
}
inline bool has_runner(uint64_t slots, int slot, int own_slot) { return horse_is_ours(slot, own_slot) || (slots >> slot & 1) != 0; }

// One character a frame goes into the world (3E8870), and the sets have their turn by number: the map's enemies first, then the
// players, then the horses. After a load, and whenever the enemies are shared out, a friend stood behind all of them. A teammate
// and every player's horse have a limit of their own, which is none (our own character comes as the game has it). `selector`: the second half of a character's handle (bits 0 to
// 10 the slot, 11 to 18 the set); `players`: the number of the players' set, the horses' is two behind it.
struct Limit {
    int32_t most = -1, count = 0, rest = 0, left = 0;  // as the game's: a frame's most (below 0 any), and frames to rest after
};
inline bool no_queue(uint32_t selector, int players) {
    const int set = static_cast<int>(selector >> 11 & 0xFF);
    return players >= 0 && selector != 0xFFFFFFFF &&
           (set == players || (set == players + 2 && players::horse_at(static_cast<int>(selector & 0x7FF))));
}

// The game's load goes on for 0.45 s after its screen has opened on the world. The teammates are looked at from then on.
class Curtain {
public:
    // True: the world is on the screen, or about to go.
    bool open(bool loading, bool screen) {
        if (!loading) return was_up_ = false, true;
        was_up_ = was_up_ || screen;
        return was_up_ && !screen;
    }

private:
    bool was_up_ = false;
};

// What a horse wears: its player's choice at a grace (0 to 3, out of the flags 6700 to 6703, which are everybody's own). The
// game sends it with the rest of a player's clothes, in packet C, and does not read it there; whoever's horse it makes, it
// takes our own player's choice.
inline uint8_t look_in(const uint8_t* clothes) { return static_cast<uint8_t>(clothes[0xB5] >> 6); }

// In the open a horse is in the world within 210 m of us, and leaves it beyond 220 m (3F3420); a player has no such limit. The
// horse that leaves takes its rider out of the saddle (474430), and one who is to sit on it again waits, unseen, until it is
// near. So a horse with somebody in the saddle has the distances that a script can give a character (squared; below 0 the
// game's own): it is there wherever its rider is, as long as the map around it is loaded.
inline float reach2(const Word& said, const Copy& copy) { return said.ridden || copy.ridden ? 1e10f : -1.0f; }

}  // namespace coop::mounts
