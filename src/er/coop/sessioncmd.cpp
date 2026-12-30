// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "sessioncmd.h"

#include "aiguard.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "log.h"
#include "crypters.h"
#include "session.h"
#include "steam.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace coop::sessioncmd {

namespace {

std::mutex g_lock;
std::vector<std::string> g_waiting;

// Where an invader would come in near our own player: the game's search, then the one that asks for no boss, so many times
// each, for both draw by chance.
void invade_spots(int times) {
    game::Place own;
    if (!game::standing() || !game::own_place(&own)) {
        LOG_INFO("[cmd] invadespot: we stand nowhere");
        return;
    }
    LOG_INFO("[cmd] invadespot: we stand at %.1f, %.1f, %.1f in %s; invaders %s", own.pos[0], own.pos[1], own.pos[2],
             game::map_name(own.map).c_str(), game::invaders_may_come() ? "may come here" : "never come here");
    for (int i = 0; i < 2 * std::clamp(times, 1, 50); ++i) {
        const bool any = i % 2 != 0;
        game::Place at;
        if (game::invasion_spot(any, &at)) {
            LOG_INFO("[cmd] invadespot: %s: %.1f, %.1f, %.1f in %s, %.0f m from us", any ? "whatever the boss" : "the game's own", at.pos[0],
                     at.pos[1], at.pos[2], game::map_name(at.map).c_str(), game::metres(own, at));
        } else {
            LOG_INFO("[cmd] invadespot: %s: none", any ? "whatever the boss" : "the game's own");
        }
    }
}

void run(const std::string& line) {
    LOG_INFO("[cmd] %s", line.c_str());
    unsigned grace = 0;
    float by[3] = {};
    if (line == "session") {
        game::log_state();
        session::log_state();
        const steam::FilterCounts c = steam::filter_counts();
        LOG_INFO("[coop] Filter: %s; frames sent %llu, received %llu; dropped %llu to and %llu from players who are not in the "
                 "session, %llu links refused",
                 c.used ? "in use" : "the session library has not asked for Steam's network yet",
                 static_cast<unsigned long long>(c.sent), static_cast<unsigned long long>(c.received),
                 static_cast<unsigned long long>(c.send_dropped), static_cast<unsigned long long>(c.receive_dropped),
                 static_cast<unsigned long long>(c.refused));
    } else if (line == "coophost") {
        session::host();
    } else if (line == "coopjoin") {
        session::join();
    } else if (line == "coopinvade") {
        session::invade();
    } else if (line == "coopleave") {
        session::leave();
    } else if (line == "sessabort" || line == "sessabort game") {  // the session ends at once, whoever sends; "game": as the game alone does it
        if (line.size() > 9) crypters::as_the_game_once();
        game::abort_session();
    } else if (std::sscanf(line.c_str(), "cooptravel %u", &grace) == 1) {
        session::travel_to(grace);
    } else if (line.rfind("coopreload", 0) == 0) {
        game::Place at;
        std::sscanf(line.c_str(), "coopreload %f %f %f", &by[0], &by[1], &by[2]);
        const bool here = game::own_place(&at);
        for (int i = 0; i < 3; ++i) at.pos[i] += by[i];
        const bool went = here && game::reload_to(at);
        LOG_INFO("[cmd] coopreload: %s", went ? "the game loads" : here ? "the game did not begin it" : "we stand nowhere");
    } else if (line == "aibreak") {
        aiguard::break_one();
    } else if (line.rfind("stranger", 0) == 0) {  // "stranger #ab12": that account is no Steam friend of ours; alone: it is again
        steam::test_stranger(line.size() > 9 ? line.substr(9) : std::string());
        LOG_INFO("[cmd] stranger: %s", line.size() > 9 ? line.c_str() + 9 : "nobody");
    } else if (line.rfind("invadespot", 0) == 0) {
        invade_spots(line.size() > 10 ? std::atoi(line.c_str() + 10) : 4);
    } else {
        LOG_INFO("[cmd] not understood: %s", line.c_str());
    }
}

}  // namespace

bool remote(const char* line, char* reply, size_t size) {
    if (!FPSU_DIAGNOSTICS) return false;
    static const char* const kNames[] = {"session", "coophost", "coopjoin", "coopinvade", "coopleave", "cooptravel", "coopreload", "invadespot", "sessabort", "aibreak", "stranger"};
    const size_t length = std::strcspn(line, " ");
    for (const char* name : kNames) {
        if (std::strlen(name) != length || std::strncmp(name, line, length) != 0) continue;
        std::lock_guard<std::mutex> lock(g_lock);
        g_waiting.push_back(line);
        std::snprintf(reply, size, "%s: runs in the co-op's next tick; the answer is in the log", name);
        return true;
    }
    return false;
}

void tick() {
    if (!FPSU_DIAGNOSTICS) return;
    std::vector<std::string> now;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        now.swap(g_waiting);
    }
    for (const std::string& line : now) run(line);
}

}  // namespace coop::sessioncmd
