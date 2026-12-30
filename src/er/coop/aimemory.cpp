// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "aimemory.h"

#include "../protocol.h"
#include "enemies.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "rules.h"
#include "runners.h"
#include "session.h"
#include "signfight.h"
#include "sessionpart.h"
#include "steam.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <utility>

namespace coop::aimemory {
namespace {

namespace proto = coop::protocol;
using coop::session::Role;

#pragma pack(push, 1)
struct MindMsg {
    proto::Header h;
    uint64_t enemy;  // its name (chrname.h)
    uint8_t what;    // kChanges, kWhole: `count` entries follow; kAsk, kAskOurs: `count` more handles
    uint8_t count;
};
#pragma pack(pop)
static_assert(sizeof(MindMsg) == 5 + 8 + 1 + 1);
static_assert(kNumbers + kTimers + kAttacks + 1 <= 255);

// kWhole: whatever is not named is empty. kAsk: who runs them, please tell all; kAskOurs: I run them, who had them before me?
constexpr uint8_t kChanges = 0, kWhole = 1, kAsk = 2, kAskOurs = 3;
constexpr uintptr_t kMovedEvery = 0xB4;  // ChrIns+: i32, the game moves it each so many frames; -1: not at all
constexpr uintptr_t kModel = 0x64;       // ChrIns+: i32, the number of cNNNN
constexpr double kEvery = 0.1;  // seconds: all enemies are looked through so often, those that we run in each frame

struct Game {
    bool read(uintptr_t at, void* out, size_t n) const { return coop::read(at, out, n); }
    bool write(uintptr_t at, const void* in, size_t n) const { return coop::write(at, in, n); }
};

std::mutex g_lock;  // for g_minds: the AIs are stepped on the game's own threads
Minds g_minds;
std::atomic<bool> g_live{false};  // the last tick was one of a session, in the world
std::atomic<uint32_t> g_put_back{0};
std::vector<uint64_t> g_ours;  // the enemies that we ran at the last look at all
bool g_session = false, g_on = true;
double g_look_at = 0;
uint32_t g_told = 0, g_heard = 0;
chrname::Check g_check;
bool g_counted = false;  // the log has said how many enemies are known by their names
#if FPSU_DIAGNOSTICS
std::unordered_map<uint64_t, double> g_heard_of;  // when, of whom
#endif

// (A guest whose session has begun still stands at home for a moment; and not in the world of a fight at a sign.)
bool on() {
    return g_session && g_on && coop::session::in_session() && coop::game::in_game() && !coop::game::loading() && !coop::game::persons_world();
}

bool others() {
    for (const coop::session::Member& m : coop::session::members()) {
        if (m.id != coop::steam::self() && m.role != Role::Invader) return true;
    }
    return false;
}

bool send(uint64_t to, uint64_t enemy, uint8_t what, const void* rest, size_t count, size_t size) {
    const MindMsg m = {{proto::kMagic, proto::kMind}, enemy, what, static_cast<uint8_t>(count)};
    std::vector<uint8_t> data(sizeof(m) + count * size);
    std::memcpy(data.data(), &m, sizeof(m));
    if (count) std::memcpy(data.data() + sizeof(m), rest, count * size);
    return coop::session::send(to, data.data(), static_cast<uint32_t>(data.size()));
}
void tell(const std::vector<Word>& words) {
    std::vector<uint64_t> ask[2];
    for (const Word& w : words) {
        if (w.ask) ask[w.ours].push_back(w.enemy);
        else if (send(w.to, w.enemy, w.whole ? kWhole : kChanges, w.entries.data(), w.entries.size(), sizeof(Entry))) ++g_told;
    }
    for (const auto& all : ask) {
        for (size_t at = 0; at < all.size(); at += 256) {  // (after a load: every enemy there)
            send(0, all[at], &all == ask ? kAsk : kAskOurs, all.data() + at + 1, std::min<size_t>(all.size() - at - 1, 255), sizeof(uint64_t));
        }
    }
}

// Between the script's Initialize and its first choice (2DA1B0 only notes that the first has been called). `fight`: AI+D980h.
void __fastcall hk_begun(uintptr_t fight) {
    coop::at<void __fastcall(uintptr_t)>(addr::kFightBegun)(fight);
    if (!g_live) return;
    const uintptr_t ai = fight - kFightAt, mover = peek::ptr_at(ai);
    const uintptr_t chr_of = mover ? peek::ptr_at(peek::ptr_at(mover) + 0x30) : 0;  // as 2C721D asks the AI for its character
    const uintptr_t chr = chr_of ? reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(chr_of)(mover) : 0;
    const uint64_t handle = chr ? enemies::name_of(chr) : 0;
    Memory memory;
    if (!chrname::valid(handle) || !enemies::runs(chr) || !read(Game{}, ai, &memory)) return;
    const std::lock_guard lock(g_lock);
    if (!g_minds.begun(handle, &memory, coop::game::now()) || !write_script(Game{}, ai, memory)) return;
    if (++g_put_back <= 20) {
        LOG_INFO("[coop] Enemies: /%08X goes on with its fight here; what its script had noted stands there again",
                 chrname::selector(handle));
    }
}

void on_message(uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
    MindMsg m;
    if (!on() || coop::signfight::apart(from) || size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    const bool ask = m.what == kAsk || m.what == kAskOurs;
    if (!chrname::valid(m.enemy) || size < sizeof(m) + m.count * (ask ? sizeof(uint64_t) : sizeof(Entry))) return;
    std::unique_lock lock(g_lock);
    if (ask) {
        std::vector<uint64_t> asked(m.count + 1u, m.enemy);
        if (m.count) std::memcpy(asked.data() + 1, data + sizeof(m), m.count * sizeof(uint64_t));
        for (const uint64_t one : asked) g_minds.hear({one, false, true, m.what == kAskOurs, {}, 0}, from, false, nullptr, coop::game::now(), nullptr);
        return;
    }
    const uintptr_t chr = enemies::loaded(m.enemy), ai = chr ? enemies::ai_of(chr) : 0;
    Memory memory;
    if (!ai || !read(Game{}, ai, &memory)) return;  // (whoever loads it later is told all of it)
    Word w{m.enemy, m.what == kWhole, false, false, std::vector<Entry>(m.count), 0};
    if (m.count) std::memcpy(w.entries.data(), data + sizeof(m), m.count * sizeof(Entry));
    std::vector<Word> say;
    if (g_minds.hear(w, from, enemies::runs(chr), &memory, coop::game::now(), &say)) write(Game{}, ai, memory), ++g_heard;
#if FPSU_DIAGNOSTICS
    g_heard_of[m.enemy] = coop::game::now();
#endif
    lock.unlock();
    tell(say);
}

void forget() {
    g_live = false;
    g_ours.clear();
    const std::lock_guard lock(g_lock);
    g_minds.clear();
}
void begin(Role role, uint32_t) {
    g_session = role != Role::Invader;
    forget();
    g_told = g_heard = g_put_back = 0;
    g_check.clear();
    g_counted = false;
#if FPSU_DIAGNOSTICS
    g_heard_of.clear();
#endif
}
void end() {
    if (g_session) {
        LOG_INFO("[coop] Enemies: what their AIs remember was told %u time(s) in this visit, heard %u time(s), and put back at the "
                 "beginning of %u fight(s)", g_told, g_heard, g_put_back.load());
    }
    g_session = false;
    forget();
}

}  // namespace

void tick() {
    if (!on()) return g_live ? forget() : void();  // (a load makes the AIs anew)
    const double now = coop::game::now();
    std::vector<Word> say;
    Memory memory;
    int all = 0, known = 0;
    bool acts = false;
    std::unique_lock lock(g_lock);
    g_live = true;
    const auto look = [&](uint64_t name, uintptr_t chr) {
        const uintptr_t ai = chrname::valid(name) && chr ? enemies::ai_of(chr) : 0;
        if (!ai || !read(Game{}, ai, &memory)) return false;
        const bool ours = enemies::runs(chr), stands = peek::value<int32_t>(chr + kMovedEvery, 0) == -1;
        ++known;
        for (const Attack& a : memory.attack) acts = acts || (ours && a.passed < 0.5f);
        if (g_minds.look(name, ours, stands, &memory, now, &say)) write(Game{}, ai, memory);
        return ours;
    };
    if (now < g_look_at) {
        for (const uint64_t handle : g_ours) look(handle, enemies::loaded(handle));
    } else {
        g_look_at = now + kEvery;
        const std::vector<uint64_t> before = std::exchange(g_ours, {});
        uint64_t one = 0;
        enemies::each([&](uintptr_t chr) {
            const uint64_t name = enemies::name_of(chr);
            const int model = peek::value<int>(chr + kModel, 0);
            if (model != 0 && model != 8000) ++all, one = name;  // (no person, no horse)
            if (enemies::loaded(name) == chr && look(name, chr)) g_ours.push_back(name);
        });
        std::sort(g_ours.begin(), g_ours.end());
        if (!std::includes(before.begin(), before.end(), g_ours.begin(), g_ours.end())) runners::came_to_us();
        g_minds.looked(now);
        if (all && !g_counted) {
            g_counted = true;
            LOG_INFO("[coop] Enemies: %d loaded here, %d with a name and a memory that we know, %zu of them run by us", all, known, g_ours.size());
        }
        if (g_check.seen(all, known, now) == chrname::Check::Say::Nobody) {
            LOG_ERROR("[coop] Enemies: %d are loaded here and NONE is known by its name (one is %08X %08X): cooldowns and parries do not go "
                      "from game to game", all, chrname::selector(one), chrname::block(one));
        }
    }
    lock.unlock();
    tell(say);
    if (g_check.told(acts, others(), g_told, now) == chrname::Check::Say::Silent) {
        LOG_ERROR("[coop] Enemies: ours have been fighting for a minute, and NOTHING of it was told to the others: cooldowns do not go from "
                  "game to game");
    }
}

void world_put_back() {
    const std::lock_guard lock(g_lock);
    g_minds.put_back();
}

void fight_lost(uint64_t name) {
    if (!on()) return;
    const uintptr_t chr = enemies::loaded(name), ai = chr ? enemies::ai_of(chr) : 0;
    Memory memory;
    if (!ai || !read(Game{}, ai, &memory)) return;
    const std::lock_guard lock(g_lock);
    g_minds.lost_fight(name, &memory);
    write(Game{}, ai, memory);
    LOG_INFO("[coop] Enemies: /%08X remembers nothing of the lost fight", chrname::selector(name));
}

void install() {
    coop::rules::redirect(addr::kFightBegunCall, addr::kFightBegun, reinterpret_cast<const void*>(&hk_begun));  // (says so if not)
    coop::session::Part part;
    part.name = "the enemies' memory";
    part.first = part.last = proto::kMind;
    part.begin = &begin;
    part.message = &on_message;
    part.end = &end;
    coop::session::add_part(part);
}

#if FPSU_DIAGNOSTICS
void set_on(bool on) {
    g_on = on;
    forget();
    LOG_INFO("[cmd] cooldowns: %s", on ? "what an enemy's AI remembers goes with it to the game that runs it next"
                                       : "each game's AIs remember only what they did here, as in the game");
}
double heard_ago(uint64_t name) {
    const auto it = g_heard_of.find(name);
    return it == g_heard_of.end() ? -1 : coop::game::now() - it->second;
}
#endif

}  // namespace coop::aimemory
