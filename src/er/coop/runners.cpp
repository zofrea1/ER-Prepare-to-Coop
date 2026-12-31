// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "runners.h"

#include "enemies.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "session.h"
#include "shareout.h"
#include "team.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <unordered_set>
#include <utility>
#include <vector>

namespace coop::runners {
namespace {

constexpr uintptr_t kHandle = 0x70;     // ChrIns+: u32 block, u32 selector
constexpr uintptr_t kNetSync = 0x1E5E0; // WorldChrMan+: CSNetChrSync*
constexpr uintptr_t kBidNow = 0x1360;   // CSNetChrSync+: u8, set by the 5 s clock (4E3222), taken away by the round (4E3562)
constexpr uintptr_t kRest = 0xC0;       // CSEventMan+: CSEventWorldAreaTimeCtrl*, the steps of a rest's black screen (610020)
constexpr uintptr_t kBlackMost = 0xF8;  // ... +: float, its seconds at the most; set once, by its maker (60E2FB)
constexpr uintptr_t kMarks = 0x1CC;     // ChrIns+: u32; bit 0: somebody of the session needs it (3F6660, by the round of packet 3)
constexpr uintptr_t kEvery = 0xB4, kDrawn = 0x1C4, kKind = 0x68, kScript = 0x1E4;  // ChrIns+: runners.h, Moved
constexpr uintptr_t kBlock = 0x7C;      // the character's data module+: u32, the block it belongs to (4379A0)
constexpr uint8_t kGateOpen = 0x7C;     // jl for the game's jle: an enemy that no script wants is asked for too
constexpr uintptr_t kModules = 0x190, kRide = 0xE8, kRideNode = 0x10, kRideState = 0x50;  // 1, 3, 5, 7 a rider; 2, 4, 6, 8 a mount (477DC0)
constexpr uintptr_t kActive = 0x10, kActiveState = 9;  // ChrIns+: ... +: u8, 4: active in this game (400CF0, each frame)
constexpr uintptr_t kBidLists = 0x1398; // CSNetChrSync+: the players' bids for the enemies of our blocks (shareout.h)
constexpr uintptr_t kShareNow = 0x1388; // CSNetChrSync+: u8, set by the 3 s clock (4E1C9F), taken away by the round (4E1F0D)

std::mutex g_lock;  // the load steps and the net's frame are two of the game's tasks
Rounds g_rounds;
Bids g_bids;
std::vector<uint32_t> g_blocks;  // where the others of the session stand
std::map<uint64_t, Loads> g_loads;
struct Away {
    uint64_t id;
    bool fell;
};
std::map<uint64_t, Fall> g_falls;
OwnFall g_own_fall;
Anew g_anew;
std::vector<Away> g_away;        // whose bids count no more: their game loads, or they have fallen
bool g_teammate_lies = false, g_came_now = false, g_often = true;
int g_away_lines = 0;
std::unordered_set<uint64_t> g_came;  // the enemies that are here without the host, for the log
std::unordered_set<uint64_t> g_mindless;  // ... and those whose mind was off here when we bid
std::atomic<bool> g_on{true}, g_session{false}, g_guest{false}, g_invader{false}, g_nobody{false};
std::atomic<bool> g_fallen_on{true}, g_we_lie{false}, g_minds{true};
std::atomic<uint32_t> g_asked{0}, g_shared{0};

// The bids of those whose game loads, or who have fallen, are forgotten (all of this frame's have been read). True: there were some.
bool forget_away(uintptr_t sync) {
    if (!addr::kBidsForget.rva) return false;
    std::vector<Away> away;
    {
        const std::lock_guard lock(g_lock);
        if (g_away.empty()) return false;
        away = g_away;
    }
    auto* const head = reinterpret_cast<shareout::Link*>(peek::ptr_at(sync + kBidLists));
    if (!head) return false;
    bool some = false;
    for (shareout::Link* l = head->next; l && l != head; l = l->next) {
        if (!l->player || !l->player->size()) continue;
        const auto who = std::find_if(away.begin(), away.end(), [&](const Away& a) { return a.id == l->player->id; });
        if (who == away.end()) continue;
        some = true;
        if (g_away_lines++ < 40) {
            LOG_INFO("[coop] Enemies: %s %s; their %zu bid(s) count no more, and these enemies are shared out anew",
                     team::name(l->player->id).c_str(), who->fell ? "has fallen" : "loads", l->player->size());
        }
        coop::at<void __fastcall(shareout::Player*)>(addr::kBidsForget)(l->player);
    }
    return some;
}

bool(__fastcall* g_read_bid)(uintptr_t sync) = nullptr;
bool __fastcall hk_read_bid(uintptr_t sync) {
    const bool one = g_read_bid(sync);
    if (!g_session || !g_on || !sync) return one;
    if (!one && forget_away(sync)) {
        {
            const std::lock_guard lock(g_lock);
            g_bids.again(coop::game::now());
        }
        const uint8_t now = 1;
        coop::write(sync + kBidNow, &now, 1);  // (we may not have bid for them: by our own number they were the other one's)
        coop::write(sync + kShareNow, &now, 1);
        ++g_shared;
        return one;
    }
    bool share;
    {
        const std::lock_guard lock(g_lock);
        share = g_bids.read(one, coop::game::now());
    }
    if (share) {  // (its own turn for that comes next in this frame, 4DF968)
        const uint8_t now = 1;
        coop::write(sync + kShareNow, &now, 1);
        ++g_shared;
    }
    return one;
}

// Asked for every enemy, each frame; the game says yes for all that do not wait for the host.
bool(__fastcall* g_may_come)(uintptr_t chr) = nullptr;

size_t mindless_seen() {
    const std::lock_guard lock(g_lock);
    return g_mindless.size();
}

int(__fastcall* g_bid)(uintptr_t chr) = nullptr;
std::atomic<int> g_word{1};  // `runners word`
int living_bid(uintptr_t chr) {
    if (FPSU_DIAGNOSTICS && g_word != 1) return 0;
    if (g_invader && g_may_come && !may_bid(g_may_come(chr), true)) return 0;
    const int game = g_bid(chr);
    Moved m{peek::value<int>(chr + kEvery, 0), peek::value<uint8_t>(chr + kDrawn, 0), peek::value<int>(chr + kKind, 4)};
    m.script = peek::value<int>(chr + kScript, 0);
    m.in_force = coop::at<int __fastcall(uintptr_t)>(addr::kMovedEvery)(chr) == m.every;  // (its sender asks this way)
    const bool out = left_out(m);
    if (!g_session || !g_on) return out ? 0 : game;
    if (!out && (game < kNotMoved || m.every != -1)) return game;
    const uintptr_t modules = peek::ptr_at(chr + kModules), ride = peek::ptr_at(peek::ptr_at(modules + kRide) + kRideNode);
    const int state = ride ? peek::value<int>(ride + kRideState, 0) : 0;
    m.ridden = state > 0 && state % 2 == 0;
    const uint32_t block = peek::value<uint32_t>(peek::ptr_at(modules) + kBlock, 0);
    Others o;
    {
        const std::lock_guard lock(g_lock);
        for (const uint32_t theirs : g_blocks) (theirs == block ? o.in_its_block : o.elsewhere) = true;
        o.fallen = g_teammate_lies;
    }
    return bid(game, m, o);
}
int __fastcall hk_bid(uintptr_t chr) {
    const int one = living_bid(chr);
    if (!g_session || !g_on || one <= 0) return one;
    const bool off = g_minds && mindless(coop::enemies::mind_is_off(chr), peek::value<int>(chr + kScript, 0));
    if (off) {
        const uint64_t name = coop::enemies::name_of(chr);
        const std::lock_guard lock(g_lock);
        if (g_mindless.size() < 4000 && g_mindless.insert(name).second && g_mindless.size() <= 10) {
            LOG_INFO("[coop] Enemies: %08X/%08X has its mind switched off here by the map's scripts: the others' games come first",
                     static_cast<uint32_t>(name), static_cast<uint32_t>(name >> 32));
        }
    }
    return off || g_we_lie ? lying(one, coop::enemies::runs(chr)) : one;
}

bool somebody_runs(uintptr_t chr) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    uint32_t handle[2] = {};  // (the function's to keep)
    return man && addr::kSomebodyRuns && coop::read(chr + kHandle, &handle) &&
           coop::at<bool __fastcall(uintptr_t, uint32_t*)>(addr::kSomebodyRuns)(man, handle);
}

bool __fastcall hk_may_come(uintptr_t chr) {
    if (g_may_come(chr)) return true;
    if (!g_on || !may_come(false, g_guest, g_invader, g_invader && somebody_runs(chr))) return false;
    if (peek::value<uint8_t>(peek::ptr_at(chr + kActive) + kActiveState, 0) == 4) {
        const uint64_t handle = peek::value<uint64_t>(chr + kHandle, 0);
        const std::lock_guard lock(g_lock);
        if (g_came.size() < 50 && g_came.insert(handle).second) {
            LOG_INFO("[coop] Enemies: %08X/%08X is here without the host, whose game does not have it active", static_cast<uint32_t>(handle),
                     static_cast<uint32_t>(handle >> 32));
        }
    }
    return true;
}

// The game's bonus for whoever runs an enemy already: ours in a session, else its own 0.
void bonus() {
    if (!addr::kRunnerStays) return;
    const uint32_t points = g_session && g_on ? kStays : 0;
    if (!coop::write(coop::va(addr::kRunnerStays), &points, sizeof(points))) {
        LOG_ERROR("[coop] Enemies: the bonus for whoever runs one was not written; between two who fight it, it may change hands often");
    }
}

// Whom the black screen of a rest waits for, read as the game does (50FC60): the nearest that are to be there, in its own order.
constexpr uintptr_t kNearList = 0x1F1E8, kNearEnd = 0x1F1F0;  // WorldChrMan+: {ChrIns*, float metres, i32 1: to be there}, nearest first
constexpr uintptr_t kThere = 0x1C8;                           // ChrIns+: u8, bit 10h: active (3E8240)
constexpr uint32_t kToBeLoaded = 8;                           // kMarks (3F38E0)
constexpr int kNearest = 40;
constexpr size_t kFilesThere = 0x4F8 / 8;                     // ChrIns' vtable: bool (ChrIns*)
Nearest nearest() {
    Nearest n;
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const uintptr_t first = man ? peek::ptr_at(man + kNearList) : 0, end = man ? peek::ptr_at(man + kNearEnd) : 0;
    if (!first || end <= first || end - first > 4000 * 16) return n;
    const double now = coop::game::now();
    int asked = 0;
    for (uintptr_t at = first; at < end && asked < kNearest; at += 16) {
        const uintptr_t chr = peek::ptr_at(at);
        if (!chr || peek::value<int>(at + 12, 0) != 1 || !(peek::value<uint32_t>(chr + kMarks, 0) & kToBeLoaded)) continue;
        ++asked;
        if (peek::value<uint8_t>(chr + kThere, 0) & 0x10) continue;
        // (It asks for a few less than forty, its own count of who is there without asking, and wants the last ones not at all.)
        if (peek::value<uint8_t>(peek::ptr_at(chr + kActive) + kActiveState, 0) != 4) continue;
        ++n.late;
        bool word;
        {
            const std::lock_guard lock(g_lock);
            word = g_rounds.waiting(peek::value<uint64_t>(chr + kHandle, 0), now);
        }
        if (word) {
            ++n.word;
        } else if (const uintptr_t table = peek::ptr_at(chr)) {
            const uintptr_t files = peek::ptr_at(table + kFilesThere * 8);
            if (files && !reinterpret_cast<bool(__fastcall*)(uintptr_t)>(files)(chr)) ++n.reading;
        }
    }
    return n;
}

// How long the screen may stay black at a rest. Only the game's own number is replaced, and only ours taken back; the object is
// made anew with each return from the title, so it is looked at each frame.
void black_most() {
    constexpr uintptr_t kBlackSoFar = 0xF4, kEvent = 0xEC, kClock = 0xC8;  // ... +: float; u8; u8: with the clock's picture,
    constexpr uintptr_t kClockPicture = 0x82B0, kClockRuns = 0x44;         // which is to be over (610E62): CSFeMan+: ... +: u8
    static float before = 0, cut = 0;
    static double rose = 0;
    static bool shorter = false;
    static BlackTime time;
    const uintptr_t events = peek::global(addr::kCSEventMan), rest = events ? peek::ptr_at(events + kRest) : 0;
    if (!rest) return;
    const bool ours = g_session && g_on;
    const float most = peek::value<float>(rest + kBlackMost, 0), so_far = peek::value<float>(rest + kBlackSoFar, 0);
    const float from = ours ? kBlackGame : kBlackOurs, to = ours ? kBlackOurs : kBlackGame;
    if (most == from || (cut > 0 && most == cut && so_far <= before)) {  // (cut short: until its step is over)
        coop::write(rest + kBlackMost, &to, sizeof(to));
        cut = 0;
    }
    const double now = coop::game::now();
    if (so_far > before) {  // the screen is black, and the game waits
        rose = now;
        if (ours) {
            const bool event = peek::value<uint8_t>(rest + kEvent, 0) != 0;
            const Nearest n = nearest();
            const Nearest last = time.last;
            time.add(so_far - before, event, n);
            if (shorter) time.last = last;  // (whom we gave up on)
            const bool clock = peek::value<uint8_t>(rest + kClock, 0) != 0 &&
                               peek::value<uint8_t>(peek::ptr_at(peek::global(addr::kCSFeMan) + kClockPicture) + kClockRuns, 0) != 0;
            if (cut == 0 && !(FPSU_DIAGNOSTICS && g_word == 2) && black_enough(so_far, event || clock, n)) {
                cut = so_far * 0.5f;
                shorter = true;
                coop::write(rest + kBlackMost, &cut, sizeof(cut));
            }
        }
    } else if (time.all > 0 && (so_far < before || now - rose > 0.5)) {  // (between two of its steps it stands for a frame)
        LOG_INFO("[coop] Rests: the screen was black for %.1f s: %.1f for events, %.1f for files, %.1f for enemies in the making, %.1f for others' "
                 "word on who runs them, %.1f for the rest; the last we waited for: %d (%d for files, %d for a word)%s",
                 time.all, time.events, time.reading, time.making, time.word, time.rest(), time.last.late, time.last.reading, time.last.word,
                 shorter ? "; for those we waited no longer" : "");
        time = {};
        shorter = false;
    }
    before = so_far;
}

}  // namespace

void load_step_begins(uintptr_t chr) {
    g_nobody.store(false, std::memory_order_relaxed);
    if (!g_session || !g_on || !addr::kChrWanted) return;
    // (on the game's main thread, as its own round; the next one writes the mark anew)
    const uint32_t marks = peek::value<uint32_t>(chr + kMarks, 1);
    if ((marks & 1) || !coop::at<bool __fastcall(uintptr_t)>(addr::kChrWanted)(chr)) return;
    const uint32_t needed = marks | 1;
    coop::write(chr + kMarks, &needed, sizeof(needed));
}
void nobody_runs() { g_nobody.store(true, std::memory_order_relaxed); }

void load_step_ends(uintptr_t chr) {
    if (!g_nobody.load(std::memory_order_relaxed) || !g_session || !g_on || !g_read_bid) return;
    {
        const std::lock_guard lock(g_lock);
        if (!g_rounds.waits(peek::value<uint64_t>(chr + kHandle, 0), coop::game::now())) return;
    }
    const uintptr_t man = peek::global(addr::kWorldChrMan), sync = man ? peek::ptr_at(man + kNetSync) : 0;
    if (!sync) return;
    const uint8_t now = 1;
    coop::write(sync + kBidNow, &now, 1);
    coop::write(sync + kShareNow, &now, 1);
    ++g_asked;
}

void came_to_us() { g_came_now = true; }

void tick() {
    const bool in = coop::session::in_session();
    g_guest = coop::session::guest();  // (to the end of the way home, so that nobody vanishes before our eyes)
    g_invader = coop::session::invader();
    {
        const std::lock_guard lock(g_lock);
        const double now = coop::game::now();
        g_blocks.clear();
        g_away.clear();
        const bool lay = std::exchange(g_teammate_lies, false);
        for (const auto& p : coop::session::peers()) {
            const bool lies = p.down && g_fallen_on, here = in && p.arrived && !p.loading && p.map != -1;
            if (here && lies) g_teammate_lies = true;
            else if (here) g_blocks.push_back(static_cast<uint32_t>(p.map));
            const bool loads = in && g_loads[p.id].next(p.trip, p.loading, now), fell = in && g_falls[p.id].next(lies, now);
            if (loads || fell) g_away.push_back({p.id, !loads});
        }
        g_we_lie = in && g_fallen_on && coop::game::down();
        // (from a teammate's fall on we bid for what we do not see as well: at once, or it waits up to 5 s for our clock)
        const bool ours = g_own_fall.next(g_we_lie, now), theirs = g_teammate_lies && !lay;
        const bool anew = g_anew.next(std::exchange(g_came_now, false), in && g_on && g_often ? static_cast<int>(g_blocks.size()) + 1 : 0, now);
        if (ours || theirs || anew) {
            const uintptr_t man = peek::global(addr::kWorldChrMan), sync = man ? peek::ptr_at(man + kNetSync) : 0;
            const uint8_t yes = 1;
            if (sync) coop::write(sync + kBidNow, &yes, 1);
            if (sync && ours) coop::write(sync + kShareNow, &yes, 1), g_bids.again(now);
        }
    }
    if (in == g_session) return black_most();
    if (!in) {
        LOG_INFO("[coop] Enemies: %u time(s) in this visit we asked for a round of who runs them, and shared out %u time(s) for others' bids; "
                 "%zu had their mind off here", g_asked.load(), g_shared.load(), mindless_seen());
    }
    const std::lock_guard lock(g_lock);
    g_rounds.clear();
    g_bids.clear();
    g_came.clear();
    g_mindless.clear();
    g_loads.clear();
    g_falls.clear();
    g_anew = {};
    g_away_lines = 0;
    g_asked = g_shared = 0;
    g_session = in;
    bonus();
}

void install() {
    g_may_come = reinterpret_cast<decltype(g_may_come)>(addr::detour(addr::kHostHasIt, reinterpret_cast<void*>(&hk_may_come)));
    if (!g_may_come) {
        LOG_ERROR("[coop] Enemies: %s was not hooked: %s; most bosses of the open world are there for a guest only while the host is near them",
                  addr::kHostHasIt.name, last_error());
    }
    g_read_bid = reinterpret_cast<decltype(g_read_bid)>(addr::detour(addr::kReadBid, reinterpret_cast<void*>(&hk_read_bid)));
    if (!g_read_bid) {
        LOG_ERROR("[coop] Enemies: %s was not hooked: %s; in a session they come up to 8 s after a rest, and its screen stays black so long",
                  addr::kReadBid.name, last_error());
    }
    g_bid = reinterpret_cast<decltype(g_bid)>(addr::detour(addr::kBidScore, reinterpret_cast<void*>(&hk_bid)));
    if (!g_bid) {
        LOG_ERROR("[coop] Enemies: %s was not hooked: %s; at the border of two map blocks one may stand still for some seconds",
                  addr::kBidScore.name, last_error());
    } else if (!addr::patch(addr::kBidGate, &kGateOpen, 1)) {  // (only with the hook, which says "no bid" in the game's place)
        LOG_ERROR("[coop] Enemies: %s was not changed: %s; at the border of two map blocks one may stand still for some seconds",
                  addr::kBidGate.name, last_error());
    }
}

#if FPSU_DIAGNOSTICS
void set_on(bool on) {
    g_on = on;
    bonus();
    LOG_INFO("[cmd] runners: %s", on ? "an enemy that waits for somebody to run it is shared out at once, and a guest has the host's bosses without the host"
                                     : "enemies are shared out by the game's clocks alone, and a guest has the host's bosses only with the host");
}
void set_fallen(bool on) {
    g_fallen_on = on;
    LOG_INFO("[cmd] runners: %s", on ? "whoever lies dead bids next to nothing" : "whoever lies dead bids as the living do");
}
void set_minds(bool on) {
    g_minds = on;
    LOG_INFO("[cmd] runners: %s", on ? "an enemy whose mind is off here goes to another game first" : "we bid in full for an enemy whose mind is off here");
}
void set_word(int how) {
    g_word = how;
    LOG_INFO("[cmd] runners: %s", how == 1 ? "we bid for enemies as in play" : how == 0 ? "we bid for no enemy" : "we bid for no enemy, and a rest waits for them");
}
void set_often(bool on) {
    g_often = on;
    LOG_INFO("[cmd] runners: %s", on ? "with others there our bids go out each half second, and as soon as an enemy has come to us"
                                     : "our bids go out by the game's clock, each 5 s");
}
#endif

}  // namespace coop::runners
