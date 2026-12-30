// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The game keeps the beacons in the map's part of the save ([GameDataMan+68h]+118h), and the map's model has a list of them
// beside it (+300h), from which the map, the compass and the lights are drawn. Both are changed by the game's own functions for
// it, in the menus' step of the frame, as when the player does it on the map; also while the map is open.
#include "waypoints.h"

#include "../addr.h"
#include "../protocol.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "waypointset.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace coop::waypoints {
namespace {

namespace proto = coop::protocol;

// ---------------------------------------------------------------- the game's
struct Entry {
    int32_t age = -1;  // goes up with each new one; -1: free
    float x = 0, z = 0;
    uint8_t layer = 0, kind = 0;
    uint8_t pad[2] = {};
};
static_assert(sizeof(Entry) == 0x10, "a beacon in the save");
constexpr uintptr_t kProfile = 0x68;  // [GameDataMan]: CSMenuProfileSaveLoad*
constexpr uintptr_t kEntries = 0x118;
constexpr int kEntryRoom = 10;  // the game uses five

constexpr uintptr_t kModelScreen = 0x08;  // the open map, 0: it is shut
constexpr uintptr_t kModelList = 0x300;   // CS::WorldMapMarkerDataList
constexpr uintptr_t kItemPlace = 0x18;
constexpr uintptr_t kScreenRenew = 0xA44, kScreenCursor = 0x2DB0, kScreenLast = 0x3908;

uintptr_t profile() {
    const uintptr_t man = peek::global(addr::kGameDataMan);
    return man ? peek::value<uintptr_t>(man + kProfile, 0) : 0;
}

Set read(uintptr_t of) {
    const auto* const all = reinterpret_cast<const Entry*>(of + kEntries);
    std::vector<std::pair<int32_t, Spot>> by_age;
    for (int i = 0; i < kEntryRoom; ++i) {
        if (all[i].age >= 0) by_age.push_back({all[i].age, {static_cast<uint8_t>(i), {all[i].x, all[i].z, all[i].layer}}});
    }
    std::sort(by_age.begin(), by_age.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    Set set;
    for (const auto& o : by_age) set.push_back(o.second);
    return set;
}

void take(uint8_t* model, int place) {
    void* const list = model + kModelList;
    void** const table = *reinterpret_cast<void***>(list);
    const int n = reinterpret_cast<int(__fastcall*)(void*)>(table[1])(list);
    for (int i = 0; i < n; ++i) {
        uint8_t* const item = reinterpret_cast<uint8_t*(__fastcall*)(void*, int)>(table[2])(list, i);
        if (!item || *reinterpret_cast<const int*>(item + kItemPlace) != place) continue;
        coop::at<bool __fastcall(void*, void*)>(addr::kBeaconTake)(model, item);
        return;
    }
}
void put(uint8_t* model, const Point& at) {
    const float place[2] = {at.x, at.z};
    coop::at<void __fastcall(void*, uint32_t, const float*)>(addr::kBeaconPlace)(model, at.layer, place);
}

// The game takes the first free place for a new one. So that it takes the right one, those before it are filled for the moment.
void bring(uint8_t* model, uintptr_t of, const Set& is, const Set& want) {
    if (uint8_t* const screen = *reinterpret_cast<uint8_t**>(model + kModelScreen)) {
        // As the game does it when the player takes one away: nothing of the open map holds on to one that goes.
        coop::at<void __fastcall(void*)>(addr::kMapCursorFree)(screen + kScreenCursor);
        *reinterpret_cast<void**>(screen + kScreenLast) = nullptr;
        screen[kScreenRenew] = 1;
    }
    for (const Change& c : between(is, want)) {
        if (c.what == What::Taken) {
            take(model, c.spot.place);
            continue;
        }
        std::vector<int> fillers;
        for (int free = first_free(read(of)); free >= 0 && free < c.spot.place; free = first_free(read(of))) {
            put(model, {-100000.0f - free, -100000.0f, c.spot.at.layer});
            fillers.push_back(free);
            if (fillers.size() > kPlaces) break;
        }
        put(model, c.spot.at);
        for (const int place : fillers) take(model, place);
    }
}

// ---------------------------------------------------------------- the player's own, while a guest
std::mutex g_lock;  // all of the following
Shared g_shared;
bool g_guest = false;
Set g_own;             // a guest's own beacons, from before the host's came
std::wstring g_whose;  // ... and whose they are
bool g_own_back = false;  // the visit is over, and they are not back on the map yet
std::vector<Change> g_test;
std::optional<Set> g_missed;  // the game's map would not become this: not tried again and again

std::string text_of(const Set& s) {
    std::string all;
    for (const Spot& o : s) {
        char one[64];
        std::snprintf(one, sizeof(one), "%s%u at %.0f %.0f", all.empty() ? "" : ", ", o.place + 1u, o.at.x, o.at.z);
        all += one;
    }
    return all.empty() ? "none" : all;
}

void look(uint8_t* model) {
    const std::lock_guard<std::mutex> hold(g_lock);
    if (!g_shared.on() && !g_own_back && g_test.empty()) return;
    const uintptr_t of = profile();
    if (!of) return;
    for (const Change& c : std::exchange(g_test, {})) {
        if (c.what == What::Set) put(model, c.spot.at);
        else take(model, c.spot.place);
    }
    const Set is = read(of);
    Set want = is;
    if (g_own_back) {
        const std::wstring who = game::own_character();
        if (who.empty()) return;
        if (who == g_whose) want = g_own;
    } else if (g_shared.on()) {
        if (g_guest && !g_shared.known()) g_own = is;
        want = g_shared.look(is);
    }
    if (!between(is, want).empty() && want != g_missed) {
        bring(model, of, is, want);
        const Set now = read(of);
        const bool good = between(now, want).empty();
        if (good) g_missed.reset();
        else g_missed = want;
        if (good) {
            LOG_INFO("[coop] Waypoints: on our map now: %s%s", text_of(now).c_str(), g_own_back ? " (our own again)" : "");
        } else {
            LOG_ERROR("[coop] Waypoints: the map has %s, and not %s", text_of(now).c_str(), text_of(want).c_str());
        }
        if (g_shared.on() && !g_own_back) g_shared.shown(now);
    }
    g_own_back = false;
}

void __fastcall hk_model_tick(uint8_t* model, float seconds) {
    look(model);
    coop::at<void __fastcall(uint8_t*, float)>(addr::kMapModelTick)(model, seconds);
}

// The player has come to one of them, and the game takes it away: for the others it stays.
void __fastcall hk_reached(void* list, uint8_t* item) {
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        const uintptr_t of = g_shared.on() ? profile() : 0;
        const int place = *reinterpret_cast<const int*>(item + kItemPlace);
        for (const Spot& o : of ? read(of) : Set()) {
            if (o.place != place) continue;
            LOG_INFO("[coop] Waypoints: we have come to %u at %.0f %.0f", o.place + 1u, o.at.x, o.at.z);
            g_shared.reached(o);
        }
    }
    coop::at<void __fastcall(void*, uint8_t*)>(addr::kBeaconListTake)(list, item);
}

// The save is the player's own world's: it gets their own beacons, also when the game is quit in the middle of a visit.
bool __fastcall hk_save_write(uintptr_t of, void* stream) {
    const auto games = coop::at<bool __fastcall(uintptr_t, void*)>(addr::kMapSaveWrite);
    const std::lock_guard<std::mutex> hold(g_lock);  // (the game's function only copies its block)
    const bool others = g_own_back || (g_shared.on() && g_guest && g_shared.known());
    if (!others || of != profile() || game::own_character() != g_whose) return games(of, stream);
    auto* const all = reinterpret_cast<Entry*>(of + kEntries);
    Entry live[kEntryRoom], own[kEntryRoom];
    std::memcpy(live, all, sizeof(live));
    int32_t age = 0;
    for (const Spot& o : g_own) {
        if (o.place < kEntryRoom) own[o.place] = {++age, o.at.x, o.at.z, o.at.layer, 1, {}};
    }
    std::memcpy(all, own, sizeof(own));
    const bool done = games(of, stream);
    std::memcpy(all, live, sizeof(live));
    return done;
}

// ---------------------------------------------------------------- between the games
std::map<uint64_t, uint32_t> g_heard;  // the host: the number of the last change of each guest that is in the set; main thread

void tell(uint64_t to, const Set& set) {
    proto::WaypointsMsg m;
    std::memset(&m, 0, sizeof(m));
    m.h = {proto::kMagic, proto::kWaypoints};
    m.number = g_heard.count(to) ? g_heard[to] : 0;
    for (const Spot& o : set) {
        if (m.count < kPlaces) m.spot[m.count++] = {o.place, o.at.layer, o.at.x, o.at.z};
    }
    session::send(to, &m, sizeof(m));
}

bool sound(const proto::WaypointSpot& s) { return s.place < kPlaces && std::isfinite(s.x) && std::isfinite(s.z); }

void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    const bool host = session::host_id() != from;
    const std::lock_guard<std::mutex> hold(g_lock);
    if (type == proto::kWaypointAsk && host && !g_guest && size >= sizeof(proto::WaypointAskMsg)) {
        proto::WaypointAskMsg m;
        std::memcpy(&m, data, sizeof(m));
        uint32_t& heard = g_heard[from];
        if (!sound(m.spot) || m.what > static_cast<uint8_t>(What::Reached) || static_cast<int32_t>(m.number - heard) <= 0) return;
        heard = m.number;
        g_shared.asked({static_cast<What>(m.what), {m.spot.place, {m.spot.x, m.spot.z, m.spot.layer}}}, from);
    } else if (type == proto::kWaypoints && !host && g_guest && size >= sizeof(proto::WaypointsMsg)) {
        proto::WaypointsMsg m;
        std::memcpy(&m, data, sizeof(m));
        Set set;
        for (int i = 0; i < m.count && i < kPlaces; ++i) {
            const proto::WaypointSpot& s = m.spot[i];
            const bool twice = std::any_of(set.begin(), set.end(), [&s](const Spot& o) { return o.place == s.place; });
            if (sound(s) && !twice) set.push_back({s.place, {s.x, s.z, s.layer}});
        }
        g_shared.told(set, m.number);
    }
}

}  // namespace

bool install() {
    const bool in = rules::redirect(addr::kMapModelTicks, addr::kMapModelTick, reinterpret_cast<const void*>(&hk_model_tick)) &&
                    coop::swap_pointer(addr::kMapSaveVtable + 3 * 8, addr::kMapSaveWrite, reinterpret_cast<const void*>(&hk_save_write));
    if (!in) {
        LOG_ERROR("[coop] Waypoints: each player keeps their own");
        return false;
    }
    if (!rules::redirect(addr::kBeaconReached, addr::kBeaconListTake, reinterpret_cast<const void*>(&hk_reached))) {
        LOG_ERROR("[coop] Waypoints: the first one to reach a beacon takes it from everybody");
    }
    session::Part part;
    part.name = "Waypoints";
    part.first = proto::kWaypointAsk;
    part.last = proto::kWaypoints;
    part.message = &on_message;
    part.begin = [](session::Role role, uint32_t) {
        const std::lock_guard<std::mutex> hold(g_lock);
        g_heard.clear();
        g_missed.reset();
        g_guest = role != session::Role::Host;
        if (g_guest && !g_own_back) g_whose = game::own_character();
        g_shared.begin(!g_guest);
    };
    part.joined = [](uint64_t id) { g_heard.erase(id); };
    part.left = [](uint64_t id) { g_heard.erase(id); };
    part.arrived = [](uint64_t id) {
        const std::lock_guard<std::mutex> hold(g_lock);
        if (!g_guest && g_shared.on()) tell(id, g_shared.set());
    };
    part.end = [] {
        const std::lock_guard<std::mutex> hold(g_lock);
        if (g_guest && g_shared.known()) g_own_back = true;
        g_shared.end();
        g_missed.reset();
        g_heard.clear();
    };
    session::add_part(part);
    return true;
}

void tick() {
    const std::lock_guard<std::mutex> hold(g_lock);
    if (!g_shared.on()) return;
    if (!g_guest) {
        std::vector<uint64_t> present = {0};
        for (const session::Member& m : session::members()) {
            if (m.id != session::host_id() && m.role != session::Role::Invader) present.push_back(m.id);
        }
        g_shared.settle(present);
        if (!g_shared.take_changed()) return;
        LOG_INFO("[coop] Waypoints: everybody's: %s", text_of(g_shared.set()).c_str());
        for (const session::Member& m : session::members()) {
            if (m.id != session::host_id() && m.role != session::Role::Invader) tell(m.id, g_shared.set());
        }
        return;
    }
    for (const Shared::Asked& a : g_shared.take_unsent()) {
        proto::WaypointAskMsg m;
        std::memset(&m, 0, sizeof(m));
        m.h = {proto::kMagic, proto::kWaypointAsk};
        m.number = a.number;
        m.what = static_cast<uint8_t>(a.change.what);
        m.spot = {a.change.spot.place, a.change.spot.at.layer, a.change.spot.at.x, a.change.spot.at.z};
        session::send(session::host_id(), &m, sizeof(m));
    }
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "waypoints", 9) != 0 || (line[9] && line[9] != ' ')) return false;
    const std::lock_guard<std::mutex> hold(g_lock);
    float x = 0, z = 0;
    unsigned n = 0;
    if (std::sscanf(line, "waypoints set %f %f %u", &x, &z, &n) >= 2) {
        g_test.push_back({What::Set, {0, {x, z, static_cast<uint8_t>(n)}}});
    } else if (std::sscanf(line, "waypoints take %u", &n) == 1 && n >= 1) {
        g_test.push_back({What::Taken, {static_cast<uint8_t>(n - 1), {}}});
    }
    const uintptr_t of = profile();
    std::snprintf(reply, size, "waypoints: %s%s; on the map: %s; the player's own put aside: %s", g_shared.on() ? (g_guest ? "guest" : "host") : "no session",
                  g_guest && g_shared.known() ? ", the host's set" : "", of ? text_of(read(of)).c_str() : "no game yet",
                  g_own_back || (g_guest && g_shared.known()) ? text_of(g_own).c_str() : "no");
    return true;
}

}  // namespace coop::waypoints
