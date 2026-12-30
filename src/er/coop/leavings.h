// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what falls once where somebody dies who never comes back is for everybody in the session.
//
// Each game of the session lays a dead character's items down for its own player, once, as that character dies. Whoever is far
// away, in a load or in another cave has no such character, and while our own player is dead the game lays nothing down
// (3FED50 asks 509C00). An ordinary enemy comes back, and that is that. One of the story's people does not, nor does a named
// enemy of the kind of the Alabaster Lord: the host finds some of them lying there after the next load, with their things, and
// some never (Edgar, Hyetta, Igon ..).
//
// So whoever hears of such a death while they are in the session is to have what fell, by their own mark, as with what an
// enemy pays (drops.h). It is given (handout.h) when they have stood for eight seconds in the world and have not got it, and
// nothing with its mark lies on the ground of their own game: what lies there is theirs to pick up, now or after the next
// load. The wait goes on through loads, deaths and the end of the session.
//
// The wait is this game's alone, and the death is at home long before it is over. So a save that is made meanwhile has the person alive
// (takehome::InSave): if the game ends then, they and their things are both still there. After Quit Game that save is loaded with this
// list still here: at home, once somebody lives again who was dead there, their things are not ours any more.
//
// Only what a death by somebody's hand leaves: leavings.inc has the scripts that write such a death, and what the character of
// that script and map carried. A story that ends without one leaves things of its own.

#include "flagsync.h"
#include "handout.h"

#include <cstdint>
#include <vector>

namespace coop::leavings {

using handout::Table;

// ---------------------------------------------------------------- the rules
struct Kill {
    uint32_t flag, event, map;
    int32_t stands;  // a step of their story that is on, or off (below 0), when it is this one of two; 0: there is only one
    uint32_t lot;
    Table table;
};

class Fallen {
public:
    static constexpr double kWait = 8;  // seconds: what falls takes its time, and so does picking it up

    struct Thing {
        uint32_t lot;
        Table table;
        const char* why;
        double since;
        bool lies = false;  // on the ground of this game, when we last looked
    };
    // False: it waits already.
    bool add(uint32_t lot, Table table, const char* why, double now) {
        for (const Thing& t : list_) {
            if (t.lot == lot && t.table == table) return false;
        }
        list_.push_back({lot, table, why, now});
        return true;
    }
    // Once a frame. True: this one is to be given, and is off the list. `can`: our player stands in the world and could take
    // something. `has(thing)`: they have had it. `lies(thing)`: it lies here.
    template <typename Has, typename Lies>
    bool next(bool can, double now, Has has, Lies lies, Thing* out) {
        for (size_t i = 0; i < list_.size();) {
            Thing& t = list_[i];
            if (!can) t.since = now;
            if (now - t.since < kWait) {
                ++i;
                continue;
            }
            if (has(t)) {
                list_.erase(list_.begin() + i);
                continue;
            }
            if (t.lies = lies(t); t.lies) {
                ++i;
                continue;
            }
            *out = t;
            list_.erase(list_.begin() + i);
            return true;
        }
        return false;
    }
    void forget(uint32_t lot, Table table) {
        for (size_t i = list_.size(); i--;) {
            if (list_[i].lot == lot && list_[i].table == table) list_.erase(list_.begin() + i);
        }
    }
    void clear() { list_.clear(); }
    const std::vector<Thing>& all() const { return list_; }

private:
    std::vector<Thing> list_;
};

// ---------------------------------------------------------------- in the game
// A flag of the world that we are in has become another, by our own game or by another player's: for a co-op player in a session,
// not in a fight at a sign. On any thread.
void changed(uint32_t flag, bool on, const flagsync::Writer& writer);
// Our player is to have this too, on the same terms: what the dead leave, when a visit ends. `dead`: the flag at home that
// says so, or 0. From any thread.
void fell(uint32_t lot, uint32_t dead, const char* why);
// The death that this flag says has left something that our player has not had yet: they lie here, or wait to be given. The main thread.
bool wait(uint32_t flag);
void tick();  // once a frame
void install();

}  // namespace coop::leavings
