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
#include <set>
#include <string>
#include <utility>

namespace coop::late {
namespace {

constexpr uintptr_t kLoad = 0x10;      // ChrIns+: an object, +8 the step of its load, +9 the wanted one, +0Ah bit 0 switched off
constexpr uintptr_t kFiles = 0x28;     // ChrIns+: CS::ChrRes*, +40h its step (2 reads, 3 to 5 read)
constexpr uintptr_t kReasons = 0x1B0;  // ChrIns+: u32, what speaks for having it in the world (400CF0); 10h goes with its mark +20h
constexpr uintptr_t kLook = 0x62D;     // PlayerIns+: u8, the parts of its look are read
constexpr uintptr_t kDrawing = 0x1C5;  // ChrIns+: u8, bit 3: it is drawn (OnEnableDraw sets it, 59D2C0)
constexpr uint8_t kDrawn = 8;

using Key = std::pair<uint64_t, Who>;
std::map<Key, Way> g_ways;
double g_ours_at = -1;                  // our last load was over
std::map<uint64_t, double> g_stood_at;  // a friend stood again, by their word
std::set<uint64_t> g_coming;            // ... on their way, seen while we stood in the world ourselves
std::set<uint64_t> g_came;              // ... and they stand since
std::map<uint64_t, Drawn> g_drawn;

std::string whose(Who who, uint64_t id) {
    if (!id) return "our own horse";
    return team::name(id) + (who == Who::Horse ? "'s horse" : "'s character");
}

bool is_drawn(uintptr_t chr) { return (peek::value<uint8_t>(chr + kDrawing, kDrawn) & kDrawn) != 0; }

// A player's character that nobody else switches on.
void draw(uint64_t id, uintptr_t chr, bool there, double now) {
    Drawn::Sight s;
    s.chr = chr;
    s.there = there;
    s.drawn = chr && is_drawn(chr);
    s.stands = g_stood_at.count(id) != 0;
    s.came = g_came.count(id) != 0;
    s.look = chr && peek::value<uint8_t>(chr + kLook, 0) != 0;
    Drawn& d = g_drawn[id];
    const bool before = d.done();
    if (!d.next(s, now)) {
        if (FPSU_DIAGNOSTICS && d.done() && !before && d.waited(now) > 0) {
            LOG_INFO("[coop] On the way: %s is drawn by the game's own event, after %.2f s", whose(Who::Player, id).c_str(), d.waited(now));
        }
        return;
    }
    const uint8_t bits = static_cast<uint8_t>(peek::value<uint8_t>(chr + kDrawing, 0) | kDrawn);
    const bool done = coop::write(chr + kDrawing, &bits, 1) && is_drawn(chr);
    LOG_INFO("[coop] On the way: %s stood here unseen, for their data came after our load: %s (%.2f s; %s)", whose(Who::Player, id).c_str(),
             done ? "drawn from now on" : "NOT DRAWN, the switch was refused", d.waited(now), s.came ? "we saw them come" : "they were here before us");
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
        if (chr && !is_drawn(chr)) after += "; not drawn yet";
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
        g_coming.clear();
        g_came.clear();
        g_drawn.clear();
        g_ours_at = -1;
        loadspeed::need(false);
        return;
    }
    const double now = coop::game::now();
    std::map<uint64_t, double> stood;
    const auto peers = coop::session::peers();
    for (const coop::session::PeerInfo& p : peers) {
        if (!p.arrived || p.loading) {
            if (g_ours_at >= 0) g_coming.insert(p.id);
            g_came.erase(p.id);
            continue;
        }
        if (g_coming.erase(p.id)) g_came.insert(p.id);
        const auto it = g_stood_at.find(p.id);
        stood[p.id] = it == g_stood_at.end() ? now : it->second;
    }
    g_stood_at.swap(stood);
    // (behind the loading screen the threads are at that priority, and the characters of before go)
    if (!coop::game::in_game() || coop::game::loading()) {
        g_ways.clear();
        g_coming.clear();
        g_came.clear();
        g_drawn.clear();
        g_ours_at = -1;
        loadspeed::need(false);
        return;
    }
    if (g_ours_at < 0) g_ours_at = now;
    std::map<Key, Way> still;
    std::map<uint64_t, Drawn> still_drawn;
    still[{0, Who::Horse}] = g_ways[{0, Who::Horse}];
    for (const coop::session::PeerInfo& p : peers) {
        const uintptr_t chr = coop::game::player_of(p.id);
        const uintptr_t load = chr ? peek::ptr_at(chr + kLoad) : 0;
        const bool out = load && (peek::value<uint8_t>(load + 0x0A, 1) & 1) == 0;
        see(Who::Player, p.id, chr, out, now);
        draw(p.id, chr, out && peek::value<uint8_t>(load + 8, 0) == 4, now);
        still_drawn[p.id] = g_drawn[p.id];
        for (const Who who : {Who::Player, Who::Horse}) still[{p.id, who}] = g_ways[{p.id, who}];
    }
    g_ways.swap(still);
    g_drawn.swap(still_drawn);
    bool hurry = false;
    // (a horse's files stay in memory when it is sent away: what it waited for was no file, mountlogic.h)
    for (const auto& [key, way] : g_ways) hurry = hurry || (key.second == Who::Player && way.hurry(now));
    loadspeed::need(hurry);
}

}  // namespace coop::late
