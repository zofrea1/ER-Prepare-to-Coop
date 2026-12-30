// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline: visits as another machine has played them, held against homerules.cpp. That machine runs the game's own scripts and
// talks (the port's workspace, quests/u.py) and has the owner's rule once more in its own words; quests/deeds.py writes down
// each deed of the host's story and what the guest's own world makes of it. The file is made of the game's data, so it is not
// in this repository: without it this test says so and passes. homeplay_test.exe FILE [how many differences to show]
// It fails when homerules.cpp writes home what the machine leaves (but for what shows where the dead lie: the machine has no
// such rule). What we leave and the machine writes is counted: what stood so when we came, or was done far from us.
// Built by build_flag_test.bat.
#include "../../src/er/coop/flagtable.h"
#include "../../src/er/coop/homerules.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace coop;
using homerules::By;

namespace {
using Flags = std::set<uint32_t>;
struct One {
    uint32_t flag;
    bool on;
};
bool of_the_world(uint32_t f) {  // what the two are compared in: a player's own marks are the giver's business
    const auto g = flagtable::of(f).group;
    return g != flagtable::kOwn && g != flagtable::kMachine && g != flagtable::kUnknown && g != flagtable::kPulse;
}
void set(Flags* w, const One& c) { if (c.on) w->insert(c.flag); else w->erase(c.flag); }

struct Guest : homerules::Worlds {
    Flags at_home, seen, first;
    double clock = 1000;
    std::map<uint32_t, std::string> why;
    homerules::Rules rules{this};
    bool home(uint32_t f, bool* on) override { return *on = at_home.count(f) != 0, true; }
    bool here(uint32_t f, bool* on) override { return *on = seen.count(f) != 0, true; }
    bool at_first(uint32_t f) override { return first.count(f) != 0; }
    bool place(uint32_t*) override { return false; }
    double now() override { return clock; }
    void write(uint32_t f, bool on, const std::string& w) override {
        ::set(&at_home, {f, on});
        why[f] = "written, " + w;
    }
    void leave(uint32_t f, bool, const std::string& w) override { why[f] = "left, " + w; }
    void give(uint32_t, const char*) override {}
    void light(uint32_t, const char*) override {}
};

std::vector<One> changes(std::istringstream& in) {  // up to the next sign or the end
    std::vector<One> out;
    for (std::string w; in >> w && w != "=" && w != "!";) out.push_back({static_cast<uint32_t>(std::strtoul(w.c_str(), nullptr, 10)), w.back() == '+'});
    return out;
}
Flags flags(std::istringstream& in) {
    Flags out;
    for (uint32_t f; in >> f;) out.insert(f);
    return out;
}
std::string plain(const std::string& s) {  // without its numbers, to count its like
    std::string out;
    for (char c : s) {
        if (c < '0' || c > '9') out += c;
        else if (out.empty() || out.back() != '#') out += '#';
    }
    return out;
}
}  // namespace

int main(int argc, char** argv) {
    std::ifstream file(argc > 1 ? argv[1] : "");
    if (!file) {
        std::printf("homeplay: no visits to play (quests/deeds.py writes them)\n");
        return 0;
    }
    int show = argc > 2 ? std::atoi(argv[2]) : 0;
    std::unique_ptr<Guest> g;
    std::string visit;
    int visits = 0, deeds = 0, went = 0, differ = 0, wrong = 0;
    std::map<std::string, int> kinds;
    for (std::string l; std::getline(file, l);) {
        std::istringstream in(l.substr(1));
        if (l[0] == 'V') {
            g = std::make_unique<Guest>();
            visit = l;
            ++visits;
            continue;
        }
        if (l[0] == 'H') {
            g->seen = g->first = flags(in);
            continue;
        }
        if (l[0] == 'G') {
            g->at_home = flags(in);
            g->rules.begin();
            continue;
        }
        homerules::Writer w;
        if (l[0] == 'D') {
            std::string kind;
            in >> kind >> w.id;
            w.by = kind == "t" ? By::Talk : By::Event;
        }
        const std::vector<One> did = changes(in), home = changes(in);
        Flags wanted = g->at_home;
        for (const One& c : home) set(&wanted, c);
        if (l[0] != 'D') {
            for (const One& c : did) set(&g->seen, c);
            g->at_home = wanted;
            continue;
        }
        ++deeds;
        g->why.clear();
        for (const One& c : did) {
            g->rules.others(c.flag, c.on, g->seen.count(c.flag) != 0, w);
            set(&g->seen, c);
        }
        g->rules.boundary();
        g->clock += 11;
        g->rules.look_again();
        Flags odd, compared;
        std::set_symmetric_difference(wanted.begin(), wanted.end(), g->at_home.begin(), g->at_home.end(), std::inserter(odd, odd.begin()));
        std::copy_if(odd.begin(), odd.end(), std::inserter(compared, compared.begin()), of_the_world);
        differ += !compared.empty();
        went += compared.empty() && std::any_of(home.begin(), home.end(), [](const One& c) { return of_the_world(c.flag); });
        for (uint32_t f : compared) {
            const bool on = g->at_home.count(f) != 0;
            const std::string why = g->why.count(f) ? g->why[f] : "(nothing said)";
            ++kinds[std::string(on ? "ours on" : "ours off") + ": " + plain(why)];
            const bool bad = why.rfind("written", 0) == 0 && why.find("what shows it") == std::string::npos;
            wrong += bad;
            if (show-- > 0 || (bad && wrong < 20)) std::printf("%s | %s\n   %u %s, %s\n", visit.c_str(), l.substr(0, 300).c_str(), f, on ? "on" : "off", why.c_str());
        }
        g->at_home = wanted;
    }
    std::printf("homeplay: %d visits, %d deeds, %d of them went home in both; %d differ\n", visits, deeds, went, differ);
    for (const auto& [k, n] : kinds) std::printf("   %5d  %s\n", n, k.c_str());
    if (wrong) std::printf("FAILED: %d changes went home that the machine leaves\n", wrong);
    return wrong || !deeds ? 1 : 0;
}
