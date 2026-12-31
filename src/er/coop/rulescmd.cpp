// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "rulescmd.h"

#include "fpsu_buildcfg.h"

#if FPSU_DIAGNOSTICS

#include "aimemory.h"
#include "arrivals.h"
#include "blossoms.h"
#include "deaths.h"
#include "graceitem.h"
#include "jolly.h"
#include "knell.h"
#include "log.h"
#include "mounts.h"
#include "parries.h"
#include "rests.h"
#include "rules.h"
#include "runnercmd.h"
#include "runners.h"
#include "samespot.h"
#include "scaling.h"
#include "spectate.h"
#include "team.h"
#include "unread.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace coop::rulescmd {

using namespace teamlogic;

namespace {

std::mutex g_mutex;
std::vector<std::string> g_lines;

// The stand-in: a player the logic knows and the session does not, so nothing is sent to it.
constexpr Id kMate = 1;
Status g_mate;
bool g_mate_in = false;

void mate_says(Message::Kind kind) {
    Message m;
    m.kind = kind;
    m.why = Why::Rest;
    m.status = g_mate;
    team::logic().message(kMate, m);
}

// The fight we are in or fell in, else the test's.
Fight our_fight() {
    const Fight& own = team::logic().own().fight;
    return own.on() ? own : team::test_fight().fight;
}

bool mate(const std::string& what) {
    Team& t = team::logic();
    if (what == "in") {
        if (!t.active()) {
            LOG_INFO("[cmd] team mate: no session, so there is no team");
            return true;
        }
        t.joined(kMate, false);
        g_mate = Status{};
        g_mate.phase = Phase::Standing;
        g_mate.reset = t.own().reset;
        g_mate_in = true;
        mate_says(Message::State);
        return true;
    }
    if (!g_mate_in) {
        LOG_INFO("[cmd] team mate: nobody is in (`team mate in`)");
        return true;
    }
    if (what == "out") {
        t.left(kMate);
        g_mate_in = false;
        return true;
    }
    if (what == "rest") {
        mate_says(Message::Ask);
        return true;
    }
    g_mate.reset = t.own().reset;
    if (what == "fight") {
        g_mate.phase = Phase::Standing;
        g_mate.fight = our_fight();
        if (!g_mate.fight.on()) LOG_INFO("[cmd] team mate: we are in no fight (`team bar 1`)");
    } else if (what == "stand") {
        g_mate.phase = Phase::Standing;
        g_mate.fight = Fight{};
    } else if (what == "down" || what == "ready") {
        if (!down(g_mate.phase)) ++g_mate.falls;
        g_mate.phase = what == "down" ? Phase::Fallen : Phase::Ready;
    } else if (what == "load") {
        g_mate.phase = Phase::Loading;
        g_mate.fight = Fight{};
    } else {
        return false;
    }
    mate_says(Message::State);
    return true;
}

void report() {
    for (const std::string& line : team::logic().report()) LOG_INFO("[cmd] team: %s", line.c_str());
    LOG_INFO("[cmd] team: %s", deaths::report().c_str());
    LOG_INFO("[cmd] team: %s", rests::report().c_str());
    const rules::State& s = rules::state();
    LOG_INFO("[cmd] team: session %s%s%s%s%s", s.active ? "on" : "off", s.host ? ", host" : "", s.guest ? ", guest" : "",
             s.leaving ? ", leaving" : "", s.closing ? ", closing" : "");
}

bool run(const std::vector<std::string>& w) {
    if (w.size() == 1) {
        report();
        return true;
    }
    const std::string& what = w[1];
    team::TestFight& test = team::test_fight();
    if (what == "rest" || what == "time") {
        if (!rules::together()) {
            LOG_INFO("[cmd] team: no session: a rest is the game's own");
            return true;
        }
        team::logic().want_reset(what == "rest" ? Why::Rest : Why::Time);
        return true;
    }
    if (what == "late" && w.size() == 3) {
        team::test_late(std::atof(w[2].c_str()));
        LOG_INFO("[cmd] team: no reset starts here for %s s", w[2].c_str());
        return true;
    }
    if (what == "bar" && w.size() == 3) {
        if (w[2] == "dead") {
            test.up = false;
            test.dead = true;
            return true;
        }
        const int name = std::atoi(w[2].c_str());
        if (w[2] != "off" && name <= 0) return false;
        test = team::TestFight{};
        if (name <= 0) return true;
        test.fight.boss[0] = {name, 0xFFFF0000u + static_cast<uint32_t>(name), 0xFFFFFFFE};
        test.up = true;
        return true;
    }
    if (what == "beaten") {
        test.up = false;
        test.dead = true;
        team::logic().boss_beaten();
        return true;
    }
    if (what == "mate" && w.size() == 3) return mate(w[2]);
    if (what == "go") {
        deaths::goes_on(Release::TooLong);
        deaths::reload_goes(Reload::Keep);
        return true;
    }
    return false;
}

}  // namespace

bool remote(const char* line, char* reply, size_t size) {
    const std::string first(line, std::strcspn(line, " "));
    if (first != "cooldowns" && first != "team" && first != "scale" && first != "spectate" && first != "knell" && first != "mount" &&
        first != "memory" && first != "parries" && first != "runners" && first != "parry" && first != "boss" && first != "arrivals" &&
        first != "jolly" && first != "blossom" && first != "samespot" && first != "late") {
        return false;
    }
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (g_lines.size() < 32) g_lines.emplace_back(line);
    std::snprintf(reply, size, "%s: at the next tick, the answer is in the log", line);
    return true;
}

void tick() {
    std::vector<std::string> lines;
    {
        const std::lock_guard<std::mutex> lock(g_mutex);
        lines.swap(g_lines);
    }
    if (g_mate_in && !team::logic().active()) g_mate_in = false;
    runnercmd::tick();
    for (const std::string& line : lines) {
        std::vector<std::string> w;
        for (size_t at = 0; at < line.size();) {
            const size_t end = std::min(line.find(' ', at), line.size());
            if (end > at) w.push_back(line.substr(at, end - at));
            at = end + 1;
        }
        LOG_INFO("[cmd] %s", line.c_str());
        const bool done = w[0] == "scale"      ? scaling::command(w)
                          : w[0] == "spectate" ? spectate::command(w)
                          : w[0] == "knell"    ? knell::command(w)
                          : w[0] == "mount"    ? mounts::command(w)
                          : w[0] == "memory"   ? graceitem::command(w)
                          : w[0] == "cooldowns" && w.size() == 2 && (w[1] == "0" || w[1] == "1") ? (aimemory::set_on(w[1] == "1"), true)
                          : w[0] == "runners" && w.size() == 2 && (w[1] == "0" || w[1] == "1") ? (runners::set_on(w[1] == "1"), true)
                          : w[0] == "runners" && w.size() == 3 && w[1] == "fallen" && (w[2] == "0" || w[2] == "1") ? (runners::set_fallen(w[2] == "1"), true)
                          : w[0] == "runners" && w.size() == 3 && w[1] == "often" && (w[2] == "0" || w[2] == "1") ? (runners::set_often(w[2] == "1"), true)
                          : w[0] == "runners" && w.size() == 3 && w[1] == "word" && (w[2] == "0" || w[2] == "1" || w[2] == "2") ? (runners::set_word(w[2][0] - '0'), true)
                          : w[0] == "runners" && w.size() == 3 && w[1] == "minds" && (w[2] == "0" || w[2] == "1") ? (runners::set_minds(w[2] == "1"), true)
                          : w[0] == "parries" && w.size() == 2 && (w[1] == "0" || w[1] == "1") ? (parries::set_on(w[1] == "1"), true)
                          : w[0] == "samespot" && w.size() == 2 && (w[1] == "0" || w[1] == "1") ? (samespot::set_on(w[1] == "1"), true)
                          : w[0] == "late" && w.size() == 2 ? (unread::answer_late(std::atof(w[1].c_str())), true)
                          : w[0] == "runners" || w[0] == "parry" || w[0] == "boss" ? runnercmd::command(w)
                          : w[0] == "jolly"    ? jolly::command(w)
                          : w[0] == "blossom"  ? blossoms::command(w)
                          : w[0] == "arrivals" ? w.size() == 2 && arrivals::command(w[1].c_str())
                                               : run(w);
        if (!done) LOG_INFO("[cmd] not understood (rulescmd.h lists the commands)");
    }
}

}  // namespace coop::rulescmd

#else

namespace coop::rulescmd {
bool remote(const char*, char*, size_t) { return false; }
void tick() {}
}  // namespace coop::rulescmd

#endif
