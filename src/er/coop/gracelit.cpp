// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "gracelit.h"

#include "../protocol.h"
#include "flagstore.h"
#include "game.h"
#include "graceplaces.h"
#include "gracetouch.h"
#include "homegraces.h"
#include "lang.h"
#include "log.h"
#include "mapscreen.h"
#include "session.h"
#include "sessionpart.h"
#include "takehome.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <vector>

namespace coop::gracelit {
namespace {

namespace proto = coop::protocol;

std::mutex g_lock;
std::vector<uint32_t> g_lit;
// Several at once are no walk through the world but a script, or a test: nobody has to read them.
constexpr size_t kAtOnce = 2;
// With more than so many players somebody lights one all the time (session.cpp has the same rule for travels).
constexpr size_t kAllTold = 8;
constexpr double kToldEvery = 15.0;
constexpr double kLookEvery = 1.0;

// The graces that were lit in a session of ours, by whomever; the main thread's.
struct Lit {
    uint32_t flag, grace;  // its mark on the map, its entity
    bool waits;            // another player lit it, and it is not lit for us yet
    bool here;             // in the session that we are in now
};
std::vector<Lit> g_all;
constexpr size_t kMost = 512;  // the game has 422
double g_look_at = 0;

// Its entity. A boss room's is in the one table, every other in the other (nobody is said to be "near" a boss room's).
uint32_t grace_of(uint32_t flag) {
    if (const homegraces::Row* const row = homegraces::row(flag)) return row->grace;
    for (const graceplaces::Row& r : graceplaces::kRows) {
        if (gracetouch::mark_on_map(r.grace) == flag) return r.grace;
    }
    return 0;
}

void keep(uint32_t flag, uint32_t grace, bool waits) {
    const auto at = std::find_if(g_all.begin(), g_all.end(), [flag](const Lit& l) { return l.flag == flag; });
    if (at != g_all.end()) {
        *at = {flag, grace, waits, true};
    } else if (g_all.size() < kMost) {
        g_all.push_back({flag, grace, waits, true});
    }
    g_look_at = 0;
}

// A load makes a guest's graces anew, as the host's were at the join; and at home nobody has touched what a visit brought. In
// another's world only what was lit in this session burns for it: all else there is as the host has it.
void let_them_burn() {
    const int visiting = flagstore::visiting();
    if (game::loading() || !game::in_game() || visiting < 0 || flagstore::persons()) return;
    for (const Lit& l : g_all) {
        bool ours = false;
        if (l.waits || (visiting > 0 && !l.here) || !flagstore::get(l.flag, &ours) || !ours) continue;
        if (gracetouch::kindle(l.grace)) LOG_INFO("[coop] Graces: %u burns in our game now", l.flag);
    }
}

void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    proto::GraceLitMsg m;
    if (type != proto::kGraceLit || size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    if (!homegraces::is_grace(m.flag)) return;
    const std::vector<session::PeerInfo> all = session::peers();
    const auto who = std::find_if(all.begin(), all.end(), [from](const session::PeerInfo& p) { return p.id == from; });
    if (who == all.end() || who->invader) return;
    bool ours = false;
    const bool known = flagstore::get(m.flag, &ours);
    const uint32_t grace = grace_of(m.flag);
    keep(m.flag, grace, !ours);
    if (!known || ours || who->char_name.empty()) return;
    static double told_at = -1000;
    const double now = game::now();
    if (all.size() > kAllTold && now - told_at < kToldEvery) return;
    told_at = now;
    const std::wstring place = mapscreen::grace_name(grace);
    std::wstring line = place.empty()          ? TR(L"{} has lit a site of grace")
                        : session::no_travel() ? TR(L"{} has lit a site of grace: {}")
                                               : TR(L"{} has lit a site of grace: {}. You can travel there from the map");
    line.replace(line.find(L"{}"), 2, who->char_name);
    if (!place.empty()) line.replace(line.rfind(L"{}"), 2, place);
    LOG_INFO("[coop] Graces: a player has lit %u, which is not lit on our map: they are named on the screen", m.flag);
    text::show(tr_line(line));
}

// The next session is another one. What waited for the end of a load is not lit any more.
void on_end() {
    g_all.erase(std::remove_if(g_all.begin(), g_all.end(), [](const Lit& l) { return l.waits; }), g_all.end());
    for (Lit& l : g_all) l.here = false;
}

}  // namespace

bool install() {
    session::Part part;
    part.name = "Lit graces";
    part.first = part.last = proto::kGraceLit;
    part.message = &on_message;
    part.end = &on_end;
    session::add_part(part);
    return true;
}

void lit(uint32_t flag) {
    if (!homegraces::is_grace(flag)) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    if (g_lit.size() < 64 && std::find(g_lit.begin(), g_lit.end(), flag) == g_lit.end()) g_lit.push_back(flag);
}

void tick() {
    for (Lit& l : g_all) {
        if (!l.waits || !takehome::lit_by_another(l.flag)) continue;
        l.waits = false;
        g_look_at = 0;
    }
    if (const double t = game::now(); t >= g_look_at) {
        g_look_at = t + kLookEvery;
        let_them_burn();
    }
    std::vector<uint32_t> now;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        now.swap(g_lit);
    }
    if (now.empty()) return;
    if (now.size() > kAtOnce) {
        LOG_INFO("[coop] Graces: %zu were lit at once: the others are not told", now.size());
        return;
    }
    for (const uint32_t flag : now) {
        // The others know: the touch said it, and its mark comes on after it; or one of them has lit it.
        if (std::any_of(g_all.begin(), g_all.end(), [flag](const Lit& l) { return l.flag == flag && l.here; })) continue;
        proto::GraceLitMsg m;
        m.h = {proto::kMagic, proto::kGraceLit};
        m.flag = flag;
        keep(flag, grace_of(flag), false);
        if (session::send(0, &m, sizeof(m))) LOG_INFO("[coop] Graces: we have lit %u: the others are told", flag);
    }
}

}  // namespace coop::gracelit
