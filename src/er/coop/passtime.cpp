// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "passtime.h"

#include "game.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "signfight.h"
#include "steam.h"
#include "team.h"
#include "text.h"

#include "lang.h"

#include <atomic>

namespace coop::passtime {
namespace {

namespace proto = coop::protocol;

std::atomic<int> g_chosen{kNone};  // in our own menu, on whatever thread that runs: the tick tells
std::atomic<bool> g_fight{false};  // a teammate fights a boss
std::atomic<int> g_kept{kNone};    // ... which the host may not have now: said by the tick
Asked g_asked;                     // the host's

bool menu_hours(Time (&menu)[kChoices]) {
    if (!peek::global(addr::kSoloParamRepository)) return false;
    uintptr_t row[2] = {};
    coop::at<void* __fastcall(uintptr_t*)>(addr::kGameSystemCommon)(row);
    return row[0] && coop::read(row[0] + 0x5C, menu, sizeof(menu));
}

bool __fastcall hk_set_time(uintptr_t clock, int hour, int minute, int second) {
    const auto set = coop::at<bool __fastcall(uintptr_t, int, int, int)>(addr::kSetWorldTime);
    Time menu[kChoices];
    const bool guest = rules::together_as_guest(), host = !guest && rules::state().host;
    if ((guest || host) && menu_hours(menu)) {
        const Time t{static_cast<uint8_t>(hour), static_cast<uint8_t>(minute), static_cast<uint8_t>(second)};
        const int choice = choice_of(menu, t);
        if (guest && choice != kNone) g_chosen = choice;
        if (host && choice != kNone && g_fight) {
            g_kept = choice;
            return false;
        }
    }
    return set(clock, hour, minute, second);  // (in another's world it does nothing)
}

// Our own choice did nothing: whose fight it is that the hour waits for. (It may be one with a boss of the night.)
void say_who_fights() {
    const uint64_t who = team::logic().fighter_but(steam::self());
    for (const session::PeerInfo& p : session::peers()) {
        if (who && p.id == who && !p.char_name.empty()) return text::show(p.char_name + tr(L" is in a boss fight"));
    }
}

// A guest. The host's game asks once more: somebody may just have come to a boss.
const char* why_not() {
    if (signfight::fight()) return "we are in a fight that began at a sign";
    if (session::no_rest()) return "an invader is near";
    if (team::logic().fighter_but(steam::self())) return "a teammate fights a boss";
    return nullptr;
}
void tell(int choice) {
    if (!rules::together_as_guest()) return;
    if (const char* const why = why_not()) {
        LOG_INFO("[world] The clock stays as it is, not %s: %s", kNames[choice], why);
        return say_who_fights();
    }
    proto::HourMsg m;
    m.h = {proto::kMagic, proto::kHour};
    m.choice = static_cast<uint8_t>(choice);
    const bool sent = session::send(session::host_id(), &m, sizeof(m));
    LOG_INFO("[world] We have passed time until %s: %s", kNames[choice], sent ? "the host's clock is asked for it" : "NOT sent to the host");
}

void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    if (type != proto::kHour || session::host_id() != steam::self()) return;
    if (const int choice = read(data, size); choice != kNone) g_asked.hear(from, choice, game::now());
}

void set(int choice, uint64_t from) {
    const std::string who = team::name(from);
    const auto no = [&](const char* why) {
        LOG_INFO("[world] %s wants to pass time until %s: the clock stays as it is, %s", who.c_str(), kNames[choice], why);
    };
    if (signfight::fight() || signfight::apart(from)) return no("one of us is in a fight that began at a sign");
    if (team::logic().fighter_but(from)) return no("somebody fights a boss");
    Time menu[kChoices];
    const uintptr_t clock = peek::global(addr::kWorldAreaTime);
    if (!clock || !menu_hours(menu)) return no("it cannot be read");
    const Time& t = menu[choice];
    const auto set_time = coop::at<bool __fastcall(uintptr_t, int, int, int)>(addr::kSetWorldTime);
    if (!set_time(clock, t.hour, t.minute, t.second)) return no("a script holds it");
    LOG_INFO("[world] %s has passed time until %s: it is %02d:%02d for everybody", who.c_str(), kNames[choice], t.hour, t.minute);
}

}  // namespace

bool install() {
    if (!rules::redirect(addr::kGraceSetsTime, addr::kSetWorldTime, reinterpret_cast<const void*>(&hk_set_time))) {
        LOG_ERROR("[world] A guest who passes time at a grace changes nothing");
        return false;
    }
    session::Part part;
    part.name = "Passing time";
    part.first = part.last = proto::kHour;
    part.message = &on_message;
    part.begin = [](session::Role, uint32_t) { g_asked.clear(), g_chosen = g_kept = kNone; };
    part.end = [] { g_asked.clear(), g_chosen = g_kept = kNone; };
    session::add_part(part);
    return true;
}

void tick() {
    g_fight = team::logic().fighter_but(steam::self()) != 0;
    if (const int choice = g_chosen.exchange(kNone); choice != kNone) tell(choice);
    if (const int choice = g_kept.exchange(kNone); choice != kNone) {
        LOG_INFO("[world] The clock stays as it is, not %s: a guest fights a boss", kNames[choice]);
        say_who_fights();
    }
    if (!g_asked.waits()) return;
    const uint64_t from = g_asked.from();
    if (const int choice = g_asked.take(game::in_game() && !game::loading(), game::now()); choice != kNone) set(choice, from);
}

}  // namespace coop::passtime
