// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "bossbars.h"

#include "deaths.h"
#include "fightstart.h"
#include "flagstore.h"
#include "game.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "sessionpart.h"
#include "team.h"

#include <atomic>
#include <type_traits>

namespace coop::bossbars {
namespace {

constexpr uintptr_t kEmkRunning = 0x120, kEventId = 0x30;

using ShowFn = void(__fastcall*)(const uint32_t* entity, int32_t slot, int32_t name);

std::atomic<bool> g_session{false};  // host or co-op guest

bool comes_late(uint32_t entity, int32_t slot, int32_t name) {
    const teamlogic::Boss up = team::bar(slot);
    if (up.name == -1) return false;
    const uint32_t event = peek::value<uint32_t>(peek::ptr_at(peek::global(addr::kCSEmkSystem) + kEmkRunning) + kEventId, 0);
    if (!fightstart::later_form(event, name, up.name)) return false;
    const uintptr_t shown = deaths::chr_of(up), wanted = deaths::chr_of_entity(entity);
    const Body body = deaths::body(wanted);
    if (!body.loaded || !left_out(true, peek::health(shown, 0) > 0, shown == wanted, body)) return false;
    LOG_INFO("[coop] Boss bars: event %u comes late with the bar %d (health %d of %d%s): %d is up, and stays", event, name, body.health,
             body.most, body.off ? ", switched off" : "", up.name);
    return true;
}
void __fastcall hk_show(const uint32_t* entity, int32_t slot, int32_t name) {
    if (g_session && comes_late(*entity, slot, name)) return;
    coop::at<std::remove_pointer_t<ShowFn>>(addr::kShowBossBar)(entity, slot, name);
}

void on_begin(coop::session::Role role, uint32_t) { g_session = role != coop::session::Role::Invader; }
void on_end() { g_session = false; }

}  // namespace

void install() {
    if (!coop::rules::redirect(addr::kOrderBossBar, addr::kShowBossBar, reinterpret_cast<const void*>(&hk_show))) {
        LOG_ERROR("[coop] Boss bars: who comes late to a boss that has changed may see the bar of his first form");
        return;
    }
    coop::session::Part part;
    part.name = "boss bars";
    part.begin = &on_begin;
    part.end = &on_end;
    coop::session::add_part(part);
}

bool left_over(const teamlogic::Boss& up) {
    if (up.name == -1) return false;
    const uintptr_t shown = deaths::chr_of(up);
    return shown && fightstart::any_named(up.name, [shown](uint32_t chr, uint32_t won) {
        bool on = false;
        return deaths::chr_of_entity(chr) == shown && flagstore::get(won, &on) && left_over(on, deaths::body(shown));
    });
}

void tick() {
    static double since[teamlogic::Fight::kBars] = {-1, -1, -1}, next = 0;
    const double now = game::now();
    if (!g_session || (now < next && next - now < 1)) return;
    next = now + 0.5;
    for (int place = 0; place < teamlogic::Fight::kBars; ++place) {
        const teamlogic::Boss up = team::bar(place);
        if (!left_over(up)) {
            since[place] = -1;
        } else if (since[place] < 0) {
            since[place] = now;
        } else if (now - since[place] >= kLeftOver) {
            since[place] = -1;
            LOG_INFO("[coop] Boss bars: the fight is won without us, and the bar %d of a dead one still stands there: it goes", up.name);
            team::take_bar_down(place);
        }
    }
}

}  // namespace coop::bossbars
