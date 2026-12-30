// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: gifts for everybody in the session. What one of the story's people gives in a talk, and what a script gives in one
// player's game alone: the game that gave it tells the others, and every co-op player whose own mark for it is off gets it too,
// wherever in the world they are and however far their own story is.
//
// A mark is an event flag of the player's own: of an item lot, the flag in its row; of a gesture, one by the table here. The
// game's own award asks it and sets it, in the player's own world. So nobody gets a gift twice, in the session or at home.
// A lot without a mark is an exchange or a purchase, and stays between the two who made it.
//
// What is told may come while the player cannot take it: in a load, dead, in a cutscene. It waits in the list here until they
// stand again, at home if the visit is over by then.
//
// No game code here: tests\er\gifts_test.cpp compiles this alone; handout.cpp puts it to the game and the session.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace coop::gifts {

enum class Kind : uint8_t { Lot = 0, Gesture = 1, Mark = 2, EnemyLot = 3 };  // the last one goes in no message
struct Gift {
    Kind kind = Kind::Lot;
    uint32_t id = 0;        // the item lot (ItemLotParam_map or _enemy), the gesture (GestureParam), or a mark that is no thing
    const char* why = "";   // for the log
};

// Whether what this script gives is told to the others. The table is made and held against the game's scripts by
// tools\make_er_gifts.py.
bool told(uint32_t event);
// The flag that says that the player has this gesture; 0: no such gesture is given.
uint32_t gesture_mark(uint32_t gesture);

// How Millicent's last fight went (7610 at her side, 7611 against her): the only marks that may be told, once she is dead. What
// lies there, and what Gowry does, hangs on it. True: this is one of them, and `other` its opposite.
bool fought(uint32_t mark, uint32_t* other);

// Rewards that exclude each other in one journey: Millicent's for who helped her or fought her, and more. Who has
// something of one side never gets anything of the other, wherever theirs came from (E179). `marks`: of the gift; `on`: whether
// a mark is on in the player's own world. True: something of the other side is on, and nothing of the gift's own.
bool other_side(const std::vector<uint32_t>& marks, bool (*on)(uint32_t mark));

// A player who comes home with one side's reward could still earn the other side's there: a guest's own story stands
// where it stood. So when a visit ends the other side is shut: its marks go on at home, as the game itself does it for Alexander.
// Marks that are on only because of that are no reward: a flag of ours beside each says so. The game uses none of these flags;
// they lie among the item marks (block 400), so they are saved, and forgotten in the next journey, like those.
// Three marks the game asks for elsewhere, and they stay off: there our flag stands alone, and the giver looks at it.
struct Shut {
    uint32_t flag;
    bool on;
};
std::vector<Shut> to_shut(bool (*on)(uint32_t mark));
// The gift is of a side that has been shut, and what is on of its marks is no reward.
bool shut(const std::vector<uint32_t>& marks, bool (*on)(uint32_t mark));

// This player's game, as the list asks it.
class Game {
public:
    virtual ~Game() = default;
    virtual bool stands() = 0;               // the player can take something now
    virtual bool has(const Gift& gift) = 0;  // every mark of it is on, and not shut
    virtual bool excluded(const Gift& gift) = 0;  // other_side
    virtual void give(const Gift& gift) = 0;
};

// What this player is to have and has not got yet.
class Owed {
public:
    enum class Done : uint8_t {
        Nothing,
        Given,
        Had,       // their own mark is on
        Excluded,  // they have the other side's
        Failed     // the game was asked, and the mark is still off
    };
    struct Step {
        Done done = Done::Nothing;
        Gift gift;
    };
    // False: it stands in the list already, or it is none.
    bool add(const Gift& gift);
    // Once a frame, until it says Nothing or has given one: the first gift goes off the list, or none does.
    Step step(Game& game);
    void clear() { list_.clear(); }
    size_t size() const { return list_.size(); }
    const std::vector<Gift>& all() const { return list_; }

private:
    std::vector<Gift> list_;
};

}  // namespace coop::gifts
