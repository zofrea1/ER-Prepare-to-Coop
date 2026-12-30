// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Gurranq's two numbers, turned round by the builds er-5 to er-9, are turned back, once.
//
// The Beast Clergyman counts the Deathroots he was handed (1051439230) and those he has paid for (1051439235), five flags each,
// the first the lowest bit. When a guest handed him one, those builds took the new numbers home with the bits in the opposite
// order: 1 as 16, 2 as 8, 3 as 24, 5 as 20, 6 as 12, 7 as 28, 8 as 2, 9 as 18; 4 stays 4. (The host's world was right.)
// At home he then rages too early, or is gone for good with his rewards, or never gives the last.
//
// What was paid can be read elsewhere: each reward has its own mark, 400239 and 400238 for the first root, down to 400230 for
// the ninth, and they are the player's own. A number is turned back only if
// - no character can have it with those marks and at that point of his story, whatever they did and whoever they played with;
// - and only one true number leads to it (or, where friends handed over many roots of their own, he pays no less for it than
//   if it were left).
// Where he stood goes back with it, as far as the wrong number has moved him. In every other case nothing is touched: also
// where somebody has gone on handing him roots with a wrong number, and when he is dead.
//
// How that was found: tests\er\gurranq_test.cpp goes through every way his talk and scripts can go, with and without the fault.
// No game code in `look`.

#include <cstdint>
#include <string>
#include <vector>

namespace coop::gurranq {

// In the block of the item marks, like lostkeys.h's: this character has been looked at.
constexpr uint32_t kLooked = 400998;

constexpr uint32_t kGiven = 1051439230, kPaid = 1051439235, kBits = 5;
constexpr uint32_t kCalm = 3640, kHostile = 3641, kRages = 3642, kDead = 3643;               // how he is
constexpr uint32_t kFirstStep = 3645, kRage = 3646, kAfter = 3647, kGone = 3648;             // how far his story is
constexpr uint32_t kThanked = 1051439211;  // he has spoken of his rage
constexpr uint32_t kRaging = 1051439212;   // blows do not make him an enemy
constexpr uint32_t kMarks[] = {400238, 400237, 400236, 400235, 400234, 400233, 400232, 400231, 400230};  // of the 1st root to the 9th
constexpr uint32_t kMost = 31;             // a number of five flags holds no more. (A journey has ten roots; friends hand over theirs into the same number.)

// The flags that a healing may write (flagstore's set_healed).
constexpr bool healed_flag(uint32_t flag) {
    return flag - kGiven < 2 * kBits || flag == kCalm || flag == kRages || flag - kFirstStep <= kGone - kFirstStep || flag == kThanked || flag == kRaging;
}

struct Seen {
    uint32_t given = 0, paid = 0;
    uint32_t marks = 0;           // bit 0: of the first root
    uint32_t is = 0, step = 0;    // one of the flags above each; 0: none, or more than one
    bool thanked = false, raging = false;
    bool first_journey = false;   // no roots can be left from an earlier one
    bool operator==(const Seen& o) const {
        return given == o.given && paid == o.paid && marks == o.marks && is == o.is && step == o.step && thanked == o.thanked &&
               raging == o.raging && first_journey == o.first_journey;
    }
};

constexpr uint32_t turned(uint32_t n) { return (n & 1) << 4 | (n & 2) << 2 | (n & 4) | (n & 8) >> 2 | (n & 16) >> 4; }
// So many of the first rewards are had, without a gap.
constexpr uint32_t rewards(uint32_t marks) {
    uint32_t n = 0;
    while (n < 9 && (marks >> n & 1)) ++n;
    return n;
}

// A character can be like this by the game's own rules.
constexpr bool can_be(const Seen& s) {
    if (!s.is || !s.step) return !s.given && !s.paid;  // nobody has met him yet
    const bool most = s.given >= s.paid && s.given <= kMost;
    const bool step = s.paid < 4 ? s.step == kFirstStep : s.paid == 4 ? s.step != kGone : s.step == kAfter || (s.paid == 9 && s.step == kGone);
    return most && step && s.paid <= rewards(s.marks);
}

enum class Found : uint8_t { Right, Healed, Unclear, Dead };

// What is to be made of what is seen; `to`: how it should be, only when Healed.
constexpr Found look(const Seen& s, Seen* to) {
    if (can_be(s)) return Found::Right;
    if (s.is == kDead) return Found::Dead;
    if (!s.is || !s.step) return Found::Unclear;
    const uint32_t had = rewards(s.marks), true_paid = turned(s.paid);
    const bool past_rage = s.step == kAfter || s.step == kGone;
    Seen t = s;
    // Paid for. More than nine there never are.
    bool wrong = s.paid > 9;
    // The others only as long as no roots can be left from an earlier journey: with more than there are in one, other ways lead
    // to the same numbers. Eight before the rage is over, or neither the fourth reward had nor the eighth: only 2 leads there.
    // (One of them alone can be missing: the game ended between his number and the reward.) Two, and the rage is over: only 8.
    if (s.first_journey) {
        const bool eighth = (s.marks >> 7 & 1) != 0;
        wrong = wrong || (s.paid == 8 && (!past_rage || (had < 4 && !eighth))) || (s.paid == 2 && past_rage);
    }
    if (wrong) {
        if (true_paid > 9 || (true_paid > 4 && !past_rage)) return Found::Unclear;
        // (All paid: nothing is missing. With roots from an earlier journey he may truly have had 18.)
        if (true_paid == 9 && !s.first_journey) return Found::Unclear;
        t.paid = true_paid;
        // He pays for all that he was handed. (That number may be right already: handed over at home, paid for on the visit.)
        if (s.given == s.paid) t.given = true_paid;
        if (t.given != true_paid) return Found::Unclear;
        if (true_paid < 4) {
            t.step = kFirstStep;
            t.thanked = t.raging = false;
            if (t.is == kRages) t.is = kCalm;
        } else if (true_paid < 9) {
            t.step = kAfter;
        }
    } else if (s.first_journey && s.paid == 4 && s.given == 2) {
        // Handed over alone: he keeps what comes before the rage, and pays for it later. Less than he has paid for there never is,
        // and two were eight. (One would be sixteen and three would be nine, handed over in two worlds, or twenty-four: no clear
        // answer.) More than ten there may be: six of the player's and six of a friend's are 12 with 4 paid (review 28). So a
        // number that is too high stays, and does no harm: at the next word he pays for all of it.
        t.given = turned(s.given);
    }
    if (t == s || !can_be(t)) return Found::Unclear;
    *to = t;
    return Found::Healed;
}

// What the healing asks that no flag says.
class Game {
public:
    virtual ~Game() = default;
    virtual bool his_map_is_loaded() = 0;  // his scripts run, and read where he stands when they begin
    virtual uint32_t journey() = 0;        // how many were ended before this one
};
void tick(Game& game);

void tick();  // the game's main thread
void command(const std::vector<std::string>& words);  // gurranq [again]

}  // namespace coop::gurranq
