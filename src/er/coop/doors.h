// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the two doors at which a death of ours is held, for deaths.cpp; without the game, so that the offline test
// (tests/er_team_test.cpp) runs this very code.
//
// The death's start hangs on a condition of the game's scripts, "our character is dead". It is asked in every frame and
// stays registered when it has fired (5A9410 registers it with "once" = 0), and what keeps the start from running twice is
// a bit that the start itself sets. So while a start is held, the game calls it again in every frame. Its reload comes from
// a timer that fires once: when a held reload is forgotten, nobody loads anything any more, and the screen stays dark.
// Here a call for what is held already changes nothing, and a held reload is dropped only when something else loads.

#include "teamlogic.h"

#include <cstdint>

namespace coop::deaths {

class Doors {
public:
    enum class Next { Nothing, Gone, Go };
    enum class Start { Runs, Held, Never };

    // The game calls the death's start. Held: do not run it. `ours`: we are in a session and stay in it.
    // Never: a load is asked for (`leaves`), a trip or the way home, and in about a second it takes us away, whole. What kills
    // us until then is no death: nothing starts, and nobody hears of one. When no load comes after all, the game asks again,
    // and it is one.
    Start death(teamlogic::Team& team, uintptr_t player, bool ours, bool leaves) {
        if (leaves) {
            death_ = {};  // (one that was held is over as well)
            return Start::Never;
        }
        if (ours) {
            if (death_.held && death_.player == player) return Start::Held;
            if (team.fell()) {
                death_ = {true, false, player};
                return Start::Held;
            }
        }
        death_ = {};
        return Start::Runs;
    }
    // The game calls the reload's step. Wait: it is held. None: it runs as the game has it.
    teamlogic::Reload reload(teamlogic::Team& team, uintptr_t player, bool ours) {
        using teamlogic::Reload;
        if (reload_.player == player && (reload_.dropped || (ours && reload_.held))) return Reload::Wait;
        const Reload how = ours ? team.reload_door() : Reload::None;
        reload_ = {how == Reload::Wait, false, player};
        return how;
    }

    // The logic's word about what is held.
    void death_goes() { death_.go = death_.held; }
    void reload_goes(teamlogic::Reload how) {
        reload_.go = reload_.held;
        how_ = how;
    }
    // Our part in the session is over. The death's start: the game calls it again, and then it runs as the game has it. The
    // reload: it goes now, into a world that starts over; but on the way to the title no world is loaded any more.
    void session_over(bool to_the_title) {
        death_ = {};
        if (to_the_title && reload_.held) reload_ = {false, false, reload_.player, true};
        reload_goes(teamlogic::Reload::Over);
    }

    // Each tick: what is to be run now. Gone: its character is not there any more, so it is history.
    Next next_death(uintptr_t player) { return next(death_, player); }
    Next next_reload(uintptr_t player, teamlogic::Reload* how) {
        *how = how_;
        // (the title has no character, and the next one may be made where the last one was)
        if (reload_.dropped && reload_.player != player) reload_ = {};
        return next(reload_, player);
    }

    bool holds_death() const { return death_.held; }
    bool holds_reload() const { return reload_.held; }
    bool waits() const { return (death_.held && !death_.go) || (reload_.held && !reload_.go); }

private:
    struct Door {
        bool held = false, go = false;
        uintptr_t player = 0;  // our character then
        bool dropped = false;  // it never runs for this character
    };
    Door death_, reload_;
    teamlogic::Reload how_ = teamlogic::Reload::None;

    static Next next(Door& d, uintptr_t player) {
        if (!d.held || (d.player == player && !d.go)) return Next::Nothing;
        const Next n = d.player == player ? Next::Go : Next::Gone;
        d = {};
        return n;
    }
};

}  // namespace coop::deaths
