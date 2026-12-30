// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "leaving.h"

#include <algorithm>
#include <cstdint>

#include "game.h"
#include "loadwaits.h"
#include "log.h"
#include "peek.h"
#include "steam.h"
#include "team.h"

namespace coop::leaving {
namespace {

using peek::value;

static_assert(kIn == game::kProtocolIn && kTrip == game::kProtocolTrip);

// MoveMapStep: the step that runs, how far the old world is on its way out, and "run in this one frame all the same".
constexpr uintptr_t kStep = 0x48, kLeaving = 0x12A, kThisFrame = 0x349;
constexpr uintptr_t kProtocol = 0x10;                        // CSSessionManager
constexpr uintptr_t kReloadAsked = 0x10, kAtGrace = 0xB5E;   // GameMan; the second: the load goes to the last grace
constexpr uintptr_t kResetStep = 0x1E524;                    // WorldChrMan: a rest's reset
constexpr int kResetHolds = 2;                               // ... the world stands still at this step of it

bool g_in = false;
Choice g_choice;
Clock g_clock;
Theirs g_theirs;
bool g_chosen = false, g_stake = false, g_went_on = false, g_they_wait = false;

template <typename T>
bool put(uintptr_t at, T v) {
    return coop::write(at, &v, sizeof(v));
}

bool others_here() {
    const auto members = game::session_members();
    return std::any_of(members.begin(), members.end(), [](const game::SessionMember& m) { return m.id && m.id != steam::self(); });
}

}  // namespace

bool install() {
    for (const addr::Site* s : {&addr::kLeavingStep, &addr::kRunThisFrame}) {
        if (addr::matches(*s)) continue;
        LOG_ERROR("[load] The game's code at %s is not what is expected: whoever chooses between a stake and the last grace holds up "
                  "the others", s->name);
        return false;
    }
    return g_in = true;
}

void tick() {
    if (!g_in) return;
    const uintptr_t g = peek::global(addr::kGameMan), step = loadwaits::map_step();
    Now n;
    // (The step's object is there while its world stands, and it is the one that takes the order back.)
    n.asked = g && step && value<uint8_t>(g + kReloadAsked, 0) != 0 && value<int>(step + kStep, -1) == loadwaits::kPlaying;
    n.step = n.asked ? value<uint8_t>(step + kLeaving, Stands) : Stands;
    n.trip = game::on_trip();
    n.anew = team::logic().anew();
    n.protocol = game::protocol_state();
    if (n.asked && choosing(n.step)) {
        const uintptr_t world = peek::global(addr::kWorldChrMan);
        n.others = others_here();
        n.held_up = game::scene_plays() || value<int>(world ? world + kResetStep : 0, 0) == kResetHolds;
    }
    const bool was = g_choice.held();
    const double t = game::now();
    const Do d = g_choice.frame(n, t);
    if (d.answers >= 0) put<uint8_t>(coop::va(addr::kAnswersBlocks), static_cast<uint8_t>(d.answers));
    if (d.protocol >= 0) {
        if (const uintptr_t s = peek::global(addr::kCSSessionManager)) put<int>(s + kProtocol, d.protocol);
    }
    if (d.run) put<uint8_t>(step + kThisFrame, 1);
    g_went_on = d.noted_anew;
    if (g_choice.held() && !was) {
        LOG_INFO("[load] We may choose between a stake and the last grace: until then we lie here, and the world goes on for the others");
    }

    const bool they_wait = g_choice.chooses() && n.anew && n.others;
    if (they_wait && !g_they_wait) {
        LOG_INFO("[load] We may choose between a stake and the last grace. This world begins anew, so nobody is told how it was: the "
                 "others' loads near here wait for our choice");
    }
    g_they_wait = they_wait;
    const bool waited = g_theirs.on();
    g_theirs.frame(n.trip, loadwaits::for_answers(), team::logic().somebody_chooses(), t);
    if (g_theirs.on() != waited) {
        LOG_INFO("[load] %s (%.1f s)", waited ? "They have chosen, or our load needs them no more"
                                             : "Our load waits for somebody who still chooses where to rise", g_theirs.took());
    }

    const bool gone = g_clock.frame(n, t);
    if (g_clock.chosen() && !g_chosen) g_stake = value<uint8_t>(g + kAtGrace, 1) == 0;
    g_chosen = g_clock.chosen();
    if (gone) LOG_INFO("[load] The old world was left after %s", g_clock.line(g_stake).c_str());
}

bool held() { return g_choice.held(); }
bool chooses() { return g_choice.chooses(); }
bool world_goes_on() { return g_choice.goes_on(); }
bool waits_for_theirs() { return g_theirs.on(); }
bool world_went_on() { return g_went_on; }
double choice_took() { return g_choice.took() + g_theirs.took(); }

}  // namespace coop::leaving
