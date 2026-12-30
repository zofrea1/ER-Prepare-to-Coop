// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what a co-op guest's own world keeps of a visit, decided at the moment it happens (er-port\events-design.md
// 3.5; the stories: er-port\quests-design.md 3 and 3a). What a player sees goes home with them (the owner, E171). It goes into
// the player's own save, so a rule that cannot be sure writes nothing: what is missing at home can be done there again.
//
// Before everything only what has CHANGED in the visit counts. What stood so in the host's world when this player came stays
// there, also when a script takes it off and puts it on again at a load.
//
//   a story         the steps of a person, what is said and remembered, who is angry, the wares that a talk opens, and the
//                   deeds that a story waits for: whoever did it and wherever we were, but only from where our own world stands
//                   too. For each run of a script or a talk, before its first change: every flag of the world and of the talks
//                   that it can ask for says the same in both worlds (homestory.inc), and so do all steps of each person it
//                   writes. A deed that names nobody: the people who wait for it stand alike. Then all of it goes home, else
//                   nothing, and the player plays on at home from where they left it.
//   a death         always, whoever stands where. It goes home as the game's own kill does it: life and anger off, dead on;
//                   then the person's last step, if the host's is the higher one, and the flags that show what lies there. A
//                   step missed is missed for good, and the neighbours wait for it. Some die by their last step alone.
//                   Only where it would shut a way of our own world (Jerren before Radahn, three of Ranni's people before
//                   her meeting is over) does it wait until that way has been gone there: in this visit, or it stays away.
//   Leda's fight    whoever falls in it is dead at home too, wherever the story stands there; who was not in it lives on. The
//                   victory (7625) goes along: at home only it opens the last stairs of Enir-Ilim, and it takes the fight away.
//   a victory       a boss, a named event, the burning, the sealing tree: always, whoever did it. Only when it goes on. With it
//                   goes what the game would have had by then, if it is missing at home: with the burning all that only Melina
//                   gives, for she never comes again after it. One that a script sets because of another boss: only when that
//                   one is the same at home, or an old victory of the host's would bring its consequences along.
//   an own deed     a door, a lever: this player's game did it, and the player stood there. And the script that did it would
//                   have done it at home too: every flag it asks for says the same in both worlds (homelinks.inc), through the
//                   whole chain: also what the scripts before it asked, whose flags are not kept.
//   paid for        an enemy that dies once and leaves something, and a boss whose script ends once its flag is on: at home
//                   nobody would ever be paid for it. So only with the own flag of what it leaves on at home: when this
//                   player's game has given it, a frame or a minute later. When the visit ends without it, the flag stays here.
//   payment         what an event script takes from this player is gone from them for good, so what it sets in that run goes
//                   home at once, whatever else differs; what belongs to a story is not taken unless the story goes along.
//                   A talk is asked the same way (talkrules.h): what a story waits for is taken where that story stands alike in both
//                   worlds, and then all that the talk writes afterwards goes home. What opens wares opens them at home at once.
//   never           the endings, the laps, the Frenzied Flame (each player decides at home whether to be branded, E180), the
//                   moment's flags, small talk with a merchant; and lifts: they stand where they were left, and at home one
//                   could stand open that nobody has opened.
//
// Another player's deed that is no story's is ours only when our own game does the same within a moment (we stood by, and both
// games ran the script). What comes in the copy at a join or a load is no deed of anybody's.
//
// A script plays the world's old state again when a map loads, and some take a flag off first and put it on again: nobody
// has done anything. So a change that is taken back within a moment is none, neither ours nor another player's, and at home
// it is again as it was before the first half of it.
//
// No game code and no game memory here: tests\er\home_test.cpp compiles this alone.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace coop::homerules {

enum class By : uint8_t {
    Event,   // an event script
    Talk,    // a talk of whoever speaks
    Object,  // a door, a lever, a chest: each game that sees it used sets its flag
    Other,   // somewhere else in the game's code, or not known
};
struct Writer {
    By by = By::Other;
    uint32_t id = 0;             // the event, or the number of the talk's script
    uint32_t map = 0, slot = 0;  // By::Event: the map (AABBCCDD) and slot it runs in
    bool operator==(const Writer& o) const { return by == o.by && id == o.id && map == o.map && slot == o.slot; }
};

// Our game's own code is about to set a flag of the world we visit.
struct Deed {
    uint32_t flag = 0;
    bool on = false;
    bool was = false;  // its value there now
    Writer writer;
};

class Worlds {
public:
    virtual ~Worlds() = default;
    // The value in our own world, and in the host's as this game knows it before the change. False: it cannot be read.
    virtual bool home(uint32_t flag, bool* on) = 0;
    virtual bool here(uint32_t flag, bool* on) = 0;
    // It was on in the host's world when this player came.
    virtual bool at_first(uint32_t flag) = 0;
    // The map our player stands in (AABBCCDD). False: it stands nowhere.
    virtual bool place(uint32_t* map) = 0;
    virtual double now() = 0;  // seconds
    // Into our own world, in the order of the calls. `why`: for the log.
    virtual void write(uint32_t flag, bool on, const std::string& why) = 0;
    // Not taken home, and why: for the log of a test.
    virtual void leave(uint32_t flag, bool on, const std::string& why) = 0;
    // This player is to have that lot, unless its own marks are on. `why` stays.
    virtual void give(uint32_t lot, const char* why) = 0;
    // The same for what lies where somebody has died, if nothing of it lies here for our player.
    // `dead`: the flag at home that says so (0: they were dead there before, and another one says it).
    virtual void fell(uint32_t lot, uint32_t /*dead*/, const char* why) { give(lot, why); }
    // The grace with this mark on the map is lit for this player.
    virtual void light(uint32_t grace, const char* why) = 0;
    // The person, or the enemy, of whom this flag says that they are dead has left something here that this player has not got yet.
    virtual bool things_wait(uint32_t) { return false; }
};

struct Counters {
    int deeds = 0, victories = 0, story = 0, own = 0, deaths = 0, bought = 0;  // written; a story's: steps, talks, deeds
    int elsewhere = 0;    // a deed, but the player stood somewhere else
    int apart = 0;        // the script asks for something that is not the same at home
    int astray = 0;       // of a story that stands elsewhere at home
    int unpaid = 0;       // what it leaves was not ours by the end of the visit
    int stays = 0;        // a lift and its like
    int old = 0;          // it was so before this player came
    int again = 0;        // a change that was taken back within a moment
    int unknown = 0;      // no rule for it, or something could not be read
};

struct Change {
    uint32_t flag;
    bool on;
};

class Rules {
public:
    explicit Rules(Worlds* worlds) : w_(worlds) {}

    void begin();  // the guest stands in the host's world
    void end();    // it goes home, or the visit is over in any other way
    bool on() const { return on_; }

    // Before the game sets the flag; also when it has the value already.
    void ours(const Deed& deed);
    // The host says that a flag of its world has changed: not a copy, not a correction. Before it is written here.
    void others(uint32_t flag, bool on, bool was, const Writer& writer);
    // A frame of our game, or a message, is over: so is the run of whatever wrote last.
    void boundary() { finish(); }
    // Once a second, and when this player may have been paid for something: what waits is asked again.
    void look_again();
    // The player may give this script what it takes: it belongs to nobody's story, or that story goes home.
    bool may_pay(uint32_t event);
    // The same of a talk that asks for something its story waits for. After a yes all that this talk writes for a while goes home.
    bool may_give(uint32_t talk);
    // Leda's people are beaten in the host's fight. `paid`: our own game's script says so, and gives this player the sword.
    // Whoever is in the visit without being in the fight hears it by Leda's last step.
    void leda_is_beaten(bool paid);
    bool held(uint32_t person);  // shuts_a_way(), with what this visit brings home

    // For a save in the middle of the visit: whoever has died in it and left something that this player has not got yet lives in it, and
    // what followed from the death has not happened. So the person and the things are both still at home if the game ends here, as with a
    // boss who has not paid. Every flag that is otherwise in such a save, and how.
    std::vector<Change> not_in_save();

    const Counters& counters() const { return c_; }

private:
    // What one script or talk writes in one go: decided once, when the next one comes or the frame is over.
    struct Run {
        bool open = false;
        Writer writer;
        std::string no;       // why it does not go home; empty: it does
        std::string waiting;  // somebody who waits for a deed of it stands elsewhere
        bool person = false;  // it writes the steps of one ...
        bool steps = false;   // ... who has several
        std::vector<Change> changes;
        std::unordered_map<uint32_t, bool> alike;  // people, as they stood before its first change
    };
    struct Dead {
        uint32_t flag;  // which said so
        double at;
        bool before;    // dead at home already
        bool fell = false;  // in Leda's fight: so whatever the host's scripts make of it
    };
    void story(uint32_t flag, bool on, const Writer& writer);
    void finish();
    std::string unlike(uint32_t flag, const Writer& writer);  // why the writer's questions are not answered alike
    std::string different(const uint32_t* what, size_t count);
    bool alike(uint32_t person);
    bool same(uint32_t flag);
    bool dead_at_home(uint32_t flag);
    bool is_home(uint32_t flag);
    bool is_here(uint32_t flag);
    void bury(bool at_once);  // the dead of this visit, once nothing takes their death back
    void deed(const Deed& d);
    void victory(uint32_t flag, const char* whose);
    void go_along();
    void a_trail_begins(uint32_t dead);
    void trails_that_stay();
    void follow(uint32_t flag, bool was);
    // Why a boss's flag that follows from others does not go home; empty: it may.
    std::string follows(uint32_t flag);
    bool put(uint32_t flag, bool on, int* count, const std::string& why);
    // The same for one that goes on, once this player has what it leaves.
    void put_paid(uint32_t flag, int* count, const std::string& why);
    bool heard(uint32_t flag, bool on) const;
    bool taken_back(uint32_t flag, bool on);  // called for each change; true: the flag is what it was a moment ago
    bool as_it_was(uint32_t flag, bool on);

    struct Heard {
        double at = 0;
        bool on = false;
    };
    struct Owed {
        int* count;
        std::string why;
        std::optional<Writer> by;
    };
    struct Before {
        uint32_t flag;
        bool on;
        int turn;  // which of all of them came first
    };
    struct Trail {
        uint32_t dead;  // the flag that says so
        std::vector<Before> before;
        double off = 0;  // since then it is off at home again: for a moment only when a script writes the old state anew
    };
    struct Turn {
        double at;      // its last change
        bool here;      // before the first of those that followed each other so fast, in the host's world ...
        bool known, home;  // ... and at home
        bool wrote;     // in this visit, before them
        std::optional<Owed> owed;
    };
    struct Given {
        uint32_t talk = 0;
        double at = 0;
    };
    bool given(const Writer& writer) const;  // the player has paid this talk a moment ago
    struct Refused {
        Writer writer;
        double at;
    };
    Worlds* w_;
    bool on_ = false;
    Run run_;
    std::vector<Refused> refused_;               // whose last run did not go home, for a moment
    Given given_;
    std::map<uint32_t, Dead> dead_;              // of this visit, by the person
    // The dead of this visit whose things this player has not got yet: what their death has changed at home, and all that was written
    // there afterwards by a script or a talk that asks for one of these flags.
    std::vector<Trail> trails_;
    const Run* now_ = nullptr;                   // what is written now is this run's
    bool paid_ = false;                          // ... and this player has paid for it
    int turn_ = 0;
    std::vector<uint32_t> won_;                  // the victories that this visit has brought home
    bool melina_ = false;                        // what she gives has gone along
    bool leda_ = false;                          // the victory over her people has
    std::unordered_map<uint32_t, Heard> heard_;  // the others' deeds, for a moment
    std::unordered_map<uint32_t, Turn> turns_;   // what changed a moment ago
    std::unordered_set<uint32_t> wrote_;         // what this visit has changed at home
    std::map<uint32_t, Owed> owed_;              // decided, but this player has not been paid
    Counters c_;
};

// Set when Rellana has fallen, and also for who went round her: a boss's flag among the people's.
constexpr uint32_t kReachedTheKeep = 4925;

// The victory over Leda's people: an own flag of every player, set by a script in each game that is in the fight (20012146).
// At home it opens the way to the Consort, and the next load ends the stories of these people because of it (4843), also for a
// player who has never met them. So the script's own writing of it is stopped in the host's fight, and leda_is_beaten() writes it
// after everything that must be there first.
constexpr uint32_t kLedaIsBeaten = 7625, kLeda = 4440;
// The five who may stand in that fight, and the flag with which each of them does.
struct Fighter {
    uint32_t person, stands;
};
std::vector<Fighter> ledas_people();
// Dead at home, this person would shut a way there that has not been gone yet. `home`: whether a flag is on there.
bool shuts_a_way(uint32_t person, const std::function<bool(uint32_t)>& home);
// Whoever the common scripts kill at home because of this own mark of a fight, whatever the story there; 0: nobody.
uint32_t killed_by_mark(uint32_t mark);

// The first of a person's twenty (or five) flags, 0 for a flag that is no person's; and how many they are (1 for no person's). The people of the
// land of shadow (4820 on) and a few others have no such group: each of their flags is one of its own.
uint32_t person_of(uint32_t flag);
uint32_t flags_of(uint32_t person);
// Life, hostility or a step of the person's story. The last two of twenty are none: +18 calls the person's script (the
// absolution calls everybody's at once, and some never take it off again), +19 is the script's own number.
bool a_step(uint32_t flag);
// The person is dead when this one goes on: the fourth of twenty or five, or a last step that is a death.
bool a_death(uint32_t flag);
// The map a flag's number names, 0 for none. The open world's: the small tile.
uint32_t map_of(uint32_t flag);
// The player's map is this one, or in the open world one beside it (a large tile: beside any of its parts).
bool beside(uint32_t map, uint32_t players);

// The tree has burned: Melina is gone for good. What only she gives: Torrent's whistle and the medallion of Rold.
constexpr uint32_t kMelinaIsGone = 110, kMelinasLots[] = {100000, 100010};

// What goes home whoever did it and wherever this player's own world stands: the victories and the deaths, ascending.
const std::vector<uint32_t>& always();
// All of them that a load has kept from us, asked one after the other as often as this: one can follow from three others, and in the
// list they stand in such an order that three times are enough.
constexpr int kTurns = 3;
// What the event asks before it sets the flag, when no story hangs on it. Null: it is not known to set it, or a story does. For
// a boss or a named event under 0, whoever writes it: the bosses it follows from; null: it follows from none.
const uint32_t* asks(uint32_t flag, uint32_t event, size_t* count);
// The same of a deed of a story, and of a talk whatever it writes. A number that ends a person's twenty (+19) stands for all of
// that person. Null: not known.
const uint32_t* story_asks(uint32_t flag, uint32_t event, size_t* count);
const uint32_t* talk_asks(uint32_t talk, size_t* count);
// The people who wait for a deed that names nobody.
const uint32_t* waited_for_by(uint32_t flag, size_t* count);
// The lots that this person's story gives (M5 of the design: with a death the others get what our player has had of them).
std::vector<uint32_t> gives(uint32_t person);
// The own flags of what the flag's enemy or boss leaves; empty: nothing that is lost with it.
std::vector<uint32_t> leaves(uint32_t flag);
// Why it stays in the world where it was done, whoever did it; null: it does not.
const char* stays(uint32_t flag);
// The script sets this flag, on or off, only in a run in which it takes something from the player, or gives that back.
bool bought(uint32_t flag, uint32_t event);

}  // namespace coop::homerules
