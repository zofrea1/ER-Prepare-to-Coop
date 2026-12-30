// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a guest's own last grace, for deaths.cpp; without the game, so that the offline test (tests/er_team_test.cpp)
// runs this very code. In the host's world GameMan's values are that world's. Our own are kept here from the moment our own
// world is left until we stand in it again: every save meanwhile holds them, and they are put back for the way home.
//
// When they may be put back (read in the game's code of 2.7.2.0):
//  - A load reads the last grace twice when it takes the character there (after a death): 595BF0 takes the map from it when
//    the load is asked for, AFE740 the place in that map later, when the world is our own already (+BCAh = 0, set by
//    AF40A0). Another value in between would be a place of another map. So nothing is written while a load is asked for or
//    runs.
//  - After the host's session has ended the player stands in its world for five more seconds (5A0FF0), can rest at a grace of
//    it, and could then die. So until the load is asked for they are put back again whenever they are not ours.
//  - Our own travel by the map in those seconds asks for the load and sets them in one go. That is seen to after the load.
//  - A character that has gone to the title is out of our hands: its world's byte turns 0 before another one can be loaded
//    (AEC640), and there we end without a word, or the next character would get this one's grace.

#include <cstdint>

namespace coop::deaths {

struct Graces {
    int32_t respawn = 0;  // GameMan+B60h: the last grace
    uint8_t flag = 0;     // +B5Fh: ... its flag
    uint32_t last = 0;    // +B6Ch: the grace of the last rest or travel
    bool operator==(const Graces& o) const { return respawn == o.respawn && flag == o.flag && last == o.last; }
    bool operator!=(const Graces& o) const { return !(*this == o); }
};

class OwnGraces {
public:
    struct Now {
        Graces live;             // what the game has
        bool own_world = true;   // +BCAh = 0: our own world is loaded, or being loaded
        bool in_game = true;     // we have a character
        bool loading = false;    // a load is asked for, or runs
        bool over = false;       // the host's session is gone, or the player leaves it or the game
    };

    // A session begins; we stand in our own world. A host's graces are its own all the time.
    void begin(bool guest, const Graces& live) {
        if (where_ != Where::Away) own_ = live;
        where_ = guest ? Where::Home : Where::Nowhere;
        going_ = false;
    }
    void end() {
        if (where_ == Where::Home) where_ = Where::Nowhere;
        going_ = true;  // (if we are still in the host's world)
    }

    // Each tick. True: own() is to be written into the game now.
    bool tick(const Now& now) {
        if (where_ == Where::Home) {
            if (now.own_world) {  // we may still rest or travel there
                own_ = now.live;
                return false;
            }
            where_ = Where::Away;
            loading_ = false;
        }
        if (where_ != Where::Away) return false;
        going_ = going_ || now.over;
        if (now.loading) {
            if (!loading_) asked_ = now.live;
            loading_ = true;
            return false;
        }
        const bool loaded = loading_;
        loading_ = false;
        if (now.own_world) {  // home again, or at the title
            where_ = Where::Nowhere;
            // (What the load itself has made of them is the game's own doing, and stays.)
            return now.in_game && now.live != own_ && (!loaded || now.live == asked_);
        }
        return going_ && now.live != own_;
    }

    const Graces& own() const { return own_; }
    bool kept() const { return where_ != Where::Nowhere; }
    // A save that is written now is to hold own(), not what the game has. `visiting`: +BCAh is not 0.
    bool guards(bool visiting) const { return where_ == Where::Away || (where_ == Where::Home && visiting); }

private:
    enum class Where { Nowhere, Home, Away } where_ = Where::Nowhere;
    Graces own_, asked_;     // asked_: what the game had when the last load was asked for
    bool going_ = false;     // on the way home
    bool loading_ = false;
};

}  // namespace coop::deaths
