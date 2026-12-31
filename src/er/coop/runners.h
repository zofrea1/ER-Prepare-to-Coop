// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: an enemy of the map that is to come into the world waits no longer than it must for somebody to run it.
//
// In a session one game runs each enemy. It is shared out by a clock: every 5 s each game bids for the enemies near it
// (packet 16), every 3 s the owner of their block gives each to the highest bid (packet 17). Until somebody runs an enemy, no
// game lets it into the world (3F8800 stops its load at step 2). So after every rest, and wherever new enemies come in, they
// were missing for up to 8 s; and a rest's black screen waits for the 40 nearest of them, 10 s at most: 6 to 10 s of black,
// against 1.3 s without a session. (The game itself never had to: with others in the world nobody can rest there.)
//
// The game keeps two marks: "bid now" and "share out now", which its clocks set and the round takes away. When an enemy waits
// for nothing but somebody to run it, we set both; if its block is ours, it is given away in the same frame, by the game's own
// rule. If another game owns the block, that game shares out when a bid comes in instead of at its clock's next turn.
//
// Each such round shares out every enemy, not only those that wait. The highest bid wins: level * 256 + 255 * (1 - distance /
// 64 m), and the game's own bonus for whoever runs the enemy already is 0. So of two who fight one enemy whoever stood a
// quarter of a metre nearer got it, and with more rounds it changed hands more often. In a session that bonus is kStays.
//
// Before that, a further clock: an enemy near a player is loaded only once the game has it in its list of those who are near
// (400CF0), and into that it comes only with a mark. Alone the game sets the mark each frame, by a question of its own (3F2FF0:
// no only while a player is nearer than chrActivateDist_forLeavePC, which is 0 in its table: so always yes). In a session a
// round of packet 3 sets it, every 5 s, and an enemy that is made anew has none: after a rest its files were asked for up to 5 s
// late, and with fewer enemies in the list than that the black screen went before they were there. Where the mark is missing,
// the game's own question is asked at once; it asks for the players of the whole session, so all games answer the same.
//
// And an enemy at the border of two map blocks. The game does not move one of another block than our own while it is out of our
// picture, and yet it bids 1280 for that one. Whoever stands in the enemy's block and only looks away moves it every 5th or 30th
// frame, and does not bid at all: the sender leaves such an enemy out (4E3397 to 4E33B3). So it went to a friend beyond the
// border, and stood like a post for up to 8 s, in the middle of a fight; and without that friend's bid it would be nobody's, and
// stand as well, for each round begins with nobody. In a session, therefore: who stands beyond the border bids 1 for it while a
// player of the session stands in its block (else 1 to 256, by nearness), and who stands in its block bids for it although they
// look away, by the game's own number, while another player stands in another block. With all players in one block nothing is
// changed: an enemy near them that none of them sees is left out, as the game does it.
//
// And the enemies that wait for the host. 152 of the maps' enemies, most bosses of the open world and a few of the dungeons, have
// a mark in their table (NpcParam, isHostSyncChr). In another player's world the game keeps such a one out of sight until the
// host's game has it active itself (within 200 m of the host in the open world), and takes it away when the host leaves it (3F3720).
// A phantom of the game stands beside the host anyway; our guests go where they like, and at a bridge by night, 277 m from the
// host, no Night's Cavalry rode for them. So for a co-op guest of ours the host's word does not count: they have these enemies as
// they have all others, by distance, by the time of day and by the scripts. Nothing else in the game asks for the mark. Who runs
// such an enemy, its health, its strength and its death go the ways of every other enemy that is active for a guest and not for
// the host: the host's game bids for none that is not active there, so a guest gets it; it takes the hits all the same, and
// falls there too. An invader has them as well, once somebody runs them, so that nobody is seen fighting the air; but an invader's
// game never bids for one that the host's game does not have active (and who does not bid gets none: the sender leaves a 0 out).
// So it is there for an invader as long as one of the co-op players has it, and goes with them.
// One kind of script asks whether such a one is active, and goes round by it: the eight of the Night's Cavalry's horses, for
// whether the rider may call it. With another answer in each game they would drive each other round, so each game asks for
// itself (waitrules.h, ownwaits.inc).
//
// And the enemies of somebody who loads. The owner of a block keeps the last bids of each player until their next ones come, or
// until their character is gone. Whoever loads sends none; in the game a phantom never loads and stays, ours do: after a travel or
// a death their old bids stood for good, no game ran these enemies, and they stood like posts before whoever had stayed (seen
// 12-27: a soldier and his dog, for more than a minute, 4 m in front of the host; the friend was 4 km away by then). Whoever only
// walks away tells it with their next round. So the bids of a player whose game loads are forgotten as soon as it says so, and the
// enemies are shared out anew at once.
//
// And the enemies of the fallen. A phantom of the game that dies goes home, and its enemies to whoever is left. Ours lies there and
// watches (spectate.cpp), was still the nearest, and had the bonus too; and in the game of a dead player an enemy may find nobody to
// fight: Godrick, run by a guest who had fallen, stood 2 m before the host for ten minutes, and struck 51 ms after the host's game had
// got him (12-28). So whoever lies dead bids next to nothing, and only keeps what no living player wants; their bids from before are
// forgotten as those of one who loads. The living bid for all that is near them, also for what they do not see: somebody runs it.
//
// And bids of one age. Whoever bid last knows best how near the enemy is by now, and each game bids by its own 5 s clock. So while a
// boss came nearer to two who fought him, every new bid beat the other's old one: the guest got him each 5 s, the host at the next
// sharing-out, and neither ever bid while they ran him, so that kStays, which the game adds on the bidder's side (3F0851), was in no
// bid. Godrick changed hands eight times in 16 s on his way in from 57 m, and went on so near them until one bid came out lower
// (12-28); his walk began anew each time, and with most battle scripts a combo ends at a change. So with others in the world we bid
// each half second, and at once when an enemy has come to us. (The other two editions bid each second.)
//
// The rule has no game code: tests/er_runners_test.h plays it.

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace coop::runners {

// Somebody else gets an enemy only when they are nearer to it by more than this: 4 m. (A boss's script adds 8192 for whom it
// wants.)
constexpr uint32_t kStays = 16;

// An enemy as our game moves it.
struct Moved {
    int every = 0;        // every so many frames; -1: not at all
    uint8_t marks = 0;    // 1: its rate is fixed; 8: in our picture; 40h: it has stood on the ground since it was made
    int kind = 0;         // for kind 4 the game's bid is 256 there, not 1280
    bool ridden = false;  // a mount with its rider has the -1 too, in every game: it is moved with the rider
    int script = 0;       // the number a script has given it
    bool in_force = true; // false: it is still being loaded, or taken out. The game bids for it as for one that it does not move
};
// Where the other players of the session stand, those who load left out.
struct Others {
    bool in_its_block = false, elsewhere = false;
    bool fallen = false;  // one lies dead somewhere, who does not count for the two before
};
constexpr int kNotMoved = 1280;
// The game's sender does not ask for our bid at all. (Our byte at kBidGate lets it ask, so this has to be said by the bid.)
constexpr bool left_out(const Moved& m) { return m.in_force && static_cast<unsigned>(m.every + 1) > 5 && !(m.marks & 8) && m.script <= 0; }
// Our bid for it in a session, from the game's own (0: none).
constexpr int bid(int game, const Moved& m, const Others& o) {
    if (left_out(m)) return o.elsewhere || o.fallen ? game : 0;
    const bool beyond = m.every == -1 && (m.marks & 0x49) == 0x40 && m.kind != 4 && !m.ridden;
    if (!beyond || game < kNotMoved) return game;
    const bool plain = game <= kNotMoved + 255 + static_cast<int>(kStays);  // (nothing of a script's in it)
    return plain && o.in_its_block ? 1 : game - kNotMoved + 1;
}

// Our bid while we lie dead, from the one before: less than any of the living's. Of two who lie there, whoever runs it keeps it.
constexpr int lying(int bid, bool we_run_it) { return bid <= 0 ? 0 : we_run_it ? 2 : 1; }

// The same for an enemy whose mind the scripts have switched off in this game: with us it would stand where it is, and be put back
// where our copy stands (a copy without a mind takes no places either). So it is with a boss for a friend whose game has loaded
// since his fight began, until that friend comes in. Mostly the script of the mist gives those inside 8192, but for eight bosses it names a
// group that they are not in (the Soldier of Godrick, the Grafted Scion, ...), and nearness decided: he broke off and stood (12-28).
constexpr bool mindless(bool mind_is_off, int script) { return mind_is_off && script <= 0; }

// May an enemy that waits for the host be active in this game? `game`: the game's own answer, always yes for all others.
// `runs`: somebody runs it, by the last sharing-out.
constexpr bool may_come(bool game, bool co_op_guest, bool invader, bool runs) { return game || co_op_guest || (invader && runs); }
// ... and may this game bid for it?
constexpr bool may_bid(bool game, bool invader) { return game || !invader; }

// The black screen of a rest goes after so long at the most, whoever is still missing; counted from its fade, as the game counts
// its own 10 s. With all of the above it goes sooner by itself: this is for a line or a PC on which it does not.
constexpr float kBlackGame = 10, kBlackOurs = 5;

// And what of the nearest is only waiting for another player's word is not waited for longer than kBlackWord: that is a matter of
// the line and of their PC, not of ours. Measured (30 December 2026, Agheel Lake North): 1.8 s of black alone, 1.2 of them the
// grace's own event; 5.1 when nobody's word comes, our limit; 2.1 with this. Such an enemy comes a moment after the picture, as it
// does on a walk. What our own game still reads or puts together is waited for as ever: without it the place would be bare.
constexpr float kBlackWord = 2;
struct Nearest {
    int late = 0;     // of the nearest 40 (CSChrDebug+FCh), whom the game's black waits for: not there yet
    int word = 0;     // ... of these: nobody runs them yet, by the last sharing-out
    int reading = 0;  // ... of these: files of theirs are not there yet
};
// `seconds`: since the fade, as the game counts. `busy`: the step waits for something else too (an event, the clock's picture).
constexpr bool black_enough(float seconds, bool busy, const Nearest& n) {
    return !busy && seconds >= kBlackWord && n.late > 0 && n.word >= n.late;
}

// What a rest's black was for, for the log: its seconds, each counted for one thing.
struct BlackTime {
    float all = 0, events = 0, reading = 0, word = 0, making = 0;
    Nearest last;
    void add(float step, bool event, const Nearest& n) {
        all += step;
        if (event) events += step;
        else if (n.reading) reading += step;
        else if (n.late > n.word) making += step;
        else if (n.word) word += step;
        if (n.late) last = n;
    }
    float rest() const { return all - events - reading - word - making; }
};

// When to ask for a round. Some enemies are never given to anybody (nobody bids: too far away for all): so an enemy is asked
// for at the times kAt after it began to wait, and is then left to the game's clock. One round serves all who wait.
class Rounds {
public:
    static constexpr double kAt[] = {0, 0.25, 0.5, 1.0, 2.0};
    static constexpr double kLeast = 0.25;  // seconds between two rounds that we ask for
    static constexpr double kGone = 0.5;    // not waiting for so long: the next time it is a new wait
    static constexpr double kNow = 0.1;     // ... and for the black screen it waits no more

    // This enemy waits for somebody to run it, now. True: ask for a round.
    bool waits(uint64_t who, double now) {
        const auto [it, fresh] = waiting_.try_emplace(who, Wait{now, now});
        Wait& w = it->second;
        if (!fresh && now - w.seen > kGone) w.since = now;
        w.seen = now;
        if (now - last_ < kLeast) return false;
        for (const double at : kAt) {
            const double due = w.since + at;
            if (due > now || last_ >= due) continue;
            last_ = now;
            forget(now);
            return true;
        }
        return false;
    }
    // It waits for that at this moment (its load step runs in every frame).
    bool waiting(uint64_t who, double now) const {
        const auto it = waiting_.find(who);
        return it != waiting_.end() && now - it->second.seen <= kNow;
    }
    void clear() { *this = Rounds{}; }
    size_t known() const { return waiting_.size(); }

private:
    struct Wait {
        double since, seen;
    };
    void forget(double now) {
        for (auto it = waiting_.begin(); it != waiting_.end();) it = now - it->second.seen > kGone ? waiting_.erase(it) : std::next(it);
    }
    std::unordered_map<uint64_t, Wait> waiting_;
    double last_ = -1e9;
};

// A player whose bids count no more: a load of theirs runs, by their own word, or they have been in no block for kNoBlock. (For a
// moment one can be in none without a load, and a boss must not change hands for that.) Only for kStragglers from then on, for what
// was still on its way: the next bids come from where they arrive, half a second before the word that the load is over.
class Loads {
public:
    static constexpr double kNoBlock = 1.0, kStragglers = 1.5;
    bool next(bool trip, bool loading, double now) {
        if (!loading) since_ = -1;
        else if (since_ < 0) since_ = now;
        const bool gone = trip || (loading && now - since_ >= kNoBlock);
        if (!gone) from_ = -1;
        else if (from_ < 0) from_ = now;
        return gone && now - from_ < kStragglers;
    }

private:
    double since_ = -1, from_ = -1;
};

// ... or who has fallen: from their game's word on, for as long. What they bid later counts, for it is next to nothing.
class Fall {
public:
    bool next(bool down, double now) {
        if (!down) since_ = -1;
        else if (since_ < 0) since_ = now;
        return down && now - since_ < Loads::kStragglers;
    }

private:
    double since_ = -1;
};

// When we have fallen ourselves: our new bids go out at once, and again when the others have stopped forgetting them.
class OwnFall {
public:
    static constexpr double kAt[] = {0, Loads::kStragglers + 0.5};
    bool next(bool down, double now) {
        if (!down) return since_ = -1, asked_ = 0, false;
        if (since_ < 0) since_ = now;
        if (asked_ >= 2 || now - since_ < kAt[asked_]) return false;
        ++asked_;
        return true;
    }

private:
    double since_ = -1;
    int asked_ = 0;
};

// When our bids go out besides the game's own clock: every kEvery while somebody else is there, with many players less often, so that
// the owner of a block reads some sixteen rounds a second at the most; and as soon as an enemy has come to us, at half that distance.
class Anew {
public:
    static constexpr double kEvery = 0.5;
    static constexpr double every(int players) { return players > 8 ? kEvery * players / 8 : kEvery; }
    bool next(bool came, int players, double now) {
        owed_ = (owed_ || came) && players > 1;
        if (players < 2 || now - last_ < (owed_ ? every(players) / 2 : every(players))) return false;
        owed_ = false;
        last_ = now;
        return true;
    }

private:
    bool owed_ = false;
    double last_ = -1e9;
};

// When the owner of a block shares out for the bids of others: once all bids that lie there have been read, and not again
// for kLeast; what comes in between is not forgotten.
class Bids {
public:
    // The game has read a bid (`one`), or found no more of them. True: share out now.
    bool read(bool one, double now) {
        owed_ = owed_ || one;
        if (one || !owed_ || now - last_ < Rounds::kLeast) return false;
        owed_ = false;
        last_ = now;
        return true;
    }
    // Shared out now for another reason, and once more when our own new bids are there.
    void again(double now) {
        owed_ = true;
        last_ = now;
    }
    void clear() { *this = Bids{}; }

private:
    bool owed_ = false;
    double last_ = -1e9;
};

void install();
// Around the game's load step of a character (3F8800, hooked by mounts.cpp): before it, and after it. In between, the game's
// question whether somebody runs it was answered "nobody": nobody_runs().
void load_step_begins(uintptr_t chr);
void nobody_runs();
void load_step_ends(uintptr_t chr);
// Game thread, every frame.
void tick();
// Game thread: an enemy that we did not run is run by us now (aimemory.cpp looks every 0.1 s).
void came_to_us();
void set_on(bool on);  // diagnostics, `runners 0|1`: all of this as in the game, or ours
void set_fallen(bool on);  // diagnostics, `runners fallen 0|1`: the fallen bid as the living, or next to nothing
void set_minds(bool on);  // diagnostics, `runners minds 0|1`: we bid in full for an enemy whose mind is off here, or next to nothing
void set_word(int how);   // diagnostics, `runners word 0|1|2`: 0: nobody runs an enemy (we bid for none, as if the others' word stayed
                          // away), 2: the same, and a rest's black waits for them to its end, as in 1.0.0; 1: as in play
void set_often(bool on);  // diagnostics, `runners often 0|1`: we bid by the game's 5 s clock, or each half second

}  // namespace coop::runners
