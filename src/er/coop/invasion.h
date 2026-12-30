// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: invasions as plain logic: no game, no Steam and no Windows in it. session.cpp puts it to work, and
// tests/er/session_test.cpp plays it.
//
// The host alone says who comes in, whom an invader hunts and how an invasion ends; the game's own four ways to end one are
// off in an invader's game. An invasion is a fight, as a boss's is: the invaders and the co-op players who have been near
// one of them in the last ten seconds. It has one outcome for everybody: all invaders are down, or all co-op players of the
// fight are. An invader who goes home before that has neither won nor lost. The others of the world rest and travel as ever;
// who fights a boss is safe: nobody hunts them, and they are not in this fight.
//
// An invader comes in at one of the game's own invasion spots, near a co-op player drawn by chance. Is there none, or is it
// far from everybody, they appear beside that player (the other editions' rule for such places).
//
// Finding a world is the other editions' (src/ds3/coop/session.cpp): by chance, the worlds near the invader's level more
// likely, and every world that cannot be invaded says why.

#include "../../shared/levelcap.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace coop::invasion {

constexpr float kNear = 250;             // metres: who is so near an invader is in the fight ...
constexpr double kNearFor = 10;          // ... and stays in it for so long afterwards
constexpr float kSpotMost = 150;         // metres: a spot that is farther from every co-op player is none
constexpr double kHomeAfterWin = 8;      // the invaders go home so long after they have won
constexpr double kRestSoon = 120, kRestOpen = 180;  // from here on a rest of the co-op players ends it
constexpr int kMostMoves = 3;            // how often an invader may ask for another player to hunt

enum class Outcome : uint8_t { None, Won, Repelled };  // the invaders have won; all of them are down
// What the hunted player's game has found for an invader: nothing now (a load, a death), no spot, one of the game's spots, one
// that the game itself passes over because the bosses of the region are dead.
enum class Found : uint8_t { Nothing, Beside, Spot, AnySpot };
inline const char* found_name(Found f) {
    static const char* const kNames[] = {"none", "beside them", "a spot of the game's", "a spot of the game's, whatever its boss"};
    return f <= Found::AnySpot ? kNames[static_cast<int>(f)] : "?";
}

// A foe near a grace keeps it dark, and to the game an invader is one. From the moment on when a rest ends the invasion that
// would let an invader hold a world for as long as they stay beside the grace. Then only a fight counts: blows between that
// player and an invader, the last for as long as nearness counts (kNearFor). Enemies always do.
inline bool keeps_grace_dark(bool rest_ends_it, double now, double last_blow) {
    return !rest_ends_it || now - last_blow < kNearFor;
}

// ---------------------------------------------------------------- how far
// Two places of the world in metres, where their blocks alone tell it: the same block, or two tiles of one open world.
// Below 0: only the game can say, if both are loaded there. (It says nothing about a dungeon that is not, although two
// players may be fighting in it.) A tile's name is m60_XX_ZZ_VL: tiles of 256, 512 and 1024 metres for L = 0, 1 and 2, and
// a place in it is told from its middle.
struct Spot {
    uint32_t map = 0xFFFFFFFF;
    float pos[3] = {};
};
inline float metres(const Spot& a, const Spot& b) {
    if (a.map == 0xFFFFFFFF || b.map == 0xFFFFFFFF) return -1;
    float x = a.pos[0] - b.pos[0], y = a.pos[1] - b.pos[1], z = a.pos[2] - b.pos[2];
    if (a.map != b.map) {
        const uint32_t area = a.map >> 24;
        if (area != b.map >> 24 || (area != 60 && area != 61)) return -1;
        const auto middle = [](uint32_t map, int shift) {
            const float size = static_cast<float>(1 << (map & 0xF));
            return 256 * (static_cast<float>(map >> shift & 0xFF) * size + (size - 1) / 2);
        };
        x += middle(a.map, 16) - middle(b.map, 16);
        z += middle(a.map, 8) - middle(b.map, 8);
    }
    return std::sqrt(x * x + y * y + z * z);
}

// ---------------------------------------------------------------- whom an invader may hunt
// A co-op player, as the host knows them.
struct Prey {
    uint64_t id = 0;
    int level = 0;
    bool stands = false;  // in the world and alive, no load
    bool boss = false;    // in a boss fight
    bool closed = false;  // where the game lets nobody be invaded
};

inline int top_level(const std::vector<Prey>& all) {
    int top = 0;
    for (const Prey& p : all) top = (std::max)(top, p.level);
    return top;
}

// Each of them could be invaded alone by the level limit, or is the strongest here: a friend who has just begun is not hunted
// by the invaders of a strong one.
inline std::vector<uint64_t> may_hunt(const std::vector<Prey>& all, int level, int gap) {
    const int top = top_level(all);
    std::vector<uint64_t> out;
    for (const Prey& p : all) {
        const int cap = levelcap::cap(p.level, levelcap::clamp_gap(gap));
        if (p.stands && !p.boss && !p.closed && (p.level == top || !cap || level <= cap)) out.push_back(p.id);
    }
    return out;
}
enum class Nobody { Busy, Boss, Closed };  // why there is nobody to hunt: it passes soon, a boss fight, the place
inline Nobody why_nobody(const std::vector<Prey>& all) {
    bool boss = false, closed = false;
    for (const Prey& p : all) {
        if (!p.boss && !p.stands) return Nobody::Busy;  // a load or a death: they can be hunted in a moment
        boss = boss || p.boss;
        closed = closed || p.closed;
    }
    return boss ? Nobody::Boss : closed ? Nobody::Closed : Nobody::Busy;
}

// One of them by chance; `but` only when there is no other. 0: nobody.
template <typename Random>
uint64_t choose(std::vector<uint64_t> of, uint64_t but, Random& random) {
    if (of.size() > 1) of.erase(std::remove(of.begin(), of.end(), but), of.end());
    return of.empty() ? 0 : of[std::uniform_int_distribution<size_t>(0, of.size() - 1)(random)];
}

// ---------------------------------------------------------------- the fight and its outcome
// Everybody who has arrived in the world, as the host knows them.
struct Someone {
    uint64_t id = 0;
    bool invader = false, stands = false, down = false;
    bool boss = false;  // a co-op player in a boss fight
};
struct Fighter {
    uint64_t id = 0;
    bool invader = false, fights = false, fell = false, hunted = false;
    bool operator==(const Fighter& o) const {
        return id == o.id && invader == o.invader && fights == o.fights && fell == o.fell && hunted == o.hunted;
    }
};
// How the invasion stands: the host counts, every other game has it by kInvasion.
struct View {
    bool on = false;       // an invader is here
    uint32_t number = 0;   // of this world's invasions, 0 none yet
    double seconds = 0;    // since the first invader came
    Outcome outcome = Outcome::None;
    int units = 0;         // how many have been defeated on the side that lost
    std::vector<Fighter> who;

    const Fighter* find(uint64_t id) const {
        for (const Fighter& f : who) {
            if (f.id == id) return &f;
        }
        return nullptr;
    }
    bool undecided() const { return on && outcome == Outcome::None; }
    // This co-op player neither travels nor rests now. (Who has fallen counts until it is decided, but if they stand again all
    // the same, somewhere, they are free.)
    bool holds(uint64_t id) const {
        const Fighter* f = find(id);
        return undecided() && f && !f->invader && f->fights && !f->fell;
    }
    bool rest_ends_it() const { return undecided() && seconds >= kRestOpen; }
    // This player is down in the fight, and somebody of their side still stands in it: their death waits.
    bool waits(uint64_t id) const {
        const Fighter* me = find(id);
        if (!undecided() || !me || !me->fell) return false;
        return std::any_of(who.begin(), who.end(), [&](const Fighter& f) { return f.invader == me->invader && f.fights && !f.fell; });
    }
};

class Host {
public:
    using Metres = std::function<float(uint64_t, uint64_t)>;  // below 0: far, or not known

    // Each tick. True: something has changed that the others have to know.
    bool tick(double now, const std::vector<Someone>& here, const Metres& metres) {
        const View before = view_;
        const bool invaders = std::any_of(here.begin(), here.end(), [](const Someone& s) { return s.invader; });
        if (invaders && !view_.on) {
            view_ = View{};
            view_.on = true;
            view_.number = before.number + 1;
            since_ = now;
            near_at_.clear();
            fell_.clear();
        }
        if (view_.on) {
            view_.seconds = now - since_;
            if (view_.outcome == Outcome::None) follow(now, here, metres);
            if (!invaders) {
                view_.on = false;
                if (view_.outcome == Outcome::None) decide(here, true);
            }
            list(now, here);
        }
        return before.on != view_.on || before.outcome != view_.outcome || !(before.who == view_.who);
    }
    // Who hunts whom, for the others' games.
    void hunts(uint64_t invader, uint64_t whom) { hunts_[invader] = whom; }
    const View& view() const { return view_; }

private:
    void follow(double now, const std::vector<Someone>& here, const Metres& metres) {
        for (const Someone& p : here) {
            if (p.invader) {
                if (p.down) fell_[p.id] = true;
                continue;
            }
            if (p.boss && !fell_.count(p.id)) {  // safe, and from this moment on; a death there is that fight's
                near_at_.erase(p.id);
                continue;
            }
            for (const Someone& i : here) {
                if (!i.invader || !i.stands || !p.stands) continue;
                const float m = metres(p.id, i.id);
                if (m >= 0 && m <= kNear) near_at_[p.id] = now;
            }
            if (p.down && fights(now, p.id)) fell_[p.id] = false;
        }
        decide(here, false);
        // (Who fell stays in the fight until it is decided, wherever a reload takes them.)
        for (const auto& f : fell_) {
            if (!f.second) near_at_[f.first] = now;
        }
    }
    bool fights(double now, uint64_t id) const {
        const auto at = near_at_.find(id);
        return at != near_at_.end() && now - at->second <= kNearFor;
    }
    // The invaders' fall is looked at first: who has fallen has not won. `gone`: no invader is left here.
    void decide(const std::vector<Someone>& here, bool gone) {
        int fallen = 0, defeated = 0, players = 0;
        for (const auto& f : fell_) fallen += f.second;
        bool stands = false;
        for (const Someone& s : here) {
            if (s.invader) {
                stands = stands || !fell_.count(s.id);
            } else if (fights(since_ + view_.seconds, s.id)) {
                ++players;
                defeated += static_cast<int>(fell_.count(s.id));
            }
        }
        if (fallen && !stands) {
            view_.outcome = Outcome::Repelled;
            view_.units = fallen;
        } else if (!gone && players && defeated == players) {
            view_.outcome = Outcome::Won;
            view_.units = defeated;
        }
    }
    void list(double now, const std::vector<Someone>& here) {
        const bool over = view_.outcome != Outcome::None;
        std::vector<Fighter> who;
        for (const Someone& s : here) {
            Fighter f;
            f.id = s.id;
            f.invader = s.invader;
            f.fell = fell_.count(s.id) != 0;
            f.fights = s.invader || (over ? was(s.id) : fights(now, s.id));
            for (const auto& h : hunts_) {
                f.hunted = f.hunted || (h.second == s.id && std::any_of(here.begin(), here.end(), [&](const Someone& o) { return o.id == h.first; }));
            }
            who.push_back(f);
        }
        view_.who = std::move(who);
    }
    bool was(uint64_t id) const {  // after the outcome: as it was then
        const Fighter* f = view_.find(id);
        return f && f->fights;
    }

    View view_;
    double since_ = 0;
    std::map<uint64_t, double> near_at_;  // a co-op player: when last near an invader
    std::map<uint64_t, bool> fell_;       // who has fallen in the fight; true: an invader
    std::map<uint64_t, uint64_t> hunts_;
};

// ---------------------------------------------------------------- the blocks of the map
// A block's owner runs its enemies for everybody and tells whoever loads it what has happened there. The game makes the first
// player who loads it the owner, an invader too, until they unload it; then the next in its list. With us an invader keeps a
// block only while no co-op player has it.
constexpr double kBlockSettles = 5;  // seconds: by then who has loaded a block has heard from its owner how it stands
struct Held {
    uint32_t block = 0;
    std::vector<uint64_t> loaded_by;  // in the game's own order
};
class Blocks {
public:
    // Once a second: `held`, all blocks that invaders own; `stands(id)`, a co-op player in the world who loads nothing. Which
    // blocks go to whom now.
    template <typename Stands>
    std::vector<std::pair<uint32_t, uint64_t>> pass_on(double now, const std::vector<Held>& held, Stands&& stands) {
        std::vector<std::pair<uint32_t, uint64_t>> out;
        std::map<std::pair<uint32_t, uint64_t>, double> since;
        for (const Held& h : held) {
            bool given = false;
            for (uint64_t id : h.loaded_by) {
                if (!stands(id)) continue;
                const auto was = since_.find({h.block, id});
                const double at = was == since_.end() ? now : was->second;
                since[{h.block, id}] = at;
                if (!given && now - at >= kBlockSettles) {
                    out.push_back({h.block, id});
                    given = true;
                }
            }
        }
        since_ = std::move(since);
        return out;
    }

private:
    std::map<std::pair<uint32_t, uint64_t>, double> since_;  // a block of an invader's, and who else has had it so long
};

// ---------------------------------------------------------------- the worlds a search has found
constexpr double kPassOver = 30;     // the world just invaded is passed over so long, while there is another
constexpr double kFingersPull = 2.5;
constexpr double kFreePull = 0.5;     // a free play world: always there and never closed, so the others come first
// Within the invader's reach, from 10 percent below their level to 10 percent and 20 levels above, a world is kLevelPull
// times as likely as one far from it; outside it the pull fades.
constexpr double kLevelPull = 8.0, kLevelUnknown = 2.5, kLevelFade = 10.0;

inline std::vector<int> read_levels(const std::string& s) {
    std::vector<int> out;
    for (const char* p = s.c_str(); *p && out.size() < 16;) {
        char* end = nullptr;
        const long v = std::strtol(p, &end, 10);
        if (end == p) break;
        if (v > 0 && v < 1000) out.push_back(static_cast<int>(v));
        p = *end == ',' ? end + 1 : end;
    }
    return out;
}

struct World {
    uint64_t lobby = 0;
    std::vector<int> levels;
    int gap = levelcap::kGapLeast;
    bool fingers = false;
    bool free = false;  // a free play world
    int cap() const { return levels.empty() ? 0 : levelcap::cap(*std::max_element(levels.begin(), levels.end()), gap); }  // 0: no limit
};
inline double weight(const World& w, int level) {
    double pull = kLevelUnknown;
    if (!w.levels.empty() && level > 0) {
        const double low = level * 0.9, high = level * 1.1 + 20;
        double off = 1e9;
        for (int v : w.levels) off = (std::min)(off, v < low ? low - v : v > high ? v - high : 0.0);
        pull = 1 + (kLevelPull - 1) * std::exp(-off / (std::max)(kLevelFade, level * 0.1));
    }
    return pull * (w.fingers ? kFingersPull : 1) * (w.free ? kFreePull : 1);
}
// The order in which they are tried: each next one by chance, by its weight among those left.
template <typename Random>
std::vector<uint64_t> in_order(std::vector<World> worlds, int level, Random& random) {
    std::vector<uint64_t> out;
    while (!worlds.empty()) {
        double all = 0;
        for (const World& w : worlds) all += weight(w, level);
        double r = std::uniform_real_distribution<double>(0, all)(random);
        size_t i = 0;
        while (i + 1 < worlds.size() && r >= weight(worlds[i], level)) r -= weight(worlds[i++], level);
        out.push_back(worlds[i].lobby);
        worlds.erase(worlds.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return out;
}

// Why none of them could be invaded, for the lines the player reads (refusals.h).
struct Refused {
    int cooldown = 0, boss = 0, full = 0, busy = 0, closed = 0, level = 0;
    double open_in = 0;  // seconds until the first of those on cooldown opens
    int cap = 0;         // the highest level the most lenient of those takes
    int all() const { return cooldown + boss + full + busy + closed + level; }
    void add_cooldown(double seconds) {
        open_in = cooldown++ ? (std::min)(open_in, seconds) : seconds;
    }
    void add_level(int highest) {
        ++level;
        cap = (std::max)(cap, highest);
    }
};

}  // namespace coop::invasion
