// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "killpay.h"

#include "../addr.h"
#include "chrname.h"
#include "deadbook.h"
#include "flagstore.h"
#include "freelists.h"
#include "game.h"
#include "handout.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "rests.h"
#include "sessionpart.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace coop::killpay {
namespace {

using coop::session::Role;

// WorldChrMan: whether our own character is dead, and the sets of loaded characters: how many, the first, one to the next.
constexpr uintptr_t kWeAreDead = 0x1E518, kSets = 0x1CC58, kFirstSet = 0x1CC60, kNextSet = 0x18;
constexpr uintptr_t kRoom = 0x10, kEntries = 0x18, kNextEntry = 0x10;  // a set: its room, and its entries, the character first
constexpr uintptr_t kData = 0x190, kDone = 0x1C6;                      // a character: its values, and what a death has done:
constexpr uint8_t kDropDone = 1, kRunesDone = 2;                       // ... rolled its drop, paid its runes (or neither, ever)
constexpr uintptr_t kDying = 0x1C5;                                    // ... bit 7: no health any more, its death not done yet (3EE730)
constexpr uintptr_t kModules = 0x58, kState = 0xC8, kStateDead = 0x24;  // ... bit 0: its death is done (3FCE20)
constexpr uintptr_t kDataBlock = 0x88, kDataNumber = 0xC0;             // its values: the block's object, the number in it
// NpcParam: what it leaves (itemLotId_enemy, itemLotId_map: the one that is there), isSoulGetByBoss (bit 0)
constexpr uintptr_t kRowLot = 0x30, kRowMapLot = 0x34, kRowByBoss = 0x15D;
constexpr uint32_t kMostRunes = 10'000'000;                            // more is no kill's
constexpr double kEvery = 0.1;                                         // seconds: the characters are looked through so often

#pragma pack(push, 1)
struct DeathPacket {  // 45h
    uint32_t block;
    uint16_t room, place;
    uint32_t runes, number;
};
#pragma pack(pop)
static_assert(sizeof(DeathPacket) == 16);

std::atomic<Role> g_role{Role::None};
std::atomic<bool> g_elsewhere{false};  // in the world of a fight at a sign
std::atomic<bool> g_left{false};       // the session is over, and we stand in its world still
std::mutex g_lock;                     // the ledger: the game may read its packets on another thread. Nothing of the game's under it.
Ledger g_ledger;
std::wstring g_character;  // whose runes are owed
double g_look_at = 0;
Going g_going;

bool with_them() { return g_role != Role::None && !g_elsewhere; }
// ... and the enemies that die here are the shared world's: a guest still stands at home for a moment after `begin`.
bool in_their_world() { return with_them() && (g_role == Role::Host) == (flagstore::visiting() <= 0); }
bool we_are_dead() {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man && peek::value<uint8_t>(man + kWeAreDead, 0) != 0;
}

// The enemy as packet 45 names it (4E8730).
bool enemy_of(uintptr_t chr, Enemy* e) {
    const uintptr_t data = peek::ptr_at(peek::ptr_at(chr ? chr + kData : 0));
    const uintptr_t set = data ? peek::ptr_at(data + kDataBlock) : 0, block = set ? peek::ptr_at(set + 8) : 0;
    if (!block) return false;
    *e = {peek::value<uint32_t>(block + 8, 0xFFFFFFFF), peek::value<uint32_t>(data + kDataNumber, 0)};
    return valid(*e);
}
// Its row of NpcParam, by the character's own answer (vt+178h: {row, number}).
uintptr_t npc_row(uintptr_t chr) {
    const uintptr_t table = peek::ptr_at(chr), get = table ? peek::ptr_at(table + 0x178) : 0;
    return get ? peek::ptr_at(reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(get)(chr)) : 0;
}
// Its runes are a boss's, which go another way (drops.h).
bool pays_as_boss(uintptr_t chr) {
    const uintptr_t row = npc_row(chr);
    return row && peek::value<uint8_t>(row + kRowByBoss, 0) & 1;
}
// What it left when it fell, into our player's hands.
bool draw_lot(uintptr_t chr) {
    const uintptr_t row = npc_row(chr);
    const int lot = row ? peek::value<int>(row + kRowLot, -1) : -1, map_lot = row ? peek::value<int>(row + kRowMapLot, -1) : -1;
    if (lot > 0) return handout::draw(static_cast<uint32_t>(lot), handout::Table::Enemy);
    return map_lot > 0 && handout::draw(static_cast<uint32_t>(map_lot), handout::Table::Map);
}
bool mine(uint32_t block) {
    const uintptr_t man = peek::global(addr::kCSSessionManager);
    return !man || coop::at<bool __fastcall(uintptr_t, const uint32_t*)>(addr::kIsBlockMine)(man, &block);
}
uint32_t place_of(uintptr_t chr) { return coop::deadbook::place_of(peek::value<uint32_t>(chr + coop::chrname::kAt, 0)); }
std::string name(const Enemy& e) {
    char s[16];
    std::snprintf(s, sizeof(s), " (%X)", e.number);
    return coop::game::map_name(e.block) + s;
}

// ---------------------------------------------------------------- the hooks
uint8_t done_of(uintptr_t chr) { return peek::value<uint8_t>(chr + kDone, 0); }
bool set_done(uintptr_t chr, uint8_t done) { return coop::write(chr + kDone, &done, sizeof(done)); }
bool note_lies_dead(const Enemy& e, uint8_t done) {
    const std::lock_guard<std::mutex> hold(g_lock);
    return g_ledger.lies_dead(e, (done & kDropDone) != 0);
}
// Rolls what the enemy leaves for our player, where it lies (as 3EE830 does).
bool lay_drop(uintptr_t chr) {
    return set_done(chr, done_of(chr) & ~kDropDone) &&
           (coop::at<bool __fastcall(uintptr_t, bool)>(addr::kLayDrop)(chr, true), true);
}

// An enemy dies in our game, and pays our player. What this returns goes out as the runes of packet 45 when the block is ours:
// what the others are to have. The game says 0 when our player lies dead and gets nothing; here it says the enemy's worth.
using KillPaysFn = float __fastcall(uintptr_t);
KillPaysFn* g_kill_pays = nullptr;
float __fastcall hk_kill_pays(uintptr_t chr) {
    Enemy e{};
    const bool here = in_their_world();
    if ((!here && !g_left) || !enemy_of(chr, &e)) return g_kill_pays(chr);
    const uint8_t done = done_of(chr);
    if (done & kRunesDone) {  // a script's kill, without pay
        const float none = g_kill_pays(chr);
        if (note_lies_dead(e, done)) lay_drop(chr);
        return none;
    }
    bool paid_before = false;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        paid_before = g_ledger.paid(e, coop::game::now());
    }
    if (paid_before) set_done(chr, done_of(chr) | kRunesDone);  // (the game then pays nothing)
    const float worth = we_are_dead() ? coop::at<KillPaysFn>(addr::kRunesOf)(chr) : 0;
    const float paid = g_kill_pays(chr);
    const bool ours = !here || mine(e.block);  // (after the end nobody tells us any more)
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        g_ledger.settled(e, ours, coop::game::now());
    }
    if (!here) return paid;
    // (The game has rolled what it leaves by now, or never will: for the host's book it has been had.)
    coop::deadbook::fell({e.block, e.number, place_of(chr), 0, !pays_as_boss(chr), true});
    if (paid_before || pays_as_boss(chr)) return 0;
    return std::max({paid, worth, static_cast<float>(kNoRunes)});
}

// A block's state says that this one is dead.
void __fastcall hk_dead_at_load(uintptr_t chr, bool drop, bool runes) {
    Enemy e{};
    if (with_them() && enemy_of(chr, &e)) {
        const uint8_t done = done_of(chr);
        if (note_lies_dead(e, done) && set_done(chr, done & ~kDropDone)) {
            LOG_INFO("[world] What an enemy of %s leaves is laid down for us: it fell while we were far away", name(e).c_str());
        }
    }
    coop::at<void __fastcall(uintptr_t, bool, bool)>(addr::kDeadAtLoad)(chr, drop, runes);
}

// Packet 45, and the block is not loaded here: the game pays by the packet.
using PayFn = void __fastcall(uintptr_t player, float runes, uintptr_t chr, uint8_t golden, uint8_t by_boss);
void __fastcall hk_pay_far(uintptr_t player, float runes, uintptr_t chr, uint8_t golden, uint8_t by_boss) {
    if (with_them()) {
        const std::lock_guard<std::mutex> hold(g_lock);
        if (!g_ledger.far_away(coop::game::now())) return;  // it has paid us already
        if (runes <= static_cast<float>(kNoRunes)) return;
    }
    coop::at<PayFn>(addr::kPayRunes)(player, runes, chr, golden, by_boss);
}

void on_death_told(const void* packet, uint32_t size, bool before) {
    if (size != sizeof(DeathPacket) || !with_them()) return;
    DeathPacket p;
    std::memcpy(&p, packet, sizeof(p));
    const Enemy e{p.block, p.number};
    if (!valid(e)) return;
    const uint32_t runes = p.runes <= kMostRunes ? p.runes : 0;
    const bool dead = we_are_dead();
    const double now = coop::game::now();
    if (!before) coop::deadbook::fell({p.block, p.number, p.place, p.room, p.runes != 0, false});
    const std::lock_guard<std::mutex> hold(g_lock);
    if (before) g_ledger.told_of_before(e, runes, dead, now);
    else g_ledger.told(e, runes, dead, now);
}
void on_world_put_back() {
    const std::lock_guard<std::mutex> hold(g_lock);
    g_ledger.reset();
}

// ---------------------------------------------------------------- the payment
struct Seen {
    Enemy enemy;
    uintptr_t chr = 0;
    Body body = Body::None;
    bool mine = false;
};
template <class Fn>  // fn(character, enemy)
void each_enemy(Fn fn) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const int sets = man ? peek::value<int>(man + kSets, 0) : 0;
    for (int i = 0; i < sets && i < 0x200; ++i) {
        const uintptr_t set = peek::ptr_at(man + kFirstSet + i * kNextSet);
        const int room = set ? peek::value<int>(set + kRoom, 0) : 0;
        const uintptr_t entries = set ? peek::ptr_at(set + kEntries) : 0;
        for (int n = 0; entries && n < room && n < 0x2000; ++n) {
            const uintptr_t chr = peek::ptr_at(entries + n * kNextEntry);
            Enemy e{};
            if (chr && enemy_of(chr, &e)) fn(chr, e);
        }
    }
}
void look_for(std::vector<Seen>& wanted) {
    each_enemy([&](uintptr_t chr, const Enemy& e) {
        for (Seen& s : wanted) {
            if (!(s.enemy == e)) continue;
            s.chr = chr;
            s.body = done_of(chr) & kRunesDone ? Body::Paid : peek::health(chr, 1) > 0 ? Body::Lives : Body::Dies;
        }
    });
}

// Our world goes, and the characters still stand there: what is dying in our blocks is settled now.
void settle_the_dying() {
    struct Dying {
        Enemy enemy;
        uintptr_t chr;
    };
    std::vector<Dying> dying;
    each_enemy([&](uintptr_t chr, const Enemy& e) {
        const bool falls = peek::value<uint8_t>(chr + kDying, 0) & 0x80 && peek::health(chr, 1) <= 0;
        const uintptr_t state = peek::ptr_at(peek::ptr_at(chr + kModules) + kState);
        const bool dead = peek::value<uint8_t>(state + kStateDead, 1) & 1;
        if (falls && !dead && !(done_of(chr) & kRunesDone)) dying.push_back({e, chr});
    });
    const bool dead = we_are_dead();
    for (const Dying& d : dying) {
        if (!mine(d.enemy.block) || pays_as_boss(d.chr)) continue;
        const float worth = std::max(coop::at<KillPaysFn>(addr::kRunesOf)(d.chr), static_cast<float>(kNoRunes));
        {
            const std::lock_guard<std::mutex> hold(g_lock);
            g_ledger.dying(d.enemy, static_cast<uint32_t>(worth), dead, coop::game::now());
        }
        coop::deadbook::fell({d.enemy.block, d.enemy.number, place_of(d.chr), 0, true, false});  // (it still stands in what our load takes along)
        uint32_t block = d.enemy.block;
        coop::at<void __fastcall(uint32_t*, uintptr_t, uint32_t)>(addr::kTellDeath)(&block, d.chr, static_cast<uint32_t>(worth));
        LOG_INFO("[world] An enemy of %s is dying as our load begins: told the others, %.0f runes", name(d.enemy).c_str(), worth);
    }
}

void pay_out() {
    std::vector<Seen> seen;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        for (const Enemy& e : g_ledger.owed()) seen.push_back({e});
    }
    if (seen.empty()) return;
    look_for(seen);
    for (Seen& s : seen) s.mine = mine(s.enemy.block);
    const bool can = handout::can_take();
    const auto find = [&](const Enemy& e) {
        const auto s = std::find_if(seen.begin(), seen.end(), [&](const Seen& x) { return x.enemy == e; });
        return s == seen.end() ? nullptr : &*s;
    };
    const auto body = [&](const Enemy& e) { const Seen* s = find(e); return s ? s->body : Body::Dies; };  // (told of just now)
    const auto ours = [&](uint32_t block) {
        return std::any_of(seen.begin(), seen.end(), [&](const Seen& s) { return s.enemy.block == block && s.mine; });
    };
    for (;;) {
        Pay p{};
        {
            const std::lock_guard<std::mutex> hold(g_lock);
            if (!g_ledger.next(can, body, ours, coop::game::now(), &p)) return;
        }
        const uintptr_t player = peek::player();
        if (p.runes && player) coop::at<PayFn>(addr::kPayRunes)(player, static_cast<float>(p.runes), 0, 0, 0);  // as 50B3F1 does
        const Seen* const s = find(p.enemy);
        const bool laid = p.drop && s && s->chr && lay_drop(s->chr);
        const bool drawn = p.draw && s && s->chr && draw_lot(s->chr);
        LOG_INFO("[world] Got %u runes for an enemy of %s: our game has not paid for this death%s", p.runes, name(p.enemy).c_str(),
                 laid ? "; what it leaves lies there" : drawn ? "; what it left was drawn for us" : "");
    }
}

// What is owed is one character's.
void look_who() {
    if (!coop::game::in_game()) return;
    const std::wstring who = coop::game::own_character();
    if (who.empty() || who == g_character) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    g_ledger.forget();
    g_character = who;
}

}  // namespace

void tick() {
    look_who();
    g_elsewhere = coop::game::persons_world();
    const Going::Now now = g_going.frame(coop::game::loading(), coop::game::world_gone());
    if (now == Going::Now::Goes) {
        g_left = false;
        if (in_their_world() && coop::game::in_game()) settle_the_dying();
        const std::lock_guard<std::mutex> hold(g_lock);
        g_ledger.load(coop::game::now());
    }
    if (now == Going::Now::Back) {
        const std::lock_guard<std::mutex> hold(g_lock);
        g_ledger.load_ended(coop::game::now());
    }
    if (g_going.gone()) return;
    if (coop::game::now() < g_look_at || !coop::game::in_game()) return;
    g_look_at = coop::game::now() + kEvery;
    pay_out();
}

bool install() {
    const auto redirect = [](const addr::Site& site, const addr::Site& target, const void* fn) {
        if (addr::matches(site) && coop::redirect_call(site, target, fn)) return true;
        LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
        return false;
    };
    g_kill_pays = reinterpret_cast<KillPaysFn*>(addr::detour(addr::kKillPays, reinterpret_cast<void*>(&hk_kill_pays)));
    if (!g_kill_pays) {
        LOG_ERROR("[world] HOOK NOT IN: %s: who loads gets no runes for what falls meanwhile", addr::kKillPays.name);
        return false;
    }
    if (!redirect(addr::kDeadAtLoadCall, addr::kDeadAtLoad, reinterpret_cast<const void*>(&hk_dead_at_load)) ||
        !redirect(addr::kPayRunesFar, addr::kPayRunes, reinterpret_cast<const void*>(&hk_pay_far))) {
        return false;  // (nothing is told us, so nothing is paid; the hooks that are in change nothing by themselves)
    }
    coop::session::Part part;
    part.name = "a kill's runes";
    part.begin = [](Role role, uint32_t) {
        const std::lock_guard<std::mutex> hold(g_lock);
        g_ledger.begin();
        g_left = false;
        g_role = role == Role::Invader ? Role::None : role;
    };
    part.end = [] {
        g_left = g_role != Role::None;
        g_role = Role::None;
        const std::lock_guard<std::mutex> hold(g_lock);
        g_ledger.end();
    };
    coop::session::add_part(part);
    freeplay::keep<g_ledger, g_lock>("runes for kills");
    rests::death_told = &on_death_told;
    rests::world_put_back = &on_world_put_back;
    LOG_INFO("[world] Every kill pays everybody in the session once: in");
    return true;
}

}  // namespace coop::killpay
