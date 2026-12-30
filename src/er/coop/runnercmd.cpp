// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "runnercmd.h"

#include "fpsu_buildcfg.h"

#if FPSU_DIAGNOSTICS

#include "aimemory.h"
#include "behavior.h"
#include "enemies.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "parries.h"
#include "peek.h"
#include "runnerwatch.h"
#include "session.h"
#include "settingsmenu.h"
#include "steam.h"
#include "team.h"
#include "testcmd.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cmath>
#include <cstdlib>
#include <mutex>

namespace coop::runnercmd {

using namespace runnerwatch;
using enemies::loaded;
using enemies::motion_of;
using enemies::runs;
using testcmd::Found;

namespace {

constexpr uintptr_t kSaving = 0xB4;        // ChrIns+: i32, moved every so many frames; -1: not at all (510120)
constexpr uintptr_t kDrawn = 0x1C4;        // ChrIns+: u8, bit 3: in this game's picture (3FBF00)
constexpr uintptr_t kScriptBid = 0x1E4;    // ChrIns+: i32, EMEVD 2004[28] writes it (3F59A0), the bid has it as a summand (3F0836)
constexpr uintptr_t kFar = 0x3FC;          // ChrIns+: float, the square of its distance to our player
constexpr uintptr_t kAction = 8;           // the character's modules+: the action module
constexpr uintptr_t kFlags = 0x40;         // action module+: u64, the action flags; bit 10: this blow can be parried now (444E30)
constexpr uintptr_t kOwnMover = 0x580;     // EnemyIns+: the mover with the AI in it, there also while another game runs it (4D0580)
constexpr uintptr_t kAi = 0xC0;            // that mover+: the AI (2CA700)
constexpr uintptr_t kAttackTimes = 0xDF10; // AI+: the seconds since each attack was asked for (2BCD10): +14h how many,
constexpr uintptr_t kTimes = 0x14, kTime = 0x18, kTimeSize = 0x14;  // +18h {number, seconds, ..}. 2BD140 counts them on
constexpr uintptr_t kNetSync = 0x1E5E0;    // WorldChrMan+: CSNetChrSync*
constexpr uintptr_t kBidNow = 0x1360, kShareNow = 0x1388;  // CSNetChrSync+: u8 (runners.cpp)
constexpr uintptr_t kBidders = 0x1398;     // CSNetChrSync+: the head of the list of who bid for our blocks (4E06D0)

constexpr int kTake = 16384, kGive = -30000;  // more than a boss's 8192 and all of sight and distance; below 0 is no bid
constexpr float kNear = 60, kFront = 6;       // metres
constexpr int kPress = 120;                   // ms

struct Held {
    uint64_t handle = 0;
    int number = 0, stood = 0;  // ours, and what the scripts want
    std::string name;
};
std::vector<Held> g_held;

struct Near {
    Found one;
    bool our_block = false;
};
std::vector<Near> g_near;
double g_looked = -1e9;

bool g_log_runners = false, g_log_parries = false;
uint64_t g_boss = 0;  // `boss log`: this one, 0 none
Attacks g_attacks;
int g_begun = 0;
Changes g_changes;
Parries g_parries;
Timing g_timing;
double g_pressed = -1;  // a press of `parry now` nobody knows the end of yet
int g_presses = 0, g_successes = 0;

std::mutex g_lock;
std::vector<parries::Seen> g_parried;  // from the game's hit tasks

uintptr_t sync() {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? peek::ptr_at(man + kNetSync) : 0;
}

uintptr_t ai_of(uintptr_t chr) { return peek::ptr_at(peek::ptr_at(chr + kOwnMover) + kAi); }
std::vector<Attacks::Entry> attack_times(uintptr_t chr) {
    std::vector<Attacks::Entry> all;
    const uintptr_t ai = ai_of(chr), table = ai ? ai + kAttackTimes : 0;
    const int n = table ? peek::value<int>(table + kTimes, 0) : 0;
    for (int i = 0; i < n && n <= 128; ++i) {
        const uintptr_t e = table + kTime + i * kTimeSize;
        all.push_back({peek::value<int>(e, 0), peek::value<float>(e + 4, 0)});
    }
    return all;
}
// Whom its AI goes for (TARGET_ENE_0): the handle at ChrIns+8, 0 none. On a copy it is what packet 47 said.
uint64_t target_of(uintptr_t chr) {
    const uintptr_t ai = ai_of(chr);
    const uintptr_t target = ai ? coop::at<uintptr_t __fastcall(uintptr_t, uint32_t)>(addr::kAiTarget)(ai, 0) : 0;
    const uintptr_t handle_of = peek::ptr_at(target ? peek::ptr_at(target) + 0xD8 : 0);  // (as 2C70BA asks it)
    if (!handle_of) return 0;
    uint64_t handle = 0;
    const uint64_t* const out = reinterpret_cast<uint64_t*(__fastcall*)(uintptr_t, uint64_t*)>(handle_of)(target, &handle);
    return out ? *out : 0;
}
std::string clock() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char s[24];
    std::snprintf(s, sizeof(s), "%02u:%02u:%02u.%03u", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    return s;
}

// ---------------------------------------------------------------- the bids of a block that is ours
struct Bid {
    uint64_t player = 0;
    int number = 0;
    bool won = false;
};
// For each player: {steam id, +10h..+18h: entries of 0Ch: handle, u16 bid, u8 won} (4D5E20, 4D5D90, 4D5DD0).
std::vector<Bid> bids_for(uint64_t handle) {
    std::vector<Bid> all;
    const uintptr_t s = sync(), head = s ? peek::ptr_at(s + kBidders) : 0;
    uintptr_t node = peek::ptr_at(head);
    for (int n = 0; node && node != head && n < 16; ++n, node = peek::ptr_at(node)) {
        const uintptr_t player = peek::ptr_at(node + 0x10), begin = peek::ptr_at(player ? player + 0x10 : 0),
                        end = peek::ptr_at(player ? player + 0x18 : 0);
        if (!begin || end < begin || end - begin > 0xC * 4096) continue;
        for (uintptr_t e = begin; e + 0xC <= end; e += 0xC) {
            if (peek::value<uint64_t>(e, 0) != handle) continue;
            all.push_back({peek::value<uint64_t>(player, 0), peek::value<uint16_t>(e + 8, 0), (peek::value<uint8_t>(e + 10, 0) & 1) != 0});
            break;
        }
    }
    return all;
}
std::string name_of(uint64_t runner) { return runner == kNobody ? "nobody" : runner == kAnother ? "another" : testcmd::who(runner); }

// Still the one that the last look found. A travel takes them away in between.
bool here(const Near& n) { return loaded(n.one.name) == n.one.ins; }
uint64_t runner_of(const Near& n) {
    if (!here(n)) return kNobody;
    if (runs(n.one.ins)) return coop::steam::self();
    if (!n.our_block) return kAnother;
    for (const Bid& b : bids_for(n.one.handle)) {
        if (b.won) return b.player == coop::steam::self() ? kAnother : b.player;
    }
    return kNobody;
}

const Held* held(uint64_t handle) {
    for (const Held& h : g_held) {
        if (h.handle == handle) return &h;
    }
    return nullptr;
}

// Ours as the game would send it now, and with it the numbers that it is made of; at our own blocks everybody's.
std::string why(const Near& n) {
    const uintptr_t c = n.one.ins;
    const int script = peek::value<int>(c + kScriptBid, 0);
    char s[240];
    std::snprintf(s, sizeof(s), "at %s; our bid %d (moved every %d frame(s), %s, %.1f m, script %d%s)", clock().c_str(),
                  coop::at<int __fastcall(uintptr_t)>(addr::kBidScore)(c), peek::value<int>(c + kSaving, -9),
                  (peek::value<uint8_t>(c + kDrawn, 0) & 8) ? "in the picture" : "out of the picture",
                  std::sqrt(peek::value<float>(c + kFar, 0)), script, held(n.one.name) ? ", from a command" : "");
    std::string line = s;
    if (n.our_block) {
        line += "; the bids:";
        for (const Bid& b : bids_for(n.one.handle)) line += " " + testcmd::who(b.player) + " " + std::to_string(b.number) + (b.won ? "*" : "");
    }
    return line;
}

bool is_boss(const Near& n) {
    const Held* h = held(n.one.name);
    if ((h ? h->stood : peek::value<int>(n.one.ins + kScriptBid, 0)) >= 8192) return true;
    for (const teamlogic::Boss& b : team::logic().own().fight.boss) {
        if (b.name != -1 && b.block == chrname::block(n.one.name) && b.selector == chrname::selector(n.one.name)) return true;
    }
    return false;
}
std::string name_of(uint64_t handle, bool boss) {
    for (const Near& n : g_near) {
        if (n.one.name == handle) return testcmd::text(n.one) + (boss && is_boss(n) ? " (a boss)" : "");
    }
    Found gone;
    gone.handle = uint64_t{chrname::selector(handle) & 0xFFFFF} << 32 | chrname::block(handle);  // (as `text` writes the others)
    return testcmd::text(gone);
}

// ---------------------------------------------------------------- take, give, free
void ask_for_a_round() {
    const uintptr_t s = sync();
    if (!s) return;
    const uint8_t now = 1;
    coop::write(s + kBidNow, &now, 1);
    coop::write(s + kShareNow, &now, 1);
}
void put_back(const Held& h) {
    const uintptr_t chr = loaded(h.handle);
    if (chr && peek::value<int>(chr + kScriptBid, 0) == h.number) coop::write(chr + kScriptBid, &h.stood, sizeof(h.stood));
}

bool hold(const std::string& name, int number) {
    if (!coop::session::in_session()) {
        LOG_INFO("[cmd] runners: no session, so nobody shares out who runs an enemy");
        return true;
    }
    Found one;
    if (!testcmd::pick(name, &one) || one.model == 0) {
        LOG_INFO("[cmd] runners: no enemy %s is loaded here (`chrs` lists them)", name.c_str());
        return true;
    }
    Held* h = const_cast<Held*>(held(one.name));
    if (!h) {
        g_held.push_back({one.name, 0, peek::value<int>(one.ins + kScriptBid, 0), testcmd::text(one)});
        h = &g_held.back();
    }
    h->number = number;
    coop::write(one.ins + kScriptBid, &h->number, sizeof(h->number));
    ask_for_a_round();
    LOG_INFO("[cmd] runners: %s %s; it is %.1f m away, run by %s; the script's number was %d", number == kTake ? "we take" : "we do not run",
             h->name.c_str(), one.metres, runs(one.ins) ? "me" : "another", h->stood);
    return true;
}
bool free_them(const std::string& name) {
    Found one;
    const bool all = name == "all", found = !all && testcmd::pick(name, &one);
    size_t n = 0;
    for (auto it = g_held.begin(); it != g_held.end();) {
        if (!all && !(found && it->handle == one.name)) {
            ++it;
            continue;
        }
        put_back(*it);
        it = g_held.erase(it);
        ++n;
    }
    if (n) ask_for_a_round();
    LOG_INFO("[cmd] runners: %zu given back to the game's own bids, %zu still held", n, g_held.size());
    return true;
}

// Each frame: a script may have written its own number since, and an enemy that was loaded anew has it again.
void keep() {
    if (g_held.empty()) return;
    if (!coop::session::in_session()) {
        for (const Held& h : g_held) put_back(h);
        LOG_INFO("[cmd] runners: the session is over, %zu given back", g_held.size());
        g_held.clear();
        return;
    }
    for (Held& h : g_held) {
        const uintptr_t chr = loaded(h.handle);
        if (!chr) continue;
        const int now = peek::value<int>(chr + kScriptBid, h.number);
        if (now == h.number) continue;
        h.stood = now;
        coop::write(chr + kScriptBid, &h.number, sizeof(h.number));
    }
}

// ---------------------------------------------------------------- parries
void on_parry(const parries::Seen& p) {
    const std::lock_guard lock(g_lock);
    if (g_parried.size() < 64) g_parried.push_back(p);
}

void look_around(double now) {
    if (now - g_looked < 0.5) return;
    g_looked = now;
    g_near.clear();
    const uintptr_t me = peek::player();
    const bool in = coop::session::in_session();
    for (const Found& one : testcmd::found()) {
        if (one.ins == me || one.model == 0 || one.model == 8000 || one.hp <= 0 || one.metres < 0 || one.metres > kNear) continue;
        g_near.push_back({one, in && testcmd::our_block(one.handle)});
    }
}

// ---------------------------------------------------------------- one enemy's attacks
// A line for each motion it begins; tools of er-port read it (boss_eval.py), so its words stay as they are.
void look_at_boss(const Near& n, const Motion& motion, double now) {
    Attacks::Began b;
    if (!g_attacks.see(motion, attack_times(n.one.ins), now, &b)) return;
    std::string target = "nobody";
    float metres = -1;
    if (const uint64_t whom = target_of(n.one.ins)) {
        target = "another";
        for (const Found& one : testcmd::found()) {
            if (peek::value<uint64_t>(one.ins + 8, 0) != whom) continue;
            target = one.ins == peek::player() ? "me" : testcmd::text(one);
            metres = peek::metres_between(n.one.ins, one.ins);
        }
    }
    const int most = peek::max_health(n.one.ins, 0);
    LOG_INFO("[cmd] boss %d: %d begins at %s, %s after %d; run by %s; last begun here: %s; by our AI's table: %s%s; health %d %%; target %s, %.1f m",
             ++g_begun, b.now.number, clock().c_str(), seconds(b.after).c_str(), b.before.number,
             !coop::session::in_session() || runs(n.one.ins) ? "me" : name_of(runner_of(n)).c_str(), seconds(b.seen).c_str(),
             seconds(b.counted).c_str(), b.asked ? " (asked for by it)" : "",
             most > 0 ? int(100.0 * peek::health(n.one.ins, 0) / most + 0.5) : -1, target.c_str(), metres);
}
bool boss(const std::vector<std::string>& w) {
    if (w.size() != 3 || (w[1] != "log" && w[1] != "table")) return false;
    if (w[1] == "log" && w[2] == "0") {
        LOG_INFO("[cmd] boss: the log is off; %d motions", g_begun);
        g_boss = 0;
        return true;
    }
    Found one;
    if (!testcmd::pick(w[2], &one) || one.model == 0) {
        LOG_INFO("[cmd] boss: no enemy %s is loaded here (`chrs` lists them)", w[2].c_str());
        return true;
    }
    const bool ours = !coop::session::in_session() || runs(one.ins);
    if (w[1] == "log") {
        g_boss = one.name;
        g_attacks = Attacks{};
        g_begun = 0;
        LOG_INFO("[cmd] boss: a line for each motion of %s from now on; it is run by %s", testcmd::text(one).c_str(), ours ? "me" : "another");
        return true;
    }
    std::string line;
    for (const Attacks::Entry& e : attack_times(one.ins)) line += (line.empty() ? " " : ", ") + std::to_string(e.number) + " " + seconds(e.passed);
    const double ago = aimemory::heard_ago(one.name);
    const std::string told = ours ? "" : ago < 0 ? " (NOBODY has told us of it)" : " (told by who runs it, the last time " + seconds(static_cast<float>(ago)) + " ago)";
    LOG_INFO("[cmd] boss table of %s, run by %s: this game's AI last asked for%s%s", testcmd::text(one).c_str(), ours ? "me" : "another",
             line.empty() ? " nothing yet" : line.c_str(), told.c_str());
    struct Direct {
        bool read(uintptr_t at, void* out, size_t n) const { return coop::read(at, out, n); }
    };
    aimemory::Memory m;
    if (!aimemory::read(Direct{}, ai_of(one.ins), &m)) return true;
    std::string numbers, timers;
    for (int i = 0; i < aimemory::kNumbers; ++i) {
        char s[32];
        std::snprintf(s, sizeof(s), " %d=%g", i, aimemory::seconds(m.number[i]));  // (a script's numbers are floats)
        if (m.number[i]) numbers += s;
    }
    for (int i = 0; i < aimemory::kTimers; ++i) {
        if (m.timer[i] > 0) timers += " " + std::to_string(i) + ": " + seconds(m.timer[i]);
    }
    LOG_INFO("[cmd] boss table: its script's numbers:%s; its timers, still to run:%s", numbers.empty() ? " all 0" : numbers.c_str(),
             timers.empty() ? " none" : timers.c_str());
    return true;
}

void press(const Near& n, const Motion& motion, double now) {
    settingsmenu_inject(0, 0, 0, 0, 0, 255, 0, kPress);
    g_pressed = now;
    ++g_presses;
    LOG_INFO("[cmd] parry now: L2 pressed at %s of %s, %.1f m away, run by %s; the signal of this blow comes at %.2f s; %d left",
             text(motion).c_str(), testcmd::text(n.one).c_str(), n.one.metres, name_of(runner_of(n)).c_str(),
             g_timing.known(n.one.name, motion.number), g_timing.left());
}

void frame(double now) {
    look_around(now);
    const uint64_t self = coop::steam::self();
    std::vector<Parries::Stagger> staggers;
    const Near* front = nullptr;
    Motion of_front;
    for (const Near& n : g_near) {
        if (!here(n)) continue;
        const Motion motion = motion_of(n.one.ins);
        if (g_log_runners && coop::session::in_session()) {
            g_changes.see(n.one.name, runner_of(n), self, motion, now, [&n] { return why(n); });
        }
        if (g_log_parries) g_parries.see(n.one.name, motion, now, &staggers);
        if (n.one.name == g_boss) look_at_boss(n, motion, now);
        if (!front && n.one.metres <= kFront && peek::health(n.one.ins, 0) > 0) front = &n, of_front = motion;
    }
    if (front && g_timing.left() > 0) {
        const uintptr_t action = behavior::module_of(front->one.ins, kAction);
        const bool signal = action && (peek::value<uint64_t>(action + kFlags, 0) >> 10 & 1);
        if (g_timing.see(front->one.name, of_front, signal, now)) press(*front, of_front, now);
    }

    std::vector<parries::Seen> parried;
    {
        const std::lock_guard lock(g_lock);
        parried.swap(g_parried);
    }
    for (const parries::Seen& p : parried) {
        if (p.ours) ++g_successes, g_pressed = -1;
        if (!g_log_parries) continue;
        std::string by = "?";
        for (const Near& n : g_near) {
            if (n.one.name == p.enemy) by = name_of(runner_of(n));
        }
        LOG_INFO("[cmd] parry %d: %s, against %s, run by %s; its motion %s%s", g_parries.parried(p.enemy, p.motion, now),
                 p.ours ? "ours" : "a teammate's copy", name_of(p.enemy, true).c_str(), by.c_str(), text(p.motion).c_str(),
                 p.again ? "; it was parried in this swing already" : "");
    }
    for (const Parries::Stagger& s : staggers) {
        std::string by = "?";
        for (const Near& n : g_near) {
            if (n.one.name == s.who) by = name_of(runner_of(n));
        }
        LOG_INFO("[cmd] stagger: %s, run by %s: motion %s, before it %s", name_of(s.who, true).c_str(), by.c_str(), text(s.now).c_str(),
                 text(s.before).c_str());
    }
    for (const Parries::Came& c : g_parries.came(now)) {
        if (c.after >= 0) {
            LOG_INFO("[cmd] parry %d: the stagger came %.2f s later (motions%s)", c.number, c.after, c.trail.text().c_str());
        } else {
            LOG_INFO("[cmd] parry %d: NO STAGGER within %.0f s (motions%s)", c.number, Parries::kAfter,
                     c.trail.text().empty() ? ": the same went on" : c.trail.text().c_str());
        }
    }
    if (g_pressed >= 0 && now - g_pressed > 1) {
        g_pressed = -1;
        LOG_INFO("[cmd] parry now: that press parried nothing (%d of %d did)", g_successes, g_presses);
    }
    for (const Changes::Change& c : g_changes.told(now)) {
        LOG_INFO("[cmd] runner: %s: from %s to %s %s. Before it %s; %.2f s later %s%s%s%s", name_of(c.who, true).c_str(),
                 name_of(c.from).c_str(), name_of(c.to).c_str(), c.why.c_str(), text(c.before).c_str(), c.told - c.at,
                 text(c.later).c_str(), c.trail.text().empty() ? ", the same went on" : (", in between" + c.trail.text()).c_str(),
                 c.trail.anew() ? ", ONE BEGAN ANEW" : "", c.here ? "" : ", then it was no longer near or loaded");
    }
}

}  // namespace

void install() { parries::on_seen = &on_parry; }

bool command(const std::vector<std::string>& w) {
    if (w[0] == "boss") return boss(w);
    if (w[0] == "runners") {
        if (w.size() == 1) {
            for (const Held& h : g_held) {
                const uintptr_t chr = loaded(h.handle);
                LOG_INFO("[cmd] runners: %s %s; %s", h.number == kTake ? "taken:" : "given away:", h.name.c_str(),
                         !chr ? "not loaded here now" : runs(chr) ? "we run it" : "we do not run it");
            }
            LOG_INFO("[cmd] runners: %zu held, log %s", g_held.size(), g_log_runners ? "on" : "off");
            return true;
        }
        if (w.size() != 3) return false;
        if (w[1] == "take") return hold(w[2], kTake);
        if (w[1] == "give") return hold(w[2], kGive);
        if (w[1] == "free") return free_them(w[2]);
        if (w[1] != "log") return false;
        g_log_runners = w[2] != "0";
        g_changes.clear();
        LOG_INFO("[cmd] runners: a line for each change of runner within %.0f m: %s", kNear, g_log_runners ? "on" : "off");
        return true;
    }
    if (w[0] != "parry" || w.size() < 3 || w.size() > 4) return false;
    if (w[1] == "log" && w.size() == 3) {
        g_log_parries = w[2] != "0";
        g_parries.clear();
        LOG_INFO("[cmd] parry: a line for each parry and each stagger of one: %s", g_log_parries ? "on" : "off");
        return true;
    }
    if (w[1] != "now") return false;
    const int times = std::atoi(w[2].c_str()), ms = w.size() == 4 ? std::atoi(w[3].c_str()) : 0;
    g_timing.begin(times, ms);
    g_presses = g_successes = 0;
    g_pressed = -1;
    LOG_INFO("[cmd] parry now: %d time(s), %d ms %s the signal of a blow, at the nearest enemy within %.0f m", times, std::abs(ms),
             ms < 0 ? "before" : "after", kFront);
    return true;
}

void tick() {
    keep();
    if (g_log_runners || g_log_parries || g_boss || g_timing.left() > 0 || g_pressed >= 0) {
        frame(coop::game::now());
    } else {
        const std::lock_guard lock(g_lock);
        g_parried.clear();
    }
}

}  // namespace coop::runnercmd

#else

namespace coop::runnercmd {
void install() {}
bool command(const std::vector<std::string>&) { return false; }
void tick() {}
}  // namespace coop::runnercmd

#endif
