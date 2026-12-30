// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Death Knell's question to the teammate's game, "may I come, and where to", and what becomes of the answer.
// Only their game knows both: what it sends to everybody each second is too old for a place, and says nothing of a trip that
// began just now. No game code: knell.cpp gives it the game, tests/er_knell_test.h two made-up ones with a slow link between.
//
// The answer is for the moment. Whatever happens to us between the choice and the answer (a death, a load, a boss fight, a hit,
// the session's end) ends the errand, and an answer that comes later finds nobody waiting for it. Combat does not (knellway.h).
//
// With their yes the bell throws us up, and the trip begins when we are up (the other editions' way out): half a second later.
// Only who can really go is thrown, once, and nobody on a horse. Whatever ends the errand ends it in the air as well: we fall
// back to where we stood, the game's own way.

#include "knellway.h"

#include <cstdint>

namespace coop::knell {

using Id = uint64_t;

// ---------------------------------------------------------------- the game that is asked
// On the wire: a value keeps its meaning.
enum class Word : uint8_t {
    Come = 0,
    BossFight = 1,
    Loading = 2,
    Fallen = 3,
    Leaves = 4,  // on the way out of the session, or the session is ending
    Moment = 5,  // on a ladder, in a fall, on the way into the saddle: nobody could stand there. Over soon
};
constexpr uint8_t kWords = 6;
inline const char* word_name(Word w) {
    static const char* const kNames[kWords] = {"come", "in a boss fight", "loading", "fallen", "leaving", "off the ground"};
    return kNames[static_cast<int>(w)];
}
struct Side {
    bool stays = false;     // in the session, and nothing takes them out of it
    bool standing = false;  // their character is in a loaded world, and no trip is asked for
    bool down = false, boss_fight = false, off_ground = false;
};
inline Word word(const Side& s) {
    if (!s.stays) return Word::Leaves;
    if (!s.standing) return Word::Loading;
    if (s.down) return Word::Fallen;
    if (s.boss_fight) return Word::BossFight;
    if (s.off_ground) return Word::Moment;
    return Word::Come;
}

// ---------------------------------------------------------------- the game that asks
enum class Lost : uint8_t {
    TheirNo,  // their word
    Ours,     // something is in our way
    Gone,     // they have left
    TooLong,
    NoLoad,   // the game did not begin the load
};

// The game: No situation(); No body(); bool here(Id); void ask(Id, uint32_t number); No road(const P&): what a trip to there would
// meet; bool launch(): we are thrown up, or not (then the trip begins at once); float risen(): the second of that motion, below 0
// while we are not in it; Went go(const P&); void lost(Id who, Lost why, Word theirs, No ours).
template <class G, class P>
class Errand {
public:
    static constexpr double kLimit = 5;     // for all of it, from the choice to the trip
    static constexpr double kAgain = 0.25;  // between two questions, while they or we are off the ground
    // The second of the launch's motion in which the trip begins: up, down and on the ground, as in the other editions (their
    // kReplayWarp; the user's 1.5 s, and "until the player lands", 2026-12-26). The top is at 0.5, the landing at 0.87.
    static constexpr float kUp = 1.5f;
    static constexpr float kAsk = 1.1f;     // ... in which they are asked once more where they stand: they may have walked on
    static constexpr double kStarts = 0.3;  // the launch is not to be seen by then: it is not coming, and we go
    static constexpr double kRise = 2.2;    // ... and after this long in any case

    explicit Errand(G& game) : g_(game) {}

    Id who() const { return who_; }

    void begin(Id who, double now) {
        who_ = who;
        since_ = next_ = now;
        asked_ = rising_ = thrown_ = again_ = false;
        ++number_;  // (whoever was asked before has nobody waiting for the answer)
        tick(now, false);
    }
    // Each frame. `disturbed`: a hit cost us health, or a menu was opened.
    void tick(double now, bool disturbed) {
        if (!who_) return;
        const No no = g_.situation();
        if (no != No::None) return lose(Lost::Ours, Word::Come, no);
        if (disturbed && !rising_) return lose(Lost::Ours);  // (once the bell has us, no hit holds us back: as in the other editions)
        if (!g_.here(who_)) return lose(Lost::Gone);
        if (rising_) {
            const float at = g_.risen();
            const double since = now - rise_at_;
            if (at >= kAsk && at < kUp && !again_) {
                again_ = true;
                g_.ask(who_, ++number_);
                if (!who_ || !rising_) return;  // (our own answer can come at once)
            }
            if (at >= kUp || since > kRise || (at < 0 && since > kStarts)) depart(now);
            return;
        }
        if (now - since_ > kLimit) return lose(Lost::TooLong);
        if (asked_ || now < next_) return;
        const No body = g_.body();
        if (passes(body)) return;
        if (body != No::None) return lose(Lost::Ours, Word::Come, body);
        asked_ = true;
        g_.ask(who_, ++number_);
    }
    // A load of ours is asked for, or our part in the session is over. Told, not only looked at: it can begin and end between
    // two of our frames.
    void over(No why) {
        if (who_) lose(Lost::Ours, Word::Come, why);
    }
    // False: nobody waits for it.
    bool answer(Id from, uint32_t number, Word theirs, const P& at, double now) {
        if (!who_ || from != who_ || number != number_ || (rising_ ? !again_ : !asked_)) return false;
        if (rising_) {  // the second answer: the newest place. None, or "in a moment": the one we have
            if (theirs == Word::Come) at_ = at;
            else if (theirs != Word::Moment) lose(Lost::TheirNo, theirs);
            return true;
        }
        tick(now, false);  // (is it all still so?)
        if (!who_) return false;
        asked_ = false;
        next_ = now + kAgain;
        if (theirs == Word::Moment) return true;
        if (theirs != Word::Come) return lose(Lost::TheirNo, theirs), true;
        at_ = at;
        if (!thrown_) {
            if (const No no = g_.road(at); no != No::None) {
                if (!passes(no)) lose(Lost::Ours, Word::Come, no);
                return true;
            }
            if (g_.launch()) {
                thrown_ = rising_ = true;
                rise_at_ = now;
                return true;
            }
        }
        depart(now);
        return true;
    }
    // We are in the air by the bell's doing, and the trip has not begun.
    bool rising() const { return who_ && rising_; }

private:
    void depart(double now) {
        rising_ = false;
        next_ = now + kAgain;
        const Id who = who_;
        who_ = 0;  // (the load that begins now is no disturbance)
        const Went w = g_.go(at_);
        if (w.began) return;
        who_ = who;
        if (!passes(w.no)) lose(w.no == No::None ? Lost::NoLoad : Lost::Ours, Word::Come, w.no);
    }
    void lose(Lost why, Word theirs = Word::Come, No ours = No::None) {
        const Id who = who_;
        who_ = 0;
        asked_ = rising_ = false;
        g_.lost(who, why, theirs, ours);
    }

    G& g_;
    Id who_ = 0;            // 0: no errand
    uint32_t number_ = 0;   // the last question's
    bool asked_ = false;    // ... and it has no answer yet
    bool rising_ = false;   // thrown up, not gone yet
    bool again_ = false;    // ... and asked once more
    bool thrown_ = false;   // ... for this errand: not a second time
    P at_{};                // where they said they stand
    double since_ = 0, next_ = 0, rise_at_ = 0;
};

}  // namespace coop::knell
