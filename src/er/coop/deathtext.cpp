// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The twin of src/ds3/coop/deathtext.cpp (deathtext.h). The death's start (59FB20) shows the banner with the function that
// every script of the game uses for one (595F50: type -> CSFeMan), in one call; that call alone is redirected. The words
// come later, when the banner starts (8C83F0: the row's text id -> the menu's table).
#include "deathtext.h"

#include "../addr.h"
#include "game.h"
#include "hook.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "signfight.h"
#include "team.h"
#include "text.h"

#include "lang.h"
#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace coop::deathtext {

namespace {

// FeTextEffectParam: the death's rows, both with the text 331305. (40, a death without a text, stays as it is.)
constexpr int kYouDied = 5, kYouDiedToo = 50;
constexpr double kStoodFor = 2.0;  // seconds on our feet: the banner is long gone

bool g_test = false;
bool g_ours = false;      // the banner that was asked for last says ours
double g_up_since = -1;   // since when we stand again
int g_team = 0, g_own = 0;

// Every co-op player is down, ourselves included, and there is another one. What we do not know is not down. Who is in another
// world than we (signfight.h) has no part in our fight, nor we in theirs.
bool team_down() {
    if (!coop::rules::together()) return false;
    const teamlogic::Team& team = coop::team::logic();
    if (!team.active() || !teamlogic::down(team.own().phase)) return false;
    int others = 0;
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.invader || coop::signfight::apart(p.id)) continue;
        const teamlogic::Status* const s = team.status(p.id);
        if (!s || !teamlogic::down(s->phase)) return false;
        ++others;
    }
    return others > 0;
}

void show(uintptr_t proxy, int type) { coop::at<void __fastcall(uintptr_t, int)>(addr::kTextEffect)(proxy, type); }
void words_are(bool teams) {
    g_ours = teams;
    g_up_since = -1;
    ++(teams ? g_team : g_own);
    coop::text::set_death_text(teams ? tr(L"YOUR TEAM DIED") : nullptr);
    if (teams) LOG_INFO("[coop] Death text: YOUR TEAM DIED%s", g_test ? " (deathteam)" : "");
}
void __fastcall hk_banner(uintptr_t proxy, int type) {
    if (type == kYouDied || type == kYouDiedToo) words_are(g_test || team_down());
    show(proxy, type);
}

// A lost fight at a sign: the host's death takes the friends out of there, and their own, which would show the banner, never
// runs (teamlogic.h).
void lost_with_the_host() {
    static bool told = false;
    const bool there = coop::rules::together_as_guest() && coop::game::persons_world();
    const teamlogic::Status* const host = there ? coop::team::logic().host_status() : nullptr;
    const bool lost = host && host->phase == teamlogic::Phase::Fallen && team_down();
    if (!there) told = false;
    if (!lost || told) return;
    told = true;
    const uintptr_t man = peek::global(addr::kScriptMan), proxy = man ? peek::ptr_at(man + 8) : 0;
    if (!proxy) return;
    words_are(true);
    show(proxy, kYouDied);
}

}  // namespace

bool install() {
    uintptr_t before = 0;
    if (coop::redirect_call(addr::kDeathBanner, addr::kTextEffect, reinterpret_cast<const void*>(&hk_banner), &before)) return true;
    LOG_ERROR("[coop] Death text: every death says YOU DIED: %s", coop::last_error());
    return false;
}

void tick() {
    lost_with_the_host();
    if (!g_ours) return;
    if (!coop::game::standing() || peek::health(peek::player(), 0) <= 0) {
        g_up_since = -1;
        return;
    }
    const double now = coop::game::now();
    if (g_up_since < 0) g_up_since = now;
    if (now - g_up_since < kStoodFor) return;
    g_ours = false;
    coop::text::set_death_text(nullptr);
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "deathteam", 9) != 0 || (line[9] && line[9] != ' ')) return false;
    if (line[9]) g_test = std::atoi(line + 10) != 0;
    std::snprintf(reply, size, "deathteam: the next death is %s; so far %d of a team, %d of our own; the words now: %s",
                  g_test ? "a team's (test)" : "judged by the team", g_team, g_own, g_ours ? "ours" : "the game's");
    return true;
}

}  // namespace coop::deathtext
