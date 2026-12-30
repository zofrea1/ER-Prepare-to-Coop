// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: the game's own session and its loads (game.h). The offsets were read in 2.7.2.0's code; every read is guarded.
#include "game.h"

#include "../../shared/joinproof.h"  // sha256
#include "../addr.h"
#include "blockowners.h"
#include "crypters.h"
#include "fightend.h"
#include "hook.h"
#include "leaving.h"
#include "aiguard.h"
#include "aiwatch.h"
#include "fpsu_buildcfg.h"
#include "letgo.h"
#include "loadwaits.h"
#include "log.h"
#include "ownid.h"
#include "partylist.h"
#include "players.h"
#include "sendroom.h"
#include "startlog.h"
#include "steam.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <intrin.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace coop::game {

namespace {

// ---------------------------------------------------------------- reading
uintptr_t pointer(uintptr_t at) {
    uintptr_t p = 0;
    return at && read_ptr(at, &p) ? p : 0;
}
uintptr_t global(const addr::Site& s) { return s.rva ? pointer(va(s)) : 0; }
template <typename T>
T value(uintptr_t at, T none) {
    T v{};
    return at && read(at, &v) ? v : none;
}
template <typename T>
bool put(uintptr_t at, T v) {
    return at && write(at, &v, sizeof(v));
}
template <typename Fn>
Fn* function(const addr::Site& s) {
    return reinterpret_cast<Fn*>(va(s));
}

// CSSessionManager
constexpr uintptr_t kSessState = 0xC, kSessProtocol = 0x10, kSessIdleTimer = 0x14, kSessMapLoad = 0x1E, kSessMembers = 0x78,
                    kSessMembersEnd = 0x80, kSessLeash = 0x188, kSessBarrier = 0x1C1;
// The session library behind it: its sessions, their number, a session's number, and how long our leave may take and the
// end of another member.
constexpr uintptr_t kSessNumber = 0x8, kSessLibrary = 0x60, kLibSessions = 0x728, kLibSessionCount = 0x734,
                    kLibSessionNumber = 0x3C8, kLibLeaveLimit = 0x70, kLibMemberLimit = 0x78;
constexpr uint32_t kLeaveLimitGame = 30000, kLeaveLimit = 5000;  // milliseconds
// WorldAreaWeather: the next weather, the one after it, and the change that runs; and the load's own FieldArea
constexpr uintptr_t kWeatherNext = 0, kWeatherAfter = 0xC, kWeatherChanges = 0x18, kWeatherNow = 0x2A, kWeatherBefore = 0x5A,
                    kWeatherSince = 0xA0, kWeatherIn = 0xF8;
constexpr uintptr_t kOrderArea = 0, kOrderWeather = 2, kOrderAtOnce = 8;  // one of the first two
constexpr uintptr_t kStepField = 0xF0;
// MoveMapStep, while a world stands: how far it is on its way out (0: not), and whether the scripts had their turn in this frame
constexpr uintptr_t kStepLeaving = 0x12A, kStepScripts = 0x4B8;
// CSStayInMultiplayAreaWarpStep's owner: the area (play region) a session's players may not leave, 0: anywhere
constexpr uintptr_t kLeashArea = 0x20;
// a member of it
constexpr uintptr_t kMemberSize = 0x100, kMemberId = 0x10, kMemberHost = 0xE8, kMemberSelf = 0xE9, kMemberArriving = 0xEA,
                    kMemberRecord = 0xD0;  // int: the number of its record in GameDataMan, -1 none
// GameMan
constexpr uintptr_t kReloadAsked = 0x10, kLastGrace = 0xB6C, kWorldKind = 0xBCA;
// The game keeps the last grace as the place where one stands up at it: its entity and 1000 (its own 5C6600 takes that off).
// (+B60h beside it, where we rise again, is the same number, until a script sets another place.)
constexpr uint32_t grace_of(uint32_t kept) { return kept > 1000 ? kept - 1000 : 0; }
static_assert(grace_of(1042362950) == 1042361950 && grace_of(0) == 0);
// Where a load goes: a visitor's own world (its map), and what would come before it: rise at the last grace, at a stake, a
// trip's place. GameDataMan: the load clears our character's effects (the game's own way home asks for it).
constexpr uintptr_t kOwnMap = 0xB00, kRiseAtGrace = 0xB5E, kRiseAtStake = 0xB64, kTripPlace = 0xB68, kClearEffects = 0x8C;
// The scripts' observer: a list of what its scripts wait for (next at +0, the condition at +10h); a condition of time
constexpr uintptr_t kWaits = 0x10, kWaitEvent = 0x10, kWaitLimit = 0x28, kWaitSoFar = 0x38, kScriptBits = 0x88;
constexpr int kLeaveEvent = 4046;  // "take me home", asked for when the session has ended, for five seconds later
constexpr uintptr_t kResetStep = 0x1E524;  // WorldChrMan: a rest's reset; the scripts stand still at step 2
constexpr uintptr_t kArrival = 0xAC8, kArrivalSize = 0x38;  // what kSetJoinData writes: the place ...
constexpr uintptr_t kArrivalAs = 0xD84, kArrivalAsSize = 6;  // ... and the join type, the character type and one more
// WorldChrMan, PlayerIns, PlayerGameData
constexpr uintptr_t kOwnPlayer = 0x1E508, kWorldInfo = 0x10D90;
constexpr uintptr_t kPlayerModules = 0x190, kHealth = 0x138;
constexpr uintptr_t kPlayerPos = 0x6C0, kPlayerAngle = 0x6CC, kPlayerMap = 0x6D0;
constexpr uintptr_t kOwnData = 8, kDataLevel = 0x68, kDataName = 0x9C;
constexpr int kNameMax = 16;

uintptr_t session() { return global(addr::kCSSessionManager); }
uintptr_t player() {
    const uintptr_t man = global(addr::kWorldChrMan);
    return man ? pointer(man + kOwnPlayer) : 0;
}
bool reload_asked() {
    const uintptr_t g = global(addr::kGameMan);
    return g && value<uint8_t>(g + kReloadAsked, 0) != 0;
}
bool map_load() {
    const uintptr_t s = session();
    return s && value<uint8_t>(s + kSessMapLoad, 0) != 0;
}
uint32_t leash_area() {
    const uintptr_t s = session(), leash = s ? pointer(s + kSessLeash) : 0;
    return value<uint32_t>(leash ? leash + kLeashArea : 0, 0);
}
// The game keeps its phantoms, and their host, in the area where the session was made: once it is up (CB5910 -> CB9F80) it
// notes the area, and from then on whoever stands in another one is put back to their last place in it (CBB110), or the
// session ends when that fails (CBA8C0, CBB110). Seen on 2026-12-23: a trip to Stormfoot came back, one to Liurnia dropped
// us where no ground was. Our players go where they like. With no area noted, nothing of it runs, and a host sends none to
// a guest (packet 5A).
void take_off_leash() {
    const uint32_t area = leash_area();
    if (!area) return;
    const bool off = put<uint32_t>(pointer(session() + kSessLeash) + kLeashArea, 0);
    static int told = 0;
    if (++told <= 20) {
        LOG_INFO("[coop] Game: it would keep the session's players in the area %u: %s", area, off ? "taken off" : "NOT taken off");
    }
}

std::string g_why;
Rules g_rules;
bool keep() { return g_rules.keep && g_rules.keep(); }

// ---------------------------------------------------------------- the patches
struct Patch {
    const addr::Site& site;
    const uint8_t* bytes;
    size_t size;
    const char* what;
    bool in = false;
};
constexpr uint8_t kJump[] = {0xEB};
constexpr uint8_t kNoJump[] = {0x90, 0x90};
constexpr uint8_t kPrivate[] = {0xBA, 0x00, 0x00, 0x00, 0x00};
constexpr uint8_t kNever[] = {0xB3, 0x00};
Patch g_patches[] = {
    {addr::kCreateAntiCheat, kJump, sizeof(kJump), "a created session goes on without Easy Anti-Cheat"},
    {addr::kSamePlayerId, kNoJump, sizeof(kNoJump), "members with the same (logged-out) player id are taken"},
    {addr::kLobbyType, kPrivate, sizeof(kPrivate), "the game's session lobby is private"},
    {addr::kBlocksWithOwner, blockowners::kCode, sizeof(blockowners::kCode), "room for the owners of the blocks of six players far apart"},
};

void take_out_patches() {
    for (Patch& p : g_patches) {
        if (p.in && patch(p.site, p.bytes, p.site.code, p.size)) p.in = false;
    }
}

// The walls of light. While a session is on, the game shuts its players into the area where it began: some of a map's objects
// exist only then (AssetEnvironmentGeometryParam, isCreateMultiPlayOnly: AEG099_230, 231 and 232, 178 of them in 120 maps, one
// between the grace and the round table of the Roundtable Hold), and more are built from a list of the map's (6AF810). One
// question decides about all of them, once a frame, and nothing else asks for its answer. Our players go where they like, so
// it is no. The mists of the bosses are other objects.
Patch g_walls = {addr::kMultiplayObjects, kNever, sizeof(kNever), "no walls of light around the players of a session"};

// Before a session is made or joined. Arxan puts back code that changed (dearxan stops that; on Dark Souls Remastered
// three patches of 131 came back all the same).
void check_patch(Patch& p) {
    if (p.in && !bytes_match(p.site, p.bytes, p.size)) {
        const bool again = patch(p.site, p.site.code, p.bytes, p.size);
        LOG_ERROR("[coop] Game: the patch at %s was gone (%s); %s", p.site.name, p.what,
                  again ? "it is in again" : "it could NOT be put back");
    }
}
void check_patches() {
    for (Patch& p : g_patches) check_patch(p);
    check_patch(g_walls);
}

// ---------------------------------------------------------------- the hooks
using ReloadFn = uint64_t(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
using GraceFn = uint64_t(uintptr_t, const uint32_t*, uintptr_t, uintptr_t);
using LoadTogetherFn = void(uintptr_t, bool);
using LeaveFn = void(uintptr_t);
using WeatherFn = void(uintptr_t);
using LoadStepFn = void(uintptr_t, uintptr_t);
ReloadFn* g_reload = nullptr;
GraceFn* g_grace_travel = nullptr;
LoadTogetherFn* g_load_together = nullptr;
LeaveFn* g_leave = nullptr;
WeatherFn* g_take_weather = nullptr;
LoadStepFn* g_last_wait = nullptr;

struct Trip {
    bool on = false;
    double since = 0;
    double idle_since = 0;   // since when no load of it runs or is asked for
    bool loaded = false;     // its load has begun
    uint32_t grace = 0;
} g_trip;
uint32_t g_grace_asked = 0;  // inside the game's travel to a grace: which one

// The state the game itself uses for a load that keeps the session, without its waiting for the others (map-sess 1.1;
// the game's own use of it is an invader who asks for another place, 5F3950).
bool begin_trip() {
    const uintptr_t s = session();
    if (!s || !keep()) return false;
    const int state = session_state(), protocol = protocol_state();
    if (state != kHosting && state != kJoined) return false;
    if (protocol == kProtocolTrip || (g_trip.on && leaving::held())) {  // a second ask in the same trip
        return put<uint8_t>(s + kSessBarrier, 0) && put<int>(s + kSessProtocol, kProtocolTrip);
    }
    if (protocol != kProtocolIn) return false;
    if (quit_asked()) return false;  // the title is no trip: the game ends the session as it always does
    g_trip = Trip{};
    g_trip.on = true;
    g_trip.since = g_trip.idle_since = now();
    g_trip.grace = g_grace_asked;
    if (g_rules.trip_begins) g_rules.trip_begins(g_trip.grace);
    put<uint8_t>(s + kSessBarrier, 0);
    put<int>(s + kSessProtocol, kProtocolTrip);
    return true;
}

uint64_t hk_reload(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) {
    begin_trip();
    return g_reload(a, b, c, d);
}

uint64_t hk_grace_travel(uintptr_t a, const uint32_t* grace, uintptr_t c, uintptr_t d) {
    uint32_t entity = 0;
    if (grace) read(reinterpret_cast<uintptr_t>(grace), &entity);
    g_grace_asked = entity;
    const uint64_t r = g_grace_travel(a, grace, c, d);
    g_grace_asked = 0;
    return r;
}

// The game's own callers: a cutscene's warp, the reload of an area, its party moves. As a host the original would also
// send away who is still arriving, and leave when nobody else is there.
void hk_load_together(uintptr_t s, bool barrier) {
    if (keep() && (begin_trip() || protocol_state() == kProtocolTrip)) return;
    g_load_together(s, barrier);
}

struct LeaveCaller {
    const addr::Site& ret;
    bool swallowed;  // in a session of ours
    const char* what;
};
const LeaveCaller kLeaves[] = {
    {addr::kLeaveLastGuest, true, "the last guest left"},
    {addr::kLeaveIdle, true, "a host alone for ten seconds"},
    {addr::kLeaveAfterLoad, true, "a load ended with fewer than two members"},
    {addr::kLeaveWorldEnds, false, "the world ends (the title, a quit)"},
    {addr::kLeaveReload, false, "a reload in another world: the way home"},
    {addr::kLeaveLoadAlone, false, "a host's load together with nobody there"},
    {addr::kLeaveHostGone, false, "the host is gone"},
    {addr::kLeaveNoMemory, false, "the network heap is nearly full"},
    {addr::kLeaveSentHome, false, "sent home by the host"},
    {addr::kLeaveRefused, false, "a member refused us, or did not answer in 30 s"},
    {addr::kLeaveNoWorld, false, "no world was loaded when the session was made"},
    {addr::kLeaveJoinFailed, false, "the join failed"},
    {addr::kLeaveJoinFailed2, false, "the join failed"},
    {addr::kLeaveBadWorldData, false, "the host's world data was not accepted"},
};

void hk_leave(uintptr_t s) {
    const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress()) - image();
    const LeaveCaller* from = nullptr;
    for (const LeaveCaller& c : kLeaves) {
        if (c.ret == ret) from = &c;
    }
    const char* what = from ? from->what : "a caller this build does not know";
    if (from && from->swallowed && keep()) {
        // A session of ours goes on with nobody else in it. The timer that asked is set back, or it asks every frame.
        put<float>(s + kSessIdleTimer, -1.0f);
        static int told = 0;
        if (++told <= 20) LOG_INFO("[coop] Game: its leave is skipped (eldenring+%llX: %s)", static_cast<unsigned long long>(ret), what);
        return;
    }
    const int state = session_state();
    if (state == kCreating || state >= kHosting) {
        LOG_INFO("[coop] Game: it leaves the session (eldenring+%llX: %s; session state %d, protocol %d)",
                 static_cast<unsigned long long>(ret), what, state, protocol_state());
    }
    g_leave(s);
}

// The host's weather reaches a guest as a slow change: the map's objects blend for 15 seconds, and a load does not end while
// they do. A host whose world starts over draws a new weather in its own load and tells it to everyone, so a guest who loads
// at the same time stood before the loading bar for those 15 seconds (2026-12-23, 17:18). The host's game changes at once
// there, but the packet does not say so. Nobody sees the sky during a load: at once for the guest too.
void hk_take_weather(uintptr_t weather) {
    g_take_weather(weather);
    if (session_state() != kJoined || protocol_state() == kProtocolIn) return;
    for (const uintptr_t order : {weather + kWeatherNext, weather + kWeatherAfter}) {
        const int next = value<int16_t>(order + kOrderWeather, -1);
        if (next == -1 || value<int16_t>(order + kOrderArea, 0) <= 0 || value<uint8_t>(order + kOrderAtOnce, 1)) continue;
        put<uint8_t>(order + kOrderAtOnce, 1);
        LOG_INFO("[coop] Game: the host's weather %d came in our load (it was %d): at once", next,
                 value<int16_t>(weather + kWeatherNow, -1));
    }
}

// The load's last wait, once a frame. A long one is a loading bar that stands: the log says what for.
constexpr double kLastWaitLong = 2.0, kLastWaitAgain = 5.0;
uintptr_t g_map_step = 0;  // of the last load
void hk_last_wait(uintptr_t step, uintptr_t time) {
    g_last_wait(step, time);
    g_map_step = step;
    static double since = 0, last = 0, told = 0;
    const double t = now();
    if (t - last > 3.0) {  // another load
        since = t;
        told = 0;
    }
    last = t;
    if (t - since < kLastWaitLong || (told && t - told < kLastWaitAgain)) return;
    told = t;
    const uintptr_t field = pointer(step + kStepField);
    std::string what = weather_awaited();
    if (what.empty()) what = loadwaits::blocks_held();
    if (what.empty()) {
        const bool map = field && !function<bool(uintptr_t, bool)>(addr::kWorldLoaded)(field, true);
        what = map ? "the map, its characters or its objects" : "what loads around us";
    }
    LOG_INFO("[coop] Game: the load's end waits for %s (%.1f s so far)", what.c_str(), t - since);
}

template <typename Fn>
bool hook(const addr::Site& site, Fn* detour, Fn** original) {
    *original = reinterpret_cast<Fn*>(addr::detour(site, reinterpret_cast<void*>(detour)));
    return *original != nullptr;
}

// ---------------------------------------------------------------- a join, to take back
struct Before {
    bool kept = false;
    uint8_t arrival[kArrivalSize] = {};
    uint8_t as[kArrivalAsSize] = {};
} g_before;

struct JoinData {  // kSetJoinData's
    uint32_t map;
    float pos[3];
    float angle;
    int32_t unknown14;  // -1 in the game's own party moves
    int32_t join_type;
    uint8_t chr_type;
    uint8_t unknown1D, unknown1E, pad1F;
};
static_assert(sizeof(JoinData) == 0x20, "the game's join data");

}  // namespace

double now() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

std::string weather_awaited() {
    const uintptr_t weather = global(addr::kWorldAreaWeather);
    if (weather && value<int>(weather + kWeatherChanges, 0)) {
        char what[96];
        std::snprintf(what, sizeof(what), "the weather, which changes from %d to %d since %.1f s", value<int16_t>(weather + kWeatherBefore, -1),
                      value<int16_t>(weather + kWeatherNow, -1), value<float>(weather + kWeatherSince, 0.0f));
        return what;
    }
    if (weather && !value<uint8_t>(weather + kWeatherIn, 1)) return session_state() == kJoined ? "a weather from the host" : "a weather";
    return {};
}

std::string map_name(uint32_t map) {
    if (map == 0xFFFFFFFF) return "no map";
    char s[24];
    std::snprintf(s, sizeof(s), "m%02u_%02u_%02u_%02u", map >> 24, (map >> 16) & 0xFF, (map >> 8) & 0xFF, map & 0xFF);
    return s;
}

// ---------------------------------------------------------------- the character and the world
bool in_game() { return player() != 0; }

bool loading() {
    const int protocol = protocol_state();
    return reload_asked() || map_load() || protocol == 4 || protocol == 5;
}

bool world_gone() { return loading() && !leaving::world_goes_on(); }

// Right after a respawn the character is there with full health, but in no block and at 0, 0, 0 for a moment (seen in the
// game, 2026-12-23). It does not stand anywhere yet: own_place says no then, and so does this.
bool standing() {
    Place at;
    if (loading() || !own_place(&at)) return false;
    const int state = session_state();
    return (state != kHosting && state != kJoined) || protocol_state() == kProtocolIn;
}

bool own_world() {
    const uintptr_t g = global(addr::kGameMan);
    return g && value<uint8_t>(g + kWorldKind, 0xFF) == 0;
}

int sign_step() {
    constexpr uintptr_t kParty = 0xD90;
    constexpr int kStep = 0x174;
    const uintptr_t g = global(addr::kGameMan), party = pointer(g ? g + kParty : 0);
    return value<int>(party ? party + partylist::field(kStep) : 0, kNoSign);
}

bool sign_begins() { return sign_step() == kSignAsked || sign_step() == kSignLoads; }

bool persons_world() {
    const uintptr_t g = global(addr::kGameMan);
    const int kind = value<uint8_t>(g ? g + kWorldKind : 0, 0);  // 1: another's world, for a host only that person's; 2: a guest there
    return kind == 2 || (kind == 1 && (session_state() == kHosting || sign_step() == kSignThere));
}

bool quit_asked() {
    // Quit Game and Return to Desktop show here only after the game has saved (67B6A0 asks for it, the menu waits for it). With Alt+F4
    // and the window's X the game does not save any more: it throws away what was asked for (AFD060). It leaves the world for all four.
    if (addr::kProgramEnds.rva && value<uint8_t>(va(addr::kProgramEnds), 0)) return true;
    const uintptr_t menu = global(addr::kCSMenuMan);
    const uintptr_t asked = menu ? pointer(menu + 8) : 0;
    return asked && value<uint8_t>(asked + 0x5D, 0) != 0;
}

bool own_place(Place* out) {
    const uintptr_t p = player();
    Place at;
    if (!p || !read(p + kPlayerPos, at.pos, sizeof(at.pos)) || !read(p + kPlayerAngle, &at.angle) ||
        !read(p + kPlayerMap, &at.map) || at.map == 0xFFFFFFFF) {
        return false;
    }
    *out = at;
    return true;
}

uint32_t last_grace() {
    const uintptr_t g = global(addr::kGameMan);
    const uint32_t kept = value<uint32_t>(g ? g + kLastGrace : 0, 0);
    return kept == 0xFFFFFFFF ? 0 : grace_of(kept);
}

std::wstring own_name() {
    const uintptr_t man = global(addr::kGameDataMan), data = man ? pointer(man + kOwnData) : 0;
    wchar_t name[kNameMax + 1] = {};
    if (!data || !read(data + kDataName, name, kNameMax * sizeof(wchar_t))) return {};
    return name;
}

std::wstring own_character() {
    constexpr uintptr_t kSaveSlot = 0xAC0;  // GameMan: the character's place in the save file
    const uintptr_t man = global(addr::kGameMan);
    const int slot = value<int>(man ? man + kSaveSlot : 0, -1);
    const std::wstring name = own_name();
    return slot < 0 || name.empty() ? std::wstring{} : std::to_wstring(slot) + L" " + name;
}

int own_level() {
    const uintptr_t man = global(addr::kGameDataMan), data = man ? pointer(man + kOwnData) : 0;
    return value<int>(data ? data + kDataLevel : 0, 0);
}

bool regulation(uint32_t* version, uint8_t hash[32]) {
    const uintptr_t man = global(addr::kCSRegulationManager);
    return man && value<uint8_t>(man + 0x5C, 0) == 1 && read(man + 0x44, version) && read(man + 0x5D, hash, 32);
}

// The list the game built its world from: the blocks that are maps of their own, in their order (the numbers in a
// character's handle count them), and the open areas. It comes from the data files, so it differs with the DLC.
bool map_list(uint8_t hash[32], int* maps) {
    const uintptr_t man = global(addr::kWorldChrMan), info = man ? pointer(man + kWorldInfo) : 0;
    if (!info) return false;
    const int blocks = value<int>(info + 0x140, 0), areas = value<int>(info + 0x18, 0);
    const uintptr_t block = pointer(info + 0x148), area = pointer(info + 0x20);
    if (blocks <= 0 || blocks > 1024 || areas < 0 || areas > 256 || !block || (areas && !area)) return false;
    std::vector<uint32_t> list{static_cast<uint32_t>(blocks), static_cast<uint32_t>(areas)};
    for (int i = 0; i < blocks; ++i) {
        uint32_t id = 0;
        if (!read(block + i * uintptr_t{0xE0} + 8, &id)) return false;
        list.push_back(id);
    }
    for (int i = 0; i < areas; ++i) {
        uint32_t id = 0;
        if (!read(area + i * uintptr_t{0xE0} + 0xC, &id)) return false;
        list.push_back(id);
    }
    joinproof::sha256(list.data(), list.size() * sizeof(uint32_t), hash);
    *maps = blocks;
    return true;
}

// ---------------------------------------------------------------- the session
bool session_manager() { return session() != 0; }

int session_state() {
    const uintptr_t s = session();
    return value<int>(s ? s + kSessState : 0, kNoSession);
}

int protocol_state() {
    const uintptr_t s = session();
    return value<int>(s ? s + kSessProtocol : 0, 0);
}

std::vector<SessionMember> session_members() {
    std::vector<SessionMember> out;
    const uintptr_t s = session();
    if (!s) return out;
    const uintptr_t begin = pointer(s + kSessMembers), end = pointer(s + kSessMembersEnd);
    if (!begin || end < begin || (end - begin) % kMemberSize || (end - begin) / kMemberSize > 64) return out;
    for (uintptr_t m = begin; m < end; m += kMemberSize) {
        SessionMember e;
        e.id = value<uint64_t>(m + kMemberId, 0);
        e.host = value<uint8_t>(m + kMemberHost, 0) != 0;
        e.self = value<uint8_t>(m + kMemberSelf, 0) != 0;
        e.arriving = value<uint8_t>(m + kMemberArriving, 0) != 0;
        if (e.id) out.push_back(e);
    }
    return out;
}

bool session_member(uint64_t id, SessionMember* out) {
    for (const SessionMember& m : session_members()) {
        if (m.id != id) continue;
        if (out) *out = m;
        return true;
    }
    return false;
}

int last_place() {
    const uintptr_t s = session(), begin = pointer(s ? s + kSessMembers : 0), end = pointer(s ? s + kSessMembersEnd : 0);
    int last = 0;
    for (uintptr_t m = begin; m && m < end && m < begin + 64 * kMemberSize; m += kMemberSize) last = std::max(last, value<int>(m + kMemberRecord, -1) + 1);
    return last;
}

uintptr_t player_of(uint64_t id) {
    const uintptr_t man = global(addr::kWorldChrMan);
    return man && id ? function<uintptr_t(uintptr_t, const uint64_t*)>(addr::kPlayerOf)(man, &id) : 0;
}

bool create_session(int max) {
    const uintptr_t s = session();
    if (!s) return false;
    check_patches();
    const uint32_t pair[2] = {0, 2};
    put<float>(s + kSessIdleTimer, -1.0f);
    return function<bool(uintptr_t, uint8_t, uint32_t, const uint32_t*)>(addr::kSessCreate)(s, 0, max, pair);
}

bool invitation(uint8_t out[8]) {
    const uintptr_t s = session();
    if (!s || session_state() != kHosting) return false;
    // The game's byte vector {begin, end, end of room, allocator}. It asks for the size, makes the vector that long (within
    // its room: nothing is allocated or freed) and has it filled.
    alignas(16) static uint8_t room[1024];
    std::memset(room, 0, sizeof(room));
    uint8_t* bytes[4] = {room, room, room + sizeof(room), nullptr};
    function<void(uintptr_t, uint8_t**)>(addr::kSessInvitation)(s, bytes);
    if (bytes[0] != room || bytes[1] - bytes[0] != 8) {
        static int told = 0;
        if (++told <= 5) LOG_ERROR("[coop] Game: its invitation is %lld bytes long, not 8", static_cast<long long>(bytes[1] - bytes[0]));
        return false;
    }
    std::memcpy(out, room, 8);
    uint64_t lobby = 0;
    std::memcpy(&lobby, room, 8);
    return lobby != 0;
}

bool join_session(const uint8_t invitation[8], const Place& at, int max, bool invader) {
    const uintptr_t s = session(), events = global(addr::kCSEventMan), game = global(addr::kGameMan);
    const uintptr_t signs = events ? pointer(pointer(events + 0x60) + 0x48) : 0;
    if (!s || !signs || !game) return false;
    check_patches();
    g_before.kept = read(game + kArrival, g_before.arrival, kArrivalSize) && read(game + kArrivalAs, g_before.as, kArrivalAsSize);
    if (!g_before.kept) return false;
    JoinData data{};
    data.map = at.map;
    std::memcpy(data.pos, at.pos, sizeof(data.pos));
    data.angle = at.angle;
    data.unknown14 = -1;
    data.join_type = invader ? -3 : -1;  // the Bloody Finger's, or a white summon's
    data.chr_type = invader ? 15 : 1;    // ... and its phantom
    function<void(uintptr_t, const JoinData*)>(addr::kSetJoinData)(signs, &data);
    put<float>(s + kSessIdleTimer, -1.0f);
    alignas(16) static uint8_t blob[16];
    std::memcpy(blob, invitation, 8);
    const uint8_t* bytes[4] = {blob, blob + 8, blob + 8, nullptr};
    const uint32_t pair[2] = {0, 2};
    return function<bool(uintptr_t, uint8_t, const uint8_t**, uint32_t, const uint32_t*)>(addr::kSessJoin)(
        s, invader ? 1 : 0, bytes, max, pair);
}

void undo_join() {
    abort_session();
    const uintptr_t game = global(addr::kGameMan);
    // (No load of our own writes these: its target is at +14h and +C90h.)
    if (g_before.kept && game && own_world()) {
        write(game + kArrival, g_before.arrival, kArrivalSize);
        write(game + kArrivalAs, g_before.as, kArrivalAsSize);
    }
    g_before.kept = false;
}

void leave_session() {
    const uintptr_t s = session();
    if (s && g_leave) g_leave(s);
}

bool scene_plays() {
    const uintptr_t man = global(addr::kSceneMan);
    return man && function<bool(uintptr_t)>(addr::kScenePlays)(man);
}

bool fallen() {
    const uintptr_t data = pointer(pointer(player() ? player() + kPlayerModules : 0));
    return data && value<int>(data + kHealth, 1) <= 0;
}

// The end of the game's own way home (59E490), step by step, and the three that could come before the mark (homeward.h).
bool ask_way_home() {
    const uintptr_t g = global(addr::kGameMan), data = global(addr::kGameDataMan);
    uint32_t map = value<uint32_t>(g ? g + kOwnMap : 0, 0xFFFFFFFF), out = 0;
    const int state = session_state();
    if (!g || !data || map == 0xFFFFFFFF || own_world() || !in_game() || loading() || state == kHosting || state == kJoined) return false;
    function<void(uint8_t)>(addr::kMarkWayHome)(0);
    put<uint8_t>(g + kRiseAtGrace, 0);
    put<int32_t>(g + kRiseAtStake, 0);
    put<int32_t>(g + kTripPlace, 0);
    function<uint32_t*(uint32_t*, const uint32_t*)>(addr::kSetTargetMap)(&out, &map);
    function<ReloadFn>(addr::kReload)(0, 0, 0, 0);
    function<void(int)>(addr::kNoteTypeAtLoad)(function<int(uint8_t)>(addr::kTypeBefore)(0));
    put<uint8_t>(data + kClearEffects, 1);
    function<void(uint8_t, bool)>(addr::kBackAsBefore)(0, true);
    return reload_asked();
}

bool way_home_begun() {
    const uintptr_t man = global(addr::kScriptMan), proxy = pointer(man ? man + 8 : 0);
    return fightend::way_home_begun(value<uint32_t>(proxy ? proxy + kScriptBits : 0, 0));
}
// The game's own five seconds among the scripts' waits; 0: they are not there.
static uintptr_t home_wait() {
    const uintptr_t man = global(addr::kScriptMan), observer = pointer(man), first = pointer(observer ? observer + kWaits : 0);
    uintptr_t at = pointer(first);
    for (int i = 0; at && at != first && i < 1000; ++i, at = pointer(at)) {
        const uintptr_t wait = pointer(at + 0x10);
        if (value<int>(wait ? wait + kWaitEvent : 0, 0) == kLeaveEvent) return wait;
    }
    return 0;
}
static bool scripts_run() { return value<uint8_t>(g_map_step ? g_map_step + kStepScripts : 0, 0) != 0; }
bool way_home_counted() { return home_wait() || !scripts_run(); }
std::string way_home_state() {
    char timer[80] = "the game's own five seconds are not running";
    if (const uintptr_t wait = home_wait()) {
        std::snprintf(timer, sizeof(timer), "the game's own timer stands at %.1f of %.1f s", value<float>(wait + kWaitSoFar, -1.0f),
                      value<float>(wait + kWaitLimit, -1.0f));
    }
    const uintptr_t man = global(addr::kScriptMan), proxy = pointer(man ? man + 8 : 0);
    const uintptr_t world = global(addr::kWorldChrMan), g = global(addr::kGameMan);
    char s[320];
    std::snprintf(s, sizeof(s), "%s, the scripts %s, the world is left at step %d, the scripts' bits %X, the world's reset at step %d, our own map %s%s",
                  timer, scripts_run() ? "run" : "stand still",
                  value<int8_t>(g_map_step ? g_map_step + kStepLeaving : 0, -1),
                  value<uint32_t>(proxy ? proxy + kScriptBits : 0, 0), value<int>(world ? world + kResetStep : 0, -1),
                  map_name(value<uint32_t>(g ? g + kOwnMap : 0, 0xFFFFFFFF)).c_str(), fallen() ? ", we lie dead" : "");
    return s;
}

void abort_session() {
    const uintptr_t s = session();
    if (s && session_state() != kNoSession) function<void(uintptr_t, bool)>(addr::kSessAbort)(s, true);
}

void send_away(uint64_t id) {
    const uintptr_t s = session();
    if (s && id && session_state() == kHosting) function<void(uintptr_t, const uint64_t*)>(addr::kSessKick)(s, &id);
}

// ---------------------------------------------------------------- trips
void set_rules(const Rules& rules) { g_rules = rules; }

bool on_trip() { return g_trip.on; }

void log_state() {
    const uintptr_t s = session();
    if (!s) {
        LOG_INFO("[coop] Game: it has made no session manager yet");
        return;
    }
    uint8_t room[8] = {};
    const bool invites = session_state() == kHosting && invitation(room);
    LOG_INFO("[coop] Game: session state %d, protocol %d, barrier %d, idle timer %.1f, a map load %s, on a trip %s, an invitation %s, "
             "kept in the area %u",
             session_state(), protocol_state(), value<uint8_t>(s + kSessBarrier, 0xFF), value<float>(s + kSessIdleTimer, 0.0f),
             map_load() ? "runs" : "does not run", g_trip.on ? "yes" : "no", invites ? "yes" : "no", leash_area());
    for (const SessionMember& m : session_members()) {
        LOG_INFO("[coop] Game: member %s%s%s%s, %s", steam::tag(m.id).c_str(), m.self ? ", ourselves" : "", m.host ? ", the host" : "",
                 m.arriving ? ", arriving" : "", player_of(m.id) ? "has a character here" : "has no character here");
    }
    Place at;
    if (own_place(&at)) {
        LOG_INFO("[coop] Game: we stand in %s at %.1f, %.1f, %.1f (%s world), last grace %u", map_name(at.map).c_str(), at.pos[0], at.pos[1],
                 at.pos[2], own_world() ? "our own" : "another player's", last_grace());
    } else {
        LOG_INFO("[coop] Game: we stand nowhere (%s)", in_game() ? "a character without a block" : "no character");
    }
    for (const Patch& p : g_patches) {
        LOG_INFO("[coop] Game: patch %s (%s): %s", p.site.name, p.what,
                 !p.in ? "NOT in" : bytes_match(p.site, p.bytes, p.size) ? "in" : "GONE");
    }
}

bool travel_to_grace(uint32_t grace) {
    if (!grace || !in_game() || loading() || on_trip()) return false;
    // The number may be another player's word: only a grace of the game's own list, looked up as the map does it.
    struct Row {
        int id = -1, pad = 0;
        uintptr_t row = 0;
    } known;
    const int entity = static_cast<int>(grace);
    if (addr::kGraceByEntity) function<void*(void*, const int*)>(addr::kGraceByEntity)(&known, &entity);
    if (!known.row) {
        LOG_ERROR("[coop] Game: there is no grace %u here; no travel", grace);
        return false;
    }
    // Lua_Warp writes only +1Ch of its object; the second argument goes on to functions that do not read it.
    alignas(16) uint8_t object[0x40] = {};
    function<void(void*, void*, uint32_t)>(addr::kLuaWarp)(object, object, grace);
    return reload_asked();
}

bool reload_to(const Place& to) {
    if (to.map == 0xFFFFFFFF || !in_game() || loading() || on_trip()) return false;
    // As the game's own 5F3950 does it, field by field.
    alignas(16) const float place[4] = {to.pos[0], to.pos[1], to.pos[2], 1.0f};
    alignas(16) const float turn[4] = {0.0f, to.angle, 0.0f, 1.0f};
    uint32_t map = to.map, out = 0;
    function<uint32_t*(uint32_t*, const uint32_t*)>(addr::kSetTargetMap)(&out, &map);
    function<void(const float*, const float*)>(addr::kSetTargetPlace)(place, turn);
    function<ReloadFn>(addr::kReload)(0, 0, 0, 0);
    return reload_asked();
}

namespace {

constexpr double kNoLoadBack = 5.0;    // our character stands there and no load came of the trip
constexpr double kNoLoadLost = 15.0;   // no character and no load: the title, or a load that failed
constexpr double kTripMax = 180.0;     // as long as every other wait for a load in Prepare to Co-op

void end_trip(TripEnd how) {
    const double seconds = now() - g_trip.since;
    g_trip = Trip{};
    static const char* const kText[] = {"we stand in the world again", "no load came of it",
                                        "no world is loaded any more (the title, or a failed load)",
                                        "it did not end", "the session ended meanwhile"};
    LOG_INFO("[coop] Game: the trip is over after %.1f s: %s", seconds, kText[static_cast<int>(how)]);
    if (g_rules.trip_ends) g_rules.trip_ends(how, seconds);
}

// Only the end of a load that went well takes the protocol state from 7 back to 6 (AF82E0). Everything else has to be
// seen here: a session left at 7 would answer nobody, and the next load of our own world would keep the world's kind.
void watch_trip() {
    if (!g_trip.on) return;
    const uintptr_t s = session();
    const int protocol = protocol_state();
    const bool busy = map_load() || reload_asked();
    if (busy) {
        g_trip.idle_since = now();
        g_trip.loaded = g_trip.loaded || map_load();
    }
    const double idle = now() - g_trip.idle_since;
    if (protocol != kProtocolIn && protocol != kProtocolTrip) return end_trip(TripEnd::Gone);
    // Back in state 6 as it should be: told once the fade is over and our character stands in a block (standing()).
    Place at;
    const bool there = own_place(&at);
    if (protocol == kProtocolIn && !busy && there) return end_trip(TripEnd::Arrived);
    // The title is asked for: the game ends its session on the way there, and it does so in state 6 only.
    TripEnd how = TripEnd::GaveUp;
    if (quit_asked() && !map_load()) {
        how = TripEnd::Lost;
    } else if (!busy && there && idle >= kNoLoadBack) {
        how = g_trip.loaded ? TripEnd::Arrived : TripEnd::NotLoaded;
    } else if (!busy && !in_game() && idle >= kNoLoadLost) {
        how = TripEnd::Lost;
    } else if (now() - g_trip.since - leaving::choice_took() < kTripMax) {  // (a choice has no limit, ours or theirs)
        return;
    }
    // GaveUp leaves the state: the game's own close waits for the end of a load that still runs, and takes us home then.
    if (how != TripEnd::GaveUp && protocol == kProtocolTrip) put<int>(s + kSessProtocol, kProtocolIn);
    end_trip(how);
}

}  // namespace

// ---------------------------------------------------------------- install
const char* why() { return g_why.c_str(); }

bool install() {
    const addr::Site* const sites[] = {&addr::kCreateAntiCheat, &addr::kSamePlayerId, &addr::kLobbyType, &addr::kReload,
                                       &addr::kGraceTravel, &addr::kSessLoadTogether, &addr::kSessLeave, &addr::kSessCreate,
                                       &addr::kSessJoin, &addr::kSessAbort, &addr::kSessInvitation, &addr::kSessKick,
                                       &addr::kSetJoinData, &addr::kSetTargetMap, &addr::kSetTargetPlace, &addr::kPlayerOf,
                                       &addr::kLuaWarp, &addr::kTakeWeather, &addr::kLoadLastWait, &addr::kWorldLoaded,
                                       &addr::kBackAsBefore, &addr::kScenePlays};
    for (const addr::Site* s : sites) {
        if (addr::matches(*s)) continue;
        g_why = std::string("the game's code at ") + s->name + " is not what the co-op expects";
        LOG_ERROR("[coop] Game: %s", g_why.c_str());
        return false;
    }
    for (Patch& p : g_patches) {
        p.in = addr::patch(p.site, p.bytes, p.size);
        if (p.in) continue;
        g_why = std::string("the patch at ") + p.site.name + " did not go in (" + last_error() + ")";
        LOG_ERROR("[coop] Game: %s", g_why.c_str());
        take_out_patches();
        return false;
    }
    // A hook that is in while a later one fails does nothing: no rules are set, so keep() is false.
    if (!hook(addr::kReload, &hk_reload, &g_reload) || !hook(addr::kGraceTravel, &hk_grace_travel, &g_grace_travel) ||
        !hook(addr::kSessLoadTogether, &hk_load_together, &g_load_together) || !hook(addr::kSessLeave, &hk_leave, &g_leave) ||
        !hook(addr::kTakeWeather, &hk_take_weather, &g_take_weather) || !hook(addr::kLoadLastWait, &hk_last_wait, &g_last_wait) ||
        !ownid::install()) {
        g_why = std::string("a hook of the session did not go in (") + last_error() + ")";
        LOG_ERROR("[coop] Game: %s", g_why.c_str());
        take_out_patches();
        return false;
    }
    g_walls.in = addr::matches(g_walls.site) && addr::patch(g_walls.site, g_walls.bytes, g_walls.size);
    if (!g_walls.in) LOG_ERROR("[coop] Game: the walls of light stay in a session: the patch at %s did not go in (%s)", g_walls.site.name, last_error());
    if (!loadwaits::install()) LOG_ERROR("[load] The log of what a load waits for is NOT in: %s", last_error());
    leaving::install();
    letgo::install();
    aiguard::install();  // (says so if not)
    if (aiwatch::kOn) aiwatch::install();
    if (!crypters::install()) LOG_ERROR("[coop] Game: a session that ends in the middle of its packets can end the game: the hook did not go in (%s)", last_error());
    sendroom::install();
    LOG_INFO("[coop] Game: the session's %zu patches and 7 hooks are in", std::size(g_patches));
    return true;
}

// A leave waits until the others' libraries have confirmed it: at once from a game that runs, never from one that has crashed.
// The game gives them 30 seconds, and the player stands in the other's world meanwhile. The same for a member whom Steam
// reports gone: until then their body and their blocks stay with the host.
void shorten_leave() {
    const uintptr_t s = session(), library = pointer(s ? s + kSessLibrary : 0);
    const uintptr_t list = pointer(library ? library + kLibSessions : 0);
    const int number = value<int>(s ? s + kSessNumber : 0, 0), count = value<int>(library ? library + kLibSessionCount : 0, 0);
    for (int i = 0; list && number && i < std::min(count, 8); ++i) {
        const uintptr_t one = pointer(list + 8 * i);
        if (!one || value<int>(one + kLibSessionNumber, 0) != number) continue;
        if (value<uint32_t>(one + kLibLeaveLimit, 0) != kLeaveLimitGame || value<uint32_t>(one + kLibMemberLimit, 0) != kLeaveLimitGame) break;
        put<uint32_t>(one + kLibLeaveLimit, kLeaveLimit);
        put<uint32_t>(one + kLibMemberLimit, kLeaveLimit);
        LOG_INFO("[coop] Game: a leave waits %.0f s at most for players who do not answer (the game: %.0f s)", kLeaveLimit / 1000.0,
                 kLeaveLimitGame / 1000.0);
        return;
    }
    LOG_ERROR("[coop] Game: the session library's limit for a leave is not where the co-op expects it (%d session(s), number %d)", count,
              number);
}

void tick() {
    // Every change of the game's own two states, with the time since the last one.
    static int state = 0, protocol = 0;
    static double at = 0;
    const int state_now = session_state(), protocol_now = protocol_state();
    if (state_now != state || protocol_now != protocol) {
        LOG_INFO("[coop] Game: session state %d -> %d, protocol %d -> %d (after %.2f s; %zu member(s))", state, state_now, protocol,
                 protocol_now, at ? now() - at : 0.0, session_members().size());
        if (state_now != state && (state_now == kHosting || state_now == kJoined)) shorten_leave();
        state = state_now;
        protocol = protocol_now;
        at = now();
    }
    take_off_leash();
    leaving::tick();
    watch_trip();
    loadwaits::tick();
    ownid::tick();
    sendroom::tick();
    crypters::tick();
    // A host counts ten seconds down whenever a guest has left, and leaves when it is alone then (kLeaveIdle).
    const uintptr_t s = session();
    if (s && keep() && value<float>(s + kSessIdleTimer, -1.0f) >= 0.0f) put<float>(s + kSessIdleTimer, -1.0f);
}

}  // namespace coop::game
