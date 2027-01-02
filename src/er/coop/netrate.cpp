// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "netrate.h"

#include "game.h"
#include "hook.h"
#include "log.h"
#include "netwalk.h"
#include "peek.h"
#include "sendrate.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace coop::netrate {
namespace {

using netwalk::Copy;
using netwalk::Settings;
using netwalk::Walk;

// Both walkers: the character (+A8h). NetAIManipulator (enemies, people, horses) and NetworkManipulator (players).
constexpr uintptr_t kChr = 0xA8;
struct Fields {
    uintptr_t to, go, facing, turn, at_once, turn_at_once, since;
};
constexpr Fields kEnemy = {0xC0, 0xE0, 0xD0, 0xF0, 0x100, 0x101, 0x104};
constexpr Fields kPlayer = {0xE0, 0x100, 0xF0, 0x110, 0x120, 0x121, 0x148};
constexpr uintptr_t kWarp = 0xA0;             // NetAIManipulator+: networkWarpDist, m/s
constexpr float kPlayerJump = 20.0f;          // m/s (2A07FA0)
constexpr double kEnemySlack = 1.1, kPlayerSlack = 1.05;  // 2A2FA88, 2A303E8
constexpr uintptr_t kNetHandle = 0x70;        // ChrIns+: u32[2]
constexpr uintptr_t kMoves = 0x414;           // ChrIns+: how it is moved in this frame: 0 whole, 1 in part, 2 not at all
constexpr int kNotAtAll = 2;
constexpr uintptr_t kNetSync = 0x1E5E0;        // WorldChrMan+: CSNetChrSync*

double clock_now() {
    static const double per_tick = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1.0 / static_cast<double>(f.QuadPart);
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * per_tick;
}

bool g_ready = false;
// Off: all is the game's. OwnRate: only a jump that is none is changed. Ours: above the game's own rate.
enum class Mode { Off, OwnRate, Ours };
std::atomic<Mode> g_mode{Mode::Off};
std::atomic<int> g_smooth_ms{33}, g_rate{0};
std::atomic<bool> g_dynamic{true}, g_take{true};
bool ours() { return g_mode.load(std::memory_order_relaxed) == Mode::Ours; }
netwalk::Frames g_frames;

Settings settings() {
    Settings s;
    s.smooth = g_smooth_ms.load(std::memory_order_relaxed) / 1000.0;
    s.dynamic = g_dynamic.load(std::memory_order_relaxed);
    s.period = 1.0 / std::max(kVanilla, g_rate.load(std::memory_order_relaxed));
    s.own_rate = !ours();
    return s;
}

// One place for each character that another game moves, by its walker. A character is moved by one thread at a time; the game
// moves several at once. Places are given out under the lock.
struct Slot {
    std::atomic<uintptr_t> walker{0};
    std::atomic<double> used{0};
    std::atomic<int> margin{-1};  // ms, for the name plate's thread
    std::atomic<int> every{1};    // Walk::every at its last place
    std::atomic<double> seen{0};  // when our tick first saw it lower than that, 0: not yet
    Copy copy;
};
constexpr int kSlots = 2048, kProbe = 16;
Slot g_slots[kSlots];
std::mutex g_slots_lock;

Slot* slot_of(uintptr_t walker, bool make) {
    const uint32_t h = static_cast<uint32_t>(walker >> 4) * 2654435761u >> 16;
    for (int i = 0; i < kProbe; ++i) {
        Slot& s = g_slots[(h + i) % kSlots];
        if (s.walker.load(std::memory_order_acquire) == walker) return &s;
    }
    if (!make) return nullptr;
    const double now = clock_now();
    const std::lock_guard<std::mutex> lock(g_slots_lock);
    for (int i = 0; i < kProbe; ++i) {
        Slot& s = g_slots[(h + i) % kSlots];
        if (s.walker.load(std::memory_order_relaxed) && now - s.used < 10) continue;
        s.walker.store(0, std::memory_order_relaxed);
        s.copy.clear(settings());
        s.margin = -1;
        s.every = 1;
        s.seen = 0;
        s.used = now;
        s.walker.store(walker, std::memory_order_release);
        return &s;
    }
    return nullptr;
}

// For the log, since its last line.
std::atomic<uint32_t> g_places{0}, g_jumps{0}, g_walked{0}, g_stalls{0}, g_hands{0}, g_packets{0}, g_in_frame{0}, g_packets_most{0}, g_left_out{0};
std::atomic<float> g_lead{0};
std::atomic<int> g_margin_least{1000}, g_margin_most{0};

template <class T>
void at_most(std::atomic<T>& a, T v) {
    if (v > a.load(std::memory_order_relaxed)) a.store(v, std::memory_order_relaxed);
}

std::mutex g_runners_lock;
netwalk::Runners g_runners;

uint64_t name_of(uintptr_t chr) {
    uint32_t h[2] = {};
    return chr && coop::read(chr + kNetHandle, h, sizeof(h)) ? netwalk::name_of(h[0], h[1]) : 0;
}

template <class T>
T& field(uintptr_t walker, uintptr_t offset) { return *reinterpret_cast<T*>(walker + offset); }

// A place has come and the game has reckoned with it: ours over it. (The walker is the game's own argument, just written to.)
void walk_as_we_do(uintptr_t walker, const Fields& f, bool enemy) {
    Slot* slot = slot_of(walker, true);
    if (!slot) return;
    const double now = clock_now();
    slot->used.store(now, std::memory_order_relaxed);
    if (enemy && ours()) {
        const uint64_t who = name_of(field<uintptr_t>(walker, kChr));
        const std::lock_guard<std::mutex> lock(g_runners_lock);
        slot->copy.runner(g_runners.changes(who));
    }
    Walk w;
    std::memcpy(w.to, &field<float>(walker, f.to), sizeof(w.to));
    std::memcpy(w.go, &field<float>(walker, f.go), sizeof(w.go));
    std::memcpy(w.turn, &field<float>(walker, f.turn), sizeof(w.turn));
    w.facing = field<float>(walker, f.facing + 4);
    w.at_once = field<uint8_t>(walker, f.at_once) != 0;
    w.turn_at_once = field<uint8_t>(walker, f.turn_at_once) != 0;
    w.since = field<float>(walker, f.since);
    w.limit = enemy ? field<float>(walker, kWarp) : kPlayerJump;
    w.slack = enemy ? kEnemySlack : kPlayerSlack;
    w.enemy = enemy;
    w.every = every(field<uintptr_t>(walker, kChr));
    const double seen = slot->seen.exchange(0, std::memory_order_relaxed);
    w.seen = seen > 0 ? now - seen : 0;
    slot->every.store(w.every, std::memory_order_relaxed);
    slot->copy.place(&w, g_frames, now, settings());
    std::memcpy(&field<float>(walker, f.to), w.to, sizeof(w.to));
    std::memcpy(&field<float>(walker, f.go), w.go, sizeof(w.go));
    std::memcpy(&field<float>(walker, f.turn), w.turn, sizeof(w.turn));
    field<float>(walker, f.facing + 4) = w.facing;
    field<uint8_t>(walker, f.at_once) = w.at_once;
    field<uint8_t>(walker, f.turn_at_once) = w.turn_at_once;

    const netwalk::Stats n = slot->copy.take_stats();
    const int margin = static_cast<int>(slot->copy.smoothing() * 1000.0 + 0.5);
    slot->margin.store(margin, std::memory_order_relaxed);
    g_places.fetch_add(n.places, std::memory_order_relaxed);
    // (A rider is where the horse is. While the horse is moved seldom, the rider's own way to each place grows, and means nothing. And
    // who is in a map that is not loaded here is told all the same, but our game does not move them at all: 3D5AA0 throws each way away.)
    if (enemy || (w.every <= 1 && peek::value<int>(field<uintptr_t>(walker, kChr) + kMoves, 0) != kNotAtAll)) {
        g_jumps.fetch_add(n.jumps, std::memory_order_relaxed);
        g_walked.fetch_add(n.walked, std::memory_order_relaxed);
    }
    g_stalls.fetch_add(n.stalls, std::memory_order_relaxed);
    g_hands.fetch_add(n.hands, std::memory_order_relaxed);
    at_most(g_lead, n.lead);
    at_most(g_margin_most, margin);
    if (margin < g_margin_least) g_margin_least = margin;
}

using EnemyFn = void(__fastcall*)(uintptr_t walker, uintptr_t record);
using PlayerFn = void(__fastcall*)(uintptr_t walker);
using ResetFn = void(__fastcall*)(uintptr_t walker, const float* place, const float* facing);
EnemyFn g_enemy = nullptr;
PlayerFn g_player = nullptr;
ResetFn g_reset = nullptr;

void __fastcall hk_enemy(uintptr_t walker, uintptr_t record) {
    g_enemy(walker, record);
    if (record && g_mode.load(std::memory_order_relaxed) != Mode::Off) walk_as_we_do(walker, kEnemy, true);
}

void __fastcall hk_player(uintptr_t walker) {
    g_player(walker);
    if (g_mode.load(std::memory_order_relaxed) != Mode::Off) walk_as_we_do(walker, kPlayer, false);
}

// Another game moves the character from now on. The game has put the walker where it stands, without a speed.
void __fastcall hk_reset(uintptr_t walker, const float* place, const float* facing) {
    g_reset(walker, place, facing);
    if (!ours()) {
        if (Slot* slot = slot_of(walker, false)) slot->copy.leaves_us(nullptr, settings());  // (what it did before we had it is over)
        return;
    }
    const uintptr_t chr = field<uintptr_t>(walker, kChr);
    // A place that came while we ran it was never looked at: it is as old as our time with it.
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    uint32_t handle[2] = {};
    if (man && peek::ptr_at(man + kNetSync) && coop::read(chr + kNetHandle, handle, sizeof(handle))) {
        coop::at<uintptr_t __fastcall(uintptr_t, uint32_t*)>(addr::kNewestPlace)(man, handle);
    }
    // (The game goes on counting from when it last was another's.)
    field<float>(walker, kEnemy.since) = 0;
    field<uint8_t>(walker, kEnemy.at_once) = field<uint8_t>(walker, kEnemy.turn_at_once) = 0;
    Slot* slot = slot_of(walker, true);
    if (!slot) return;
    slot->used.store(clock_now(), std::memory_order_relaxed);
    float speed[3];
    // (Faster than its jumps: that was one.)
    const bool ran = sendrate::speed_of(peek::value<uint64_t>(chr + kNetHandle, 0), speed) && netwalk::length(speed) <= field<float>(walker, kWarp);
    slot->copy.leaves_us(ran ? speed : nullptr, settings());
    if (!ran) return;
    for (int i = 0; i < 3; ++i) {  // it walks on until the new runner is heard
        field<float>(walker, kEnemy.go + 4 * i) = speed[i];
        field<float>(walker, kEnemy.to + 4 * i) += static_cast<float>(speed[i] * netwalk::kCoast);
    }
}

uint64_t g_from = 0;  // the network's thread alone

// The game takes all the packets of places that wait, one after another, in each frame: this is where it asks for the next one.
int __fastcall read_one(uintptr_t man, uint32_t number, uint8_t* packet, uint32_t room) {
    g_from = 0;
    const int size = coop::at<int __fastcall(uintptr_t, uint32_t, uint8_t*, uint32_t)>(addr::kReceiveAnyone)(man, number, packet, room);
    if (size <= 0) return size;
    g_packets.fetch_add(1, std::memory_order_relaxed);
    g_in_frame.fetch_add(1, std::memory_order_relaxed);
    if (!g_from || !ours()) return size;
    int out = 0;
    const double now = clock_now();
    const std::lock_guard<std::mutex> lock(g_runners_lock);
    const int left = netwalk::filter(packet, size, [&](uint64_t who) { return g_runners.takes(who, g_from, now); }, &out);
    if (out) g_left_out.fetch_add(out, std::memory_order_relaxed);
    return left;
}

void forget() {
    {
        const std::lock_guard<std::mutex> lock(g_slots_lock);
        for (Slot& s : g_slots) s.walker = 0;
    }
    const std::lock_guard<std::mutex> lock(g_runners_lock);
    g_runners.clear();
}

void say_minute() {
    static double said = 0;
    const double now = clock_now(), s = now - said;
    if (said && s < 60) return;
    said = now;
    const uint32_t places = g_places.exchange(0), jumps = g_jumps.exchange(0), walked = g_walked.exchange(0), stalls = g_stalls.exchange(0);
    const uint32_t hands = g_hands.exchange(0), packets = g_packets.exchange(0), most = g_packets_most.exchange(0), out = g_left_out.exchange(0);
    const int least = g_margin_least.exchange(1000), highest = g_margin_most.exchange(0);
    const float lead = g_lead.exchange(0);
    if (s > 90 || !places) return;
    if (!ours()) {
        LOG_INFO("[coop] Characters that others move, last minute, at the game's own rate: %.0f places a second, %u jumps, %u walked that the "
                 "game would have made jumps", places / s, jumps, walked);
        return;
    }
    LOG_INFO("[coop] Characters that others move, last minute: %.0f places a second, margins %d to %d ms, %u came too late for one, %u jumps, "
             "%u walked that the game would have made jumps; %u changes of hands (%.2f m given up at most), %u places of an old runner left "
             "out; %.0f packets a second, %u in one frame at most",
             places / s, std::min(least, highest), highest, stalls, jumps, walked, hands, lead, out, packets / s, most);
}

}  // namespace

bool install() {
    const auto hook = [](auto& original, const addr::Site& site, auto* ours) {
        original = reinterpret_cast<std::decay_t<decltype(original)>>(addr::detour(site, reinterpret_cast<void*>(ours)));
        if (!original) LOG_ERROR("[coop] Network updates: %s was not hooked: %s", site.name, last_error());
        return original != nullptr;
    };
    // g_mode keeps all of them still until every one of them is in.
    bool ok = hook(g_enemy, addr::kPlaceWalk, &hk_enemy);
    ok = hook(g_player, addr::kPacketWalk, &hk_player) && ok;
    ok = hook(g_reset, addr::kPlaceWalkReset, &hk_reset) && ok;
    if (!addr::matches(addr::kPlacesReadOne) ||
        !coop::redirect_call(addr::kPlacesReadOne, addr::kReceiveAnyone, reinterpret_cast<const void*>(&read_one))) {
        LOG_ERROR("[coop] Network updates: %s was not redirected: %s", addr::kPlacesReadOne.name, last_error());
        ok = false;
    }
    g_ready = ok;
    if (!ok) LOG_ERROR("[coop] Network updates: the receiving side is not whole: other games' characters walk as the game has it");
    return ok;
}

void set_smoothing(int ms) { g_smooth_ms = std::max(0, std::min(kMaxSmoothing, ms)); }
void set_dynamic(bool on) { g_dynamic = on; }

int every(uintptr_t chr) { return std::max(1, peek::value<int>(chr + 0xB4, 1)); }

int smoothing_ms(uintptr_t manip) {
    const Slot* s = manip && ours() ? slot_of(manip, false) : nullptr;
    return s && clock_now() - s->used < 3 ? s->margin.load() : -1;
}

void places_from(uint64_t player) { g_from = player; }

// Since when our game moves somebody more often than at their last place: that is, sees them.
void look_who_is_seen() {
    const double now = clock_now();
    for (Slot& s : g_slots) {
        const int was = s.every.load(std::memory_order_relaxed);
        const uintptr_t walker = s.walker.load(std::memory_order_acquire);
        if (was < netwalk::kSeldomLooked || !walker || now - s.used > netwalk::kGapMost || s.seen.load(std::memory_order_relaxed) > 0) continue;
        if (every(peek::ptr_at(walker + kChr)) < was) s.seen.store(now, std::memory_order_relaxed);
    }
}

void tick(int rate) {
    g_frames.frame(clock_now());
    if (ours()) look_who_is_seen();
    at_most(g_packets_most, g_in_frame.exchange(0));
    const Mode mode = !g_ready || !g_take ? Mode::Off : rate > kVanilla ? Mode::Ours : Mode::OwnRate;
    g_rate = rate;
    if (mode != g_mode) {
        g_mode = mode;
        forget();
        LOG_INFO("[coop] Network updates: other games' characters walk %s from here",
                 mode == Mode::Off ? "as the game has it" : mode == Mode::OwnRate ? "at the game's own rate, without its false jumps"
                 : g_dynamic ? "with a margin of 25 to 200 ms, each its own" : "with the margin of NetworkSmoothing");
    }
    static bool was_loading = false;
    const bool loading = game::loading();
    if (loading && !was_loading) forget();
    was_loading = loading;
    say_minute();
}

// The game saves on characters when it is slow: its load balancer (E10910) goes up a level while the mean of the last 16 frames is under
// 29 a second, and a second one under 28, and WorldChrMan moves only the 10, 7 or 5 most important characters in every frame then, the
// next 15 in every second one (510120). Friends are important, but not exempt. Their place goes on in a frame that is left out and
// their pose does not: they seem to slide. The log says when that was so.
void watch_saving(const std::vector<uintptr_t>& friends) {
    static double said = 0;
    static uint32_t frames = 0, slow = 0, left_out = 0;
    static int level = 0;
    static float least = 1000;
    const double now = clock_now();
    const uintptr_t balancer = addr::kCSLoadBalancer ? peek::global(addr::kCSLoadBalancer) : 0;
    if (!balancer || friends.empty() || game::loading()) return;
    const int today = std::clamp(peek::value<int>(balancer + 0x34, 0), 0, 20);
    ++frames;
    slow += today > 0;
    level = std::max(level, today);
    least = std::min(least, peek::value<float>(balancer + 8, 1000));
    left_out += std::any_of(friends.begin(), friends.end(), [](uintptr_t chr) { return every(chr) == 2; });
    if (now - said < 60) return;
    if (said && now - said < 90 && (level || left_out)) {
        LOG_INFO("[coop] The game saved on characters in the last minute: in %.0f %% of the frames, level %d at most, its mean frame rate down to "
                 "%.1f; a friend's character was moved in every second frame only in %.0f %%", 100.0 * slow / frames, level, least,
                 100.0 * left_out / frames);
    }
    said = now;
    frames = slow = left_out = 0;
    level = 0;
    least = 1000;
}

std::atomic<bool> g_smooth_players{true};
void set_smooth_players(bool on) { g_smooth_players = on; }
void every_frame(const std::vector<uintptr_t>& others) {
    constexpr uintptr_t kLimit = 0xB8;
    static std::vector<uintptr_t> ours;  // whose limit we have set
    static bool was = true;
    const bool on = g_smooth_players.load(std::memory_order_relaxed);
    if (on != was) LOG_INFO("[coop] The other players are moved %s from here (SmoothPlayers)", on ? "in every frame" : "as often as the game likes");
    was = on;
    std::vector<uintptr_t> now;
    for (const uintptr_t chr : others) {
        const int limit = peek::value<int>(chr + kLimit, 0);
        const bool had = std::find(ours.begin(), ours.end(), chr) != ours.end();
        const int want = on ? 0 : -1;
        if (on && limit < 0) coop::write(chr + kLimit, &want, sizeof(want));
        if (!on && had && limit == 0) coop::write(chr + kLimit, &want, sizeof(want));
        if (on && (had || limit < 0)) now.push_back(chr);
    }
    ours.swap(now);  // (who is gone takes the limit along)
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "netrate", 7) != 0 || (line[7] && line[7] != ' ')) return false;
    int n = 0;
    if (std::sscanf(line + 7, " take %d", &n) == 1) g_take = n != 0;
    if (std::sscanf(line + 7, " dynamic %d", &n) == 1) g_dynamic = n != 0;
    if (std::sscanf(line + 7, " smooth %d", &n) == 1) set_smooth_players(n != 0);
    if (!std::strcmp(line + 7, " saving")) {
        const uintptr_t balancer = addr::kCSLoadBalancer ? peek::global(addr::kCSLoadBalancer) : 0;
        std::snprintf(reply, size, "netrate saving: level %d, mean %.1f frames a second", balancer ? peek::value<int>(balancer + 0x34, -1) : -1,
                      balancer ? peek::value<float>(balancer + 8, 0) : 0);
        return true;
    }
    size_t at = static_cast<size_t>(std::max(0, std::snprintf(reply, size, "netrate: %s, rate %d, take %d, dynamic %d, frame %.1f ms;",
                                                              !g_ready ? "NOT READY" : ours() ? "ours" : g_mode == Mode::OwnRate ? "own rate, false jumps walked" : "the game's own", g_rate.load(),
                                                              g_take.load(), g_dynamic.load(), g_frames.mean() * 1000)));
    const double now = clock_now();
    float here[3] = {}, there[3] = {};
    const auto place = [](uintptr_t chr, float to[3]) {  // (only read: a walker of a moment ago may be gone)
        return coop::read(peek::ptr_at(peek::ptr_at(chr + 0x190) + 0x68) + 0x70, to, 3 * sizeof(float));
    };
    place(peek::player(), here);
    std::vector<std::pair<float, const Slot*>> by_way;
    for (const Slot& s : g_slots) {
        if (!s.walker || now - s.used > 1 || !place(peek::ptr_at(s.walker + kChr), there)) continue;
        by_way.push_back({std::hypot(there[0] - here[0], there[1] - here[1], there[2] - here[2]), &s});
    }
    std::sort(by_way.begin(), by_way.end());
    for (const auto& [metres, s] : by_way) {  // (the nearest first, as many as there is room for)
        const uintptr_t chr = peek::ptr_at(s->walker + kChr);
        char one[96];
        const int n = std::snprintf(one, sizeof(one), " %llX %.0f m /%d: gap %.0f margin %.0f jitter %.1f tail %.0f;", static_cast<unsigned long long>(name_of(chr)),
                                    metres, every(chr), s->copy.mean() * 1000, s->copy.smoothing() * 1000, s->copy.jitter() * 1000, s->copy.tail() * 1000);
        if (n <= 0 || n >= static_cast<int>(sizeof(one)) || at + static_cast<size_t>(n) + 1 > size) break;
        std::memcpy(reply + at, one, static_cast<size_t>(n) + 1);
        at += static_cast<size_t>(n);
    }
    return true;
}

}  // namespace coop::netrate
