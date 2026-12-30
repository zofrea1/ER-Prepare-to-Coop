// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// See invaderside.h. Read in 2.7.2.0's code; invasions were played on 2026-12-24, but not yet with what is new under "The price".
//
// The ends. The game sends an invader home when the host has died (event 4000), a boss is beaten (4050), a boss's fight has
// begun (4110, 4111) or is over (4112), or the host has left a boss's area (4113), and none of these asks how far from the
// invader it was: a boss at the other end of the map would end the invasion. 4000, 4112 and 4113 are rules.cpp's hooks, the
// others are here. The invader's own death stays the game's, and so do the items that leave. A boss's fight that begins in the
// host's world is nothing to those of us who are in a person's world either.
//
// The price. A death as an invader takes all runes in the game and lays them where the invader stood in the own world. In
// Prepare to Co-op it costs nothing: the one step that takes them (5961D0) is left out. Everything else is the game's own: its
// way home puts health, FP, flasks and the place back to what they were when the invasion began (GameMan+B29h, AFD940), and
// the Rune Arc is not touched by an invader's death. What was used up besides stays used up, as in the other editions. A fall in
// a fight that began at a sign costs nothing in the same way: there the game takes the runes of whoever came as an invader.
//
// The hits. The attacker's game decides what a player's weapon does, and sends it to the other player's (kChrHit). An invader
// is the foe of players, summons and spirits by the game's table, the friend of all enemies, and nothing to the people of the
// world: them the game would let an invader kill in the host's world. And who fights a boss is safe: a room's fog keeps an
// invader out, but nothing does in the open. One kind of hit (which, is not known: the throws?) every game works out for its
// own player, so a boss's opponents turn that away themselves.
//
// In a fight that began at a sign (signfight.h) the co-op players' weapons hurt each other until it is decided. As invaders in
// a person's world they are foes by the game's table; as helpers they are friends by it, and no weapon touches a friend. Every
// hit and every effect of a hit asks one question first, by the two teams (kMayHit): it is answered here when both are co-op
// players. Their teams stay as they are, and so does everything between them and the people of the story. What does not ask it
// goes by the table alone: between helpers there is no parry and no critical hit. What is meant for friends only (most heals)
// reaches a friend where the table calls them one.
#include "invaderside.h"

#include "deaths.h"
#include "flagstore.h"
#include "game.h"
#include "invasion.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "signfight.h"

#include <algorithm>
#include <atomic>
#include <utility>

namespace coop::invaderside {

namespace {

constexpr int kTeams = 79, kPlayers = 1, kInvaders = 16, kPeople = 26, kHorse = 10;
constexpr uintptr_t kTeam = 0x6C, kModuleChr = 8;
constexpr uintptr_t kSelector = 0x74, kHitBy = 0x124;  // the second half of a character's handle; of the attacker's in packet Fh

// ---------------------------------------------------------------- the ends
using ScriptFn = void(__fastcall*)(uintptr_t script, uintptr_t proxy, const uint8_t* data);
ScriptFn g_boss_beaten = nullptr;
void __fastcall hk_boss_beaten(uintptr_t script, uintptr_t proxy, const uint8_t* data) {
    if (!here()) return g_boss_beaten(script, proxy, data);
    LOG_INFO("[coop] Invasion: a boss is beaten: we stay");
}
using FailedFn = void(__fastcall*)(uintptr_t script, uintptr_t proxy, const uint8_t* data, int line);
FailedFn g_area_failed = nullptr;
void __fastcall hk_area_failed(uintptr_t script, uintptr_t proxy, const uint8_t* data, int line) {
    if (rules::together() && game::persons_world()) {
        LOG_INFO("[coop] Sign: a boss's fight has begun in the host's world: we stay in this one");
        return;
    }
    if (!here()) return g_area_failed(script, proxy, data, line);
    LOG_INFO("[coop] Invasion: a boss's fight has begun: we stay, unless our host says otherwise");
}

void __fastcall lay_runes(uintptr_t proxy) {
    const bool sign = signfight::keeps_runes();
    if (!sign && (!session::invader() || game::own_world())) return coop::at<void __fastcall(uintptr_t)>(addr::kLayRunes)(proxy);
    LOG_INFO("[coop] %s: our runes stay with us", sign ? "Sign: the fight is over by our fall" : "Invasion: we have fallen as an invader");
}

// The deaths' part of the session has nothing for invaders but this.
bool g_guards_grace = false;
void on_begin(session::Role role, uint32_t) {
    g_guards_grace = role == session::Role::Invader;
    if (g_guards_grace) deaths::invasion_begins();
}
void on_end() {
    if (std::exchange(g_guards_grace, false)) deaths::invasion_ends();
}

// ---------------------------------------------------------------- the hits
std::atomic<uintptr_t> g_last_spared{0};  // one log line for each of them
template <typename T>
bool one_of(const std::atomic<T>* begin, T what) {
    return what && std::any_of(begin, begin + session::kMaxSessionPlayers, [&](const std::atomic<T>& v) { return v == what; });
}
// An invader's game: the co-op players in a boss fight. A co-op player's, in a boss fight: the invaders.
std::atomic<uintptr_t> g_kept_apart[session::kMaxSessionPlayers];
bool apart(uintptr_t chr) { return one_of(g_kept_apart, chr); }
// In a person's world: the co-op players in there, our own too.
std::atomic<uintptr_t> g_friends[session::kMaxSessionPlayers];
// Where the Ominous Tome lets co-op players harm each other (tome.h): all of them that stand here, our own too.
struct Reader {
    std::atomic<uintptr_t> chr{0};
    std::atomic<uint8_t> is{0};  // 1: the host; 2: their hand is up
};
Reader g_readers[session::kMaxSessionPlayers];
std::atomic<uint8_t> g_law{0};  // 0: nobody can harm anybody; else the page, or 16 in free play
tome::Between by_tome(uintptr_t a, uintptr_t b) {
    const uint8_t law = g_law;
    if (!law || !a || !b || a == b) return tome::Between::Friends;
    tome::Ally of[2];
    bool found[2] = {};
    for (const Reader& r : g_readers) {
        const uintptr_t chr = r.chr;
        if (chr == a || chr == b) found[chr == b] = true, of[chr == b] = {(r.is & 1) != 0, (r.is & 2) != 0};
    }
    if (!found[0] || !found[1]) return tome::Between::Friends;
    return tome::between({law == 16, static_cast<tome::Rule>(law & 15), law == 16}, of[0], of[1]);
}
void read_tome(bool in_there) {
    const tome::Law law = rules::together() && !in_there ? session::law() : tome::Law();
    size_t n = 0;
    const auto put = [&n](uintptr_t chr, bool host, bool hand) {
        if (!chr || n == std::size(g_readers)) return;
        g_readers[n].is = static_cast<uint8_t>((host ? 1 : 0) | (hand ? 2 : 0));
        g_readers[n++].chr = chr;
    };
    if (law.any()) {
        const uint64_t host = session::world_owner();
        put(peek::player(), session::hosting(), law.hand);
        for (const session::PeerInfo& p : session::peers()) {
            if (!p.invader && p.arrived) put(game::player_of(p.id), p.id == host, p.hand);
        }
    }
    for (; n < std::size(g_readers) && g_readers[n].chr; ++n) g_readers[n].chr = 0;
    g_law = !law.any() ? uint8_t{0} : law.free ? uint8_t{16} : static_cast<uint8_t>(law.rule);
}

// Are these two foes? The lock-on, throws and critical hits, and whatever seeks a target ask it.
using AreFoesFn = uintptr_t(__fastcall*)(uintptr_t a, uintptr_t b);
AreFoesFn g_are_foes = nullptr;
uintptr_t __fastcall hk_are_foes(uintptr_t a, uintptr_t b) {
    const uintptr_t r = g_are_foes(a, b);
    return (r & 0xFF) || by_tome(a, b) != tome::Between::Foes ? r : 1;
}

signway::Blow between(uintptr_t attacker, uintptr_t victim) {
    if (by_tome(attacker, victim) != tome::Between::Friends) return signway::Blow::Counts;
    return signway::blow(attacker != victim && one_of(g_friends, attacker) && one_of(g_friends, victim), signfight::stand());
}

// What the second team is to the first, by the class of the game's object for it.
uintptr_t relation(int one, int other) {
    if (one >= kTeams || other >= kTeams) return 0;
    return peek::ptr_at(peek::ptr_at(coop::va(addr::kTeamRelations) + static_cast<uintptr_t>(one * kTeams + other) * 8));
}
int team_of(uintptr_t chr) { return peek::value<uint8_t>(chr + kTeam, kTeams); }
// One of the world's people who has nothing against that team: an invader's weapon leaves them alone.
bool at_peace(uintptr_t victim, int with) {
    const int team = team_of(victim);
    const uintptr_t neutral = relation(kPeople, with);
    return neutral && team != kHorse && relation(team, with) == neutral;
}
// Why this hit does nothing; null: it is the game's.
const char* spared(uintptr_t victim, uintptr_t attacker) {
    if (!victim || !attacker || victim == attacker) return nullptr;
    const uintptr_t own = peek::player();
    if (rules::together() && game::persons_world()) {
        // (a throw that goes on, for one. Helpers are friends by the table too, and may heal each other to the last.)
        const bool foes = relation(team_of(victim), team_of(attacker)) != relation(kPlayers, kPlayers);
        return foes && between(attacker, victim) == signway::Blow::Nothing ? "friends, in a fight at a sign that is decided" : nullptr;
    }
    if (victim == own) return apart(attacker) ? "an invader hits us, who fight a boss" : nullptr;
    if (attacker != own || !here()) return nullptr;
    if (apart(victim)) return "we hit somebody who fights a boss";
    return at_peace(victim, team_of(attacker)) ? "we hit one of the world's people" : nullptr;
}

bool left_out(uintptr_t module, uintptr_t attacker) {
    const uintptr_t victim = peek::ptr_at(module + kModuleChr);
    const char* const why = spared(victim, attacker);
    if (why && g_last_spared.exchange(victim) != victim) {
        LOG_INFO("[coop] Invasion: %s (team %d hits team %d): nothing comes of it", why, team_of(attacker), team_of(victim));
    }
    return why != nullptr;
}

// May this hit, or this effect of a hit, touch that character? (foes, friends, self: for whom it is meant.)
using MayHitFn = int(__fastcall*)(uintptr_t attacker, uintptr_t victim, int foes, int friends, int self);
MayHitFn g_may_hit = nullptr;
std::atomic<signway::Blow> g_blow_said{signway::Blow::Games};  // one log line for each kind and fight
int __fastcall hk_may_hit(uintptr_t attacker, uintptr_t victim, int foes, int friends, int self) {
    const signway::Blow blow = between(attacker, victim);
    if (blow != signway::Blow::Games && foes && !g_law && g_blow_said.exchange(blow) != blow) {
        LOG_INFO("[coop] Sign: a blow between friends (team %d at team %d): %s", team_of(attacker), team_of(victim),
                 blow == signway::Blow::Counts ? "it counts" : "the fight is decided, nothing comes of it");
    }
    return signway::may_touch(blow, foes, friends, [&](int f, int g) { return g_may_hit(attacker, victim, f, g, self); });
}

// ---------------------------------------------------------------- a grace beside an invader
// The invaders in our world, for a co-op player's game: the players and their characters.
std::atomic<uint64_t> g_invaders[session::kMaxSessionPlayers];
std::atomic<uintptr_t> g_invader_chrs[session::kMaxSessionPlayers];
std::atomic<double> g_last_blow{-1000};
std::atomic<bool> g_only_blows{false};  // an invader's presence counts for nothing at a grace now

void note_blow(uintptr_t victim, uintptr_t attacker) {
    const uintptr_t own = peek::player();
    if (!own || (victim != own && attacker != own)) return;
    if (one_of(g_invader_chrs, victim == own ? attacker : victim)) g_last_blow = game::now();
}
// The game looks at every character that is a foe of the player's (508400, for one grace a frame).
void on_foe_near(coop::Regs& r) {
    if (g_only_blows && one_of(g_invader_chrs, static_cast<uintptr_t>(r.rax))) r.rax = 0;
}
void grace_tick() {
    size_t n = 0;
    if (rules::together()) {
        for (const session::PeerInfo& p : session::peers()) {
            if (!p.invader || n == std::size(g_invaders)) continue;
            g_invader_chrs[n] = game::player_of(p.id);
            g_invaders[n++] = p.id;
        }
    }
    const bool any = n > 0;
    for (; n < std::size(g_invaders); ++n) g_invaders[n] = 0, g_invader_chrs[n] = 0;
    // (in the fight, and yet a rest is no longer refused: it ends the invasion)
    const bool ends = any && session::no_travel() && !session::no_rest();
    const bool only_blows = !invasion::keeps_grace_dark(ends, game::now(), g_last_blow);
    if (g_only_blows.exchange(only_blows) != only_blows && ends) {
        LOG_INFO("[coop] Rests: %s", only_blows ? "an invader who only stands there does not keep a grace dark any more"
                                                : "blows were exchanged with an invader: beside them a grace is dark for a while");
    }
}

using HitFn = void(__fastcall*)(uintptr_t module, uintptr_t attacker, uintptr_t hit);
HitFn g_hit = nullptr, g_player_hit = nullptr;
void __fastcall hk_hit(uintptr_t module, uintptr_t attacker, uintptr_t hit) {
    if (!left_out(module, attacker)) g_hit(module, attacker, hit);
}
void __fastcall hk_player_hit(uintptr_t module, uintptr_t attacker, uintptr_t hit) {
    if (left_out(module, attacker)) return;
    note_blow(peek::ptr_at(module + kModuleChr), attacker);
    g_player_hit(module, attacker, hit);
}

}  // namespace

bool visits() { return session::invader() && flagstore::visiting() > 0; }
bool here() { return visits() && !rules::state().leaving; }
void hit_by(uint64_t member) {
    if (one_of(g_invaders, member)) g_last_blow = game::now();
}
bool too_late(const void* hit) {
    if (signfight::stand() != signway::Stand::Decided) return false;
    const uint32_t by = peek::value<uint32_t>(reinterpret_cast<uintptr_t>(hit) + kHitBy, 0);
    const bool late = std::any_of(std::begin(g_friends), std::end(g_friends), [&](const std::atomic<uintptr_t>& p) {
        const uintptr_t chr = p;
        return chr && chr != peek::player() && peek::value<uint32_t>(chr + kSelector, ~by) == by;
    });
    if (late) LOG_INFO("[coop] Sign: a friend's blow comes when the fight is decided: nothing comes of it");
    return late;
}
bool on_the_peaceful(uint64_t from, const void* handle) {
    if (!one_of(g_invaders, from)) return false;
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const uint64_t name = peek::value<uint64_t>(reinterpret_cast<uintptr_t>(handle), 0);
    const uintptr_t victim = man && name ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &name) : 0;
    if (!victim || !at_peace(victim, kInvaders)) return false;
    static std::atomic<int> lines{0};
    if (lines++ < 20) LOG_INFO("[coop] Invasion: an invader's blow on one of the world's people (team %d) is not taken here", team_of(victim));
    return true;
}

int install() {
    int failed = 0;
    failed += !rules::detour(addr::kBossBeaten, reinterpret_cast<void*>(&hk_boss_beaten), reinterpret_cast<void**>(&g_boss_beaten));
    failed += !rules::detour(addr::kBossAreaFailed, reinterpret_cast<void*>(&hk_area_failed), reinterpret_cast<void**>(&g_area_failed));
    failed += !rules::detour(addr::kChrHit, reinterpret_cast<void*>(&hk_hit), reinterpret_cast<void**>(&g_hit));
    failed += !rules::detour(addr::kPlayerHitCode, reinterpret_cast<void*>(&hk_player_hit), reinterpret_cast<void**>(&g_player_hit));
    failed += !rules::detour(addr::kMayHit, reinterpret_cast<void*>(&hk_may_hit), reinterpret_cast<void**>(&g_may_hit));
    failed += !rules::mid_hook(addr::kFoeNearGrace, &on_foe_near);
    failed += !rules::redirect(addr::kAskLayRunes, addr::kLayRunes, reinterpret_cast<const void*>(&lay_runes));
    failed += !rules::redirect(addr::kAskLayRunesOwn, addr::kLayRunes, reinterpret_cast<const void*>(&lay_runes));
    failed += !rules::detour(addr::kAreFoes, reinterpret_cast<void*>(&hk_are_foes), reinterpret_cast<void**>(&g_are_foes));
    session::Part part;
    part.name = "an invader's own last grace";
    part.invaders = true;
    part.begin = &on_begin;
    part.end = &on_end;
    session::add_part(part);
    return failed;
}

void tick() {
    size_t kept = 0, friends = 0;
    const bool invading = here(), in_there = rules::together() && game::persons_world();
    const bool fighting = rules::together() && session::boss_fight() && !in_there;
    if (in_there) g_friends[friends++] = peek::player();
    if (invading || fighting || in_there) {
        for (const session::PeerInfo& p : session::peers()) {
            const uintptr_t chr = game::player_of(p.id);
            if (in_there) {
                if (friends < std::size(g_friends) && !p.invader && chr) g_friends[friends++] = chr;
            } else if (kept < std::size(g_kept_apart) && (invading ? !p.invader && p.boss_fight : p.invader) && chr) {
                g_kept_apart[kept++] = chr;
            }
        }
    }
    for (; kept < std::size(g_kept_apart); ++kept) g_kept_apart[kept] = 0;
    for (; friends < std::size(g_friends); ++friends) g_friends[friends] = 0;
    if (!in_there) g_blow_said = signway::Blow::Games;
    read_tome(in_there);
    grace_tick();
}

}  // namespace coop::invaderside
