// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "endings.h"

#include "../addr.h"
#include "flagstore.h"
#include "freelists.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "session.h"
#include "worldflags.h"

#include <string>

namespace coop::endings {
namespace {

constexpr uintptr_t kSessionUp = 8;      // CSSessionManager: 0: no session, the only thing the game asks here
constexpr uintptr_t kSaveSlot = 0xAC0;   // GameMan: the character's place in the save file
constexpr double kStandsAlone = 1.0;     // the host in its own world, without a session, before the game is asked again
constexpr uint32_t kNextJourney = 30;

// What the game gets to look at instead of its session manager, where the answer has to be "there is a session".
const uint32_t g_a_session[4] = {0, 0, 1, 0};
static_assert(kSessionUp == 2 * sizeof(uint32_t));

struct Character {
    int slot = -1;
    std::wstring name;
    bool operator==(const Character& o) const { return slot == o.slot && name == o.name; }
};
Character character() {
    Character c;
    uintptr_t man = 0;
    if (coop::read_ptr(coop::va(addr::kGameMan), &man) && man) coop::read(man + kSaveSlot, &c.slot);
    c.name = game::own_name();
    return c;
}

// All on the game's main thread: the world's step and the co-op's tick.
uint32_t g_held = 0;
Character g_whose;
bool g_leaving = false;      // this session was told to end
double g_alone_since = 0;
int g_visitor_lines = 0;

const char* what(uint32_t flag) { return flag == kNextJourney ? "the next journey" : "an ending"; }

bool session_up() {
    uintptr_t man = 0;
    uint32_t up = 0;
    return coop::read_ptr(coop::va(addr::kCSSessionManager), &man) && man && coop::read32(man + kSessionUp, &up) && up != 0;
}

// The flag that the game has just read as on, an ending before the next journey, as the game takes them; 0 for none.
uint32_t asked(const coop::Regs& r) {
    uint8_t first = 0;
    coop::read8(r.rbp + 0x48, &first);
    const uint8_t on[] = {first, static_cast<uint8_t>(r.r13), static_cast<uint8_t>(r.r12), static_cast<uint8_t>(r.r15),
                          static_cast<uint8_t>(r.r14)};
    for (uint32_t i = 0; i < 5; ++i) {
        if (on[i]) return 20 + i;
    }
    return static_cast<uint8_t>(r.rdi) ? kNextJourney : 0;
}

void hold(uint32_t flag) {
    // The first ending stands; one of them goes before the next journey, which it leads to by itself.
    if (g_held && (g_held != kNextJourney || flag == kNextJourney)) return;
    if (!g_held) g_leaving = false;
    g_held = flag;
    g_whose = character();
    g_alone_since = 0;
    LOG_INFO("[world] The story: %s (%u) in a session: it waits, the session ends first", what(flag), flag);
}

void drop(const char* why) {
    LOG_INFO("[world] The story: %s (%u) does not come any more: %s", what(g_held), g_held, why);
    g_held = 0;
}

// The game's question whether there is a session, just before it begins an ending or the next journey.
void on_ending_asked(coop::Regs& r) {
    const uint32_t flag = asked(r);
    if (!flag) return;
    uint32_t up = 0;
    coop::read32(r.rcx + kSessionUp, &up);
    if (worldflags::visitor()) {
        if (g_visitor_lines++ < 20) {
            LOG_INFO("[world] The story: %s (%u) was asked for in another's world: not this player's, nothing begins (%s)",
                     what(flag), flag, up ? "in the session" : "WITHOUT a session: the game would have begun it");
        }
    } else if (freeplay::lists_are_aside()) {
        // Free play ends at the title screen and keeps nothing: no ending there, and no next journey.
        if (g_visitor_lines++ < 20) LOG_INFO("[world] The story: %s (%u) was asked for in free play: nothing begins", what(flag), flag);
    } else if (up || session::active()) {
        hold(flag);
    } else {
        LOG_INFO("[world] The story: %s (%u) begins, in this player's own world and alone", what(flag), flag);
        g_held = 0;
        return;
    }
    r.rcx = reinterpret_cast<uintptr_t>(g_a_session);
}

}  // namespace

bool install() {
    // What waits is not taken along: it is asked for again where it was asked for, and free play's own never waits.
    freeplay::keeps({"an ending that waits", [] { if (g_held) drop("free play begins"); }, [] { g_held = 0; }});
    if (addr::mid_hook(addr::kEndingAsked, &on_ending_asked)) return true;
    LOG_ERROR("[world] HOOK NOT IN: %s (%s): an ending could begin in a guest's game", addr::kEndingAsked.name,
              coop::last_error());
    return false;
}

void tick() {
    if (!g_held) return;
    const bool same = character() == g_whose;
    // The yes to the next journey stays on in the save until that journey clears it, and event 11100030 asks for the
    // journey again at the next load of the Roundtable: after a quit or a crash it would begin there without a question.
    // What is held here does not need the yes. In every tick, as the player can say it again meanwhile.
    if (same && flagstore::take_back_yes()) {
        LOG_INFO("[world] The story: the yes to the next journey is out of the save's flags; it waits here alone");
    }
    // The player who asked for it, in the world where it was asked for, and nobody else. An ending is written down by then,
    // and only its scene is lost; the grace of the Roundtable offers the next journey again.
    if (worldflags::visitor()) return drop("this player goes to another's world");
    if (game::quit_asked()) return drop("the player goes back to the title");
    if (!same) return drop("another character is loaded");
    if (session::active()) {
        g_alone_since = 0;
        if (!g_leaving) session::leave_for_journey();
        g_leaving = true;
        return;
    }
    g_leaving = false;
    if (session_up() || !game::own_world() || !game::standing()) {
        g_alone_since = 0;
        return;
    }
    if (g_alone_since == 0) g_alone_since = game::now();
    if (game::now() - g_alone_since < kStandsAlone) return;
    const uint32_t flag = g_held;
    if (!flagstore::ask_for_ending(flag)) return drop("the game's flags are not our own world's");
    g_held = 0;
    LOG_INFO("[world] The story: the session is over and the player alone: %s (%u) is asked for again", what(flag), flag);
}

uint32_t held() { return g_held; }

}  // namespace coop::endings
