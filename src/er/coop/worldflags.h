// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the world's lasting event flags in a session: doors, chests, bosses, NPCs' steps, the open world's
// changes. flagtable.h says whose a flag is, flagsync.h how a change travels, flagstore.h how it is written; this file
// puts them to the game and the session.
//
// Diagnostics builds: a log line for each flag the game changes (test command `flaglog`), with the event that did it.

#include "flagsync.h"

#include <string>
#include <vector>

namespace coop::rings {
class OwnWay;
}

namespace coop::worldflags {

// The hooks. After dearxan, before a save is loaded. False: one is not in; the co-op must stay off then (a guest would
// play in a world whose doors and bosses are not the host's).
bool install();
// The co-op's tick, after the session's.
void tick();
// Our player is in a fight that a map's start would forget (eventlists.h, forgets_a_fight): the others are told (session.h).
bool in_a_fight();
// Hidden test key TestNoHomeWrites (takehome.h): what a guest's own world would keep of a visit is only said in the log.
void no_home_writes(bool yes);
// The host is in a fight that began at a sign (signfight.h), and a friend is in it too: the host's fall ends nothing, and the
// scripts of the host's game do not say that it has.
void friend_in_there(bool yes);
// We are the host of a session, and in a person's world with that fight in it.
bool host_in_there();
// The host's world is around us, and this lasting flag of it was on before we came: no deed of this session. Also when it
// cannot be told any more, and for an invader always. In our own world never.
bool before_us(uint32_t flag);
// The same for what is told once and paid later, maybe only when the session is over: only a co-op guest who stands in the host's
// world can say it. Yes: it was on before we came. NotYet: the host's flags are still on their way.
enum class Before { No, Yes, NotYet };
Before told_before_us(uint32_t flag);
// In a session: whose game made this flag what it is now, and by what: a script, a talk, an object. Unknown: nobody since we
// came, or it is none of those that go between the games.
flagsync::Writer writer(uint32_t flag);
// Our own way into the Evergaols, for ringway.cpp. Main thread.
rings::OwnWay& own_way();
// This player is in another's world, on the way into it or not yet all the way out: a guest or an invader. On any thread.
bool visitor();

// Diagnostics builds, the test command:
//   flaglog                what was counted: changes by group and thread, flags the data does not know
//   flaglog on|all|off     log lines for the lasting, talk and own flags (on, as the game starts), for every flag, none
//   flaglog copy           makes the full copy a guest would get from this world, and writes its size
void command(const std::vector<std::string>& words);

}  // namespace coop::worldflags
