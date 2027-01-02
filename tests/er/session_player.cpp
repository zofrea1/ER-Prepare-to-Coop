// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// One player of the offline session test (session_world.h): stand-ins for everything src/er/coop/session.cpp calls.
#include "session_world.h"

#include "../../src/er/coop/cutoff.h"
#include "../../src/er/coop/deaths.h"
#include "../../src/er/coop/freeplay.h"
#include "../../src/er/coop/rules.h"
#include "../../src/er/coop/session.h"
#include "../../src/er/coop/steam.h"
#include "../../src/er/coop/summoned.h"
#include "../../src/er/coop/text.h"
#include "../../src/er/protocol.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {
World* w = nullptr;
int me = -1;
coop::rules::State g_state;
uint32_t g_number = 0;
double g_talked = 0;
}  // namespace

void log_write(const char* level, const char* fmt, ...) {
    char line[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    w->log(me, level, line);
}
const wchar_t* tr(const wchar_t* english) { return english; }
std::wstring tr_line(const std::wstring& english) { return english; }

namespace coop::game {
double now() { return w->now(); }
std::string map_name(uint32_t map) {
    char b[24];
    std::snprintf(b, sizeof(b), "m%u_%02u_%02u_%02u", map >> 24, map >> 16 & 255, map >> 8 & 255, map & 255);
    return b;
}
bool in_game() { return w->view(me).in_game; }
std::vector<SessionMember> session_members() {
    std::vector<SessionMember> all;
    for (uint64_t id : w->game_members(me)) all.push_back({id});
    return all;
}
bool loading() { return w->view(me).loading; }
bool standing() { return w->view(me).standing; }
bool own_world() { return w->view(me).own_world; }
bool sign_begins() { return w->view(me).sign; }
bool persons_world() { return w->view(me).persons || (!w->view(me).own_world && w->view(me).state == kHosting); }
bool quit_asked() { return w->view(me).quit; }
bool own_place(Place* out) {
    const World::View v = w->view(me);
    *out = v.at;
    return v.in_game;
}
uint32_t last_grace() { return w->view(me).grace; }
std::wstring own_name() { return L"Tarnished " + std::to_wstring(me); }
int own_level() { return w->view(me).level; }
bool down() { return w->view(me).down; }
bool in_combat() { return w->view(me).combat; }
bool invaders_may_come() { return !w->view(me).closed; }
uint32_t own_region() { return w->view(me).closed ? 1110000 : 6100000; }
bool invasion_spot(bool whatever_boss, Place* out) { return w->spot(me, whatever_boss, out); }
float metres(const Place& a, const Place& b) { return w->metres(me, a, b); }
bool move_to(const Place& to) { return w->move(me, to); }
bool give_rune_arcs(int n) { return w->rune_arcs(me, n); }
std::vector<invasion::Held> blocks_of(uint64_t owner) { return w->blocks_of(me, owner); }
bool give_block(uint32_t block, uint64_t to) { return w->give_block(me, block, to); }
bool regulation(uint32_t* version, uint8_t hash[32]) {
    int maps = 0;
    std::memset(hash, 7, 32);
    return w->data(me, version, &maps);
}
bool map_list(uint8_t hash[32], int* maps) {
    uint32_t version = 0;
    if (!w->data(me, &version, maps) || !w->view(me).in_game) return false;
    std::memset(hash, *maps & 0xFF, 32);
    return true;
}
int session_state() { return w->view(me).state; }
int protocol_state() { return w->view(me).protocol; }
bool session_member(uint64_t id, SessionMember*) { return w->member(me, id); }
bool create_session(int max) { return w->create(me, max); }
bool invitation(uint8_t out[8]) { return w->invitation(me, out); }
bool join_session(const uint8_t i[8], const Place& at, int max, bool invader) { return w->join(me, i, at, max, invader); }
void undo_join() { w->undo_join(me); }
void leave_session() { w->leave(me); }
void abort_session() { w->abort(me); }
bool ask_way_home() { return w->ask_way_home(me); }
bool fallen() { return w->fallen(me); }
bool scene_plays() { return w->scene_plays(me); }
bool way_home_counted() { return w->way_home_counted(me); }
std::string way_home_state() { return "in the test"; }
void send_away(uint64_t id) { w->send_away(me, id); }
void set_rules(const Rules& rules) { w->rules(me, rules); }
bool on_trip() { return w->view(me).on_trip; }
bool travel_to_grace(uint32_t grace) { return w->travel(me, grace); }
void tick() { w->game_tick(me); }
}  // namespace coop::game

namespace coop::summoned {
int invaders() { return w->view(me).storys; }
}  // namespace coop::summoned

namespace coop::steam {
bool ready() { return true; }
bool online() { return w->online(me); }
uint64_t self() { return id_of(me); }
std::string tag(uint64_t id) { return "#" + std::to_string(player_of_id(id)); }
std::string persona(uint64_t id) { return "steam" + std::to_string(player_of_id(id)); }
void admit(uint64_t id) { w->admit(me, id, true); }
void dismiss(uint64_t id) { w->admit(me, id, false); }
void create_lobby(int room, LobbyResult done) { w->create_lobby(me, room, std::move(done)); }
void find_lobbies(const KeyValues& equal, int, std::function<void(bool, std::vector<uint64_t>)> done, bool aside) {
    w->find_lobbies(me, equal, std::move(done), aside);
}
void join_lobby(uint64_t lobby, LobbyResult done) { w->join_lobby(me, lobby, std::move(done)); }
void leave_lobby(uint64_t lobby) { w->leave_lobby(me, lobby); }
bool set_lobby_data(uint64_t lobby, const char* key, const char* value) {
    return w->set_lobby_data(me, lobby, key, value);
}
std::string lobby_data(uint64_t lobby, const char* key) { return w->lobby_data(lobby, key); }
uint64_t lobby_owner(uint64_t lobby) {
    const std::vector<uint64_t> all = w->lobby_members(me, lobby);
    return all.empty() ? 0 : all.front();
}
std::vector<uint64_t> lobby_members(uint64_t lobby) { return w->lobby_members(me, lobby); }
bool in_lobby(uint64_t lobby) {
    for (uint64_t id : w->lobby_members(me, lobby)) {
        if (id == self()) return true;
    }
    return false;
}
bool say_in_lobby(uint64_t lobby, const void* data, uint32_t size) { return w->say_in_lobby(me, lobby, data, size); }
void on_lobby_word(std::function<void(uint64_t, uint64_t, const uint8_t*, uint32_t)> fn) { w->lobby_words(me, std::move(fn)); }
const char* link_kind(uint64_t) { return "direct"; }
std::string link_queue(uint64_t) { return "direct"; }
bool send(uint64_t to, const void* data, uint32_t size, bool reliable) { return w->send(me, to, data, size, reliable); }
void poll(const std::function<void(uint64_t, const uint8_t*, uint32_t)>& fn) { w->poll(me, fn); }
void set_accept_check(std::function<bool(uint64_t)> fn) { w->accept_check(me, std::move(fn)); }
void accept_waiting() { w->accept_waiting(me); }
void close(uint64_t peer) { w->close(me, peer); }
bool is_friend(uint64_t id) { return w->is_friend(me, id); }
bool is_blocked(uint64_t id) { return w->is_blocked(me, id); }
uint32_t server_time() { return static_cast<uint32_t>(1700000000.0 + w->now()); }
void on_p2p_failed(std::function<void(uint64_t, int)>) {}
}  // namespace coop::steam

namespace core::cutoff {
bool allow_steam_sessions() { return w->allow_sessions(me); }
bool steam_sign_in() { return w->sign_in(me); }
int sign_in_state() { return w->sign_in_state(me); }
const char* sign_in_text(int) { return "a stand-in's"; }
}  // namespace core::cutoff
namespace coop::freeplay {
bool available() { return w->vault_there(me); }
void arm(const char*) { w->arm(me); }
Arming arming() { return static_cast<Arming>(w->arming(me)); }
void give_up() { w->give_up(me); }
bool armed() { return arming() == Arming::Armed; }
bool request_title() { return w->request_title(me); }
unsigned title_entries() { return w->title_entries(me); }
}  // namespace coop::freeplay
namespace coop::rules {
State& state() { return g_state; }
}
namespace coop::deaths {
void load_begins() {}
void no_load_came() {}
}  // namespace coop::deaths
namespace coop::text {
void show(const std::wstring& line, int, bool) { w->shown(me, line); }
void set_seamless_active(bool active, bool invader) { w->session_of_ours(me, active, invader); }
std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }
}  // namespace coop::text

// The test's parts. The first takes invaders and stands for the world's flags: it owns kFlags and kWorldFlags, notes every call, and sends numbered messages all the time.
// The second stands for all the others: it does not know that there are invaders.
namespace {
using namespace coop::session;
Config g_config;
bool g_free_rules = false;
struct Numbered {
    coop::protocol::Header h;
    uint32_t number;
};
void talk() {
    if (!host_id() || !w->part_talks(me) || w->now() - g_talked < 0.2) return;
    g_talked = w->now();
    Numbered m{{coop::protocol::kMagic, coop::protocol::kFlags}, ++g_number};
    coop::session::send(0, &m, sizeof(m));
}
const Player kPlayer = {
    [](const char* password, int max, bool free_play, int protocol) {
        Config& c = g_config = Config{};
        c.password = password;
        c.max_players = max;
        c.room = max;  // (as the game was started)
        c.free_play = free_play;
        c.test_protocol = protocol;
        configure(c);
    },
    [](const char* password, int max, int protocol, bool list, bool join_, bool only) {
        Config& c = g_config = Config{};
        c.password = password;
        c.max_players = max;
        c.room = max;
        c.test_protocol = protocol;
        c.friends_list = list;
        c.friends_join = join_;
        c.friends_only = only;
        configure(c);
    },
    [] {
        set_boss_fight(w->view(me).boss);
        set_last_place([] { return w->last_place(me); });
        set_travels([] { return w->view(me).travels; });
        set_grace_name([](uint32_t grace) { return grace < 1000 ? std::wstring() : L"Grace " + std::to_wstring(grace); });
        set_free_rules([](bool on) { g_free_rules = on; });
        if (coop::freeplay::armed()) coop::freeplay::lists().armed = true;
        tick();
        talk();
    },
    &host,
    &join,
    &look_ahead,
    &leave,
    &leave_for_journey,
    &free_entry,
    &active,
    &in_session,
    &with_others,
    &hosting,
    [](uint64_t* who, uint32_t* grace) {
        TravelOffer o;
        if (!travel_offer(&o)) return false;
        *who = o.who;
        *grace = o.grace;
        return true;
    },
    &travel_to,
    [](uint64_t id) { return join_friend(id); },
    [](uint64_t id) { return join_friend(id, true); },
    [] { return friend_world().door; },
    &invite_friend,
    [](bool* host_, bool* open, bool* guest_, int* players) {
        const FriendWorld f = friend_world();
        *host_ = f.hosting;
        *open = f.open;
        *guest_ = f.guest;
        *players = f.players;
    },
    [] { return g_state.active; },
    [](std::vector<PeerView>* out) {
        out->clear();
        for (const PeerInfo& p : peers()) out->push_back({p.id, p.char_name, p.arrived, p.loading, p.last_grace, p.rtt_ms, p.region, p.travels, p.invader});
    },
    [](bool allow, int gap, int extra, int cooldown, bool rewards) {
        g_config.allow_invaders = allow;
        g_config.invader_level_gap = gap;
        g_config.extra_invaders = extra;
        g_config.invasion_cooldown_s = cooldown;
        g_config.invasion_rewards = rewards;
        configure(g_config);
    },
    &invade,
    &invader,
    &invasion,
    &no_travel,
    &no_rest,
    &fallen_waits,
    &rest_begins,
    &memory_used,
    [](bool on) {
        if (on != taunting()) taunt();
    },
    [] {
        if (!can_use_tome()) return false;
        use_tome();
        return true;
    },
    [] {
        const coop::tome::Law l = law();
        return static_cast<int>(l.rule) + (l.free ? 16 : 0) + (l.hand ? 32 : 0);
    },
    [](uint64_t id) {
        for (const PeerInfo& p : peers()) {
            if (p.id == id) return p.hand ? 1 : 0;
        }
        return -1;
    },
    &hunt_refusal,
    [](bool* host_, bool* guest_, bool* invader_) {
        *host_ = g_state.host;
        *guest_ = g_state.guest;
        *invader_ = g_state.invader;
    },
    [](int rate, bool ready) {
        g_config.net_rate = rate;
        configure(g_config);
        set_net_ready(ready);
    },
    &net_rate,
    [](const char* realm, bool test_machine) {
        g_config.password.clear();
        g_config.free_play = true;
        g_config.free_realm = realm;
        g_config.test_machine = test_machine;
        configure(g_config);
    },
    [](const char* password, bool free_play, bool invaders) {
        g_config.password = password;
        g_config.free_play = free_play;
        g_config.allow_invaders = invaders;
        reconfigure(g_config);
    },
    &free_in,
    &free_world,
    [] { return friend_world().free; },
    [] { return g_free_rules; },
    [] { return coop::freeplay::lists_are_aside(); },
    &item_discovery,
    [](bool invaders, bool bonus) {
        g_config.allow_invaders = invaders;
        g_config.invasion_bonus = bonus;
        reconfigure(g_config);
    },
    [](bool looked, bool entering, bool elsewhere) {
        static bool is_looked, is_entering, is_elsewhere;
        is_looked = looked, is_entering = entering, is_elsewhere = elsewhere;
        set_friend_lines({[] { return is_looked; }, [] { return is_entering; },
                          [] { if (is_elsewhere) tell(L"Your friend {} has a world open to you", L"Anna", "#1"); }});
    },
    &tell_elsewhere,
    [](bool lantern, int* worlds, int* players) {
        const coop::worldwords::Question q = question(lantern);
        *worlds = q.count.known ? q.count.worlds : -1;
        *players = q.count.known ? q.count.players : -1;
        return static_cast<int>(q.what);
    },
};
}  // namespace

extern "C" __declspec(dllexport) const Player* get_player(World* world, int number) {
    w = world;
    me = number;
    Part p;
    p.name = "the test's part";
    p.invaders = true;
    p.first = coop::protocol::kFlags;
    p.last = coop::protocol::kWorldFlags;
    p.begin = [](Role role, uint32_t world_number) { w->part(me, "begin", static_cast<uint64_t>(role), world_number); };
    p.joined = [](uint64_t id) { w->part(me, "joined", id, 0); };
    p.ready = [] { return w->part_ready(me); };
    p.arrived = [](uint64_t id) { w->part(me, "arrived", id, 0); };
    p.message = [](uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
        Numbered m;
        if (size != sizeof(m)) return;
        std::memcpy(&m, data, sizeof(m));
        w->part(me, "message", from, m.number);
    };
    p.before_trip = [] { w->part(me, "before_trip", 0, 0); };
    p.load_ended = [] { w->part(me, "load_ended", 0, 0); };
    p.may_leave = [] { return w->part_may_leave(me); };
    p.going_home = [] { w->part(me, "going_home", 0, 0); };
    p.left = [](uint64_t id) { w->part(me, "left", id, 0); };
    p.end = [] { w->part(me, "end", 0, 0); };
    add_part(p);
    Part q;
    q.name = "a part without invaders";
    q.begin = [](Role role, uint32_t) { w->plain_part(me, "begin", static_cast<uint64_t>(role)); };
    q.joined = [](uint64_t id) { w->plain_part(me, "joined", id); };
    q.arrived = [](uint64_t id) { w->plain_part(me, "arrived", id); };
    q.left = [](uint64_t id) { w->plain_part(me, "left", id); };
    q.before_trip = [] { w->plain_part(me, "before_trip", 0); };
    q.load_ended = [] { w->plain_part(me, "load_ended", 0); };
    q.going_home = [] { w->plain_part(me, "going_home", 0); };
    q.ready = [] { return !coop::session::invader(); };  // (an invader must not wait for it)
    q.end = [] { w->plain_part(me, "end", 0); };
    add_part(q);
    on_invited([](uint64_t from, uint32_t, const std::string&) { w->invited(me, from); });
    return &kPlayer;
}
