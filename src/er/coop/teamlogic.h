// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what happens to a team when somebody dies or rests, as plain logic: no game, no Steam and no Windows in it,
// so tests/er_team_test.cpp can play it with several players and slow links. team.cpp puts it to the game.
//
// The rules (Prepare to Co-op's own, README "Deaths" and "Bonfires"):
//   - A death: back at the last grace in the host's world, and the session goes on. The world stays as it is.
//   - In a boss fight the fallen wait and watch while a teammate stands in that fight. The team wins, or everyone in
//     that fight reloads, together: whoever reloaded early would find the boss as the last one's game still has it.
//   - They watch through the camera: it goes to one of those who still fight, and is back on the player's own body before
//     anything else happens to that player, whatever ends the watching.
//   - Everybody down at once, or a death with no teammate: the world starts over.
//   - A rest is everybody's: every game puts its world back at the same moment, on the host's word. Nobody can rest while
//     a teammate fights a boss. The way into an Evergaol ends as a rest does, and its player kneels until then: refused, or
//     without an answer, it goes on in that player's game alone (ringway.h).
//   - A lost fight that still runs in the game of somebody who stood outside is put back in the same way, as soon as nobody
//     stands in a boss fight. A fight whose last fighter leaves the session is lost too.
//   - The fight with an invader is a fight as well: the fallen wait, watch, and rise together. But who is in it and how it ends
//     is the host's word alone (invasion.h), it holds up nobody's rest but the fighters' own, and whatever comes of it the world
//     stays as it is: the invader's game would not start over with ours. Who fights a boss is in that fight only.
//   - A fight at a sign (signfight.h) is won or lost by the team: nobody pays for a fall in it. Whoever falls waits and watches,
//     the host too, whose game runs that world, while another player stands in there or is on the way in. The victory takes the
//     fallen back with the others. It is lost when all in there are down, by the host's word alone and a moment later, since
//     the last blow may still be on its way: then the host's death goes on, and the game's own event brings the friends back.
//     What happens in the host's world meanwhile (a rest, a lost fight) reaches those in there when they are back.
//
// Every game sends the others its state (Status) at each change and once a second, and decides for itself from what it
// knows. Only the rests have one place that decides: the host, who counts them.

#include "worldorder.h"

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace coop::invasion {
struct View;
}

namespace coop::teamlogic {

using Id = uint64_t;  // a Steam id; 0: nobody, or everybody (Game::send)

// A boss whose health bar is up: the name's text id and the character's handle, the same in every game of the session.
struct Boss {
    int32_t name = -1;  // -1: none
    uint32_t selector = 0xFFFFFFFF, block = 0xFFFFFFFF;
    bool same(const Boss& o) const { return name != -1 && o.name != -1 && selector == o.selector && block == o.block; }
};
struct Fight {
    static constexpr int kBars = 3;
    Boss boss[kBars];
    uint32_t invasion = 0;  // the fight with an invader: which one of this world's invasions (View::number); 0: it is none
    uint32_t sign = 0;      // the fight at a sign, by its number (signway.h), from the way in to the way back; 0: it is none
    bool on() const { return with_boss() || invasion || sign; }
    bool with_boss() const;
    bool shares(const Fight& o) const;  // a boss in both, the same invasion, or the same fight at a sign
    bool equal(const Fight& o) const;
};
std::string fight_name(const Fight& f);  // for the log

enum class Phase : uint8_t {
    Standing,  // alive in the world
    Fallen,    // dead, on the way to the reload (the game's own banner and fade)
    Watching,  // dead, and the death waits: a teammate stands in the fight
    Ready,     // dead, and the reload waits for the others of the fight
    Loading,   // a load: a death's, a travel's, the arrival's
};
inline bool down(Phase p) { return p == Phase::Fallen || p == Phase::Watching || p == Phase::Ready; }
const char* phase_name(Phase p);

// How a death's reload went (Status::went), and the answer at its door (Team::reload_door).
enum class Reload : uint8_t { None, Wait, Keep, Over };  // Keep: the world stays; Over: it starts over

enum class Why : uint8_t { Rest, Time, Lost };  // what a reset of the world is for: a rest, time passed at a grace,
                                                // a lost boss fight that a living player's game still has running
const char* why_name(Why w);

struct Status {
    Phase phase = Phase::Loading;
    Reload went = Reload::None;  // our last death's reload
    bool seated = false;         // at a grace
    uint8_t respawn_flag = 0;
    int32_t respawn = 0;         // the last grace in this world (GameMan+B60h, +B5Fh)
    uint32_t falls = 0;          // our deaths in this session
    uint32_t reset = 0;          // the last reset of the world that our game has done
    uint32_t ordered = 0;        // the host: the last one it has asked for
    Fight fight;                 // standing: whom we fight; down: the fight we fell in
    bool won = false;            // our game says that this fight at a sign is won
    bool chooses = false;        // loading: at the box "stake or last grace", the load begins with the answer (leaving.h)
};

struct Message {
    enum Kind : uint8_t { State = 1, Ask, Order, Refuse, LostFight } kind = State;
    Why why = Why::Rest;
    uint32_t number = 0;  // Order
    Id who = 0;           // Order: who rested; Refuse: who fights
    Status status;        // State
    Fight fight;          // LostFight, and an Ask for Why::Lost: the fight that is lost
};

// Why a waiting death goes on.
enum class Release : uint8_t { Lost, Won, FightOff, Rested, TooLong, SessionOver };
const char* release_name(Release r);

// What the logic needs of the game and of the link. Everything is called from Team's own functions, on one thread.
struct Game {
    virtual ~Game() = default;
    virtual double now() = 0;                             // seconds
    virtual void send(Id to, const Message& m) = 0;       // 0: every co-op player but us
    virtual bool in_world() = 0;                          // our character is in a loaded world, alive or dead
    virtual bool resetting() = 0;                         // a reset of the world is under way in our game
    virtual void reset_world() = 0;                       // start one now
    virtual bool reset_waits() { return false; }          // ... but not in this frame: something of the old world ends first
    // Our reset n is done: sends the marker behind everything our game has sent about the world before it, on the game's
    // own way (our messages travel apart from it). False: the game's session does not send now; asked again.
    virtual bool mark(uint32_t n) = 0;
    virtual void death_goes_on(Release why) = 0;          // the death that waited: the game's own way from here
    virtual bool can_show(Id who) = 0;                    // the camera can go to this player: they stand on loaded ground here
    virtual void show(Id who) = 0;                        // the camera goes there; 0: back to our own body
    virtual void nobody_to_show() = 0;                    // we watch, and it has to stay with our own body
    virtual void reload_goes(Reload how) = 0;             // the reload that waited: Keep or Over
    virtual void fight_lost(const Fight& f) = 0;          // nobody fights these bosses any more: forget how far the fight was
    // One of these bosses is loaded in our game, and it is not as it was before the fight: hurt, or still in it.
    virtual bool fight_runs(const Fight& f) = 0;
    // We stand beside one of these bosses, who lives, and whose bar goes by his own fighting (bossrooms.h, beside).
    virtual bool beside(const Fight&) { return false; }
    virtual bool bosses_dead(const Fight& f) = 0;         // those of them that are loaded in our game (one at least) are dead
    virtual void refused(Id fighter) = 0;                 // our rest is refused: this player fights a boss
    // Our way into an Evergaol waits for the world to be put back, and it is not, or nobody answers: it goes on without.
    virtual void scene_goes_on() = 0;
    virtual void teammate_died(Id who) = 0;
    virtual void fight_begun(Id who, const Fight& f) = 0; // a teammate fights this boss, and we do not
    virtual void rested(Id who, Why why, uint32_t n) = 0; // the order for reset n has come (or we have given it)
    virtual void log(const std::string& line) = 0;
    virtual std::string name(Id id) = 0;                  // for the log: "me", "player N"
};

class Team {
public:
    explicit Team(Game& game) : g_(game) {}

    // ---- the session
    void begin(bool host, Id self);
    void joined(Id id, bool is_host);  // is_host: we are a guest and this is the host
    void left(Id id);
    void end();
    bool active() const { return active_; }
    void message(Id from, const Message& m);
    void marker(Id from, uint32_t n);  // the other game's marker (Game::mark) has come
    void tick();

    // ---- what our game does (set each frame, before tick)
    void set_fight(const Fight& bars);   // the boss bars that are up now
    void set_invasion(const invasion::View& v);  // how the invasion of this world stands, by the host's word
    void set_sign(uint32_t fight, bool won);     // the fight at a sign (Fight::sign), and whether our game says that it is won
    void set_seated(bool seated);
    void set_choosing(bool on);
    void set_respawn(int32_t id, uint8_t flag);

    // ---- events
    void boss_beaten();  // the game's own end of a boss fight runs here (its banner), whether we are alive or not
    void boss_paid();    // ... and has come to the boss's runes
    // Our character has died. True: the death waits (death_goes_on comes later). False: the game goes on with it.
    // Asked again while it waits, it is the same death still.
    bool fell();
    // The death's reload is about to start. Wait: hold it (reload_goes comes later).
    Reload reload_door();
    void show_next(int step);  // while we watch: the next (1) or the last (-1) of those who can be shown
    void going_home();  // our part in the session is over: what still waited is, too, and nothing of it goes on
    void loading();     // a load of ours begins
    // The Memory of Grace is about to take us away, alive (graceitem.cpp): what that load does with the world, Keep or Over.
    Reload leaves_by_item();
    void load_ended();  // we stand in the world again
    // Our game wants the world put back. Alone it does so at once, else the host is asked. `lost`: for Why::Lost.
    void want_reset(Why why, const Fight& lost = {});
    // The same for the way into an Evergaol, which ends as a rest does. Our player kneels there and can do nothing until it has:
    // so either a reset begins here, or Game::scene_goes_on comes, whatever happens to the question, the answer or the host.
    void want_reset_for_scene();

    // ---- questions
    // A grace may be used: no teammate fights a boss, or we sit at one already.
    bool may_rest() const;
    // Any standing player in a boss fight, `asker` aside; 0: nobody.
    Id fighter_but(Id asker) const;
    // A packet of this player's about the shared enemies and objects comes from before the reset we have done: drop it.
    bool stale(Id from) const;
    // We have come, and the host's first word with the count of the resets is still under way: whatever we are told may be of
    // any world.
    bool uncounted() const { return active_ && !synced_; }
    // Which reset every player's game has done: what decides about each packet of theirs (worldorder.h).
    rests::Worlds worlds() const;
    // The load that runs makes our world anew, or the place of a lost boss fight in it: nobody is to be told any more how it was.
    bool anew() const { return own_.phase == Phase::Loading && anew_; }
    // Our last death was one of the whole team's, though the world stays: an invader was there.
    bool all_fell() const { return all_fell_; }
    bool somebody_chooses() const;  // another player is at the box
    // We fight a boss, or have fallen in that fight: no invader hunts or hurts us, and we do not count for theirs.
    bool with_boss() const;
    // Another player is in our fight at a sign, or on the way into it; ... and is not down: our fall is not its end.
    bool sign_company() const;
    bool sign_goes_on() const;
    // Our fall in a fight at a sign waits for its end, or would wait: what fell() answers there, before it is asked.
    bool sign_fall_waits() const;
    const Status& own() const { return own_; }
    uint32_t begun() const { return started_; }  // the last reset that has begun here
    Id shown() const { return shown_; }  // whom the camera shows, 0: ourselves
    std::vector<Id> choices() const;     // ... and all whom it can show, by their ids
    // The host's state, null when it is not known (yet) or we host.
    const Status* host_status() const;
    // Another player's state as they last told it, null when none has come.
    const Status* status(Id id) const {
        const auto p = peers_.find(id);
        return p != peers_.end() && p->second.known ? &p->second.s : nullptr;
    }
    std::vector<std::string> report() const;

    static constexpr double kFightOff = 1.5;     // a fight counts as over once it has been over this long
    // The bar of a boss of the open world goes out a second after he has struck down whom he fought, until he turns to somebody
    // else. For the fallen who wait, a teammate beside him stands in the fight for as long as this. When he turns to nobody, or
    // everybody has gone from there, it is lost.
    static constexpr double kTurnsTo = 10;
    static constexpr double kNextForm = 60;      // ... but a boss that is dead and not beaten may rise in its next form
    static constexpr double kPaidWait = 12;      // a won fight's fallen wait for the runes, but no longer than this
    static constexpr double kWatchLimit = 600;   // nobody waits longer than this
    static constexpr double kShowAfter = 3;      // the camera stays with our own body for the fall
    static constexpr double kDoorLimit = 20;     // the reload waits this long for the others of the fight
    static constexpr double kSignEnds = 60;      // a fight at a sign that is won, or without its host, has let us out by then
    static constexpr double kSceneWait = 3;      // the answer to a scene's question; it goes on without one then
    static constexpr double kStateEvery = 1;
    static constexpr double kFirstWord = 10;     // so long the answers about blocks wait for the first word of whoever gives them
    static constexpr double kMarkerWait = 3;     // no marker this long after their word that the reset is done, or after our
                                                 // load: taken as done

private:
    struct Peer {
        bool known = false;     // a state of theirs has come
        Status s;
        double here_at = 0;     // when we first saw them
        uint32_t first = 0;     // the reset that their first word told of
        uint32_t marked = 0;    // the last reset whose marker has come
        double reset_at = 0;    // when they said that their last one is done
        bool no_marker = false; // said in the log
    };
    Game& g_;
    bool active_ = false, host_ = false;
    Id self_ = 0, host_id_ = 0;
    bool synced_ = false;  // guest: the host's count of the resets is known
    std::map<Id, Peer> peers_;
    Status own_;
    bool dirty_ = false;
    double sent_at_ = 0;
    double stood_at_ = -1e9;  // when our last load ended

    Fight bars_;            // the fight we stand in now
    Fight last_bars_;       // the last bars that were up, when they were last seen, and until when they counted as a fight
    double bars_at_ = -1e9, fight_at_ = -1e9;
    bool held_ = false;     // its bar is out, and it goes on for the fallen (kTurnsTo)
    Fight beaten_;          // its bar stays up for some seconds
    bool boss_down_ = false, paid_ = false;
    struct Invasion {
        uint32_t number = 0;
        bool on = false;         // an invader is in the world
        bool repelled = false, won = false;  // the outcome; `won`: by the invaders
        bool ours = false;       // it is not decided, and we are in the fight
        bool fell = false;       // ... but have fallen in it
        uint32_t fall = 0;       // ... with which of our deaths (Status::falls)
        Id teammate = 0;         // ... a teammate who still stands in it
    } invasion_;
    uint32_t sign_ = 0;         // the fight at a sign that we are in
    bool sign_won_ = false;     // ... somebody's game has said that it is won. They may be out of there before we are
    double sign_over_ = -1;     // ... since when it is won, or its host is not in it
    double watch_since_ = 0, off_since_ = -1, ready_since_ = 0;
    // The boss fights of the others, for the one line that says so (hear_begun). A fight is one, however many go in, when its
    // bar goes and comes back, and when it is lost and tried again soon. (A next form with a name of its own is told too.)
    static constexpr double kBegunFor = 1.5;  // who begin it together have their bars within that time
    static constexpr double kBegunOver = 60;
    struct Begun {
        Fight fight;
        Id who = 0;
        double since = 0, seen = 0;
        bool told = false;
    };
    std::vector<Begun> begun_;
    std::vector<Id> fighters_;  // who stood in our fight while we watched
    Id shown_ = 0, shown_last_ = 0;  // whom the camera shows, and whom it showed last
    double shown_off_ = -1;          // since when they have not fought
    bool nobody_said_ = false;
    bool others_went_over_ = false;
    bool with_all_ = false;     // everybody lay down, and somebody of them has gone into the reload
    bool all_fell_ = false;     // our reload has gone, and it was so
    bool lost_told_ = false;    // another player of our lost fight has told everybody
    bool anew_ = false;         // since our fall, or in our load: the world starts over, or a boss fight has been lost
    Fight untold_;              // our lost fight, which another player is to tell of: they may leave before they do

    uint32_t wanted_ = 0, started_ = 0, marked_ = 0;  // resets: the last asked for by the host, begun here, marked
    Why wanted_why_ = Why::Rest;
    std::vector<Fight> lost_;   // the host: lost fights that still run in somebody's game
    Id lost_by_ = 0;            // ... whose
    double fought_at_ = -1e9;   // ... and when somebody last stood in any boss fight
    double scene_since_ = -1;   // our scene waits for a reset, since when; -1: none does
    std::deque<bool> asked_;    // a guest: what the host has not answered yet, in order; true: it was for a scene

    void state_changed() { dirty_ = true; }
    void fight_changed();
    bool in_invasion(uint32_t fall) const { return invasion_.ours && (!invasion_.fell || invasion_.fall == fall); }  // ... up to that death
    bool someone_waits(const Fight& f) const;
    void send_state(Id to);
    void set_phase(Phase p);
    void release(Release why);
    bool no_marker_comes(const Peer& p) const;
    Id fighter(const Fight& f) const;
    void lost_here(const Fight& f);
    void tell_lost(const Fight& f);
    bool invaded() const;
    void watch();
    void watch_invasion();
    void watch_sign();
    void hear_won();
    void hear_begun();
    bool apart(const Status& s) const { return s.fight.sign != own_.fight.sign; }  // in another world than ours
    bool fights(Id who) const;
    void choose();
    void show(Id who, const char* why);
    Reload door() const;
    void go(Reload how);
    void ask(Id who, Why why, const Fight& lost);
    void settle_lost();
    void order(Id who, Why why);
    void take_order(uint32_t n, Why why, Id who);
    void run_reset();
    bool answered();
    void scene_without(const char* why);
    bool everybody_down() const;
};

}  // namespace coop::teamlogic
