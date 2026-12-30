// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the rules of signfight.h, without the game, so that the offline test (tests/er/signfight_test.cpp) runs this
// very code.

#include <cstdint>
#include <map>

namespace coop::signway {

// ---------------------------------------------------------------- which fights
// What the game makes of who comes in: an ally of the one whose world it is, an invader, somebody who meets one person in an
// empty place, a foe sent by the manor or by another one of the story. The numbers are the map file's.
enum class Side : uint8_t { Help = 0, Invader = 1, Alone = 2, Recusant = 3 };
struct Place {
    uint32_t fight;  // the flag the scripts ask for the fight with
    uint32_t mark;   // the player's own: they have won it. 0: none
    uint32_t story;  // on while the story of its people has come to the sign
    uint32_t other;  // the mark of the other side, where the player chooses between two. 0: none
    uint32_t dead;   // with the mark, a person of the story is dead in the player's own world, however far it is. 0: nobody
    uint32_t back;   // the region beside the sign, where the game puts the victor. 0: none
    Side side;
    uint32_t foe_fell;  // what a script there says when the foe is dead, and their last words wait for. 0: nothing
    uint32_t foes[2];   // whose deaths give the mark, characters or a group of them, all of them. 0: no second one, or no mark
};
#include "signplaces.inc"
constexpr uint32_t kLedasFight = 20012140;  // the only one that the game knows for a party: two friends, whoever asks

constexpr const Place* place_of(uint32_t fight) {
    for (const Place& p : kPlaces) {
        if (p.fight == fight) return &p;
    }
    return nullptr;
}
constexpr const Place* won_with(uint32_t mark) {
    for (const Place& p : kPlaces) {
        if (mark && p.mark == mark) return &p;
    }
    return nullptr;
}
// A place in which one person is met alone is on the player's own way (the Roundtable Hold with Ensha in it; the other one,
// in Stormveil, nothing in the game leads to): the friends stay in the host's world, and meet that person on theirs.
constexpr bool for_friends(uint32_t fight) {
    const Place* const p = place_of(fight);
    return fight == kLedasFight || (p && p->side != Side::Alone);
}

// The way to the Roundtable Hold leads to Ensha while the first flag is on, the host's: a guest travels to the Hold as it always
// is. The end of the fight puts the second one on and takes the first one off, and in the game it never comes again. But in the
// test builds up to er-15 every friend took that end home from the host's world, also one to whom Ensha was still to be sent
// (homerules.cpp asks for it now), and then their own marks put the first one on as well (common 3056). With both on no script of
// the fight begins: there is no opponent, no end, and no way out. So whoever has that victory travels to the ordinary Hold.
constexpr uint32_t kEnshaComes = 1035429211, kEnshaFell = 11109656;
constexpr bool leads_to_ensha(bool comes, bool fell, bool guest) { return comes && !fell && !guest; }

// The game's table of join types (3B18230): the type, and its number. A player alone comes in as one of -24 to -27, by the
// side. Who comes with a party is an invader, whatever the side: the host -29 and a guest -30. That is right for Leda's people,
// and where the sign is an invader's or a recusant's (these two are one team, with the same foes).
struct As {
    int32_t join;  // 0: as the party's
    uint8_t number;
};
constexpr As as_who(Side side) {
    switch (side) {
        case Side::Help: return {-24, 25};
        case Side::Alone: return {-27, 28};
        default: return {0, 0};
    }
}
// The way out goes by that type, and only the party's has what a session needs: the friends hear of it.
constexpr int32_t ends_as(int32_t join, bool ours, bool guest) {
    return ours && join >= -27 && join <= -24 ? (guest ? -30 : -29) : join;
}

// The victory is written into each player's own flags, which go straight into their save. Null: it may be; else why not.
// A friend whose story has not come to that sign fights it at home when it has. But the dead are dead at home too.
constexpr const char* stays_out(const Place& p, bool story_at_home, bool other_at_home) {
    return other_at_home               ? "at home the other side of it was taken"
           : !p.dead && !story_at_home ? "at home its story is not there"
                                       : nullptr;
}
// "The player has fallen", for what the opponents say last in the Land of Shadow. The scripts of a friend's game say it of the
// friend, to everybody. In the host's game their talk then says nothing more, and the end after a victory waits for it for good.
constexpr bool says_we_fell(uint32_t flag) {
    for (const uint32_t f : kSaysWeFell) {
        if (f == flag) return true;
    }
    return false;
}

// "The foe has fallen", in the same place. A script says it, but it waits for the first of the two, the player's fall or the
// foe's: a game whose player has fallen never comes to it. While a friend stands theirs says it, to everybody. When nobody
// does, the victory would wait for the foe's last words for good, so the host's game says it then. 0: nothing to say.
constexpr uint32_t says_foe_fell(uint32_t fight, bool host, bool won, bool fallen) {
    const Place* const p = place_of(fight);
    return p && host && won && fallen ? p->foe_fell : 0;
}

// The map that a region is in, out of its number, as the game works it out (5C6910).
constexpr uint32_t map_of_region(uint32_t region) {
    const uint32_t open = region / 1000000000;  // 1, 2: a tile of the open world's two halves
    if (open) return (0x3Bu + open) << 24 | region / 1000000 % 100 << 16 | region / 10000 % 100 << 8 | region / 100000000 % 10;
    return region / 1000000 % 100 << 24 | region / 10000 % 100 << 16;
}
static_assert(map_of_region(1042392141) == 0x3C2A2700 && map_of_region(20012777) == 0x14010000);
constexpr uint32_t kBackFromLeda = 20012777;
constexpr uint32_t way_back(uint32_t fight) {  // the region beside the sign; 0: none is known
    const Place* const p = place_of(fight);
    return fight == kLedasFight ? kBackFromLeda : p ? p->back : 0;
}

// ---------------------------------------------------------------- the friend
// Who is beside the host: in the same map, and in the open world, whose maps are tiles, as near as one who counts for a fight.
constexpr float kBeside = 250;  // metres
constexpr bool beside(uint32_t hosts_map, uint32_t map, float metres) {  // metres: below 0, not known
    const uint32_t area = hosts_map >> 24;
    return area == 60 || area == 61 ? metres >= 0 && metres <= kBeside : hosts_map == map;
}
// Who stands beside the host at rest comes along, unasked, as with a cutscene. Null: we come; else why not, for the log.
struct Moment {
    bool standing = false, alive = false, beside = false;
    bool seated = false, menu = false, talk = false, scene = false, fights = false;
};
constexpr const char* hindrance(const Moment& m) {
    return !m.standing   ? "a load of ours"
           : !m.alive    ? "we have fallen"
           : !m.beside   ? "we are not beside them"
           : m.seated    ? "we sit at a grace, or the world is being put back after a rest"
           : m.menu      ? "a menu or a question is open"
           : m.talk      ? "we talk to somebody"
           : m.scene     ? "a cutscene plays"
           : m.fights    ? "we are fighting"
                         : nullptr;
}
// The same for the two players' eyes: nobody is left behind in silence.
enum class Stays : uint8_t { Unknown, Far, Busy, Game };  // Game: the game's own no
constexpr Stays stays_for(const Moment& m) { return m.standing && m.alive && !m.beside ? Stays::Far : Stays::Busy; }

// ---------------------------------------------------------------- a friend at the sign
// The signs stand in a friend's game too, while the fight is still to be won by them. Only the host can begin it, whose world it all is: so
// a friend's yes goes there, and the host's game goes in as if the host had said it, and takes everybody along who can come. The
// host has to be at rest beside the sign for that, as a friend who comes along. Leda's sign is the host's alone (eventlists.cpp).
struct Called {
    bool known = false;    // one of the fights here that friends come along to, asked for as the map has it
    bool won = false;      // the host has won it before: its end would never come for them
    bool invader = false;  // one is in the world: the game would say no
    bool apart = false;    // the host is in such a fight, or on the way there
    Moment moment;         // the host's
    double waited = 0;     // seconds since the friend's word
};
struct Reply {
    enum class What : uint8_t { Begins, Waits, No } what;
    Stays why;
};
constexpr double kHostTriesFor = 2.5;
constexpr Reply reply_to(const Called& c) {
    if (!c.known || c.won || c.invader || c.apart) return {Reply::What::No, Stays::Game};
    if (!hindrance(c.moment)) return {Reply::What::Begins, Stays::Unknown};
    const Stays why = stays_for(c.moment);
    return {why == Stays::Far || c.waited >= kHostTriesFor ? Reply::What::No : Reply::What::Waits, why};
}

// Varre's sign takes a Festering Bloody Finger for the yes, from who has no Bloody Finger. When the fight does not begin after
// all, the player gets it back.
constexpr uint32_t kVarresFight = 1040532140;
constexpr int32_t kFesteringFinger = 111, kBloodyFinger = 102;
constexpr bool gives_back(uint32_t fight, int bloody_fingers) { return fight == kVarresFight && bloody_fingers == 0; }

// ---------------------------------------------------------------- the host
constexpr double kAnswerWait = 3;  // seconds for a friend's answer; the host's own load is longer

// A friend who cannot come in the first moment tries again while the host still waits for the answer: a menu closes, a blow is
// over, the game counts its invaders anew. Who is too far away says so at once.
class Tries {
public:
    void begins(double now) { since_ = now, next_ = now + kPause; }
    bool give_up(Stays why, double now) const { return why == Stays::Far || now - since_ >= kTryFor; }
    bool due(double now) {
        if (now < next_) return false;
        next_ = now + kPause;
        return true;
    }

private:
    static constexpr double kPause = 0.1, kTryFor = kAnswerWait - 0.5;  // (the answer still has to travel)
    double since_ = 0, next_ = 0;
};

// Those the host has asked, from the sign on.
class Party {
public:
    void begins(double now) { who_.clear(), since_ = now; }
    void ask(uint64_t id) { who_[id] = State::Asked; }
    void answered(uint64_t id, bool comes) {
        const auto it = who_.find(id);
        if (it != who_.end()) it->second = comes ? State::Comes : State::Stays;
    }
    void as_far(uint64_t id) {  // their load has come to the common wait
        const auto it = who_.find(id);
        if (it != who_.end() && it->second != State::Stays) it->second = State::AsFar;
    }
    void left(uint64_t id) { who_.erase(id); }
    // How many helpers the scripts are told of: they know none, one and two (7631, 7632).
    int helpers() const {
        int n = 0;
        for (const auto& [id, s] : who_) n += s == State::Comes || s == State::AsFar;
        return n < 2 ? n : 2;
    }
    bool awaited(double now) const {
        for (const auto& [id, s] : who_) {
            if (s == State::Comes || (s == State::Asked && now - since_ < kAnswerWait)) return true;
        }
        return false;
    }

private:
    enum class State : uint8_t { Asked, Stays, Comes, AsFar };
    std::map<uint64_t, State> who_;
    double since_ = 0;
};

// ---------------------------------------------------------------- the load's common wait
// Step 8 of a load (WaitChrTypeSyncReady), only on the way into a person's world and back out of it: the host waits until
// every member of the session has said that its load is as far (packet 75), and a guest for the host's answer (76), thirty
// seconds at most. In the game's own co-op they all go. In ours most stay where they are, and say nothing.
enum class Way { In, Back };

// May the load go on? `game`: the game's own answer. `ours`: a session of ours. `awaited`: on the way in, somebody goes with
// us and is not as far yet. On the way back nobody waits: each comes home at a time of their own, whoever falls first.
constexpr bool goes_on(bool game, bool ours, Way way, bool awaited) {
    return game || (ours && (way == Way::Back || !awaited));
}

// ---------------------------------------------------------------- who fights
// The host's scripts say it once, two frames after the map's start, by the net: who of Leda's people fights, who of their
// helpers, where each has stepped in, and last of all that this has been said (20010739). A friend whose load ends a moment
// later never hears it, or their own scripts clear it (20010738), and the opponents stay hidden in their game (20010700).
// So a friend asks the host until the last one is on. These are all of the fight's flags that the scripts send.
constexpr struct {
    uint32_t first, last;
} kWhoFights[] = {{20012765, 20012769}, {20012783, 20012799}};
constexpr uint32_t kSaidWhoFights = 20012791;  // written last: the scripts wait for it
constexpr int kWhoFightsCount = 22;            // one bit each in the message
constexpr double kAskWhoFights = 0.5;          // seconds between two questions
constexpr uint32_t who_fights(int bit) {       // 0: no such bit
    for (const auto& r : kWhoFights) {
        const int n = static_cast<int>(r.last - r.first) + 1;
        if (bit >= 0 && bit < n) return r.first + static_cast<uint32_t>(bit);
        bit -= n;
    }
    return 0;
}
constexpr bool says_who_fights(uint32_t flag) {
    for (const auto& r : kWhoFights) {
        if (flag >= r.first && flag <= r.last) return true;
    }
    return false;
}
static_assert(who_fights(kWhoFightsCount - 1) == 20012799 && who_fights(kWhoFightsCount) == 0 && kWhoFightsCount <= 32);

// The sword that this fight pays, and its mark, 510420: the game sets it in the person's world alone, also for one who has won
// without a session. So a friend whose own mark says that the fight is won has had the sword, as the script gives both.
constexpr uint32_t kLedaIsWon = 7625, kSwordIsHad = 510420;
constexpr bool sword_was_had(uint32_t fight, bool won_at_home, bool marked) { return fight == kLedasFight && won_at_home && !marked; }

// ---------------------------------------------------------------- the visit
// Whether we are in the fight, for the team's rule about a fall there (teamlogic.h, Fight::sign): from the yes on, through the
// load, until the load back begins. `there`, `loads`: as in Outcome.
class Visit {
public:
    void begins(double now) { state_ = State::Goes, since_ = now; }
    void stays() { state_ = State::Out; }  // the game has said no after all
    // True: we have just landed there.
    bool tick(bool there, bool loads, double now) {
        const bool stands = there && !loads;
        if (state_ == State::Goes && stands) return state_ = State::In, true;
        if (state_ == State::In && !stands) state_ = State::Out;
        if (state_ == State::Goes && !loads && now - since_ >= kNoLoad) state_ = State::Out;
        return false;
    }
    bool in() const { return state_ != State::Out; }

private:
    static constexpr double kNoLoad = 10;  // seconds: the way in did not begin
    enum class State : uint8_t { Out, Goes, In };
    State state_ = State::Out;
    double since_ = 0;
};

// ---------------------------------------------------------------- friendly fire
// How the fight stands: we are in none; it goes on; it is won or lost, and the way back is still to come.
enum class Stand : uint8_t { None, Open, Decided };
class Outcome {
public:
    void begins(bool mark_is_on) { decided_ = false, before_ = mark_is_on, stand_ = Stand::None; }
    void decided() { decided_ = true; }  // the host's word: a friend whose mark stays out, or is on already, sees no win
    // `there`: in the person's world; `loads`: a load runs; `mark`: the mark of the victory is on; `way_home`: the game has
    // begun a way back; `foes_down`: all whose deaths give the mark have no health left. A mark from before says nothing. The
    // scripts give it when the last of them has died away, up to seven seconds later, and a friend's blow in the joy of
    // winning must kill nobody. Whoever of us falls decides nothing by it.
    Stand tick(bool there, bool loads, bool mark, bool way_home, bool foes_down = false) {
        if (!there) return stand_ = Stand::None;
        decided_ = decided_ || (mark && !before_) || ((way_home || foes_down) && stand_ == Stand::Open);
        return stand_ = decided_ || way_home ? Stand::Decided : loads ? Stand::None : Stand::Open;
    }

private:
    bool decided_ = false, before_ = false;
    Stand stand_ = Stand::None;
};
// These fights were made for one player, so the friends' weapons are dangerous to each other in every one of them, whatever
// holds outside. As invaders they are foes by the game's own table. As helpers they are friends by it, and there a blow has
// to be made to count. After the decision it hurts nobody: seconds still pass before the way back.
enum class Blow : uint8_t { Games, Counts, Nothing };
constexpr Blow blow(bool both_ours, Stand stand) {  // both_ours: the two are co-op players who are in there
    return !both_ours || stand == Stand::None ? Blow::Games : stand == Stand::Open ? Blow::Counts : Blow::Nothing;
}
// May it touch? What a hit, or an effect of it, is meant for: foes, friends. `game`: the game's answer for this meaning.
template <typename Game>
int may_touch(Blow b, int foes, int friends, Game&& game) {
    if (b == Blow::Counts && foes) return 1;
    return game(b == Blow::Nothing ? 0 : foes, friends);
}

// ---------------------------------------------------------------- the end
// The host's fall and the host's victory take a friend home by the game's own event. It does not reach one whose load still
// runs: that one would stand there alone for good.
constexpr double kAloneFor = 10;
class LeftBehind {
public:
    // `there`: we stand in the person's world, and no way back has begun. True: go now.
    bool tick(bool there, bool host_there, double now) {
        if (!there || host_there) return since_ = -1, false;
        if (since_ < 0) since_ = now;
        if (now - since_ < kAloneFor) return false;
        since_ = now;
        return true;
    }

private:
    double since_ = -1;
};

}  // namespace coop::signway
