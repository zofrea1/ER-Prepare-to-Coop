// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "worldflags.h"

#include "../addr.h"
#include "counts.h"
#include "dice.h"
#include "enemies.h"
#include "eventlists.h"
#include "flagstore.h"
#include "flagsync.h"
#include "flagtable.h"
#include "game.h"
#include "gracelit.h"
#include "helpsigns.h"
#include "fpsu_buildcfg.h"
#include "guesttalks.h"
#include "handout.h"
#include "homerules.h"
#include "hook.h"
#include "leavings.h"
#include "log.h"
#include "ownworld.h"
#include "peek.h"
#include "rests.h"
#include "rings.h"
#include "rules.h"
#include "signway.h"
#include "steam.h"
#include "takehome.h"

#if __has_include("sessionpart.h")
#include "../protocol.h"
#include "sessionpart.h"
#define PTC_SESSION_PART 1
#else
#define PTC_SESSION_PART 0  // no session in this build: the flags are only watched
#endif

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <set>
#include <type_traits>

namespace coop::worldflags {
namespace {

using flagstore::Place;
using flagsync::Kind;
using flagsync::Role;

// The event script that runs now, 0 for none (then talk, an object or the engine itself did it).
uint32_t running_event(uint32_t* map, uint32_t* slot) {
    uintptr_t emk = 0, event = 0;
    uint32_t id = 0;
    *map = *slot = 0;
    if (!coop::read_ptr(coop::va(addr::kCSEmkSystem), &emk) || !emk || !coop::read_ptr(emk + 0x120, &event) || !event ||
        !coop::read32(event + 0x30, &id)) {
        return 0;
    }
    coop::read32(event + 0x7C, map);
    coop::read32(event + 0x38, slot);
    return id;
}
flagsync::Writer writer_of(const flagstore::Changed& c) {
    flagsync::Writer w;
    if (c.by == flagstore::By::Talk) {
        w.by = flagsync::By::Talk;
        w.id = c.talk;
    } else if (c.by == flagstore::By::Object) {
        w.by = flagsync::By::Object;
    } else {
        w.id = running_event(&w.map, &w.slot);
        w.by = w.id ? flagsync::By::Script : flagsync::By::Engine;
    }
    return w;
}

// ---------------------------------------------------------------- the diagnostics' log
#if FPSU_DIAGNOSTICS
std::atomic<int> g_show{1};  // 0 nothing, 1 what lasts, 2 everything
std::atomic<DWORD> g_main_thread{0};
std::atomic<bool> g_in_tick{false};
struct Seen {
    std::mutex lock;
    int by_group[flagtable::kGroups] = {};
    int main_thread = 0, other_threads = 0, during_tick = 0, by_event = 0;
    std::set<DWORD> threads;
    std::set<uint32_t> unlisted;
    ULONGLONG second = 0;
    int lines = 0, dropped = 0;
} g_seen;
constexpr int kLinesASecond = 100;

bool may_log() {  // under g_seen.lock
    const ULONGLONG second = GetTickCount64() / 1000;
    if (second != g_seen.second) {
        if (g_seen.dropped) LOG_INFO("[flags] ... %d more in that second", g_seen.dropped);
        g_seen.second = second;
        g_seen.lines = g_seen.dropped = 0;
    }
    if (++g_seen.lines <= kLinesASecond) return true;
    ++g_seen.dropped;
    return false;
}

void note(const flagstore::Changed& c) {
    const flagtable::Entry entry = flagtable::of(c.flag);
    const DWORD thread = GetCurrentThreadId();
    const bool on_main = thread == g_main_thread;
    const flagsync::Writer writer = writer_of(c);
    const std::lock_guard<std::mutex> hold(g_seen.lock);
    ++g_seen.by_group[entry.group];
    ++(on_main ? g_seen.main_thread : g_seen.other_threads);
    if (!on_main && g_in_tick) ++g_seen.during_tick;
    if (writer.by == flagsync::By::Script) ++g_seen.by_event;
    if (g_seen.threads.size() < 32) g_seen.threads.insert(thread);
    // One of the moment is an event's own mark that it has ended (the event's number, and its slot added): no loss.
    const bool unlisted = entry.group == flagtable::kUnknown && flagtable::saved(c.flag);
    if (unlisted && g_seen.unlisted.size() < 2000) g_seen.unlisted.insert(c.flag);
    const bool quiet = entry.group == flagtable::kMoment || entry.group == flagtable::kMachine;
    if (g_show == 0 || (g_show == 1 && quiet) || !may_log()) return;
    LOG_INFO("[flags] %u -> %d (%s%s%s) by %s%s%s%s", c.flag, c.on ? 1 : 0, flagtable::name(entry.group),
             entry.group == flagtable::kUnknown && flagtable::lasting_world(c.flag) ? ", by its number the world's" : "",
             entry.game_sends ? ", the game sends it" : "", flagsync::text(writer).c_str(),
             c.packet == 0x22 ? ", from packet 22" : c.packet ? ", from packet 1A" : "",
             c.place == Place::Visited ? ", in the visited world" : "", on_main ? "" : ", another thread");
}
// A packet of the game that is not taken, where it would have changed something.
void note_left_out(uint32_t flag, bool on, uint8_t packet) {
    bool now = false;
    if (g_show < (packet == 0x22 ? 1 : 2) || !flagstore::get(flag, &now) || now == on) return;
    const std::lock_guard<std::mutex> hold(g_seen.lock);
    if (!may_log()) return;
    LOG_INFO("[flags] %u -> %d (%s) of packet %X is left out: that is each game's own", flag, on ? 1 : 0,
             flagtable::name(flagtable::of(flag).group), packet);
}
// Somebody else's change, and who made it. (Under g_lock.)
void note_others(uint32_t flag, bool on, const flagsync::Writer& writer) {
    if (g_show == 0) return;
    const std::lock_guard<std::mutex> hold(g_seen.lock);
    if (!may_log()) return;
    LOG_INFO("[flags] %u -> %d (%s) by %s in the game of %s", flag, on ? 1 : 0, flagtable::name(flagtable::of(flag).group),
             flagsync::text(writer).c_str(), coop::steam::tag(writer.who).c_str());
}
#else
void note_left_out(uint32_t, bool, uint8_t) {}
void note_others(uint32_t, bool, const flagsync::Writer&) {}
#endif

// ---------------------------------------------------------------- the game and the session, for flagsync
struct Out {
    uint64_t to;
    Kind kind;
    std::vector<uint8_t> body;
};

bool plays_along();  // a co-op player in a session, host or guest

class Game : public flagsync::World {
public:
    bool get_block(uint32_t block, uint8_t* bytes) override {
        Place place = Place::None;
        // On a visit a block that is still our own world's says nothing about the host's.
        return flagstore::get_block(block, bytes, &place) && place == (visitor ? Place::Visited : Place::Own);
    }
    bool write(uint32_t flag, bool on) override {
        if (!may_write) return false;
        if (!window) window = std::make_unique<flagstore::Received>(visitor ? flagstore::Received::As::Guest
                                                                            : flagstore::Received::As::Host);
        if (window->write(flag, on)) return true;
        // (One that was still on its way as the session ended, on a visit or in our own world: the game is nobody's guest or host any more.)
        const bool left = visitor ? !flagstore::a_guest() : !flagstore::a_host();
        if (left) {
            if (late++ < 5) LOG_INFO("[flags] %u from another game came as %s: not written", flag, visitor ? "we were leaving" : "our world was closing");
        } else if (refusals++ < 20) {
            LOG_ERROR("[flags] %u from another game was NOT written: %s", flag, window->why());
        }
        return false;
    }
    bool store_ready() override {
        const int state = flagstore::visiting();
        return visitor ? state == 1 || state == 3 : state == 0;
    }
    void send(uint64_t to, Kind kind, const std::vector<uint8_t>& body) override { out.push_back({to, kind, body}); }
    double now() override { return static_cast<double>(GetTickCount64()) / 1000.0; }
    void log(const std::string& line) override { LOG_INFO("[flags] %s", line.c_str()); }
    void others_changed(uint32_t flag, bool on, const flagsync::Writer& writer) override {
        note_others(flag, on, writer);
        if (writer.by == flagsync::By::Talk) coop::guesttalks::another(writer.id, flag);
        coop::takehome::others(flag, on, writer);
        if (plays_along()) coop::leavings::changed(flag, on, writer);
    }

    bool reaches(uint32_t flag) override {
        coop::game::Place at;
        const uint32_t map = coop::homerules::map_of(flag);
        return !visitor || (map && !coop::game::loading() && coop::game::own_place(&at) && coop::homerules::beside(map, at.map));
    }
    bool clears_soon() override { return coop::rests::flags_go_yet(); }

    bool visitor = false;
    int refusals = 0, late = 0;
    bool may_write = false;                       // only while a message, a load or a tick is worked on
    std::unique_ptr<flagstore::Received> window;  // from the first write in it on
    std::vector<Out> out;                         // what waits to be sent: never under the lock
};

std::mutex g_lock;
Game g_game;
flagsync::Sync g_sync(&g_game);
std::atomic<Role> g_role{Role::None};  // g_sync's, readable without the lock

void send_out(std::vector<Out> out) {
#if PTC_SESSION_PART
    using namespace coop::protocol;
    static const uint8_t kIds[] = {kFlags, kWorldFlags};
    for (const Out& o : out) {
        std::vector<uint8_t> data(sizeof(Header) + o.body.size());
        const Header h{kMagic, kIds[static_cast<int>(o.kind)]};
        std::memcpy(data.data(), &h, sizeof(h));
        std::memcpy(data.data() + sizeof(h), o.body.data(), o.body.size());
        if (!coop::session::send(o.to, data.data(), static_cast<uint32_t>(data.size())) && o.to) {
            LOG_ERROR("[flags] A message of %zu bytes was not sent: the player is gone", data.size());
        }
    }
#else
    (void)out;
#endif
}

// Everything that may write or send goes through here: the lock, the window for writes, then the sends, and what of it
// goes home.
template <class F>
void with_sync(bool writes, F&& work) {
    std::vector<Out> out;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        g_game.may_write = writes && g_game.store_ready();
        work(g_sync);
        g_game.may_write = false;
        g_game.window.reset();
        out.swap(g_game.out);
    }
    if (!out.empty()) send_out(std::move(out));
    coop::takehome::write_out();
}

// The Evergaols' way in: each game's own (rings.h).
class RingFlags : public rings::Flags {
public:
    int get(uint32_t flag) override {
        bool on = false;
        return flagstore::get(flag, &on) ? on : -1;
    }
    void put(uint32_t flag, bool on, const char* why) override {
        if (flagstore::set_alone(flag, on)) {
            LOG_INFO("[flags] An Evergaol's %u is %s here: %s", flag, on ? "on" : "off", why);
        } else if (refused_++ < 20) {
            LOG_ERROR("[flags] An Evergaol's %u could not be put %s", flag, on ? "on" : "off");
        }
    }

private:
    int refused_ = 0;
} g_ring_flags;
rings::OwnWay g_rings(&g_ring_flags);

// The number that misses what a friend did (counts.h).
class CountGame : public counts::Game {
public:
    int get(uint32_t flag) override { return g_ring_flags.get(flag); }
    bool put(uint32_t flag, bool on) override { return flagstore::set_counted(flag, on); }
    bool had(uint32_t lot) override { return handout::has(lot); }
    void give(uint32_t lot) override { handout::give(lot, "Queelign is beaten at both of his places"); }
} g_count_game;
counts::Keeper g_counts(&g_count_game);
void count_again() {
    static double next = 0;
    const double now = coop::game::now();
    if (now < next && next - now <= 1) return;
    next = now + 1;
    const int state = flagstore::visiting();
    using counts::Flags;
    Flags whose = Flags::Others;
    if (g_role == Role::Guest) {
        if (state == 1 || state == 3) whose = Flags::Hosts;
    } else if (g_role != Role::Invader && state == 0) {
        whose = Flags::Own;
    }
    if (!coop::game::in_game()) whose = Flags::Others;
    if (g_counts.tick(now, whose)) LOG_INFO("[flags] Queelign has been beaten at both of his places, and the count was lower: put right");
}

bool plays_along() { return g_role == Role::Host || g_role == Role::Guest; }
bool visiting_with_us() { return g_role == Role::Guest || g_role == Role::Invader; }

// In a fight that began at a sign (signfight.h) the store in use is that person's, for the host and for a guest who has gone
// along. Its flags are the game's business alone: they go between the games by its own packets, and nowhere else.
bool persons_store() { return flagstore::persons() || (g_role == Role::Host && flagstore::visiting() > 0); }

// A boss's dice (dice.h). Only for flags of its own, which nothing but his scripts sets. The game's thread for scripts.
bool dice_left_out(uint32_t flag, bool on) {
    if (!dice::concerns(flag) || !plays_along() || persons_store()) return false;
    uint32_t map, slot;
    const auto boss = [](uint32_t entity) {
        const uintptr_t man = peek::global(addr::kWorldChrMan);
        const uintptr_t chr = man ? coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kChrOfEntity)(man, &entity) : 0;
        return chr ? dice::Boss{peek::health(chr, -1), peek::max_health(chr, 0), coop::enemies::runs_elsewhere(chr)} : dice::Boss{};
    };
    const auto is_on = [](uint32_t f) {
        bool yes = false;
        return flagstore::get(f, &yes) && yes;
    };
    return dice::left_out(running_event(&map, &slot), flag, on, boss, is_on);
}
using TellFn = void(__fastcall*)(uintptr_t, const uint32_t*, uint8_t);
void tell_everybody(const uint32_t* flag, uint8_t on) {
    uint64_t not_read = 0;
    coop::at<std::remove_pointer_t<TellFn>>(addr::kTellFlag)(reinterpret_cast<uintptr_t>(&not_read), flag, on);
}
// 2003[63] and [69], behind the setter: what was left out there is not told either.
void __fastcall hk_told(uintptr_t, const uint32_t* flag, uint8_t on) {
    if (!dice_left_out(*flag, on != 0)) tell_everybody(flag, on);
}
void tell_dice(const flagstore::Changed& c) {
    if (c.packet || !dice::concerns(c.flag) || !plays_along() || persons_store()) return;
    uint32_t map, slot;
    const uint32_t event = running_event(&map, &slot);
    if (!dice::to_be_told(event, c.flag, c.on)) return;
    tell_everybody(&c.flag, c.on);
    static int lines = 0;
    if (lines++ < 60) LOG_INFO("[flags] Event %u has thrown %u: told to everybody", event, c.flag);
}

// This player is in the host's fight, or was when the session ended and has not got out of it yet. (Alone, somebody in a
// person's world is there for a fight of their own.)
std::atomic<bool> g_hosts_fight{false};
bool in_the_hosts_fight() { return flagstore::persons() && (g_role == Role::Guest || g_hosts_fight); }
std::atomic<bool> g_friend_in_there{false};  // friend_in_there()

// A flag changed in this game (flagstore's hook), on whatever thread: only noted here, sent by the tick.
void on_changed(const flagstore::Changed& c) {
#if FPSU_DIAGNOSTICS
    note(c);
#endif
    if (!c.packet) {
        coop::ownworld::changed_here(c.flag, c.on);
        uint32_t map, slot;
        g_rings.set_here(c.flag, c.on, running_event(&map, &slot) != 0);
    }
    if (g_role == Role::None) return;
    if (c.place == Place::Own && g_role == Role::Guest && flagstore::visiting() > 0) coop::takehome::own_changed(c.flag, c.on);
    if (c.place == Place::Own && g_role == Role::Host) coop::takehome::changed_in_ours(c.flag, c.on);
    if (plays_along() && !persons_store() && c.place == (g_role == Role::Guest ? Place::Visited : Place::Own)) {
        coop::leavings::changed(c.flag, c.on, writer_of(c));
    }
    if (c.place == Place::Own && g_role == Role::Host && c.on && !c.packet) coop::gracelit::lit(c.flag);
    if (c.packet) return;  // whose change it was tells the others; said again by us, it could undo their next one
    tell_dice(c);
    const std::lock_guard<std::mutex> hold(g_lock);
    // A guest's own world is none of the session's (5D3600 writes there from inside a visit too).
    if (c.place != (g_game.visitor ? Place::Visited : Place::Own)) return;
    g_sync.changed_here(c.flag, c.on, writer_of(c));
    // TILE EDITIONS (world): 900, 901 and 902 change which edition of Leyndell is there; whoever stands in it has to be
    // taken along to the new one (E42). It belongs here and in Game::write's callers, once the editions are read.
}

// This game's own code is about to set a flag of the host's world (flagstore's hook).
void on_setting(const flagstore::Setting& s) {
    if ((g_role != Role::Guest && g_role != Role::None) || flagstore::persons()) return;  // (None: the session is over, and we still stand there)
    flagstore::Changed c{};  // (only who does it)
    c.by = s.by;
    c.talk = s.by == flagstore::By::Talk ? flagstore::talk_at_work() : 0;
    coop::takehome::ours(s, writer_of(c));
}

// What goes between the games our way (flagsync.h).
bool goes_our_way(uint32_t flag) {
    return flagtable::shared(flag) || flagtable::of(flag).group == flagtable::kPulse;
}

// The game's own packet for such a flag: two channels have no order between them. Never one for an ending: the game sends
// none itself, and would take one from anybody. And none for what is each game's own.
// Packet 22 brings only flags of the moment, of a map that the host has not loaded. So no script of that map hears of them here,
// but the menu of every grace, the scripts of every map and the great lifts do: with a friend at the Forge every grace of the
// host would offer what is offered there, and whoever rides a great lift could take the host along. All else of it is taken:
// what the host's game knows of that map is what the next one to come there gets, once nobody is there.
bool leave_out(uint32_t flag, bool on, uint8_t packet) {
    const flagtable::Group group = flagtable::of(flag).group;
    const bool own = group == flagtable::kMachine;
    const bool left = group == flagtable::kEnding || (g_role != Role::None && !persons_store() && (goes_our_way(flag) || own));
    if (left && own) note_left_out(flag, on, packet);
    return left;
}

// The endings are never a guest's or an invader's: which one is chosen, that it plays, that the next journey begins.
// Whatever part of the visitor's game asks for one, in the host's world or in its own (endings.h has the last word).
bool refuse_ending(uint32_t flag, bool on) {
    if (!on || !visitor() || flagtable::of(flag).group != flagtable::kEnding) return false;
    static std::atomic<int> lines{0};
    if (lines++ < 20) {
        uint32_t map, slot;
        const uint32_t event = running_event(&map, &slot);
        LOG_INFO("[flags] %u, an ending or a journey, is not asked for in another's world (event %u, 0: no event)", flag, event);
    }
    return true;
}

// The start of a map that we come to, the host too: where a fight stands there is not forgotten while a friend is in it.
// Nobody hears of it then, for nothing has changed. Else it is forgotten for all, also with a friend outside the fight: in a
// lost one everybody has stepped in, and in the next one nobody would.
bool friend_fights_on(uint32_t event, uint32_t map) {
    size_t n = 0;
    const eventlists::Forgets* const rows = eventlists::forgets_a_fight(&n);
    if (std::none_of(rows, rows + n, [event](const auto& r) { return r.event == event; }) || !coop::ownworld::friend_fights_in(map)) return false;
    static std::atomic<uint64_t> said{0};
    const uint64_t now = GetTickCount64();
    if (now - said.exchange(now) > 5000) {  // (some ninety flags in one frame)
        LOG_INFO("[flags] Event %u would forget how far a fight here has come: another player is in it, that is left out", event);
    }
    return true;
}

// A friend in the host's fight at a sign (signway.h): what their own scripts say of it.
bool sign_refuses(uint32_t flag) {
    if (coop::signway::says_we_fell(flag)) return true;
    const coop::signway::Place* const p = coop::signway::won_with(flag);
    if (!p) return false;
    bool story = false, other = false;
    flagstore::get_home(p->story, &story);
    if (p->other) flagstore::get_home(p->other, &other);
    const char* why = coop::signway::stays_out(*p, story, other);
    if (!why && coop::takehome::shuts_a_way(flag)) why = "at home the death that goes with it would shut a way that has not been gone yet";
    if (why) {
        LOG_INFO("[home] %u on stays out of our own flags: %s", flag, why);
        return true;
    }
    LOG_INFO("[home] %u on%s: a fight at a sign is won", flag, coop::takehome::writes_nothing() ? " would go home" : "");
    return coop::takehome::writes_nothing();
}

// What a game of the session does not write into the host's world. A guest's: a flag that is the host's alone, and one that
// a script works out from the guest's own marks (eventlists.h). Anybody's: the end of a fight that a friend is in.
bool refuse(uint32_t flag, bool on) {
    if (on && in_the_hosts_fight() && sign_refuses(flag)) return true;
    // (the host's fall is not the end of it either: the friend may still win, and that end would wait for good)
    if (on && g_friend_in_there && coop::signway::says_we_fell(flag)) return true;
    if (refuse_ending(flag, on)) return true;
    if (dice_left_out(flag, on)) {
        static int lines = 0;
        uint32_t map, slot;
        if (flag == dice::kSnailWhole && on && running_event(&map, &slot) == dice::kSnailBegins && lines++ < 20) {
            LOG_INFO("[flags] We come late to the Spiritcaller Snail: how far his fight is stays as it is");
        }
        return true;
    }
    if (on && flag == coop::homerules::kLedaIsBeaten && in_the_hosts_fight()) return coop::takehome::leda_is_beaten(), true;
    if (g_role == Role::None || persons_store() || !goes_our_way(flag) || (g_role != Role::Host && flagstore::visiting() <= 0)) return false;
    const bool guest = g_role == Role::Guest;
    if (guest && flagtable::of(flag).group == flagtable::kWorldHosts) return true;
    // (While a talk writes, an event may count as running that has nothing to do with it.)
    uint32_t map = 0, slot = 0;
    const uint32_t event = flagstore::talk_at_work() ? 0 : running_event(&map, &slot);
    return (guest && eventlists::writes_from_own_marks(event)) || (!on && friend_fights_on(event, map));
}

// ---------------------------------------------------------------- the game's own copies of the host's flags
using VisitingFn = void(__fastcall*)(uintptr_t, int);
using PacketFn = bool(__fastcall*)(uintptr_t, const void*, uint32_t);
VisitingFn g_visiting = nullptr;
PacketFn g_join_copy = nullptr, g_add_blocks = nullptr;
using RestFn = void(__fastcall*)(uintptr_t);
RestFn g_rest = nullptr;

// What the game would take from the host with a visit, though it is each player's own: taken, bought. Back to our own
// world's pool, so a treasure is there once for each of us, and what we take is taken at home (taken.h: the marks).
void keep_own_blocks() {
    size_t n = 0;
    const uint32_t* blocks = flagtable::own_blocks(&n);
    const int changed = flagstore::make_own(blocks, n);
    if (changed) LOG_INFO("[flags] %d blocks of taken and bought marks stay our own world's in this visit", changed);
}

// The world's blocks that the game did not put into the visited store: what the host sends for them is refused and our own
// changes there reach nobody, while the game's packet is left out for them too. There should be none; one would be a hole
// that nothing else shows.
void look_for_holes() {
    size_t n = 0;
    const uint32_t* blocks = flagtable::world_blocks(&n);
    int holes = 0;
    std::string first;
    for (size_t i = 0; i < n; ++i) {
        uint8_t bytes[flagtable::kBlockBytes];
        Place place = Place::None;
        flagstore::get_block(blocks[i], bytes, &place);
        if (place == Place::Visited) continue;
        if (++holes <= 20) first += " " + std::to_string(blocks[i]) + (place == Place::Own ? " (our own)" : " (none)");
    }
    if (holes) {
        LOG_ERROR("[flags] %d of %zu blocks of the world's flags are not the host's in this visit:%s", holes, n,
                  first.c_str());
    }
}

void __fastcall hk_visiting(uintptr_t man, int state) {
    const int before = flagstore::visiting();
    g_visiting(man, state);
    if (before == state) return;
    LOG_INFO("[flags] The flags in use are now %s (%d -> %d)", state == 0 ? "our own world's" : "the visited world's",
             before, state);
    if ((before > 0) != (state > 0)) g_rings.other_flags();
    if (state == 0 || state == 2 || !visiting_with_us()) return;
    if (g_role == Role::Guest) keep_own_blocks();
    look_for_holes();
    with_sync(true, [](flagsync::Sync& s) { s.store_opened(); });
}

bool __fastcall hk_join_copy(uintptr_t man, const void* data, uint32_t size) {
    g_rings.copy_comes();
    const bool ok = g_join_copy(man, data, size);
    if (!visiting_with_us() || flagstore::visiting() <= 0) return ok;  // before the load: kFlagsVisiting comes after it
    if (g_role == Role::Guest) keep_own_blocks();
    g_rings.copy_came();
    const std::vector<uint32_t> blocks = flagstore::blocks_of_packet(data, size);
    with_sync(true, [&](flagsync::Sync& s) { s.store_overwritten(blocks, true); });
    return ok;
}

bool __fastcall hk_add_blocks(uintptr_t man, const void* data, uint32_t size) {
    g_rings.copy_comes();
    const bool ok = g_add_blocks(man, data, size);
    // The host too: what is of the moment comes from the map's owner, who may be a friend inside an Evergaol.
    if (g_role != Role::None) g_rings.copy_came();
    if (!visiting_with_us()) return ok;
    const std::vector<uint32_t> blocks = flagstore::blocks_of_packet(data, size);
    if (!blocks.empty()) with_sync(true, [&](flagsync::Sync& s) { s.store_overwritten(blocks, false); });
    return ok;
}

// The world is put back, and is at the flags of the moment now. The scripts begin anew right behind this, in the same frame.
void __fastcall hk_rest(uintptr_t man) {
    g_rest(man);
    if (const int n = flagstore::forget_the_moment()) {
        LOG_INFO("[flags] A rest in another's world: %d flag(s) of the moment put off, as at home", n);
    }
    helpsigns::flags_cleared();
    if (g_role == Role::None) return;
    with_sync(true, [](flagsync::Sync& s) { s.flags_cleared(); });
    coop::rests::flags_begin_anew();
}

template <typename Fn>
bool put_in(const addr::Site& site, Fn hook, Fn* old) {
    *old = reinterpret_cast<Fn>(addr::detour(site, reinterpret_cast<void*>(hook)));
    if (!*old) LOG_ERROR("[flags] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return *old != nullptr;
}

bool redirect(const addr::Site& call) {
    if (addr::matches(call) && coop::redirect_call(call, addr::kTellFlag, reinterpret_cast<const void*>(&hk_told))) return true;
    LOG_ERROR("[flags] HOOK NOT IN: %s (%s)", call.name, coop::last_error());
    return false;
}

// ---------------------------------------------------------------- the session (sessionpart.h)
#if PTC_SESSION_PART
void part_begin(coop::session::Role role, uint32_t world) {
    const Role r = static_cast<Role>(role);
    static_assert(static_cast<int>(coop::session::Role::Invader) == static_cast<int>(Role::Invader));
    const uint64_t self = coop::steam::self(), host = coop::session::host_id();
    with_sync(false, [&](flagsync::Sync& s) {
        g_game.visitor = r == Role::Guest || r == Role::Invader;
        g_game.refusals = g_game.late = 0;
        s.begin(r, world, self, host);
        g_role = r;
    });
    if (r == Role::Host) coop::takehome::hosting(true);
}
void part_joined(uint64_t id) {
    with_sync(true, [id](flagsync::Sync& s) { s.joined(id); });
}
void part_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    using namespace coop::protocol;
    if (size < sizeof(Header)) return;
    const Kind kind = static_cast<Kind>(type - kFlags);
    static_assert(kWorldFlags == kFlags + 1);
    with_sync(true, [&](flagsync::Sync& s) {
        if (!s.message(from, kind, data + sizeof(Header), size - sizeof(Header)) && s.counters().bad <= 10) {
            LOG_ERROR("[flags] A message of kind %d with %u bytes was not used", static_cast<int>(kind), size);
        }
    });
    // The next message of this frame may find people elsewhere: a copy moves them, and the rules do not hear of it.
    coop::takehome::boundary();
}
bool part_ready() {
    bool yes = false;
    with_sync(false, [&](flagsync::Sync& s) { yes = s.ready(); });
    return yes;
}
void part_load_ended() {
    with_sync(true, [](flagsync::Sync& s) { s.load_ended(); });
    if (g_role == Role::Guest) coop::takehome::begin();
}
void part_going_home() { coop::takehome::end(); }
bool part_may_leave() {
    bool yes = true;
    with_sync(true, [&](flagsync::Sync& s) {
        s.flush(true);
        yes = s.may_leave();
    });
    return yes;
}
void part_left(uint64_t id) {
    with_sync(false, [id](flagsync::Sync& s) { s.left(id); });
}
void part_end() {
    coop::takehome::end();
    coop::takehome::hosting(false);
    with_sync(false, [](flagsync::Sync& s) {
        if (s.role() != Role::None) LOG_INFO("[flags] The session is over: %s", s.state().c_str());
        s.end();
        g_role = Role::None;
    });
}
#endif

}  // namespace

bool host_in_there() { return g_role == Role::Host && flagstore::persons(); }
bool in_a_fight() {
    size_t n = 0;
    const eventlists::Forgets* const rows = eventlists::forgets_a_fight(&n);
    return std::any_of(rows, rows + n, [](const auto& r) { return flagstore::taken(r.in_it); });
}
void no_home_writes(bool yes) { coop::takehome::no_writes(yes); }
void friend_in_there(bool yes) { g_friend_in_there = yes; }

rings::OwnWay& own_way() { return g_rings; }
bool visitor() { return visiting_with_us() || coop::ownworld::guest() || flagstore::visiting() > 0; }

bool before_us(uint32_t flag) {
    // (Whoever goes to a fight alone, to Ensha's, has other flags of the moment there. What lasts is in our own world's all the
    // while, and it is done now: without a session its reward was refused in there, and came a load later.)
    constexpr int kAlone = 3;
    const int state = flagstore::visiting();
    if (state <= 0 || state == kAlone || persons_store()) return false;
    if (g_role != Role::Guest) return true;  // an invader; a guest whose session is over and who is still there
    const std::lock_guard<std::mutex> hold(g_lock);
    return !g_sync.ready() || g_sync.on_at_first(flag);
}

Before told_before_us(uint32_t flag) {
    if (g_role != Role::Guest || flagstore::visiting() <= 0 || persons_store()) return Before::No;
    const std::lock_guard<std::mutex> hold(g_lock);
    if (!g_sync.ready()) return Before::NotYet;
    return g_sync.on_at_first(flag) ? Before::Yes : Before::No;
}

flagsync::Writer writer(uint32_t flag) {
    const std::lock_guard<std::mutex> hold(g_lock);
    return g_sync.writer(flag);
}

bool install() {
    if (!flagstore::install(&on_changed, &leave_out, &refuse, &on_setting)) return false;
    // On the main thread, and while the lock is held (others_changed) or not (on_setting).
    coop::takehome::set_up([](uint32_t flag, bool* on) { return g_sync.mirrored(flag, on); },
                           [](uint32_t flag) { return !g_sync.ready() || g_sync.on_at_first(flag); });
    const bool ok = put_in<VisitingFn>(addr::kFlagsVisiting, &hk_visiting, &g_visiting) &&
                    put_in<PacketFn>(addr::kFlagsJoinCopy, &hk_join_copy, &g_join_copy) &&
                    put_in<PacketFn>(addr::kFlagsAddBlocks, &hk_add_blocks, &g_add_blocks) &&
                    put_in<RestFn>(addr::kVolatileAtRest, &hk_rest, &g_rest) && redirect(addr::kFlagTold) && redirect(addr::kRangeTold);
    if (!ok) return false;
#if PTC_SESSION_PART
    coop::session::Part part;
    part.name = "the world's flags";
    part.first = coop::protocol::kFlags;
    part.last = coop::protocol::kWorldFlags;
    part.invaders = true;  // (E42: the world's lasting changes)
    part.begin = &part_begin;
    part.joined = &part_joined;
    part.message = &part_message;
    part.ready = &part_ready;
    part.load_ended = &part_load_ended;
    part.may_leave = &part_may_leave;
    part.going_home = &part_going_home;
    part.left = &part_left;
    part.end = &part_end;
    coop::session::add_part(part);
#endif
    LOG_INFO("[flags] The world's flags: watched%s", PTC_SESSION_PART ? "" : " only (this build has no session for them)");
    return true;
}

void tick() {
#if FPSU_DIAGNOSTICS
    g_main_thread = GetCurrentThreadId();
    g_in_tick = true;
#endif
    g_hosts_fight = in_the_hosts_fight();
    coop::takehome::boundary();
    if (g_role != Role::None) with_sync(true, [](flagsync::Sync& s) { s.flush(); });
    // The host's session may just have ended, and nobody calls going_home then: what is done here from now on is done alone.
    if (coop::rules::state().leaving && coop::takehome::on()) coop::takehome::end();
    coop::takehome::tick();
    g_rings.tick();
    count_again();
#if FPSU_DIAGNOSTICS
    g_in_tick = false;
#endif
}

#if FPSU_DIAGNOSTICS
void command(const std::vector<std::string>& words) {
    const std::string what = words.size() > 1 ? words[1] : "";
    if (what == "on" || what == "all" || what == "off") {
        g_show = what == "off" ? 0 : what == "on" ? 1 : 2;
        LOG_INFO("[cmd] flaglog: %s", what == "off" ? "off" : what == "on" ? "what lasts" : "every flag");
        return;
    }
    if (what == "copy") {
        if (flagstore::visiting() != 0) {
            LOG_INFO("[cmd] flaglog copy: the flags in use are not our own world's (state %d)", flagstore::visiting());
            return;
        }
        Game here;
        flagsync::Sync host(&here);
        host.begin(Role::Host, 1, 1, 1);
        host.joined(2);
        for (const Out& o : here.out) LOG_INFO("[cmd] flaglog copy: %zu bytes; nothing was sent or changed", o.body.size());
        return;
    }
    std::string groups;
    const std::lock_guard<std::mutex> hold(g_seen.lock);
    for (int g = 0; g < flagtable::kGroups; ++g) {
        if (!g_seen.by_group[g]) continue;
        groups += (groups.empty() ? "" : "; ") + std::string(flagtable::name(static_cast<flagtable::Group>(g))) + " " +
                  std::to_string(g_seen.by_group[g]);
    }
    LOG_INFO("[cmd] flaglog: changes since the start: %s", groups.empty() ? "none" : groups.c_str());
    LOG_INFO("[cmd] flaglog: %d on the main thread, %d on others (%zu threads seen), %d of them during the co-op's tick; "
             "%d while an event ran", g_seen.main_thread, g_seen.other_threads, g_seen.threads.size(),
             g_seen.during_tick, g_seen.by_event);
    std::string ids;
    int n = 0;
    for (uint32_t id : g_seen.unlisted) {
        if (++n > 60) break;
        ids += " " + std::to_string(id) + (flagtable::lasting_world(id) ? "(world)" : "");
    }
    LOG_INFO("[cmd] flaglog: %zu flags the data does not know:%s", g_seen.unlisted.size(), ids.empty() ? " none" : ids.c_str());
    LOG_INFO("[cmd] flaglog: visiting %d, alarm %s", flagstore::visiting(), flagstore::alarm() ? "YES" : "no");
}
#else
void command(const std::vector<std::string>&) {}
#endif

}  // namespace coop::worldflags
