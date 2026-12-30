// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "arrivals.h"

#include "game.h"
#include "ground.h"
#include "hook.h"
#include "knell.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "steam.h"
#include "team.h"
#include "visible.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace coop::arrivals {
namespace {

std::atomic<bool> g_lights{true};

// ---------------------------------------------------------------- our own load
bool g_in = false, g_guest = false, g_invader = false;  // a session of ours, and what we are in it
bool g_arrived = false, g_home = false;

Load load() {
    Load l;
    l.together = g_in && !g_invader;
    l.arrived = g_arrived;
    l.person = coop::game::persons_world() || coop::game::sign_begins();
    l.knell = coop::knell::on_the_way();
    l.guest = g_guest;
    l.home = g_home;
    return l;
}
void session_begins(coop::session::Role role, uint32_t) {
    g_in = true;
    g_guest = role == coop::session::Role::Guest;
    g_invader = role == coop::session::Role::Invader;
    g_arrived = role == coop::session::Role::Host;
    g_home = false;
}
// (when the game itself ends the session, `end` alone comes, and its load follows)
void session_ends() {
    if ((g_guest || g_invader) && !coop::game::own_world()) g_home = true;
    g_in = g_guest = g_invader = g_arrived = false;
}

// The one question of the step that has us rise, asked once in each load, before the world stands (597D6B).
bool __fastcall hk_no_motion() {
    const bool games = coop::at<bool __fastcall()>(addr::kArrivesPlain)();
    const Load l = load();
    if (games || !plain(l)) return games;
    LOG_INFO("[coop] Arrival: we stand at once, without a motion (%s)",
             l.home ? "the way home" : l.knell ? "the Death Knell brings its own" : "a travel");
    return true;
}

// ---------------------------------------------------------------- the light and its sound
constexpr int kSummonLight = 30320;  // the friend's in event 120 of 63010 and 63020; in the effects that are always loaded

struct Light {
    uint64_t handle = 0;
    double until = 0;
    uint64_t leaves = 0;  // whose departure it shows: it stays until their character is gone, `longest` at most
    double longest = 0;
    coop::game::Place by;  // the world's middle moves: it stands `off` beside a place that the game knows
    float off[3] = {}, at[3] = {};
};
std::vector<Light> g_shown;

bool stands_at(const coop::game::Place& p, float to[3]) {
    alignas(16) float world[4] = {};
    if (!ground::in_world(p, world)) return false;
    std::copy(world, world + 3, to);
    return true;
}
void put(uint64_t& handle, const float at[3]) {
    alignas(16) const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at[0], at[1], at[2], 1};
    coop::at<void __fastcall(uint64_t*, const float*)>(addr::kSfxPlace)(&handle, m);
}
void end(Light& l) {
    coop::at<void __fastcall(uint64_t*)>(addr::kSfxEnd)(&l.handle);
    coop::at<void __fastcall(uint64_t*)>(addr::kSfxLetGo)(&l.handle);
}
float apart(const float a[3], const float b[3]) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
bool show(const float at[3], double seconds, uint64_t leaves = 0) {
    const uintptr_t effects = peek::global(addr::kCSSfx), group = peek::global(addr::kSfxGroup);
    Light l;
    float by[3];
    if (!effects || !group || !coop::game::own_place(&l.by) || !stands_at(l.by, by)) return false;
    coop::at<uint64_t* __fastcall(uintptr_t, uint64_t*, const int*, uintptr_t)>(addr::kSfxMake)(effects, &l.handle, &kSummonLight, group + 0x30);
    if (!l.handle) return false;
    for (int i = 0; i < 3; ++i) l.off[i] = at[i] - by[i], l.at[i] = at[i];
    l.until = coop::game::now() + seconds;
    l.leaves = leaves;
    l.longest = coop::game::now() + Other::kNeverCame;
    put(l.handle, at);
    g_shown.push_back(l);
    return true;
}
void look_after(bool here) {
    const double now = coop::game::now();
    for (size_t i = 0; i < g_shown.size();) {
        Light& l = g_shown[i];
        float by[3];
        // (a load ends every effect)
        const bool stays = here && now < l.until && coop::at<bool __fastcall(uint64_t*)>(addr::kSfxAlive)(&l.handle) && stands_at(l.by, by);
        if (!stays) {
            end(l);
            g_shown.erase(g_shown.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        const float at[3] = {by[0] + l.off[0], by[1] + l.off[1], by[2] + l.off[2]};
        const auto moved = [&](int k) { return at[k] - l.at[k] > 0.001f || l.at[k] - at[k] > 0.001f; };
        if (moved(0) || moved(1) || moved(2)) {
            std::copy(at, at + 3, l.at);
            put(l.handle, at);
        }
        ++i;
    }
}

// ---------------------------------------------------------------- the others
struct Seen {
    Other other;
    uintptr_t chr = 0;  // in our world, and to be seen
    float at[3] = {};
    bool beside = false;     // from_us is of the frame before
    float from_us[3] = {};
};
std::map<uint64_t, Seen> g_others;

void where(uintptr_t chr, float to[3]) {
    alignas(16) float at[4] = {};
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(chr, at);
    std::copy(at, at + 3, to);
}

// Every way in which somebody comes or goes has its line, with a light or with the reason why there is none.
const char* text(Why why) {
    static const char* const kText[] = {"",
                                        "they were not to be seen here",
                                        "they had fallen",
                                        "a load that is no travel, the game's own motion has its light",
                                        "a load of ours",
                                        "they are where nothing is loaded here",
                                        "their character went, and no word of a load came",
                                        "the way into this world has its own",
                                        "they come back without a load",
                                        "a travel, but we have loaded ourselves and stood later than they",
                                        "a travel, but their character has not come here",
                                        "a travel to somewhere far from us: their character stays where it was until they come nearer",
                                        "their next load began before their character came"};
    static_assert(std::size(kText) == static_cast<size_t>(Why::kCount));
    return kText[static_cast<size_t>(why)];
}
void tell(uint64_t id, const Seen& s, const News& news) {
    const std::string name = team::name(id);
    const bool goes = news.what == News::Goes;
    const char* const does = goes ? "sets out from here" : "appears here after a travel";
    if (news.why != Why::Light) {
        LOG_INFO("[coop] Arrival: %s %s, no light: %s", name.c_str(), goes ? "goes" : "comes", text(news.why));
        return;
    }
    float us[3] = {};
    where(peek::player(), us);
    if (!g_lights) {
        LOG_INFO("[coop] Arrival: %s %s, no light: WarpEffects is off", name.c_str(), does);
        return;
    }
    const bool shown = show(s.at, goes ? kDeparture : kArrival, goes ? id : 0);
    LOG_INFO("[coop] Arrival: %s %s%s (%.0f m from us)", name.c_str(), does, shown ? ", with light" : "; NO LIGHT CAME", apart(s.at, us));
}

// Where they say they are; false: our game cannot tell.
bool said_place(const coop::session::PeerInfo& p, float to[3]) {
    coop::game::Place place;
    place.map = static_cast<uint32_t>(p.map);
    std::copy(p.pos, p.pos + 3, place.pos);
    return p.map != -1 && stands_at(place, to);
}

// Somebody who is somewhere else from one frame to the next and has told of no load: nothing of ours knows of such a way.
void look_for_a_jump(uint64_t id, Seen& s) {
    constexpr float kJump = 30;
    float us[3] = {}, now[3];
    const bool beside = s.chr && s.other.here();
    if (beside) where(peek::player(), us);
    for (int i = 0; i < 3; ++i) now[i] = s.at[i] - us[i];
    if (beside && s.beside && apart(now, s.from_us) > kJump) {
        LOG_INFO("[coop] Arrival: %s stands %.0f m further on at once, no light: no word of a load came", team::name(id).c_str(), apart(now, s.from_us));
    }
    s.beside = beside;
    std::copy(now, now + 3, s.from_us);
}

}  // namespace

void configure(bool lights) { g_lights = lights; }
bool light_for_us() { return light_for_us(load()); }

bool install() {
    if (!coop::rules::redirect(addr::kAskArrivesPlain, addr::kArrivesPlain, reinterpret_cast<const void*>(&hk_no_motion))) return false;
    coop::session::Part part;
    part.name = "arrivals";
    part.invaders = true;
    part.begin = &session_begins;
    part.load_ended = [] { g_arrived = true; };
    part.going_home = [] { g_home = g_guest || g_invader; };
    part.end = &session_ends;
    coop::session::add_part(part);
    coop::session::set_travels(&light_for_us);
    return true;
}

void tick() {
    const bool here = coop::game::in_game() && !coop::game::loading();
    // (at home, or at the title)
    if (g_home && !g_in && !coop::game::loading() && (!coop::game::in_game() || (coop::game::own_world() && coop::game::standing()))) g_home = false;
    look_after(here);
    const bool together = coop::session::in_session();
    const double now = coop::game::now();
    std::map<uint64_t, Seen> still;
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.invader) continue;
        Seen s = g_others[p.id];
        // (our own load takes everybody's character away; what stands wrong is out of sight, and no place of theirs)
        if (!here || coop::game::player_of(p.id) != s.chr || visible::hides(p.id)) s.chr = 0;
        if (s.chr) where(s.chr, s.at);
        look_for_a_jump(p.id, s);
        const Word word{p.trip, p.loading || !p.arrived, p.travels && p.arrived, p.down};
        Look look{here && together, s.chr != 0, false, false, visible::where(p)};
        if (float to[3], us[3] = {}; s.chr && said_place(p, to)) {
            where(peek::player(), us);
            look.there = apart(to, s.at) <= kThere;
            look.far = apart(to, us) >= kFar;
        }
        const News news = s.other.next(word, look, now);
        if (news.what != News::None) tell(p.id, s, news);
        for (Light& l : g_shown) {
            // (their character still stands in the light it was left in)
            if (l.leaves == p.id && s.chr && !s.other.here() && apart(s.at, l.at) < 2) l.until = std::min(std::max(l.until, now + 0.1), l.longest);
        }
        still[p.id] = s;
    }
    for (const auto& [id, s] : g_others) {
        if (together && !still.count(id) && s.other.here()) LOG_INFO("[coop] Arrival: %s goes, no light: they have left the session", coop::steam::tag(id).c_str());
    }
    g_others.swap(still);
}

void appears(uint64_t id, uintptr_t chr) {
    const auto it = g_others.find(id);
    if (it == g_others.end() || !chr) return;
    it->second.chr = chr;
    where(chr, it->second.at);
}

bool command(const char* what) {
    const std::string w = what;
    if (w != "arrival" && w != "departure") return false;
    float at[3];
    where(peek::player(), at);
    LOG_INFO("[cmd] arrivals: %s", show(at, w == "arrival" ? kArrival : kDeparture) ? "shown where we stand" : "NOTHING SHOWN");
    return true;
}

}  // namespace coop::arrivals
