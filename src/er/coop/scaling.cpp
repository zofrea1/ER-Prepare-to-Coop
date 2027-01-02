// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "scaling.h"

#include "../addr.h"
#include "../protocol.h"
#include "deaths.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "signfight.h"
#include "storyfoes.h"
#include "team.h"
#include "vicinity.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <iterator>
#include <vector>
#include <unordered_map>

namespace coop::scaling {

using namespace scalelogic;
using coop::session::Role;
namespace proto = coop::protocol;

namespace {

// ---------------------------------------------------------------- state
enum class Mode {
    Game,  // the game's own correction, as without Prepare to Co-op
    None,  // no correction at all
    Ours,
};
std::atomic<Mode> g_mode{Mode::Ours};
std::atomic<Role> g_role{Role::None};
std::atomic<int> g_test{0};   // so many players, whoever is there (0: off)
std::atomic<int> g_level{0};  // co-op players besides one, in force: for every enemy, or with g_near the most there is
std::atomic<bool> g_near{false};       // VicinityScaling, in force
std::atomic<bool> g_test_near{false};  // `scale players N near`
std::atomic<int> g_apart{0};  // co-op players who are in a person's world (signfight.h) and we are not, or the other way round

const char* name_of(Mode m) {
    return m == Mode::Game ? "the game's own" : m == Mode::None ? "none" : "Prepare to Co-op's";
}

// The enemies loaded now are those of a session's world: from the first enemy of a guest's arrival on, which comes long
// before the guest stands there.
bool visits(Role r) { return r == Role::Guest || r == Role::Invader; }
bool shared_world() {
    const Role role = g_role;
    if (role == Role::Host) return true;
    return visits(role) && (rules::state().active || game::protocol_state() >= game::kProtocolArrival);
}
bool ours() { return g_mode != Mode::Game && (shared_world() || (g_test > 0 && g_role == Role::None)); }

// ---------------------------------------------------------------- the rows
// SP_EFFECT_PARAM_ST in 2.7.2.0: the fields that the game's correction rows set (7800 ... 7882), and what is said below. Their
// places were found by holding the raw rows against the decoded table.
constexpr size_t kRowSize = 0x390;
constexpr int kHealthRate = 0x10;                                          // maxHpRate
// regist{Poizon,Disease,Blood,Curse,Freeze,Sleep,Madness}: what fills a gauge. The game's rows leave the blight (Curse) alone.
constexpr int kGaugeRates[] = {0x108, 0x10C, 0x110, 0x114, 0x2B4, 0x340, 0x344};
constexpr int kDamageRates[] = {0x48, 0x4C, 0x50, 0x54, 0x1E0};            // {physics,magic,fire,thunder,dark}AttackPowerRate
constexpr int kPoiseRate = 0x25C;                                          // saReceiveDamageRate
// {slash,blow,thrust,neutral,magic,fire,thunder,dark}DamageCutRate: every hit on the character is multiplied by them (4F6290,
// for the hit calculation 4478F0). The game's correction rows leave them at 1.
constexpr int kTakenRates[] = {0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x1D0};
constexpr int kCategory = 0x13E, kStateInfo = 0x156;
constexpr uint16_t kState = 0x11A;  // the stateInfo and ...
constexpr int16_t kSort = 140;      // ... the spCategory of those rows, and of nothing else: one of them at a time is on

using Row = uint8_t[kRowSize];

std::mutex g_lock;  // the rows and the settings in them (the hooks run in the game's own steps)
alignas(16) Row g_template;
bool g_have_template = false;
// Two sets, so that a changed setting gives every enemy another row: that is how a round sees that it has to follow.
alignas(16) Row g_rows[2][kKinds][kLevels];
int g_set = 0;
Settings g_in_force;
// The rows of the bosses whose health is held: each for one own health.
struct Held {
    int set = -1, level = 0, own = 0;
    Kind kind = Enemy;
};
constexpr int kHeld = 256;  // (a boss takes another one for each player who joins its fight)
Held g_held[kHeld];
alignas(16) Row g_held_rows[kHeld];

void put(uint8_t* row, int at, float v) { std::memcpy(row + at, &v, sizeof(v)); }

// `gauges`: a held boss's status gauges are filled as if its health were not held.
void fill(uint8_t* r, const Rates& rate, float gauges) {
    std::memcpy(r, g_template, kRowSize);
    put(r, kHealthRate, rate.health);
    for (int at : kGaugeRates) put(r, at, gauges);
    for (int at : kDamageRates) put(r, at, rate.damage);
    for (int at : kTakenRates) put(r, at, rate.taken);
    put(r, kPoiseRate, rate.poise);
}
void build(int set, const Settings& s) {
    for (int kind = 0; kind < kKinds; ++kind) {
        for (int level = 0; level < kLevels; ++level) {
            const Rates rate = rates(s, kind, level);
            fill(g_rows[set][kind][level], rate, rate.health);
        }
    }
    for (Held& h : g_held) {  // (no enemy has one of this set any more)
        if (h.set == set) h.set = -1;
    }
}

// The game's own row, seen on the first enemy: ours are copies of it.
bool learn(uintptr_t row) {
    uint8_t copy[kRowSize];
    if (!coop::read(row, copy, sizeof(copy))) return false;
    int16_t sort;
    uint16_t state;
    std::memcpy(&sort, copy + kCategory, 2);
    std::memcpy(&state, copy + kStateInfo, 2);
    if (sort != kSort || state != kState) return false;
    const std::lock_guard<std::mutex> lock(g_lock);
    std::memcpy(g_template, copy, kRowSize);
    build(g_set, g_in_force);
    g_have_template = true;
    return true;
}
uintptr_t row_for(Kind kind, int level) {
    const std::lock_guard<std::mutex> lock(g_lock);
    return g_have_template ? reinterpret_cast<uintptr_t>(g_rows[g_set][kind][level]) : 0;
}
// The row for a boss with `own` most health, 0 when it needs none, or when there is no room for one more.
uintptr_t held_row_for(Kind kind, int level, int own) {
    const std::lock_guard<std::mutex> lock(g_lock);
    Rates rate = rates(g_in_force, kind, level);
    const float gauges = rate.health;
    if (!g_have_template || !held(&rate, own)) return 0;
    int room = -1;
    for (int i = 0; i < kHeld; ++i) {
        const Held& h = g_held[i];
        if (h.set == g_set && h.kind == kind && h.level == level && h.own == own) return reinterpret_cast<uintptr_t>(g_held_rows[i]);
        if (h.set < 0 && room < 0) room = i;
    }
    if (room < 0) return 0;
    g_held[room] = {g_set, level, own, kind};
    fill(g_held_rows[room], rate, gauges);
    return reinterpret_cast<uintptr_t>(g_held_rows[room]);
}
// Is this the row of a held boss of ours, and has it the health of one?
bool is_held(uintptr_t row, Kind kind, int level, int most) {
    const uintptr_t first = reinterpret_cast<uintptr_t>(g_held_rows);
    if (row < first || row >= first + sizeof(g_held_rows)) return false;
    const std::lock_guard<std::mutex> lock(g_lock);
    const Held& h = g_held[(row - first) / kRowSize];
    return h.set == g_set && h.kind == kind && h.level == level && most >= held_least(h.own);
}
bool is_ours(uintptr_t row) {
    const auto in = [row](const void* first, size_t size) {
        return row >= reinterpret_cast<uintptr_t>(first) && row < reinterpret_cast<uintptr_t>(first) + size;
    };
    return in(g_rows, sizeof(g_rows)) || in(g_held_rows, sizeof(g_held_rows));
}
// The level that one of our rows stands for.
int level_of_row(uintptr_t row) {
    const uintptr_t first = reinterpret_cast<uintptr_t>(g_rows), held_first = reinterpret_cast<uintptr_t>(g_held_rows);
    if (row >= first && row < first + sizeof(g_rows)) return static_cast<int>((row - first) / kRowSize % kLevels);
    if (row < held_first || row >= held_first + sizeof(g_held_rows)) return 0;
    const std::lock_guard<std::mutex> lock(g_lock);
    return g_held[(row - held_first) / kRowSize].level;
}

// ---------------------------------------------------------------- an enemy
// [chr+178h] CS::SpecialEffect: +8 the first node {row*, int row number, ... +30h next, +44h seconds left, 0: it ends}.
struct Node {
    uintptr_t at = 0, row = 0;
};
Node find(uintptr_t chr) {
    const uintptr_t effects = peek::ptr_at(chr + 0x178);
    uintptr_t node = effects ? peek::ptr_at(effects + 8) : 0;
    for (int i = 0; node && i < 512; ++i, node = peek::ptr_at(node + 0x30)) {
        const uintptr_t row = peek::ptr_at(node);
        if (row && peek::value<uint16_t>(row + kStateInfo, 0) == kState && peek::value<uint32_t>(node + 0x44, 0) != 0) {
            return {node, row};
        }
    }
    return {};
}
void point_at(const Node& n, uintptr_t row) { *coop::ptr<uintptr_t>(n.at) = row; }

// Its row of NpcParam, by the character's own answer (vt+178h: {row*, int row number}): an enemy keeps it at another place
// than one that is built like a player. -1: none.
int npc_param(uintptr_t chr) {
    const uintptr_t table = peek::ptr_at(chr), get = table ? peek::ptr_at(table + 0x178) : 0;
    const uintptr_t param = get ? reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(get)(chr) : 0;
    return peek::ptr_at(param) ? peek::value<int32_t>(param + 8, -1) : -1;
}
// The level an enemy has in this game now.
int level_of(uintptr_t chr) {
    const Node n = find(chr);
    return n.at ? level_of_row(n.row) : 0;
}

uintptr_t data_of(uintptr_t chr) {
    const uintptr_t modules = peek::ptr_at(chr + 0x190);
    return modules ? peek::ptr_at(modules) : 0;
}
void count_health(uintptr_t data, bool grow) {
    coop::at<void __fastcall(uintptr_t, bool)>(addr::kCountHealth)(data, grow);
}
void set_health(uintptr_t data, int health) {
    coop::at<void __fastcall(uintptr_t, int, bool, float, float, bool)>(addr::kSetHp)(data, health, false, 0.0f, 1.0f, true);
}

// The character's sums follow its effects at once, as the game does it after its own correction.
void count_effects(uintptr_t chr) { coop::at<void __fastcall(uintptr_t, float)>(addr::kCountEffects)(chr, 0.0f); }
// Its most health with a neutral row in the place of ours: what it is by itself in this world. `n` is left neutral.
int own_most(uintptr_t chr, uintptr_t data, const Node& n) {
    point_at(n, row_for(Enemy, 0));
    count_health(data, false);
    return peek::max_health(chr, 0);
}
// The health keeps its share of the most it can be, where the game would add the difference (and make a wounded boss
// healthier). Then ours is in force: `row`, or for a boss with more health than the game can count the one that holds it.
void count_again(uintptr_t chr, const Node& n, uintptr_t row, Kind kind, int level, int health, int most) {
    const uintptr_t data = data_of(chr);
    point_at(n, row);
    if (!data) return;
    count_effects(chr);
    count_health(data, true);
    if (peek::max_health(chr, 0) > kMostHealth + kRounding) {
        const int own = own_most(chr, data, n);
        const uintptr_t held_at = held_row_for(kind, level, own);
        point_at(n, held_at ? held_at : row);
        count_effects(chr);
        count_health(data, true);
        const float rate = rates(g_in_force, kind, level).health;
        LOG_INFO("[coop] Scaling: a boss (param %d) should have %.0f health, more than the game can count: it has %d%s",
                 npc_param(chr), static_cast<double>(own) * rate, peek::max_health(chr, 0),
                 held_at ? " and takes less damage in the same measure" : " (there is no room for its row)");
    }
    const int want = share(health, most, peek::max_health(chr, most));
    if (want != peek::health(chr, want)) set_health(data, want);
}

void end_correction(uintptr_t chr) {
    const uintptr_t effects = peek::ptr_at(chr + 0x178);
    if (effects) coop::at<void __fastcall(uintptr_t, uint16_t)>(addr::kEndEffectsOf)(effects, kState);
}
// Ours no longer: the enemy is as strong as it is by itself, and the effect ends.
void release(uintptr_t chr) {
    const Node n = find(chr);
    if (!n.at || !is_ours(n.row)) return;
    const int health = peek::health(chr, 0), most = peek::max_health(chr, 0);
    if (health > 0) {
        count_again(chr, n, row_for(Enemy, 0), Enemy, 0, health, most);
    } else {
        point_at(n, row_for(Enemy, 0));
    }
    end_correction(chr);
}

// The owner of an enemy reports its health when it differs from what it reported last (packet 70, 50DE10), and the others
// take the number as it is. A guest that had not yet followed a change when the new number came has cut it to the old most
// health. So the owner says it again a little later: the number it said last is made to differ.
void report_again(uintptr_t chr) {
    const uintptr_t man = peek::global(addr::kWorldChrMan), sync = man ? peek::ptr_at(man + 0x1E5E0) : 0;
    uint64_t handle = 0;
    if (!sync || !coop::read(chr + 0x70, &handle)) return;
    const uintptr_t last = coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kHealthSlot)(sync, &handle);
    if (last) *coop::ptr<uint32_t>(last) ^= 1;
}

// ---------------------------------------------------------------- for how many players
// The players who count, with their last places. The tick writes them, the hooks read them.
struct Player {
    uint64_t id = 0;  // 0: we, without a session
    bool self = false, here = false;
    vicinity::Trail trail;
    uintptr_t foes[3] = {};              // the bosses they fight, as they are loaded here
    std::vector<vicinity::Point> places; // the trail in our world's own measure, for this frame
};
std::mutex g_near_lock;
std::vector<Player> g_players;
uint32_t g_frame = 0, g_places_of = 0xFFFFFFFF;  // which frame `places` are of
vicinity::Point g_anchor;                        // ... and where their first one was

bool point_of(const vicinity::Spot& s, vicinity::Point* out) {
    alignas(16) float to[4] = {}, in[4] = {s.pos[0], s.pos[1], s.pos[2], 1};
    if (s.map == 0xFFFFFFFF ||
        !coop::at<bool __fastcall(float*, const float*, const uint32_t*)>(addr::kBlockToWorld)(to, in, &s.map)) {
        return false;  // (a dungeon that is not loaded here: its player is near nothing that we have)
    }
    *out = {to[0], to[1], to[2]};
    return true;
}
// The game moves its world's origin with the player, so the places hold for a frame, and only while the first of them is
// still where it was.
void measure_places() {
    vicinity::Point first;
    bool any = false;
    for (const Player& p : g_players) {
        for (const auto& step : p.trail.steps()) {
            if ((any = point_of(step.spot, &first))) break;
        }
        if (any) break;
    }
    if (g_places_of == g_frame && first.x == g_anchor.x && first.y == g_anchor.y && first.z == g_anchor.z) return;
    g_places_of = g_frame;
    g_anchor = first;
    for (Player& p : g_players) {
        p.places.clear();
        for (const auto& step : p.trail.steps()) {
            vicinity::Point at;
            if (point_of(step.spot, &at)) p.places.push_back(at);
        }
    }
}
int level_by_rule(uintptr_t chr, Kind kind) {
    const int level = vicinity::level_without(g_level, g_test > 0 ? 0 : g_apart.load());
    if (!g_near || !level) return level;
    if (!peek::ptr_at(chr + 0x58)) return 0;  // (it stands nowhere yet: the next round knows)
    alignas(16) float p[4] = {};  // (the game writes all four at once)
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(chr, p);
    const std::lock_guard<std::mutex> lock(g_near_lock);
    measure_places();
    const bool one_fight = game::persons_world();
    int count = 0;
    bool us = false;
    for (const Player& one : g_players) {
        const bool here = one_fight || std::count(std::begin(one.foes), std::end(one.foes), chr) ||
                          vicinity::near_any(one.places, {p[0], p[1], p[2]}, vicinity::kNear[kind]);
        count += here;
        us |= here && one.self;
    }
    if (us && g_test > 0) count += std::max(0, g_test - static_cast<int>(g_players.size()));  // (they stand where we do)
    return vicinity::level_of_count(count, level);
}

// A player's own helper, by its place among the characters (4DC6B0): ten for each player, in a set of their own. It has that
// from its first moment, before its team is known.
bool spirit(uintptr_t chr) {
    const uintptr_t man = peek::global(addr::kWorldChrMan), sets = man ? peek::ptr_at(man + 0x10D90) : 0;
    const uint32_t selector = peek::value<uint32_t>(chr + 0x74, 0xFFFFFFFF);
    const int first = peek::value<int32_t>(sets ? sets + 0x140 : 0, -1);
    const uint32_t index = selector & 0x7FF;
    return first >= 0 && selector != 0xFFFFFFFF && (selector >> 11 & 0xFF) == static_cast<uint32_t>(first + 2) && index >= 0x14 && index <= 0x4F;
}
// A friend of the players' team, by the game's own table (what the first is to the second) and by the character's own team,
// whatever has bewitched it for a while. In the world of one of the story's people the players are the intruders, in a team of
// that kind, and their opponents are in the team that is the players' elsewhere: there our own team says who is a friend.
bool helper(uintptr_t chr) {
    static constexpr int kTeams = 79, kPlayers = 1;
    const int team = peek::value<uint8_t>(chr + 0x6C, 0);
    if (spirit(chr)) return true;
    const int players = game::persons_world() ? peek::value<uint8_t>(peek::player() + 0x6C, kTeams) : kPlayers;
    if (team >= kTeams || players >= kTeams) return false;
    const auto relation = [](int one, int other) {
        return peek::ptr_at(peek::ptr_at(coop::va(addr::kTeamRelations) + static_cast<uintptr_t>(one * kTeams + other) * 8));
    };
    return vicinity::stands_by_us(relation(players, players), relation(players, team), relation(kPlayers, kPlayers));
}

// The upper half of an enemy's health slot: the level that came with its health, or that goes out with it.
uint32_t* word_of(uintptr_t man, uint64_t handle) {
    const uintptr_t sync = man ? peek::ptr_at(man + 0x1E5E0) : 0;
    const uintptr_t slot = sync ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kHealthSlot)(sync, &handle) : 0;
    return slot ? coop::ptr<uint32_t>(slot + 4) : nullptr;
}
// Whether our game decides this character's health.
bool mine(uintptr_t chr) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    uint64_t handle = 0;
    if (!man || !coop::read(chr + 0x70, &handle)) return true;
    return coop::at<bool __fastcall(uintptr_t, uint64_t*)>(addr::kIsMyAuthority)(man, &handle);  // (the handle is gone after it)
}
int said_of(uintptr_t chr) {
    uint64_t handle = 0;
    if (!coop::read(chr + 0x70, &handle)) return -1;
    const uint32_t* const word = word_of(peek::global(addr::kWorldChrMan), handle);
    return word ? vicinity::level_in(*word) : -1;
}
int level_for(uintptr_t chr, Kind kind) {
    if (!shared_world()) return vicinity::level_for(true, -1, helper(chr), level_by_rule(chr, kind));
    const bool own = mine(chr);
    const int said = own ? -1 : std::min(said_of(chr), kLevels - 1);
    return vicinity::level_for(own, said, helper(chr), said >= 0 ? 0 : level_by_rule(chr, kind));
}

// ---------------------------------------------------------------- the rounds
// The game goes over all enemies when the number of players it noted last (WorldChrMan+1E618h) is not today's (50FAA0,
// each frame). No number of players is -1. An enemy that is right already costs a look at its effects.
constexpr double kEach = 1.0;
double g_round_at = 0;
double g_again_at[2] = {0, 0};  // when the owners report once more, 0: no
std::atomic<bool> g_again{false};
std::atomic<int> g_followed{0}, g_fallen{0};  // in this round
std::atomic<int> g_told_lines{0};
std::atomic<int> g_for[kLevels];  // in this round: the living enemies of each level
bool g_announce = false, g_was_on = false, g_was_near = false;
std::string g_told_for;           // the last line about them, and when
double g_told_for_at = 0;

// Diagnostics: what the next round writes to the log.
struct Look {
    std::atomic<bool> list{false}, check{false};
    float metres = 0;
    int shown = 0, seen = 0, wrong = 0;
} g_look;

int32_t* round_mark() {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? coop::ptr<int32_t>(man + 0x1E618) : nullptr;
}
void ask_round() {
    for (auto& n : g_for) n = 0;
    if (int32_t* mark = round_mark()) *mark = -1;
    g_round_at = game::now();
}
bool round_waits() {
    const int32_t* mark = round_mark();
    return mark && *mark == -1;
}

// `scale list`, `scale check`. The check: the enemy's most health with a neutral row in the place of ours, and then with
// ours again: is it what the settings say?
void look_at(uintptr_t chr, const Node& n, Kind kind, int correction) {
    const int health = peek::health(chr, 0), most = peek::max_health(chr, 0);
    if (g_look.list) {
        const float away = peek::metres_between(chr, peek::player());
        if ((g_look.metres <= 0 || (away >= 0 && away <= g_look.metres)) && g_look.shown < 60) {
            ++g_look.shown;
            LOG_INFO("[cmd] scale: %s, param %d, row %d, team %d, %.0f m: health %d of %d, takes x%.2f; for %d player(s), %s%s",
                     kind == Boss ? "boss" : kind == Person ? "person" : "enemy", npc_param(chr), correction, peek::value<uint8_t>(chr + 0x6C, 0), away, health,
                     most, n.at ? peek::value<float>(n.row + kTakenRates[0], 1) : 1, n.at ? level_of_row(n.row) + 1 : 1,
                     !shared_world() || mine(chr) ? "we decide" : "another game decides",
                     !n.at ? "; no correction" : is_ours(n.row) ? "" : "; the game's correction");
        }
    }
    const uintptr_t data = data_of(chr);
    if (!g_look.check || health <= 0 || !n.at || !is_ours(n.row) || !data) return;
    const int own = own_most(chr, data, n);
    point_at(n, n.row);
    count_health(data, false);
    const int now = peek::max_health(chr, 0);
    if (peek::health(chr, 0) != health) set_health(data, health);
    // What counts: how much it can take, the held health and the lowered damage together.
    const float rate = rates(g_in_force, kind, level_of_row(n.row)).health, taken = peek::value<float>(n.row + kTakenRates[0], 0);
    const float wanted = static_cast<float>(own) * rate;
    ++g_look.seen;
    if (now != most || now > kMostHealth + kRounding || taken <= 0 || std::abs(static_cast<float>(now) / taken - wanted) > (rate + 1) * 2) {
        ++g_look.wrong;
        LOG_ERROR("[cmd] scale: WRONG: param %d, row %d: %d by itself, x%.2f, but %d and takes x%.2f (before the check %d)",
                  npc_param(chr), correction, own, rate, now, taken, most);
    }
}

// ---------------------------------------------------------------- the hooks
struct RowRef {
    int32_t id = -1;
    uint32_t pad = 0;
    uintptr_t row = 0;  // MULTI_PLAY_CORRECTION_PARAM_ST: +4 the effects for 1, 2, 3 others, +10h when it comes on
};
using ApplyFn = void __fastcall(uintptr_t chr, const RowRef* row);
using RowOfFn = RowRef* __fastcall(uintptr_t chr, RowRef* out);
ApplyFn* g_apply = nullptr;
RowOfFn* g_row_of = nullptr;

// When the game's correction comes on (row+10h): 0 when a boss fight starts, 1 at the spawn and at every change of the
// players, 2 the same but only upwards. Ours comes on at the spawn and at every change for all of them: the game is told 1.
struct CorrectionRow {
    int32_t disabled = 0, effect[3] = {-1, -1, -1};
    uint8_t when = 1, pad[15] = {};
};
const CorrectionRow g_always{};

// Whether one of our rows is still on it.
bool carries_ours(uintptr_t chr) {
    const Node n = find(chr);
    return n.at && is_ours(n.row);
}

// Also after a session, for whoever still has ours: the game's round passes over the bosses (0), and one that is loaded
// would keep the strength it had for the friends who are gone.
RowRef* __fastcall hk_row_of(uintptr_t chr, RowRef* out) {
    RowRef* const r = g_row_of(chr, out);
    if (!r || !r->row) return r;
    const bool in_force = ours(), left_over = !in_force && carries_ours(chr);
    if (!in_force && g_look.check) {  // (`scale check` without a session)
        ++g_look.seen;
        g_look.wrong += left_over;
    }
    if (in_force || left_over) r->row = reinterpret_cast<uintptr_t>(&g_always);
    return r;
}

// The weak and the strong enemies' rows (100, 200) come on at the spawn; the bosses' (300, 400) are the others. Who opposes the
// players in one of the story's own duels and invasions stands between the two, whatever row they have (storyfoes.h).
Kind kind_of(uintptr_t chr, const RowRef& game_row) {
    if (storyfoes::is_one(npc_param(chr))) return Person;
    return peek::value<uint8_t>(game_row.row + 0x10, 1) != 1 ? Boss : Enemy;
}

// The fallen (ChrIns+70h: block and selector; and where it is). One that gets up again, as each of the Godskin Duo does, has the
// health of a single player's game, and the correction is gone, or still on it in the games that do not decide it: until the next
// round it stood there for one player, and the others' bars fell for a second (two PCs, 2027-01-01: 3333 of 8000).
std::mutex g_fallen_lock;
std::unordered_map<uint64_t, uintptr_t> g_lie;
std::atomic<int> g_lying{0};
void lies(uintptr_t chr) {
    uint64_t which = 0;
    if (!coop::read(chr + 0x70, &which)) return;
    const std::lock_guard<std::mutex> lock(g_fallen_lock);
    g_lie[which] = chr;
    g_lying = static_cast<int>(g_lie.size());
}
void forget_fallen() {
    const std::lock_guard<std::mutex> lock(g_fallen_lock);
    g_lie.clear();
    g_lying = 0;
}
bool got_up(uintptr_t chr) {
    uint64_t which = 0;
    if (!g_lying || peek::health(chr, 0) <= 0 || !peek::ptr_at(chr + 0x58) || !coop::read(chr + 0x70, &which)) return false;
    const std::lock_guard<std::mutex> lock(g_fallen_lock);
    const bool was = g_lie.erase(which) != 0;
    g_lying = static_cast<int>(g_lie.size());
    return was;
}

void scale(uintptr_t chr, const RowRef& game_row, int level) {
    const Kind kind = kind_of(chr, game_row);
    const int health = peek::health(chr, 0), most = peek::max_health(chr, 0);
    Node n = find(chr);
    if (health <= 0) {  // the fallen keep what they have
        ++g_fallen;
        lies(chr);
        return;
    }
    const uintptr_t want = row_for(kind, level);
    // (A held boss is right at the most the game shall count; one above it got more health since, of a New Game or a scene.)
    static std::atomic<bool> no_room{false};
    const bool within = most <= kMostHealth + kRounding;
    if (n.at && want && ((n.row == want && (within || no_room)) || (within && is_held(n.row, kind, level, most)))) {
        if (g_again && health < most) report_again(chr);
        return;
    }
    if (!n.at) {
        if (!level) return;
        coop::at<void __fastcall(uintptr_t, int, bool)>(addr::kAddEffect)(chr, peek::value<int32_t>(game_row.row + 4, -1), true);
        n = find(chr);
    }
    if (!n.at || (!want && !learn(n.row))) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1) < 10) {
            LOG_ERROR("[coop] Scaling: an enemy (param %d, row %d) is not scaled: %s", npc_param(chr), game_row.id,
                      n.at ? "the game's correction is not the row we know" : "the game did not take the effect");
        }
        return;
    }
    count_again(chr, n, row_for(kind, level), kind, level, health, most);
    if (peek::max_health(chr, 0) > kMostHealth + kRounding) no_room = true;
    ++g_followed;
    if (g_told_lines < (kind == Enemy ? 20 : 60)) {
        ++g_told_lines;
        LOG_INFO("[coop] Scaling: %s (param %d, row %d) for %d: health %d of %d, was %d of %d",
                 kind == Boss ? "a boss" : kind == Person ? "a person" : "an enemy", npc_param(chr), game_row.id, level + 1, peek::health(chr, 0),
                 peek::max_health(chr, 0), health, most);
    }
}

// Who has just got up is as strong as the others at once, in every game. All of its own health is all of ours.
void raise(uintptr_t chr, int level) {
    RowRef game_row;
    g_row_of(chr, &game_row);
    if (!game_row.row) return;
    const Kind kind = kind_of(chr, game_row);
    const Node n = find(chr);
    const uintptr_t data = data_of(chr);
    if (n.at && is_ours(n.row) && data) {
        const int health = peek::health(chr, 0);
        const uintptr_t row = n.row;
        const int own = own_most(chr, data, n);
        if (health == own) return count_again(chr, n, row_for(kind, level), kind, level, own, own);
        point_at(n, row);
        count_health(data, false);
        if (peek::health(chr, 0) != health) set_health(data, health);
    }
    scale(chr, game_row, level);
}

// Each frame: the rounds come once a second, and who falls and gets up between two of them was seen for one player until the next.
void look_at_fallen() {
    if (!g_lying) return;
    if (g_mode != Mode::Ours || !ours()) return forget_fallen();
    std::vector<uintptr_t> up;
    {
        const std::lock_guard<std::mutex> lock(g_fallen_lock);
        for (auto it = g_lie.begin(); it != g_lie.end();) {
            uint64_t which = 0;
            const bool there = coop::read(it->second + 0x70, &which) && which == it->first;
            const bool stands = there && peek::health(it->second, 0) > 0 && peek::ptr_at(it->second + 0x58);
            if (stands) up.push_back(it->second);
            it = !there || stands ? g_lie.erase(it) : std::next(it);
        }
        g_lying = static_cast<int>(g_lie.size());
    }
    for (const uintptr_t chr : up) {
        RowRef game_row;
        g_row_of(chr, &game_row);
        if (game_row.row) raise(chr, level_for(chr, kind_of(chr, game_row)));
    }
}

void __fastcall hk_apply(uintptr_t chr, const RowRef* row) {
    RowRef game_row;
    if (!ours()) {
        release(chr);
        if (!row || row->row != reinterpret_cast<uintptr_t>(&g_always)) return g_apply(chr, row);
        // We had it called: the game goes on with its own row, and leaves out those it would have passed over.
        g_row_of(chr, &game_row);
        if (game_row.row && peek::value<uint8_t>(game_row.row + 0x10, 0) != 0) g_apply(chr, &game_row);
        return;
    }
    g_row_of(chr, &game_row);
    if (!game_row.row) return;
    if (g_mode == Mode::None) {
        release(chr);
        end_correction(chr);
        return;
    }
    const Kind kind = kind_of(chr, game_row);
    if (g_look.list || g_look.check) look_at(chr, find(chr), kind, game_row.id);
    const int level = level_for(chr, kind);
    if (peek::health(chr, 0) > 0) ++g_for[level];
    if (got_up(chr)) return raise(chr, level);
    scale(chr, game_row, level);
}

// Packet 70 carries a slot of eight bytes for each enemy. The game that decides the enemy fills it each frame: the level
// goes in behind the game's own numbers, and a new level is sent at once. With the others the level comes first, so that
// the number finds the most health it was counted with.
using HealthFn = void __fastcall(uintptr_t man, uintptr_t chr, uint64_t* handle, uintptr_t four);
HealthFn* g_health_out = nullptr;
HealthFn* g_health_in = nullptr;

void __fastcall hk_health_out(uintptr_t man, uintptr_t chr, uint64_t* handle, uintptr_t four) {
    uint64_t which = 0;  // (the game's function takes the handle apart)
    uint32_t* const word = g_role != Role::None && coop::read(reinterpret_cast<uintptr_t>(handle), &which) ? word_of(man, which) : nullptr;
    const int said = word ? vicinity::level_in(*word) : -1;
    if (word && g_mode == Mode::Ours && ours() && peek::health(chr, 1) <= 0) lies(chr);
    if (word && g_mode == Mode::Ours && ours() && got_up(chr)) {
        RowRef game_row;
        g_row_of(chr, &game_row);
        if (game_row.row) raise(chr, level_for(chr, kind_of(chr, game_row)));
    }
    g_health_out(man, chr, handle, four);
    if (!word || g_mode != Mode::Ours || !ours()) return;
    const int level = level_of(chr);
    *word = vicinity::with_level(*word, level);
    if (said != level) {
        coop::at<void __fastcall(uintptr_t, const uint64_t*)>(addr::kReportHealth)(peek::ptr_at(man + 0x1E5E0), &which);
    }
}
void __fastcall hk_health_in(uintptr_t man, uintptr_t chr, uint64_t* handle, uintptr_t four) {
    uint64_t which = 0;
    uint32_t* const word = g_role != Role::None && coop::read(reinterpret_cast<uintptr_t>(handle), &which) ? word_of(man, which) : nullptr;
    const int said = word ? vicinity::level_in(*word) : -1;
    if (said >= 0 && said < kLevels && g_mode == Mode::Ours && ours() && got_up(chr)) {
        raise(chr, said);
    } else if (said >= 0 && said < kLevels && g_mode == Mode::Ours && ours() && level_of(chr) != said) {
        RowRef game_row;
        g_row_of(chr, &game_row);
        if (game_row.row) scale(chr, game_row, said);
    }
    if (word) *word = vicinity::without_level(*word);  // (the rest is a damage number)
    g_health_in(man, chr, handle, four);
    if (said >= 0) *word = vicinity::with_level(*word, said);
    if (said >= 0 && g_mode == Mode::Ours && ours() && peek::health(chr, 1) <= 0) lies(chr);
}

// ---------------------------------------------------------------- the number of players and the settings
#pragma pack(push, 1)
struct ScalingMsg {
    proto::Header h;
    uint8_t level;       // co-op players besides one
    uint8_t vicinity;    // 1: that is the most, and each enemy has its own
    int16_t percent[6];  // enemies: health, damage, posture; bosses: the same
};
#pragma pack(pop)
static_assert(sizeof(ScalingMsg) == 5 + 2 + 12, "ScalingMsg on the wire");

Settings g_own;   // what counts when we host
Settings g_told;  // a guest: the host's
bool g_own_near = true, g_told_near = false, g_sent_near = false;
int g_told_level = 0;
bool g_was_told = false;
int g_sent_level = -1;  // a host: what its guests know, -1 nothing
Settings g_sent;

void send_to(uint64_t id) {  // 0: all guests, those too who still load
    ScalingMsg m{};
    m.h = {proto::kMagic, proto::kScaling};
    m.level = static_cast<uint8_t>(g_sent_level);
    m.vicinity = g_sent_near;
    const int v[6] = {g_sent.enemy.health, g_sent.enemy.damage, g_sent.enemy.posture,
                      g_sent.boss.health,  g_sent.boss.damage,  g_sent.boss.posture};
    for (int i = 0; i < 6; ++i) m.percent[i] = static_cast<int16_t>(v[i]);
    coop::session::send(id, &m, sizeof(m));
}

int players_here() {
    int n = 0;
    for (const coop::session::PeerInfo& p : coop::session::peers()) n += p.arrived && !p.invader;
    return std::min(n, kLevels - 1);
}

int players_apart() {
    int n = 0;
    for (const coop::session::PeerInfo& p : coop::session::peers()) n += p.arrived && !p.invader && coop::signfight::apart(p.id);
    return n;
}

// Who counts for the enemies near them, and where they are: once a second, as the others tell it.
double g_places_at = 0;
void places_tick(double now) {
    if (now - g_places_at < 1 && now >= g_places_at) return;
    g_places_at = now;
    const std::lock_guard<std::mutex> lock(g_near_lock);
    for (Player& p : g_players) p.here = false;
    const auto one = [&](uint64_t id, bool self, bool stands, const vicinity::Spot& at, const teamlogic::Fight* fight) {
        auto p = std::find_if(g_players.begin(), g_players.end(), [&](const Player& o) { return self ? o.self : !o.self && o.id == id; });
        if (p == g_players.end()) p = g_players.insert(p, Player{});
        p->id = id;
        p->self = self;
        p->here = true;
        if (stands) {
            p->trail.stands(now, at);
        } else {
            p->trail.away();
        }
        for (int i = 0; i < teamlogic::Fight::kBars; ++i) p->foes[i] = fight ? deaths::chr_of(fight->boss[i]) : 0;
    };
    const Role role = g_role;
    if (g_near && (role != Role::None || g_test > 0)) {
        const teamlogic::Team& team = coop::team::logic();
        game::Place place;
        const bool standing = game::standing() && game::own_place(&place) && !teamlogic::down(team.own().phase);
        if (role != Role::Invader) {
            one(0, true, standing, {place.map, {place.pos[0], place.pos[1], place.pos[2]}},
                role == Role::None ? nullptr : &team.own().fight);
        }
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            if (p.invader || !p.arrived || coop::signfight::apart(p.id)) continue;
            const teamlogic::Status* const s = team.status(p.id);
            // (an invader's game hears nothing of the team: there the session's word stands for it)
            const bool stands = !p.loading && p.map != -1 && !(s ? teamlogic::down(s->phase) : role == Role::Invader && p.down);
            one(p.id, false, stands, {static_cast<uint32_t>(p.map), {p.pos[0], p.pos[1], p.pos[2]}}, s ? &s->fight : nullptr);
        }
    }
    g_players.erase(std::remove_if(g_players.begin(), g_players.end(), [](const Player& p) { return !p.here; }), g_players.end());
    g_places_of = 0xFFFFFFFF;
}
// "1: 40, 2: 12": so many living enemies are scaled for so many players.
std::string levels_line() {
    std::string line;
    for (int i = 0; i < kLevels; ++i) {
        if (g_for[i]) line += (line.empty() ? "" : ", ") + std::to_string(g_for[i].load()) + " for " + std::to_string(i + 1);
    }
    return line.empty() ? "none" : line;
}

void on_begin(Role role, uint32_t) {
    g_role = role;
    g_was_told = false;
    g_told_level = 0;
    g_sent_level = -1;
    g_told_lines = 0;
}
void on_joined(uint64_t id) {
    if (g_role == Role::Host && g_sent_level >= 0) send_to(id);
}
bool on_ready() { return g_was_told; }
void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    ScalingMsg m;
    if (type != proto::kScaling || !visits(g_role) || from != coop::session::host_id()) return;
    if (size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    if (m.level >= kLevels) return;
    int v[6];
    for (int i = 0; i < 6; ++i) {
        v[i] = m.percent[i];
        if (v[i] < 0 || v[i] > 1000) return;
    }
    g_told_level = m.level;
    g_told_near = m.vicinity != 0;
    g_told = {{v[0], v[1], v[2]}, {v[3], v[4], v[5]}};
    g_was_told = true;
}
void on_end() {
    forget_fallen();
    g_role = Role::None;
    ask_round();  // (a guest still stands in the host's world, and a host's enemies are its own again)
}

std::string describe(const Settings& s, int level) {
    const Rates e = rates(s.enemy, level), b = rates(s.boss, level), p = rates(s, Person, level);
    char text[260];
    std::snprintf(text, sizeof(text),
                  "health x%.2f, bosses x%.2f, the story's invaders and duellists x%.2f; damage x%.2f, bosses x%.2f; poise damage "
                  "taken x%.2f, bosses x%.2f", e.health, b.health, p.health, e.damage, b.damage, e.poise, b.poise);
    return text;
}

}  // namespace

int install() {
    int failed = 0;
    failed += !rules::detour(addr::kCorrectionRow, reinterpret_cast<void*>(&hk_row_of), reinterpret_cast<void**>(&g_row_of));
    failed += !rules::detour(addr::kApplyCorrection, reinterpret_cast<void*>(&hk_apply), reinterpret_cast<void**>(&g_apply));
    failed += !rules::detour(addr::kHealthOut, reinterpret_cast<void*>(&hk_health_out), reinterpret_cast<void**>(&g_health_out));
    failed += !rules::detour(addr::kHealthIn, reinterpret_cast<void*>(&hk_health_in), reinterpret_cast<void**>(&g_health_in));
    coop::session::Part part;
    part.name = "scaling";
    part.first = part.last = proto::kScaling;
    part.invaders = true;  // (they see the same enemies; nobody counts them)
    part.begin = &on_begin;
    part.joined = &on_joined;
    part.ready = &on_ready;
    part.message = &on_message;
    part.end = &on_end;
    coop::session::add_part(part);
    return failed;
}

void configure(const Settings& own, bool vicinity, int test_players) {
    g_own = own;
    g_own_near = vicinity;
    if (FPSU_DIAGNOSTICS) g_test = test_players < 2 ? 0 : std::min(kLevels, test_players);
}

void tick() {
    look_at_fallen();
    const Role role = g_role;
    const double now = game::now();
    int level = 0;
    bool near_them = false;
    Settings settings = g_own;
    if (visits(role)) {
        if (g_was_told) {
            level = g_told_level;
            near_them = g_told_near;
            settings = g_told;
        }
    } else if (g_test > 0) {
        level = g_test - 1;
        near_them = g_test_near;
    } else if (role == Role::Host) {
        level = players_here();
        near_them = g_own_near;
    }
    if (role == Role::Host && (level != g_sent_level || near_them != g_sent_near || !(settings == g_sent))) {
        g_sent_level = level;
        g_sent_near = near_them;
        g_sent = settings;
        send_to(0);
    }
    g_near = near_them;
    g_apart = players_apart();
    {
        const std::lock_guard<std::mutex> lock(g_near_lock);
        ++g_frame;
    }
    places_tick(now);

    // Other settings go into the set of rows that no enemy uses, so they wait until the last round is over.
    const bool round_over = !round_waits(), other_settings = round_over && !(settings == g_in_force), on = ours();
    if (level != g_level || other_settings || on != g_was_on || near_them != g_was_near) {
        g_was_on = on;
        g_was_near = near_them;
        g_level = level;
        if (other_settings) {
            const std::lock_guard<std::mutex> lock(g_lock);
            g_in_force = settings;
            if (g_have_template) {
                build(1 - g_set, settings);
                g_set = 1 - g_set;
            }
        }
        if (on) {
            LOG_INFO("[coop] Scaling: the enemies are scaled for %d player(s)%s%s: %s", level + 1,
                     near_them ? " at most, each for those near it" : "",
                     visits(role) ? " (the host's settings)" : g_test > 0 ? " (a test)" : "", describe(settings, level).c_str());
            g_announce = true;
            g_followed = g_fallen = 0;
            if (other_settings) {  // (a level goes with the number; the settings do not)
                g_again_at[0] = now + 1;
                g_again_at[1] = now + 4;
            }
        }
        ask_round();
        return;
    }
    if (!round_over) return;
    if (g_announce) {
        g_announce = false;
        LOG_INFO("[coop] Scaling: %d enemies here follow and keep their share of health; %d have fallen and keep theirs",
                 g_followed.load(), g_fallen.load());
    }
    if (g_look.list || g_look.check) {
        if (g_look.list) LOG_INFO("[cmd] scale: %d enemies listed", g_look.shown);
        if (g_look.check) LOG_INFO("[cmd] scale: %d enemies checked, %d wrong", g_look.seen, g_look.wrong);
        g_look.list = g_look.check = false;
    }
    g_again = false;
    if (!on) return;
    if (near_them && level > 0 && now - g_told_for_at >= 30) {
        const std::string line = levels_line();
        if (line != g_told_for) {
            g_told_for = line;
            g_told_for_at = now;
            LOG_INFO("[coop] Scaling: the living enemies here are scaled: %s player(s)", line.c_str());
        }
    }
    for (double& at : g_again_at) {
        if (at > 0 && now >= at) {
            at = 0;
            g_again = shared_world();
            ask_round();
            return;
        }
    }
    if (now - g_round_at >= kEach) ask_round();
}

// ---------------------------------------------------------------- commands
bool command(const std::vector<std::string>& w) {
    if (w.size() == 1) {
        LOG_INFO("[cmd] scale: %s", report().c_str());
        return true;
    }
    const std::string& what = w[1];
    if (what == "list" || what == "check") {
        if (!ours()) {
            LOG_INFO("[cmd] scale: no session and no test: the enemies are the game's own (`scale players 2`)%s",
                     what == "check" ? "; counted as wrong: who still has our scaling" : "");
            if (what == "list") return true;
        }
        g_look.metres = w.size() > 2 ? static_cast<float>(std::atof(w[2].c_str())) : 0;
        g_look.shown = g_look.seen = g_look.wrong = 0;
        (what == "list" ? g_look.list : g_look.check) = true;
    } else if (what == "players" && (w.size() == 3 || (w.size() == 4 && w[3] == "near"))) {
        const int n = std::atoi(w[2].c_str());
        if (n < 0 || n == 1 || n > kLevels) return false;
        g_test_near = w.size() == 4;
        g_test = n;
    } else if (what == "near" && w.size() == 2) {
        const std::lock_guard<std::mutex> lock(g_near_lock);
        for (const Player& p : g_players) {
            LOG_INFO("[cmd] scale: %s: %d place(s) of the last %.0f s count, %d of them in our world, %d boss(es)",
                     p.self ? "me" : coop::team::name(p.id).c_str(), static_cast<int>(p.trail.steps().size()), vicinity::kKeep,
                     static_cast<int>(p.places.size()), static_cast<int>(3 - std::count(std::begin(p.foes), std::end(p.foes), uintptr_t{0})));
        }
        LOG_INFO("[cmd] scale: vicinity %s; the living enemies here: %s player(s)", g_near ? "on" : "off", levels_line().c_str());
        return true;
    } else if (what == "keys" && w.size() == 8) {
        int v[6];
        for (int i = 0; i < 6; ++i) v[i] = std::max(0, std::min(1000, std::atoi(w[static_cast<size_t>(i) + 2].c_str())));
        g_own = {{v[0], v[1], v[2]}, {v[3], v[4], v[5]}};
    } else if (w.size() == 2 && (what == "game" || what == "off" || what == "ours")) {
        g_mode = what == "game" ? Mode::Game : what == "off" ? Mode::None : Mode::Ours;
        LOG_INFO("[cmd] scale: %s", report().c_str());
    } else {
        return false;
    }
    ask_round();
    return true;
}

std::string report() {
    return std::string("in a session: ") + name_of(g_mode) + (ours() ? "; in force" : "; not in force") + "; for " +
           std::to_string(g_level + 1) + " player(s)" + (g_near ? " at most, each enemy for those near it" : "") + ": " + describe(g_in_force, g_level) +
           (g_test > 0 ? "; a test for " + std::to_string(g_test.load()) : std::string());
}

}  // namespace coop::scaling
