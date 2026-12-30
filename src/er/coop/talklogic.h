// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what of the lines that the people of the world say is told to the others, and which of the others' lines is heard
// here. The rules alone, without the game (talk.cpp has the hooks). No game code here: tests\er\talk_test.cpp.
//
//   told    each line one of the people says in our game to our player: its number, its next page, its end. Not what is said at a
//           grace or at the statue of the spirits: whoever speaks there is there for that player alone.
//   heard   by who stands within 30 m of a teammate who is spoken to, from the same person here.
//   ours    goes first: while anybody speaks to our own player, while a talk of ours has its menu or its text up, and between two
//           lines of it, no other line is heard. When ours begins, theirs is silent in the same moment. Only a call that is the
//           same one goes on, and is ours from there.
//   one     teammate at a time: the one we listen to, until they have been silent for a while.
//   the end is told as well, so that a page turned early, or a talk that is broken off, is over here too.

#include <cstdint>

namespace coop::talklogic {

constexpr float kReach = 30.0f;    // metres
constexpr double kWaits = 0.5;     // seconds a word waits for the turn of its person here: each has one in every frame
constexpr double kBetween = 1.0;   // between two lines of a talk of ours some frames pass
constexpr double kListens = 3.0;   // ... and for so long after a line we go on listening to the same teammate

// The talks of a grace, of the statue, and of the one who comes to a grace: everybody has their own. (The game's scripts for all
// maps, t000001000 to t000003000; a person's number has eight digits or nine.)
inline bool ones_own(uint32_t talk) { return talk < 10000; }

enum Kind : uint8_t { kPage = 0, kEnd = 1, kStart = 2, kKinds = 3 };

#pragma pack(push, 1)
struct Word {  // on the wire
    uint8_t kind = kEnd;
    uint8_t body = 0;     // the body type of the player it is said to: some lines have a "sir" or a "lady" in them
    uint8_t caption = 0;  // a line in the middle of the screen
    uint8_t team = 0;     // the person's: one who has turned on the players has another
    uint32_t talk = 0;    // the person's talk script
    uint64_t person = 0;  // their character, by the number it has in every game
    int32_t line = -1;    // the row of TalkParam it began with
    int32_t row = -1;     // ... and the one that is said now: a line's pages are the rows behind it
};
#pragma pack(pop)
static_assert(sizeof(Word) == 24);

inline bool same_line(const Word& a, const Word& b) {
    return a.talk == b.talk && a.person == b.person && a.line == b.line;
}

// When the person of a line had their turn last. Their turn and our tick come once in every frame, so one long frame is not yet a
// person without a turn: the time has to be over, and a second tick has to come without one.
class Turn {
public:
    void had(double now) {
        at_ = now;
        ticks_ = 0;
    }
    bool missed(double now) { return ++ticks_ >= 2 && now - at_ >= kWaits; }  // asked once in a tick

private:
    double at_ = 0;
    int ticks_ = 0;
};

// A line of our own game, for the others. Each call that says true has a word for them in `out`.
class Own {
public:
    bool begins(const Word& line, double now, Word* out) {
        word_ = line;
        on_ = told_ = true;
        return tell(kStart, now, out);
    }
    // The person has had their turn: the line is still said, and which row of it.
    bool turn(bool said, int row, double now, Word* out) {
        if (!on_) return false;
        if (!said) {
            on_ = false;
            return told_ && tell(kEnd, now, out);
        }
        turn_.had(now);
        if (row <= word_.row) return false;
        word_.row = row;
        told_ = true;
        return tell(kPage, now, out);
    }
    // They have had no turn for a while: our player has walked away, and in our game nobody says anything any more.
    bool left(double now, Word* out) {
        if (!on_ || !told_ || !turn_.missed(now)) return false;
        told_ = false;
        out[0] = word_;
        out->kind = kEnd;
        return true;
    }
    bool on() const { return on_; }
    const Word& word() const { return word_; }
    void clear() { on_ = false; }

private:
    bool tell(Kind kind, double now, Word* out) {
        turn_.had(now);
        word_.kind = kind;
        *out = word_;
        return true;
    }
    Word word_;
    bool on_ = false, told_ = false;
    Turn turn_;
};

// Whether our own player is in a talk: somebody speaks to them, a menu of a talk is open, a line's text is still up, or that was so
// a moment ago.
class Ours {
public:
    void look(bool sign, double now) {
        if (sign) last_ = now;
    }
    bool open(double now) const { return now - last_ < kBetween; }
    void clear() { last_ = -1e9; }

private:
    double last_ = -1e9;
};

struct Around {
    bool ours = false;       // our own player is in a talk
    bool person = false;     // the person lives and is there
    bool alike = true;       // ... and is to the players what they are in the teammate's game
    float mate = -1;         // the teammate's character here: from us, and from the person; below 0: it is not here
    float mate_person = -1;
};

enum class Why { Hear, Known, OurTalk, Another, NotHere, NotAlike, Far };
inline const char* text(Why w) {
    static const char* const kText[] = {"heard", "said here already", "our own talk goes first", "we listen to another teammate",
                                        "they are not here", "the person is in another state here", "too far away"};
    return kText[static_cast<int>(w)];
}

// The one line of a teammate that is said here.
class Ear {
public:
    Why asks(uint64_t who, const Word& w, const Around& a, double now) const {
        // (Our copy turns its pages by itself. It may be there first.)
        if (w.kind == kPage && who == who_ && same_line(w, word_) && w.row <= word_.row) return Why::Known;
        if (a.ours) return Why::OurTalk;
        if (who != who_ && (on_ || now < until_)) return Why::Another;
        return place(a);
    }
    void begins(uint64_t who, const Word& w) {
        who_ = who;
        word_ = w;
        on_ = true;
    }
    // Asked in every frame of it.
    Why goes_on(const Around& a) const { return a.ours ? Why::OurTalk : place(a); }
    // Their line is over in their game.
    bool ends(uint64_t who, const Word& w) const { return on_ && who == who_ && same_line(w, word_); }
    void page(int row) {
        if (row > word_.row) word_.row = row;
    }
    // It is over here. `left`: they or we have gone away, and nobody waits for more of them.
    void over(bool left, double now) {
        on_ = false;
        until_ = left ? -1e9 : now + kListens;
    }
    void clear() { *this = Ear(); }
    bool on() const { return on_; }
    uint64_t who() const { return who_; }
    const Word& word() const { return word_; }

private:
    static Why place(const Around& a) {
        if (!a.person || a.mate < 0 || a.mate_person < 0) return Why::NotHere;
        if (!a.alike) return Why::NotAlike;
        return a.mate > kReach || a.mate_person > kReach ? Why::Far : Why::Hear;
    }
    uint64_t who_ = 0;
    Word word_;
    bool on_ = false;
    double until_ = -1e9;
};

}  // namespace coop::talklogic
