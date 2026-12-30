// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "visible.h"

#include "../addr.h"
#include "../loadspeed.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "mountlogic.h"
#include "peek.h"
#include "session.h"
#include "signfight.h"
#include "team.h"

#include <map>

namespace coop::visible {
namespace {

constexpr uintptr_t kFlagsAt = 0x10;  // ChrIns+: an object, +0Ah bit 0: switched off (mounts.cpp)

bool g_in = false;
std::map<uint64_t, Sight> g_sights;
coop::mounts::Curtain g_curtain;

Where where_is(const coop::session::PeerInfo& p) {
    if (!p.arrived || p.loading || p.map == -1) return Where::Unknown;
    if (coop::signfight::apart(p.id)) return Where::Nowhere;
    const uint32_t block = static_cast<uint32_t>(p.map);
    alignas(16) float to[4] = {};
    alignas(16) const float in[4] = {p.pos[0], p.pos[1], p.pos[2], 0};
    return coop::at<bool __fastcall(float*, const float*, const uint32_t*)>(addr::kBlockToWorld)(to, in, &block) ? Where::Known
                                                                                                             : Where::Nowhere;
}
Copy copy_of(uintptr_t chr) {
    const uintptr_t flags = peek::ptr_at(chr ? chr + kFlagsAt : 0);
    return {flags != 0, (peek::value<uint8_t>(flags + 0x0A, 0) & 1) != 0};
}

}  // namespace

Where where(const coop::session::PeerInfo& p) { return where_is(p); }

bool install() {
    g_in = addr::kSwitchOff.rva && addr::kBlockToWorld.rva && addr::kPlayerOf.rva;
    if (!g_in) LOG_ERROR("[coop] A teammate in a cave that is not loaded here stays standing at its door: this game version is not known");
    return g_in;
}

void tick() {
    if (!g_in) return;
    if (!coop::session::in_session()) {
        g_sights.clear();  // (the game takes their characters away, and at home we have loaded anew)
        g_curtain = {};
        return;
    }
    // A load frees the characters; what comes after it is on. The first look is when the screen opens.
    if (!g_curtain.open(coop::game::loading(), loadspeed::screen_up()) || !coop::game::in_game()) {
        for (auto& [id, s] : g_sights) s.we_load();
        return;
    }
    std::map<uint64_t, Sight> still;
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        const uintptr_t chr = coop::game::player_of(p.id);
        const Copy c = copy_of(chr);
        Sight& s = still[p.id] = g_sights[p.id];
        const Step step = s.next(where_is(p), c, coop::game::now());
        if (step == Step::None) continue;
        coop::at<void __fastcall(uintptr_t, uint8_t)>(addr::kSwitchOff)(chr, step == Step::Hide ? 1 : 0);
        LOG_INFO("[coop] %s %s (block %08X)", team::name(p.id).c_str(),
                 step == Step::Hide ? "is where nothing is loaded here: not shown" : "is where we can see them: shown again",
                 static_cast<uint32_t>(p.map));
    }
    g_sights.swap(still);
}

bool hides(uint64_t id) {
    const auto it = g_sights.find(id);
    return it != g_sights.end() && it->second.hidden();
}

}  // namespace coop::visible
