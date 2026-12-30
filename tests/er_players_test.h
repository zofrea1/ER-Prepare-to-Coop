// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: more than six players (src\er\coop\roomlogic.h, partylist.h, partysites.inc, vicinity.h). Part of er_team_test.cpp.
// The arithmetic of the places and the bytes of the game that they go by. Not shown here: that the game's functions do what was read
// of them; `players check` and `npcs` in a running game are for that (src\er\coop\crowd.cpp).

#include "../src/er/coop/shareout.h"
#include "../src/er/coop/partylist.h"
#include "../src/er/coop/roomlogic.h"
#include "../src/er/coop/scalelogic.h"
#include "../src/er/coop/vicinity.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace players_test {

namespace pl = coop::players;
namespace party = coop::partylist;

struct Check {
    int failed = 0;
    void operator()(bool ok, const char* what) {
        if (!ok && ++failed <= 8) std::printf("[%s] ", what);
    }
};

// Horses and spirits: nobody stands in another's place, the first six where the game has them, the game's others where they were.
inline int places() {
    Check check;
    std::map<int, int> taken;
    for (int p = 0; p < pl::kMaxPlayers; ++p) {
        const int horse = pl::horse_place(p);
        check(p >= pl::kGamePlayers || horse == p, "the first six horses stand where the game has them");
        check(horse >= 0 && horse < pl::kHelpers && !taken[horse]++, "a horse's place is its own");
        check(pl::horse_of(horse) == p && pl::horse_at(horse) && !pl::spirit_at(horse), "and says whose it is");
        for (int s = 0; s < pl::kHelpersEach; ++s) {
            const int spirit = (p + 2) * pl::kHelpersEach + s;  // the game's own rule
            check(spirit < pl::kHelpers && !taken[spirit]++, "a spirit's place is its own");
            check(pl::spirit_at(spirit) && pl::horse_of(spirit) < 0, "and is known as a spirit's");
        }
    }
    for (int o = pl::kGamePlayers; o < 2 * pl::kHelpersEach; ++o) check(!taken.count(o) && !pl::spirit_at(o) && !pl::horse_at(o), "6 to 19 are the game's others'");
    check(static_cast<int>(taken.size()) == pl::kHelpers - (2 * pl::kHelpersEach - pl::kGamePlayers), "and no place is left over");
    for (int o : {-1, pl::kHelpers, 0x7FF}) check(!pl::spirit_at(o) && !pl::horse_at(o), "nobody's");
    check(pl::network_bytes(6) == 16u << 20 && pl::network_bytes(8) == 16u << 20 && pl::network_bytes(64) == 128u << 20, "the network's memory");
    return check.failed;
}

// The numbers of the players, as six games' worth of joins and leaves go on for longer than there are numbers.
inline int numbers() {
    Check check;
    std::mt19937 rng(1);
    pl::Numbers list;
    std::vector<int> in, record;
    int next = 1;
    for (int n = 0; n < 40000; ++n) {
        const bool full = in.size() >= pl::kMaxPlayers;
        if (!full && (in.size() < 2 || rng() % 2)) {
            // Somebody whose number the list has lost, and only a record has.
            if (record.empty() && rng() % 50 == 0) record.push_back(next);
            const int got = list.take(&next, [&](int x) { return std::find(record.begin(), record.end(), x) != record.end(); });
            check(got >= 1 && got < pl::Numbers::kEnd, "within the game's range");
            check(std::find(in.begin(), in.end(), got) == in.end() && std::find(record.begin(), record.end(), got) == record.end(), "nobody else's");
            in.push_back(got);
        } else {
            const size_t who = rng() % in.size();
            list.drop(in[who]);
            in.erase(in.begin() + static_cast<std::ptrdiff_t>(who));
            if (rng() % 20 == 0) record.clear();
        }
        check(list.count() == in.size(), "as many as are in");
    }
    list.clear();
    check(list.count() == 0, "empty again");
    return check.failed;
}

// The tags: the nearest six, a place kept while it is held, no change back and forth between two who are equally far.
inline int tags() {
    Check check;
    pl::Tags now;
    now.fill(pl::kNoTag);
    const auto has = [&now](uint64_t h) { return std::find(now.begin(), now.end(), h) != now.end(); };
    std::vector<pl::Other> all;
    for (int i = 0; i < 63; ++i) all.push_back({100ull + static_cast<uint64_t>(i), static_cast<float>((i + 1) * (i + 1))});
    now = pl::choose_tags(now, all);
    for (uint64_t i = 0; i < 6; ++i) check(has(100 + i), "the nearest six");
    const pl::Tags before = now;
    now = pl::choose_tags(now, all);
    check(now == before, "each keeps its place");
    all[6].squared = all[5].squared * 0.8f;  // the seventh a little nearer than the sixth
    now = pl::choose_tags(now, all);
    check(now == before, "a little nearer changes nothing");
    all[6].squared = all[5].squared * 0.5f;
    now = pl::choose_tags(now, all);
    check(has(106) && !has(105), "clearly nearer does");
    int same = 0;
    for (int i = 0; i < pl::kTags; ++i) same += now[static_cast<size_t>(i)] == before[static_cast<size_t>(i)];
    check(same == pl::kTags - 1, "and the other five stay in their places");
    const pl::Tags then = now;
    all[5].squared = all[6].squared * 0.9f;
    check(pl::choose_tags(now, all) == then, "nor back at once");
    // Fewer than six, and some who are nowhere.
    now = pl::choose_tags(now, {{100, 1}, {7, 1e12f}});
    check(has(100) && has(7) && std::count(now.begin(), now.end(), pl::kNoTag) == 4, "fewer than six");
    now = pl::choose_tags(now, {});
    check(std::count(now.begin(), now.end(), pl::kNoTag) == pl::kTags, "nobody");
    std::mt19937 rng(2);
    for (int n = 0; n < 2000; ++n) {
        for (pl::Other& o : all) o.squared = static_cast<float>(rng() % 10000);
        std::vector<pl::Other> some(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(rng() % 64));
        now = pl::choose_tags(now, some);
        std::set<uint64_t> once;
        size_t shown = 0;
        for (uint64_t h : now) {
            if (h == pl::kNoTag) continue;
            ++shown;
            check(once.insert(h).second, "nobody has two");
            check(std::find_if(some.begin(), some.end(), [h](const pl::Other& o) { return o.handle == h; }) != some.end(), "only who is there");
        }
        check(shown == std::min<size_t>(some.size(), pl::kTags), "as many as can be");
    }
    return check.failed;
}

// The party record: every place of partysites.inc has in the known game's bytes a field that moves, or a bound over six entries.
inline int party_sites() {
    Check check;
    struct Place {
        const char* name;
        int at, size;
        bool field;
    };
    const Place all[] = {
#define FIELD(name, at) {#name, at, 4, true},
#define ENTRIES(name, at, size) {#name, at, size, false},
#include "../src/er/coop/partysites.inc"
#undef FIELD
#undef ENTRIES
    };
    int versions = 0;
    std::error_code none;
    for (const auto& file : std::filesystem::directory_iterator("src/er/versions", none)) {
        if (file.path().extension() != ".txt") continue;
        ++versions;
        std::map<std::string, std::vector<uint8_t>> code;
        std::ifstream in(file.path());
        for (std::string line; std::getline(in, line);) {
            std::istringstream words(line);
            std::string name, rva, bytes;
            if (!(words >> name >> rva >> bytes)) continue;
            for (size_t i = 0; i + 1 < bytes.size(); i += 2) code[name].push_back(static_cast<uint8_t>(std::strtoul(bytes.substr(i, 2).c_str(), nullptr, 16)));
        }
        std::set<std::string> once;
        for (const Place& p : all) {
            const std::vector<uint8_t>& c = code[p.name];
            check(once.insert(p.name).second, p.name);
            check(static_cast<int>(c.size()) >= p.at + p.size, p.name);
            if (static_cast<int>(c.size()) < p.at + p.size) continue;
            int32_t v = 0;
            for (int i = 0; i < p.size; ++i) v |= c[static_cast<size_t>(p.at + i)] << 8 * i;
            if (p.field) {
                check(v >= static_cast<int>(party::kFieldsFrom) && v < static_cast<int>(party::kFieldsEnd), p.name);
                const int to = party::moved(v);
                check(to < 0 && to >= -static_cast<int>(party::kBefore) && to == v - static_cast<int>(party::kFieldsEnd), p.name);
            } else {
                if (p.size == 1) v = static_cast<int8_t>(v);
                const int from = std::string(p.name) == "kPartyEach2" ? 0x30 : 0;  // (lea r8d,[rdx-2Ah], rdx 30h)
                check(from + v == party::kGameEntries || from + v == party::kGameEntries - 1, p.name);
                check(p.size == 4 || v + party::kWide - party::kGameEntries <= 127, p.name);  // (a signed byte)
            }
        }
    }
    check(versions > 0, "src/er/versions: run it from the repository's folder");
    for (int o : {0, 8, 0xC, 0x14, 0x28, 0x147, 0x1A8}) check(party::moved(o) == o, "what does not move");
    check(party::room_for(0, 1, 0, false) && party::room_for(party::kWide - 1, 1, 0, false) && !party::room_for(party::kWide, 1, 0, false), "entries for players");
    check(party::room_for(6, 2, 4, false) && !party::room_for(6, 2, 5, false) && party::room_for(6, 2, 5, true), "entries for the game's own characters");
    check(party::kWide >= pl::kMaxPlayers + 5, "all players and five of the game's own");
    return check.failed;
}

// The hand-out of the enemies: the same bids are left as after the game's walk over every pair (er-port has compared both with the
// game's own code).
inline int share_out() {
    using namespace coop::shareout;
    Check check;
    std::mt19937 rng(3);
    ShareOut out;
    for (int run = 0; run < 3000; ++run) {
        const size_t n = 2 + rng() % (run % 20 ? 14 : 63);
        std::vector<std::vector<Bid>> bids[2];
        bids[0].resize(n);
        for (std::vector<Bid>& of : bids[0]) {
            for (size_t k = rng() % 20; k; --k) of.push_back({1, static_cast<uint32_t>(rng() % 24), static_cast<uint16_t>(rng() % 5), static_cast<uint16_t>(rng() % 10 ? 1 : 0)});
        }
        bids[1] = bids[0];
        bool ran = false;
        for (int way = 0; way < 2; ++way) {
            std::vector<Player> player(n);
            std::vector<Link> link(n + 1);
            for (size_t i = 0; i <= n; ++i) link[i].next = &link[(i + 1) % (n + 1)];
            for (size_t i = 0; i < n; ++i) {
                std::vector<Bid>& of = bids[way][i];
                player[i] = {i, 0, of.data(), of.data() + of.size()};
                link[i + 1].player = &player[i];
            }
            if (way) ran = out.run(link.data());
            else share_out_slow(link.data());
        }
        check(ran == (n > 6), "up to six it is the game's");
        for (size_t i = 0; ran && i < n; ++i) {
            for (size_t k = 0; k < bids[0][i].size(); ++k) check(bids[0][i][k].marks == bids[1][i][k].marks, "the same bids are left");
        }
    }
    return check.failed;
}

// An enemy's level in the report of its health: every number of players, and what a game of before reads.
inline int levels() {
    namespace vic = coop::vicinity;
    Check check;
    const auto before = [](uint32_t word) { return static_cast<int>(word >> 28) - 1; };  // (er-12 and older: four bits)
    for (uint32_t word : {0u, 0x1FFFFFFu, 0x1234567u}) {
        check(vic::level_in(word) == -1, "none is said in the game's own report");
        for (int level = 0; level < pl::kMaxPlayers; ++level) {
            const uint32_t said = vic::with_level(word, level);
            check(vic::level_in(said) == level && vic::without_level(said) == word, "the level, and the game's own number untouched");
            check(level > 14 || before(said) == level, "up to 15 players an older game reads the same");
        }
    }
    check(vic::level_of_count(64, 63) == 63, "64 players");
    return check.failed;
}

}  // namespace players_test
