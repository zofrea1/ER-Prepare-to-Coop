// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "late.h"

#include "../loadspeed.h"
#include "arrivals.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "log.h"
#include "peek.h"
#include "session.h"
#include "team.h"

#include <cstdio>
#include <map>
#include <string>
#include <utility>

namespace coop::late {
namespace {

constexpr uintptr_t kLoad = 0x10;      // ChrIns+: an object, +8 the step of its load, +9 the wanted one, +0Ah bit 0 switched off
constexpr uintptr_t kFiles = 0x28;     // ChrIns+: CS::ChrRes*, +40h its step (2 reads, 3 to 5 read)
constexpr uintptr_t kReasons = 0x1B0;  // ChrIns+: u32, what speaks for having it in the world (400CF0); 10h goes with its mark +20h
constexpr uintptr_t kLook = 0x62D;     // PlayerIns+: u8, the parts of its look are read

using Key = std::pair<uint64_t, Who>;
std::map<Key, Way> g_ways;
double g_ours_at = -1;                  // our last load was over
std::map<uint64_t, double> g_stood_at;  // a friend stood again, by their word

std::string whose(Who who, uint64_t id) {
    if (!id) return "our own horse";
    return team::name(id) + (who == Who::Horse ? "'s horse" : "'s character");
}

}  // namespace

void see(Who who, uint64_t id, uintptr_t chr, bool out, double now) {
    if (!coop::session::in_session()) return;  // (tick() forgets all then: it would be news in every frame of a join)
    State s;
    s.chr = chr;
    s.out = out;
    const uintptr_t load = chr ? peek::ptr_at(chr + kLoad) : 0;
    s.step = peek::value<uint8_t>(load + 8, 0);
    s.wanted = peek::value<uint8_t>(load + 9, 0);
    Way& way = g_ways[{id, who}];
    const News news = way.next(s, now);
    if (news == News::None || (news == News::Step && !FPSU_DIAGNOSTICS)) return;
    std::string after;
    if (who == Who::Player) {
        char text[96];
        const auto stood = g_stood_at.find(id);
        std::snprintf(text, sizeof(text), "; %.2f s after our last load, %.2f s after they stood", g_ours_at < 0 ? 0 : now - g_ours_at,
                      stood == g_stood_at.end() ? 0 : now - stood->second);
        after = text;
    }
    if (news == News::There) {
        LOG_INFO("[coop] On the way: %s is in our world, %.2f s after it %s%s", whose(who, id).c_str(), way.took(now),
                 who == Who::Horse ? "came" : "was made", after.c_str());
        if (who == Who::Player) arrivals::appears(id, chr);
        return;
    }
    LOG_INFO("[coop] On the way: %s is at step %d of its load (wanted: %d), its files at %d%s, for it speaks %X; %.2f s%s", whose(who, id).c_str(),
             s.step, s.wanted, peek::value<int>(peek::ptr_at(chr + kFiles) + 0x40, -1),
             who == Who::Horse ? "" : peek::value<uint8_t>(chr + kLook, 0) ? ", the look is read" : ", the look is not read",
             peek::value<uint32_t>(chr + kReasons, 0), way.took(now), after.c_str());
}

void tick() {
    if (!coop::session::in_session()) {
        g_ways.clear();
        g_stood_at.clear();
        g_ours_at = -1;
        loadspeed::need(false);
        return;
    }
    const double now = coop::game::now();
    std::map<uint64_t, double> stood;
    const auto peers = coop::session::peers();
    for (const coop::session::PeerInfo& p : peers) {
        if (!p.arrived || p.loading) continue;
        const auto it = g_stood_at.find(p.id);
        stood[p.id] = it == g_stood_at.end() ? now : it->second;
    }
    g_stood_at.swap(stood);
    // (behind the loading screen the threads are at that priority, and the characters of before go)
    if (!coop::game::in_game() || coop::game::loading()) {
        g_ways.clear();
        g_ours_at = -1;
        loadspeed::need(false);
        return;
    }
    if (g_ours_at < 0) g_ours_at = now;
    std::map<Key, Way> still;
    still[{0, Who::Horse}] = g_ways[{0, Who::Horse}];
    for (const coop::session::PeerInfo& p : peers) {
        const uintptr_t chr = coop::game::player_of(p.id);
        const uintptr_t load = chr ? peek::ptr_at(chr + kLoad) : 0;
        see(Who::Player, p.id, chr, load && (peek::value<uint8_t>(load + 0x0A, 1) & 1) == 0, now);
        for (const Who who : {Who::Player, Who::Horse}) still[{p.id, who}] = g_ways[{p.id, who}];
    }
    g_ways.swap(still);
    bool hurry = false;
    // (a horse's files stay in memory when it is sent away: what it waited for was no file, mountlogic.h)
    for (const auto& [key, way] : g_ways) hurry = hurry || (key.second == Who::Player && way.hurry(now));
    loadspeed::need(hurry);
}

}  // namespace coop::late
