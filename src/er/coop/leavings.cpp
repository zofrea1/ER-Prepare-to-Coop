// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "leavings.h"

#include "flagstore.h"
#include "freelists.h"
#include "game.h"
#include "log.h"
#include "peek.h"

#include <algorithm>
#include <iterator>
#include <mutex>
#include <string>

namespace coop::leavings {
namespace {

#include "leavings.inc"

constexpr double kEvery = 0.25;  // seconds: the list is looked at so often, and what lies on the ground with it
constexpr const char* kFell = "it fell where somebody died, and we have not got it";

struct Asked {
    uint32_t lot;
    Table table;
    const char* why;
};
std::mutex g_lock;
std::vector<Asked> g_asked;  // the tick takes them
struct Unhad {
    uint32_t flag, lot;  // the flag that says who is dead
    Table table;
    bool given = false;  // the giver has it: when that one waits for nothing any more it is had, or will never be
    bool home = false;   // the death has been at home
    double back = 0;     // since then it is not there any more, and we are at home
};
constexpr double kBack = 4;  // seconds: a script that writes the old state anew has it off for a moment
std::vector<Unhad> g_unhad;  // what our player has not had yet
Fallen g_fallen;             // the tick's alone, as the next
std::wstring g_character;    // whose list it is
double g_look_at = 0;

// (Asked without the lock: the game's functions have locks of their own, and changed() is called from inside them.)
bool settled(const Unhad& u) { return handout::has(u.lot, u.table) || (u.given && !handout::waits()); }
std::vector<Unhad> unhad() {
    const std::lock_guard<std::mutex> hold(g_lock);
    return g_unhad;
}

const char* of(Table table) { return table == Table::Map ? "lot" : "an enemy's lot"; }

bool stands(int32_t step) {
    bool on = false;
    return !step || (flagstore::get(static_cast<uint32_t>(step < 0 ? -step : step), &on) && on == (step > 0));
}

// MapItemMan: five lists of what lies on the ground, by where it came from. A thing: the next one first, its item's mark.
constexpr uintptr_t kFirstList = 0x20, kNextList = 0x10, kMark = 0x28;
constexpr int kLists = 5, kMostThings = 0x4000;
bool lies_here(const std::vector<uint32_t>& marks) {
    const uintptr_t man = peek::global(addr::kMapItemMan);
    for (int i = 0; man && i < kLists; ++i) {
        uintptr_t thing = peek::ptr_at(man + kFirstList + i * kNextList);
        for (int n = 0; thing && n < kMostThings; ++n, thing = peek::ptr_at(thing)) {
            const uint32_t mark = peek::value<uint32_t>(thing + kMark, 0);
            if (mark && std::count(marks.begin(), marks.end(), mark)) return true;
        }
    }
    return false;
}

void look_who() {
    if (!game::in_game()) return;
    const std::wstring who = game::own_character();
    if (who.empty() || who == g_character) return;
    g_fallen.clear();
    if (!g_character.empty()) {
        const std::lock_guard<std::mutex> hold(g_lock);
        g_unhad.clear();
    }
    g_character = who;
}

// Those that are had go, and those of somebody who lives in our own world again.
void look_unhad() {
    std::vector<Unhad> all = unhad();
    if (all.empty()) return;
    const bool at_home = flagstore::visiting() == 0 && !flagstore::a_guest() && !flagstore::a_host() && handout::can_take();
    for (Unhad& u : all) {
        bool on = false;
        if (!flagstore::get_home(u.flag, &on)) continue;
        u.home = u.home || on;
        if (on || !u.home || !at_home) {
            u.back = 0;
        } else if (!u.back) {
            u.back = game::now();
        }
    }
    const auto lives = [](const Unhad& u) { return u.back && game::now() - u.back >= kBack; };
    std::vector<Unhad> stay;
    std::remove_copy_if(all.begin(), all.end(), std::back_inserter(stay), [&](const Unhad& u) { return settled(u) || lives(u); });
    for (const Unhad& u : all) {
        const auto same = [&u](const Unhad& o) { return o.lot == u.lot && o.table == u.table; };
        if (!lives(u) || std::any_of(stay.begin(), stay.end(), same)) continue;
        g_fallen.forget(u.lot, u.table);
        LOG_INFO("[world] %s %u is not for us any more: whoever %u says is dead lives in our own world, as it was saved", of(u.table), u.lot, u.flag);
    }
    const std::lock_guard<std::mutex> hold(g_lock);  // (what came meanwhile is behind them)
    stay.insert(stay.end(), g_unhad.begin() + all.size(), g_unhad.end());
    g_unhad = std::move(stay);
}

void ask(uint32_t lot, Table table, const char* why, uint32_t dead, bool home = false) {
    const std::lock_guard<std::mutex> hold(g_lock);
    g_asked.push_back({lot, table, why});
    if (!dead) return;
    const auto same = [&](const Unhad& u) { return u.flag == dead && u.lot == lot && u.table == table; };
    const auto it = std::find_if(g_unhad.begin(), g_unhad.end(), same);
    if (it == g_unhad.end()) {
        g_unhad.push_back({dead, lot, table, false, home});
    } else {
        it->home = it->home || home;
    }
}

}  // namespace

void install() {
    freeplay::keep<g_asked, g_lock>("what fell, asked for");
    freeplay::keep<g_unhad, g_lock>("what fell, not had yet");
    freeplay::keep<g_fallen>("what fell");
}

void changed(uint32_t flag, bool on, const flagsync::Writer& writer) {
    if (!on || writer.by != flagsync::By::Script) return;
    const Kill* const end = std::end(kKills);
    for (const Kill* k = std::lower_bound(kKills, end, flag, [](const Kill& a, uint32_t f) { return a.flag < f; });
         k != end && k->flag == flag; ++k) {
        if (k->event == writer.id && k->map == writer.map && stands(k->stands)) ask(k->lot, k->table, kFell, flag);
    }
}
void fell(uint32_t lot, uint32_t dead, const char* why) { ask(lot, Table::Map, why, dead, true); }

bool wait(uint32_t flag) {
    const std::vector<Unhad> all = unhad();
    return std::any_of(all.begin(), all.end(), [flag](const Unhad& u) { return u.flag == flag && !settled(u); });
}

void tick() {
    look_who();
    std::vector<Asked> asked;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        asked.swap(g_asked);
    }
    for (const Asked& a : asked) {
        if (!handout::has(a.lot, a.table) && g_fallen.add(a.lot, a.table, a.why, game::now())) {
            LOG_INFO("[world] %s %u is for us too: %s", of(a.table), a.lot, a.why);
        }
    }
    if (game::now() < g_look_at) return;
    g_look_at = game::now() + kEvery;
    look_unhad();
    Fallen::Thing due;
    if (g_fallen.next(handout::can_take(), game::now(), [](const Fallen::Thing& t) { return handout::has(t.lot, t.table); },
                      [](const Fallen::Thing& t) {
                          const bool lies = lies_here(handout::marks(t.lot, t.table));
                          if (lies && !t.lies) LOG_INFO("[world] %s %u lies here: ours to pick up", of(t.table), t.lot);
                          return lies;
                      },
                      &due)) {
        handout::give(due.lot, due.why, due.table);
        const std::lock_guard<std::mutex> hold(g_lock);
        for (Unhad& u : g_unhad) u.given = u.given || (u.lot == due.lot && u.table == due.table);
    }
}

}  // namespace coop::leavings
