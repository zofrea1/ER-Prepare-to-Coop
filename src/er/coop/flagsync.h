// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how the world's lasting flags, and what its people have said (flagtable::shared), travel between the games of
// a session. The game itself never sends most of them, and a guest's bosses not at all, so a chest opened in a part of the
// world the host has not loaded was closed again for the next visitor and missing in the host's save. Dark Souls III's
// kFlags and kWorldFlags did this (rules.cpp, session.cpp); new here are the batches and their receipts, because the
// players are apart and each loads alone.
//
//   guest -> host     a batch: what its game changed in one frame and left changed, in its order, with the guest's number
//   host -> everyone  each change of its world, whoever made it, in the order in which the host's world took them
//   host -> author    the receipt: "I have your batches up to number N"
//   host -> one       the full copy: every such flag of its world (at a join)
//
// Each change says who wrote it: whose game, and what in it, which script of the world or which talk (Writer). The host
// puts the name in; what a guest says of itself is not asked. Where two games ran the same script, it is the first of them
// for everybody else, and each of the two takes it for its own. The full copy says
// nothing of it: what is in there was done before.
//
// The session's channel is reliable and keeps one order, through loads too, so the host's order is everyone's. A guest
// does not take others' values for a flag while a change of its own is without its receipt, because the host put theirs
// before ours. The game's own packet for the 520 flags it sends itself (1A) comes on another channel, in no order with
// this one, and a load swallows it; so it is not used for the world's lasting flags while a session is up (worldflags.cpp),
// and these go this way like the others.
//
// A call (flagtable.h, kPulse) is no state: a guest's goes to the host once, in the batch with what led to it, and is taken
// off again here, where no script does it. The host's go to nobody.
//
// Neither is a flag of the moment that a talk sets and the scripts wait for (flagtable::told_moment). It goes the same way, in its
// place among the lasting ones, but no copy holds it and nobody puts it right: whoever is elsewhere, or loads, does without. Only the
// host takes it wherever the player is, for scripts that no other game runs. Many go off again a frame later; so that the
// scripts here see such a one, it stays on for a moment (`kSeen`). And a rest, which every game does for itself, clears them all in
// the middle of it: what the host's scripts set right behind their own clearing can be here before ours, and stays on over it.
//
// A flag that keeps changing. By more than one game: they undo each other's change, and it is left alone from then on. In
// this game alone: that is the game's own way, and the others get the value it has once it is calm.
//
// The host goes away too: in a fight begun at a sign (one of the world's people invaded, or helped) its game is in that
// person's world, with an empty store in use, and its own flags lie aside. What the others change meanwhile is kept, in its
// order, and taken when our own world's flags are back. Only then does it have its receipt, and only then do the other
// guests hear of it. Whoever is let in meanwhile gets the copy then.
//
// A guest keeps the host's world a second time (`mirror_`), because the game overwrites its own copy: packet 10 empties
// the visited store, and a packet 43 can carry a value older than a change that has already come.
//
// No game code and no game memory here: the tests compile this file alone (tests/er/flagsync_test.cpp). The owner
// (worldflags.cpp) calls everything under one lock.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace coop::flagsync {

enum class Role : uint8_t { None, Host, Guest, Invader };  // sessionpart.h's, in its order

// The two messages, in the order of their numbers (protocol.h kFlags, kWorldFlags).
enum class Kind : uint8_t { Changes, Copy };

// What in a player's game wrote a flag: an event script (the world's own), a talk of that player, an object (a door, a
// lever), or the game itself.
enum class By : uint8_t { Unknown, Script, Talk, Object, Engine, kCount };

struct Writer {
    By by = By::Unknown;
    uint32_t id = 0;             // Script: the event. Talk: the number of its script
    uint32_t map = 0, slot = 0;  // Script: the map (AABBCCDD) and slot that the event runs in
    uint64_t who = 0;            // whose game: the host, a guest; 0: not known
};
std::string text(const Writer& writer);  // for the log, without who

struct Change {
    uint32_t flag = 0;
    bool on = false;
    Writer writer;
};

// What the owner does for it.
class World {
public:
    virtual ~World() = default;
    // The block's 125 bytes in the game's store now. False: none there.
    virtual bool get_block(uint32_t block, uint8_t* bytes) = 0;
    // Writes a flag that came from another game. The owner's guard decides; false: it refused.
    virtual bool write(uint32_t flag, bool on) = 0;
    // The game's store is now the one of the world we play in (a guest: the visited world's). False before a guest's
    // arrival load and after the load home, and for either while its game is in the world of one of the people: nothing is
    // written then. A guest keeps the mirror, the host the batches.
    virtual bool store_ready() = 0;
    // To every co-op player but us with `to` 0.
    virtual void send(uint64_t to, Kind kind, const std::vector<uint8_t>& body) = 0;
    virtual double now() = 0;  // seconds
    virtual void log(const std::string& line) = 0;
    // Somebody else changed this flag: before it is written here, and also while nothing can be written. Not for a copy, and
    // not for a value that puts right what the game wrote over.
    virtual void others_changed(uint32_t flag, bool on, const Writer& writer) { (void)flag, (void)on, (void)writer; }
    // Our player stands in the map that the flag's number names, or beside it. The host: always.
    virtual bool reaches(uint32_t flag) { return (void)flag, true; }
    // A rest is under way here, and has still to come to the flags of the moment (flags_cleared).
    virtual bool clears_soon() { return false; }
};

struct Counters {
    int sent = 0;       // changes of our game that went out
    int undone = 0;     // flags that our game changed and put back before they were sent
    int taken = 0;      // others' changes written
    int same = 0;       // others' changes our store had already
    int refused = 0;    // the guard refused, or the flag is not the world's
    int contested = 0;  // changes of a contested flag, left alone
    int restless = 0;   // changes of a flag that kept changing in our game alone: only the last one goes out
    int calls = 0;      // sent (a guest), or written (the host)
    int held_back = 0;  // changes of our game before the host's copy was here: not sent
    int put_back = 0;   // flags written again after the game wrote over its store
    int untold = 0;     // values in the game's own copies that no message had told of: there should be none
    int bad = 0;        // broken messages
    int kept = 0;       // the host: batches that had to wait until its own world's flags were back
    int moments = 0;    // others' flags of the moment that went on here
};

class Sync {
public:
    explicit Sync(World* world) : w_(world) {}

    void begin(Role role, uint32_t world_number, uint64_t self, uint64_t host);
    void end();
    Role role() const { return role_; }

    // A flag of this game's store was changed by the game's own code. Any flag may come; what is not the world's and
    // lasting is left alone.
    void changed_here(uint32_t flag, bool on, const Writer& writer);  // (who: we)
    // Once a frame: the frame's changes go out in one message. `leaving`: and what would have waited a moment longer. The
    // host takes what it had to keep, as soon as it can.
    void flush(bool leaving = false);

    void joined(uint64_t member);  // host: it gets the full copy
    void left(uint64_t member);
    // False: broken, or not one we take in our role (nothing of it was used).
    bool message(uint64_t from, Kind kind, const uint8_t* body, size_t size);
    void load_ended();       // what could not be written during the load goes in
    void flags_cleared();    // a rest has just taken every flag of the moment off here, and no script has run since
    bool may_leave() const;  // no change of ours is without its receipt
    bool ready() const { return role_ == Role::Host || have_copy_; }  // the host's world is known here
    // A guest, an invader: the flag was on in the host's world when this session began for us, in the first full copy. Before
    // that copy: no.
    bool on_at_first(uint32_t flag) const;
    // Who made it what it is now. Unknown: nobody since this session began for us.
    Writer writer(uint32_t flag) const;

    // The game's store became the visited world's (5D20C0, 0 -> 1): the host's world goes in.
    void store_opened();
    // The game wrote these blocks over its store (packet 43; packet 10 with `emptied`: it emptied the store before).
    void store_overwritten(const std::vector<uint32_t>& blocks, bool emptied);

    // A guest: the host's value of a shared flag, as its messages gave it. False: they gave none.
    bool mirrored(uint32_t flag, bool* on) const;

    const Counters& counters() const { return c_; }
    std::string state() const;  // one line for the log

private:
    using Bytes = std::vector<uint8_t>;
    void mirror_set(uint32_t flag, bool on);
    int put_mirror(uint32_t block);  // writes what differs from the mirror into the store
    int put_all();
    enum class Verdict : uint8_t { Pass, Wait, Never };
    std::vector<Change> settled();   // empties the outbox
    Verdict judge(const Change& c, uint64_t whose, double at);  // counts a change; Pass up to the seventh in two seconds
    void add_calm(std::vector<Change>* out, bool leaving);
    void add_calls(std::vector<Change>* out, bool leaving);
    void drop_calls();               // those of the host's game that came with its store
    void hear(const Change& c);      // another's flag of the moment
    void end_moments();
    bool fresh(uint32_t flag);
    void note_block(uint32_t flag);
    void take_batch(uint64_t from, uint32_t batch, const std::vector<Change>& changes, double at);
    bool keeps() const { return !kept_.empty() || !w_->store_ready(); }  // the host: nothing may be taken before these
    void keep(uint64_t from, uint32_t batch, std::vector<Change> changes, bool joins);
    void take_kept();
    void take_changes(const std::vector<Change>& changes);
    void take_copy(const uint8_t* p, size_t count);
    void send_changes(uint64_t to, uint32_t batch, uint64_t author, const std::vector<Change>& changes);
    void send_copy(uint64_t to);

    World* w_;
    Role role_ = Role::None;
    uint32_t world_ = 0;
    uint64_t self_ = 0, host_ = 0;
    std::vector<Change> outbox_;
    std::unordered_map<uint32_t, Writer> writers_;
    Counters c_;

    // Host.
    std::unordered_map<uint64_t, uint32_t> took_;  // member -> its last batch
    std::set<uint32_t> more_blocks_;               // changed in this session, and the data names no flag in them
    struct Kept {
        uint64_t from;
        uint32_t batch;
        std::vector<Change> changes;
        bool joins;  // no batch: they were let in at this moment and get the copy
        double at;   // when it came: flags that games fight over are judged by that
    };
    std::deque<Kept> kept_;

    // Guest and invader.
    bool have_copy_ = false;
    double copied_ = 0;                            // when it came
    std::map<uint32_t, Bytes> mirror_;             // block -> its 125 bytes
    std::map<uint32_t, Bytes> first_;              // the same as the first copy brought it; never changed
    uint32_t batch_ = 0;                           // our last batch
    std::unordered_map<uint32_t, uint32_t> open_;  // flag -> our last batch with it, while without a receipt
    std::unordered_map<uint32_t, double> fresh_;   // flag -> when it last changed

    struct Call {
        bool waits = false;
        double sent = -1e9;
        Writer writer;
    };
    std::map<uint32_t, Call> calls_;
    struct Moment {
        double at = 0;      // when it went on here
        bool goes = false;  // it is to go off again
        bool ahead = false; // a guest: told while our own rest had still to clear, so it is of the world behind that
    };
    std::map<uint32_t, Moment> moments_;

    struct Flip {
        double at;
        uint64_t whose;
    };
    std::unordered_map<uint32_t, std::deque<Flip>> flips_;
    std::set<uint32_t> contested_;
    struct Restless {
        double at;  // its last change
        Writer writer;
    };
    std::map<uint32_t, Restless> restless_;
    std::set<uint32_t> restless_once_;             // said in the log
};

}  // namespace coop::flagsync
