// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Memory of Grace, used out of the bag by whoever has no ground under their feet, for graceitem.cpp; without
// the game, so that the offline test (tests/er_graceitem_test.h) runs this very code.
//
// The game's use of an item is a motion: the choice in the bag waits for it as a pressed button does, the motion asks the
// item's question, and then the effect comes. A character that falls has no such motion, and the bag offers nothing to it.
// Whoever falls and falls (through a hole in the map, or stuck between two rocks) is who needs this item most. So for this
// one item the bag says yes in the air too. When the game has let go of the choice and the character is still in the air, we
// ask the item's own question, and a yes is the item's own effect at once. On the ground it is all the game's.

namespace coop::graceitem {

class StuckUse {
public:
    enum class Do {
        Nothing,
        Ask,    // open the item's question
        Close,  // ... it is ours, and nobody can answer it any more
        Take,   // the effect
        No,     // the question is answered: no
    };
    // The item's question, as the game keeps it for any item.
    enum class Question { None, Open, Yes, No };
    struct Now {
        bool can = false;    // alive, in the session, and the game would let us use the item
        bool waits = false;  // the choice still waits for the character's motion
        bool air = false;
        Question question = Question::None;
    };

    // The item was chosen in the bag.
    void chosen() {
        if (step_ == Step::None) step_ = Step::Chosen;
    }
    Do next(const Now& n) {
        switch (step_) {
            case Step::None: return Do::Nothing;
            case Step::Chosen:
                if (n.can && n.waits && n.question == Question::None) return Do::Nothing;
                // (The game asks by itself, or the character stands: then the choice has gone the way of every other.)
                if (!n.can || n.question != Question::None || !n.air) return ends(Do::Nothing);
                step_ = Step::Asked;
                return Do::Ask;
            case Step::Asked:
                if (!n.can) return ends(Do::Close);
                if (n.question == Question::Open) return Do::Nothing;
                return ends(n.question == Question::Yes ? Do::Take : Do::No);
        }
        return Do::Nothing;
    }
    bool idle() const { return step_ == Step::None; }

private:
    enum class Step { None, Chosen, Asked } step_ = Step::None;
    Do ends(Do what) {
        step_ = Step::None;
        return what;
    }
};

}  // namespace coop::graceitem
