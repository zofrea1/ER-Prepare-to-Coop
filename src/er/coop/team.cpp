// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "team.h"

#include "../protocol.h"
#include "bossbars.h"
#include "bossrooms.h"
#include "deadbook.h"
#include "deaths.h"
#include "endings.h"
#include "enemies.h"
#include "fightplace.h"
#include "fightstart.h"
#include "flagstore.h"
#include "game.h"
#include "knell.h"
#include "leaving.h"
#include "log.h"
#include "overlay.h"
#include "ownworld.h"
#include "peek.h"
#include "rests.h"
#include "ringway.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "signfight.h"
#include "spectate.h"
#include "steam.h"
#include "summoned.h"
#include "text.h"
#include "waits.h"

#include "lang.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstring>

namespace coop::team {

using namespace teamlogic;
namespace proto = coop::protocol;

namespace {

// ---------------------------------------------------------------- the message
#pragma pack(push, 1)
struct WireBoss {
    int32_t name;
    uint32_t selector, block;
};
// One size for every kind (Message::Kind): what a kind does not use is 0, or -1 for no boss.
struct TeamMsg {
    proto::Header h;
    uint8_t kind, why;
    uint32_t number;
    uint64_t who;
    // State
    uint8_t phase, went, seated, respawn_flag;
    int32_t respawn;
    uint32_t falls, reset, ordered;
    WireBoss boss[Fight::kBars];  // State: the player's fight; LostFight, and Ask for one: the fight that is lost
    uint32_t invasion;            // ... State: the fight with an invader instead (Fight::invasion)
    uint32_t sign;                // ... State: the fight at a sign instead (Fight::sign)
    uint8_t won;                  // ... State: the sender's game says that this one is won
    uint8_t chooses;              // State: Status::chooses. (The first builds of protocol 15 do not send it)
};
#pragma pack(pop)
static_assert(sizeof(TeamMsg) == 5 + 2 + 4 + 8 + 4 + 4 + 12 + 36 + 4 + 4 + 1 + 1, "TeamMsg on the wire");

void pack(const Message& m, TeamMsg* w) {
    *w = TeamMsg{};
    w->h = {proto::kMagic, proto::kTeam};
    w->kind = static_cast<uint8_t>(m.kind);
    w->why = static_cast<uint8_t>(m.why);
    w->number = m.number;
    w->who = m.who;
    w->phase = static_cast<uint8_t>(m.status.phase);
    w->went = static_cast<uint8_t>(m.status.went);
    w->seated = m.status.seated;
    w->respawn_flag = m.status.respawn_flag;
    w->respawn = m.status.respawn;
    w->falls = m.status.falls;
    w->reset = m.status.reset;
    w->ordered = m.status.ordered;
    const Fight& f = m.kind == Message::State ? m.status.fight : m.fight;
    for (int i = 0; i < Fight::kBars; ++i) w->boss[i] = {f.boss[i].name, f.boss[i].selector, f.boss[i].block};
    w->invasion = f.invasion;
    w->sign = f.sign;
    w->won = m.status.won;
    w->chooses = m.status.chooses;
}

bool unpack(const uint8_t* data, uint32_t size, Message* m) {
    TeamMsg w{};
    if (size < offsetof(TeamMsg, chooses)) return false;
    std::memcpy(&w, data, std::min<size_t>(size, sizeof(w)));
    if (w.kind < Message::State || w.kind > Message::LostFight || w.why > static_cast<uint8_t>(Why::Lost) ||
        w.phase > static_cast<uint8_t>(Phase::Loading) || w.went > static_cast<uint8_t>(Reload::Over)) {
        return false;
    }
    m->kind = static_cast<Message::Kind>(w.kind);
    m->why = static_cast<Why>(w.why);
    m->number = w.number;
    m->who = w.who;
    m->status.phase = static_cast<Phase>(w.phase);
    m->status.went = static_cast<Reload>(w.went);
    m->status.seated = w.seated != 0;
    m->status.respawn_flag = w.respawn_flag;
    m->status.respawn = w.respawn;
    m->status.falls = w.falls;
    m->status.reset = w.reset;
    m->status.ordered = w.ordered;
    Fight& f = m->kind == Message::State ? m->status.fight : m->fight;
    for (int i = 0; i < Fight::kBars; ++i) f.boss[i] = {w.boss[i].name, w.boss[i].selector, w.boss[i].block};
    f.invasion = w.invasion;
    f.sign = w.sign;
    m->status.won = w.won != 0;
    m->status.chooses = w.chooses != 0;
    return true;
}

// ---------------------------------------------------------------- the game's side
std::wstring character(uint64_t id) {
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.id == id) return p.char_name.empty() ? coop::text::widen(p.name) : p.char_name;
    }
    return {};
}

// On the screen, in the player's language; `times`: how often it comes (text.h).
void say(std::wstring line, const std::wstring& who, int times = 1) {
    line.replace(line.find(L"{}"), 2, who);
    coop::text::show(tr_line(line), times);
}

double g_late_until = 0;  // diagnostics (test_late)

Fight bars();
Fight bars_and_begun();

struct Side : Game {
    double now() override { return coop::game::now(); }
    void send(Id to, const Message& m) override {
        TeamMsg w;
        pack(m, &w);
        coop::session::send(to, &w, sizeof(w));
    }
    bool in_world() override { return coop::game::in_game() && !coop::game::loading(); }
    bool resetting() override { return coop::rests::resetting() || now() < g_late_until; }
    // Not when the host goes to the title, an ending or the next journey: this world is over anyway.
    void reset_world() override {
        if (!closing || !(coop::game::quit_asked() || coop::endings::held())) coop::rests::start_reset();
    }
    bool reset_waits() override { return !closing && coop::summoned::falls_end_first(); }
    bool closing = false;  // our session ends
    bool mark(uint32_t n) override { return coop::rests::send_marker(n); }
    void death_goes_on(Release why) override { coop::deaths::goes_on(why); }
    bool can_show(Id who) override { return coop::spectate::can_show(who); }
    void show(Id who) override {
        coop::spectate::look_at(who);
        if (!who) coop::overlay::set_prompt({});  // (its name must not stand under the death's banner)
        prompt_at = 0;
    }
    double prompt_at = 0;
    void nobody_to_show() override { coop::text::show(tr(L"Waiting for the fight to be decided")); }
    void reload_goes(Reload how) override { coop::deaths::reload_goes(how); }
    void fight_lost(const Fight& f) override { coop::deaths::forget_fight(f); }
    bool fight_runs(const Fight& f) override { return coop::deaths::fight_runs(f, bars_and_begun()); }
    bool beside(const Fight& f) override;
    bool bosses_dead(const Fight& f) override {
        return (test_fight().dead && f.shares(test_fight().fight)) || coop::deaths::bosses_dead(f);
    }
    void refused(Id fighter) override {
        say(TR(L"{} is fighting a boss: nobody can rest until it is decided"),
            fighter == coop::steam::self() ? coop::game::own_name() : character(fighter), 2);
    }
    // A teammate has begun one, wherever they are in the world: who, and which, in the reader's own language.
    void fight_begun(Id who, const Fight& f) override {
        if (coop::session::invader() || coop::game::persons_world()) return;
        // With more than eight players somebody fights one all the time (gracelit.cpp has the same rule).
        static double told_at = -1000;
        const double t = coop::game::now();
        const std::wstring name = character(who);
        LOG_INFO("[coop] Team: %s is in %s, and we are not: %s", coop::team::name(who).c_str(), fight_name(f).c_str(),
                 name.empty() ? "they have no name yet" : "said on the screen");
        if (name.empty() || (coop::session::peers().size() > 8 && t - told_at < 15)) return;
        told_at = t;
        std::wstring bosses;
        for (const Boss& b : f.boss) {
            const std::wstring boss = b.name == -1 ? std::wstring() : coop::text::npc_name(b.name);
            if (!boss.empty() && bosses.find(boss) == std::wstring::npos) bosses += (bosses.empty() ? L"" : L", ") + boss;
        }
        if (bosses.empty()) return say(TR(L"{} is fighting a boss: nobody can rest until it is decided"), name, 2);
        std::wstring line = TR(L"{} is fighting a boss: {}. Nobody can rest until it is decided");
        line.replace(line.rfind(L"{}"), 2, bosses);
        say(line, name, 2);
    }
    void scene_goes_on() override { coop::ringway::goes_on(); }
    void teammate_died(Id who) override { say(TR(L"{} has died"), character(who), 2); }
    void rested(Id, Why why, uint32_t) override {
        if (why != Why::Lost) coop::session::rest_begins();  // (after three minutes it sends the invaders home)
    }
    void log(const std::string& line) override { LOG_INFO("[coop] Team: %s", line.c_str()); }
    std::string name(Id id) override { return coop::team::name(id); }
};
Side g_side;
Team g_team(g_side);

// While we watch: whom, at the bottom of the screen, and the way to another one when there is one. It goes after some moments,
// and comes back when either has changed.
constexpr double kPromptStays = 2;
void prompt_tick() {
    static bool waited = false;  // our load does, for somebody who still chooses where to rise
    if (const bool waits = coop::leaving::waits_for_theirs(); waits != waited) {
        waited = waits;
        const LangPage own_text;
        coop::overlay::set_prompt(waits ? std::vector<std::wstring>{tr(L"Waiting for the other players...")} : std::vector<std::wstring>{});
    }
    const bool invading = coop::session::invader();
    const Id who = invading ? coop::deaths::invader_watches() : g_team.shown();
    const double now = coop::game::now();
    static std::vector<std::wstring> told;  // the lines of this watching, and since when; none: they have gone again
    static double told_at = 0;
    static bool up = false;
    if (!who) {
        told.clear();
        up = false;
        return;
    }
    if (now < g_side.prompt_at) return;
    g_side.prompt_at = now + 0.25;
    const LangPage own_text;  // the overlay draws with a font of its own: the INI's Language (lang.h)
    const std::vector<Id> can = invading ? coop::deaths::invader_choices() : g_team.choices();
    std::vector<std::wstring> lines{tr(L"Spectating ") + character(who)};
    if (can.size() > 1) {
        const auto at = std::find(can.begin(), can.end(), who) - can.begin() + 1;
        lines.push_back(tr(L"Left / Right: ") + std::to_wstring(at) + tr(L" of ") + std::to_wstring(can.size()));
    }
    if (lines != told) {
        told = lines;
        told_at = now;
        up = true;
        coop::overlay::set_prompt(lines);
    } else if (up && now - told_at >= kPromptStays) {
        up = false;
        coop::overlay::set_prompt({});
    }
}

// The boss bars that are up: CSFeMan+5BF0h, three of 20h bytes: the name's text id, at +8 the character's handle.
Fight bars() {
    if (test_fight().up) return test_fight().fight;
    Fight f;
    for (int i = 0; i < Fight::kBars; ++i) f.boss[i] = coop::team::bar(i);
    return f;
}

// ---------------------------------------------------------------- the part of the session
void on_begin(coop::session::Role role, uint32_t) {
    g_team.begin(role == coop::session::Role::Host, coop::steam::self());
    coop::deaths::session_begins(role == coop::session::Role::Guest);
}
void on_joined(uint64_t id) { g_team.joined(id, id == coop::session::host_id()); }
void on_left(uint64_t id) { g_team.left(id); }
void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    Message m;
    if (type != proto::kTeam) return;
    if (!unpack(data, size, &m)) {
        LOG_ERROR("[coop] Team: a message of %u bytes from %s cannot be read", size, name(from).c_str());
        return;
    }
    g_team.message(from, m);
}
// After a load the character exists at once, whole, but for some moments with no block and at 0, 0, 0. Until it has its
// place we count as loading: that is neither standing nor down, no rest starts, and nobody takes it for a fight's end.
constexpr double kPlaceWait = 20;
double g_placing_since = -1;  // -1: we have our place

bool placed() {
    coop::game::Place p;
    return coop::game::own_place(&p) && p.map != 0xFFFFFFFF && p.map != 0 && (p.pos[0] != 0 || p.pos[1] != 0 || p.pos[2] != 0);
}
void place_tick() {
    if (g_placing_since < 0) return;
    const double waited = coop::game::now() - g_placing_since;
    if (down(g_team.own().phase)) {  // (dead before it had a place: the death has said where we are)
        g_placing_since = -1;
        return;
    }
    if (!placed() && waited < kPlaceWait) return;
    if (!placed()) {
        LOG_ERROR("[coop] Team: %.0f s after the load our character has no place; we count as standing all the same", waited);
    } else if (waited > 0.5) {
        LOG_INFO("[coop] Team: our character has its place, %.1f s after the load", waited);
    }
    g_placing_since = -1;
    g_team.load_ended();
}

// ---------------------------------------------------------------- which bosses we fight
// Of a teammate in our play region: not 800 m above or below us (fightplace.h).
bool on_our_floor(const coop::session::PeerInfo& p) {
    coop::game::Place at;
    return p.map == -1 || !coop::game::own_place(&at) || coop::fightplace::one_floor(at.map, at.pos[1], static_cast<uint32_t>(p.map), p.pos[1]);
}
struct Sight : coop::bossrooms::Eyes {
    bool stands_in(uint32_t region) override {
        static const uint32_t player = 10000;  // the scripts' number for the own character
        return coop::at<int __fastcall(const uint32_t*, const uint32_t*)>(addr::kCountInRegion)(&player, &region) > 0;
    }
    float metres_to(const Boss& boss) override {
        return peek::metres_between(coop::deaths::chr_of(boss), peek::player());
    }
    void log(const char* what, const Boss& boss) override { LOG_INFO("[coop] Team: boss %d: %s", boss.name, what); }
    uint32_t region() override { return coop::game::own_region(); }
    bool is_hall(uint32_t region) override { return !coop::game::invaders_may_come(region); }
    bool fought_beside(const Boss& boss, uint32_t region) override {
        if (coop::session::invader() || coop::game::persons_world()) return false;
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            if (p.invader || !p.arrived || p.elsewhere || p.region != region || !on_our_floor(p)) continue;
            const Status* const s = g_team.status(p.id);
            if (s && coop::bossrooms::stands_in_fight(*s, boss)) return true;
        }
        return false;
    }
    uint32_t ground() override {
        coop::game::Place at;
        return coop::game::own_place(&at) ? coop::bossrooms::ground_at(coop::game::own_region(), at.map, at.pos) : 0;
    }
    void set_down_in(uint32_t region) override {
        LOG_INFO("[coop] Team: we have been set down in the boss room %u: its fight and its scenes are ours too", region);
        coop::ownworld::set_down_in(region);
    }
} g_sight;
coop::bossrooms::Rooms g_rooms(g_sight);
bool Side::beside(const Fight& f) {
    return coop::game::standing() && !coop::rests::resetting() && !coop::game::persons_world() && coop::bossrooms::beside(f, g_sight);
}

// ... and from when on.
struct StartSight : coop::fightstart::Eyes {
    double now() override { return coop::game::now(); }
    bool scene() override { return coop::game::scene_plays(); }
    bool flag(uint32_t flag) override {
        bool on = false;
        return coop::flagstore::get(flag, &on) && on;
    }
    uint32_t parameter(uintptr_t script, uint32_t at) override { return coop::waits::parameter(script, at); }
    int next_line(uintptr_t script, uint32_t event) override { return coop::waits::next_line(script, event); }
    bool boss(uint32_t chr, int32_t bar, Boss* b) override { return coop::deaths::boss_here(chr, bar, b); }
    bool spent(uint32_t chr) override { return coop::bossbars::spent(coop::deaths::body(coop::deaths::chr_of_entity(chr))); }
    float metres_to(const Boss& boss) override { return g_sight.metres_to(boss); }
    bool stands_in(uint32_t region) override { return g_sight.stands_in(region); }
    void in_room(const Boss& boss) override { g_rooms.in_room(boss); }
    void log(const char* what, int32_t bar) override { LOG_INFO("[coop] Team: boss %d: %s", bar, what); }
} g_start_sight;
coop::fightstart::Starts g_starts(g_start_sight);
// ... and the ones that go on in another place.
struct PlaceSight : coop::fightplace::Eyes {
    double now() override { return coop::game::now(); }
    bool flag(uint32_t flag) override { return g_start_sight.flag(flag); }
    bool free() override {
        return coop::game::standing() && !coop::game::on_trip() && !coop::game::scene_plays() && !coop::rests::seated() && !coop::rests::resetting() &&
               peek::health(peek::player(), 0) > 0 && !down(g_team.own().phase);
    }
    bool there(const coop::fightplace::Goes& g) override {
        coop::game::Place at;
        return !coop::game::own_place(&at) || (at.map == g.map && coop::fightplace::one_floor(at.map, at.pos[1], g.map, g.pos[1]));
    }
    bool spent(const Boss& boss) override { return coop::bossbars::spent(coop::deaths::body(coop::deaths::chr_of(boss))); }
    bool fought_there(const coop::fightplace::Goes& g) override {
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            if (p.invader || !p.arrived || p.elsewhere || static_cast<uint32_t>(p.map) != g.map) continue;
            const Status* const s = g_team.status(p.id);
            if (!s || s->phase != Phase::Standing || !coop::fightplace::one_floor(g.map, g.pos[1], g.map, p.pos[1])) continue;
            for (const Boss& b : s->fight.boss) {
                if (b.name == g.second) return true;
            }
        }
        return false;
    }
    coop::fightplace::Took take(const coop::fightplace::Goes& g, bool load) override {
        using coop::fightplace::Took;
        coop::game::Place to;
        to.map = g.map;
        std::copy(std::begin(g.pos), std::end(g.pos), std::begin(to.pos));
        to.angle = g.degrees * 3.14159265f / 180;
        bool loads = false;
        if (!coop::knell::carry(to, load, &loads)) return Took::No;
        LOG_INFO("[coop] Team: boss %d: we are set down where he is fought, %s", g.second, loads ? "through a load" : "in place");
        if (loads) coop::ownworld::carried_on();
        return loads ? Took::Load : Took::InPlace;
    }
    void fight_is_on(uint32_t flag) override {
        LOG_INFO("[coop] Team: the fight's flag %u is off here, for we came late: %s", flag, coop::flagstore::say_fight_is_on(flag) ? "on now" : "REFUSED");
    }
    bool mindless(const coop::fightplace::Goes& g) override {
        const uintptr_t chr = coop::deaths::chr_of_entity(g.won);
        const coop::bossbars::Body b = coop::deaths::body(chr);
        return b.loaded && b.health > 0 && !b.off && !coop::enemies::mind_is_on(chr);
    }
    void mind_on(const coop::fightplace::Goes& g) override {
        const uintptr_t chr = coop::deaths::chr_of_entity(g.won);
        coop::enemies::switch_mind_on(chr);
        LOG_INFO("[coop] Team: boss %d: his mind is switched off here, for we came late: %s", g.second, coop::enemies::mind_is_on(chr) ? "on now" : "REFUSED");
    }
    void log(const char* what, int32_t bar) override { g_start_sight.log(what, bar); }
} g_place_sight;
coop::fightplace::Follow g_follow(g_place_sight);
Fight bars_and_begun() { return g_starts.with_begun(bars()); }
void on_wait_passed(uintptr_t script, uint32_t event, uint32_t line, bool own) {
    g_follow.passed(event);
    if (coop::fightstart::watched(event, line)) g_starts.passed(script, event, line, own);
}

// Also without a session: we may be in the room when the first friend comes.
Fight own_fight() {
    static bool was_loading = false, fighting = false;
    const bool loading = !coop::game::in_game() || coop::game::loading();
    if (loading && !was_loading) {
        fighting = fighting || g_follow.loads();
        g_rooms.load_begins(fighting);
        g_starts.load_begins(fighting);
        g_follow.load_begins();
        coop::ringway::load_seen();
    }
    was_loading = loading;
    if (loading) return {};
    Fight f;
    coop::game::Place at;
    const Fight up = bars();
    if (coop::rests::resetting()) world_put_back();  // (it takes some frames, and the old scripts still go on in the first)
    g_starts.tick(up);
    if (coop::game::standing() && g_placing_since < 0 && coop::game::own_place(&at)) {
        f = g_rooms.ours(g_starts.with_begun(up), at.map, coop::game::now());
        coop::ringway::our_fight(&f);
        for (Boss& b : f.boss) {
            if (coop::bossbars::left_over(b)) b = Boss{};
        }
        if (coop::deaths::staying() && !coop::game::persons_world() && !coop::session::invader()) g_follow.tick(up, &f);
        g_starts.on_the_way(up, &f);
    }
    fighting = f.on() && peek::health(peek::player(), 0) > 0;
    return f;
}

void on_before_trip() {
    g_placing_since = -1;
    coop::ringway::load_begins();
    g_team.loading();
}
void on_load_ended() {
    coop::deaths::load_ended();
    coop::rests::load_ended();
    g_placing_since = coop::game::now();
    place_tick();
}
void on_going_home() { coop::deaths::going_home(); }  // (which tells the logic first)
void on_end() {
    g_placing_since = -1;
    g_side.closing = true;
    g_team.end();
    g_side.closing = false;
    coop::deaths::session_ends();
}

}  // namespace

Team& logic() { return g_team; }

void test_late(double seconds) { g_late_until = coop::game::now() + seconds; }
TestFight& test_fight() {
    static TestFight t;
    return t;
}

std::string name(uint64_t id) {
    if (!id) return "nobody";
    if (id == coop::steam::self()) return "me";
    char utf8[96] = {};
    for (const coop::session::PeerInfo& p : coop::session::peers()) {  // (never their Steam name, which stands in until then)
        if (p.id == id) WideCharToMultiByte(CP_UTF8, 0, p.char_name.c_str(), -1, utf8, sizeof(utf8) - 1, nullptr, nullptr);
    }
    return (*utf8 ? std::string(utf8) + " " : std::string()) + coop::steam::tag(id);
}

Boss bar(int place) {
    const uintptr_t man = peek::global(addr::kCSFeMan);
    if (!man || place < 0 || place >= Fight::kBars) return {};
    const uintptr_t at = man + 0x5BF0 + static_cast<uintptr_t>(place) * 0x20;
    uint32_t handle[2] = {0xFFFFFFFF, 0xFFFFFFFF};
    const int32_t name = peek::value<int32_t>(at, -1);
    if (name == -1 || !coop::read(at + 8, handle, sizeof(handle)) || handle[0] == 0xFFFFFFFF) return {};
    return {name, handle[0], handle[1]};
}
void take_bar_down(int place) {
    // (as 76EAE0 does it with all three. The scripts' own way, 5ED570, tells the game's server besides)
    const uintptr_t man = peek::global(addr::kCSFeMan);
    if (!man || place < 0 || place >= Fight::kBars) return;
    const uintptr_t at = man + 0x5BF0 + static_cast<uintptr_t>(place) * 0x20;
    const struct {
        int32_t name = -1, zero = 0;
        uint64_t handle = ~uint64_t{0}, rest[2] = {};
    } none;
    static_assert(sizeof(none) == 0x20);
    coop::write(at, &none, sizeof(none));
}
void world_put_back() {
    g_starts.begins_anew();
    g_follow.begins_anew();
}
bool came_into_room(uint32_t fight) { return g_rooms.came_in(fight); }
void in_room(uint32_t region) { g_rooms.in_room(region); }
void set_down() { g_rooms.set_down(); }

bool host_respawn(int32_t* id, uint8_t* flag) {
    const Status* s = g_team.host_status();
    if (!s || !s->respawn) return false;
    *id = s->respawn;
    *flag = s->respawn_flag;
    return true;
}

void install() {
    coop::session::Part part;
    part.name = "deaths and rests";
    part.first = part.last = proto::kTeam;
    part.begin = &on_begin;
    part.joined = &on_joined;
    part.message = &on_message;
    part.before_trip = &on_before_trip;
    part.load_ended = &on_load_ended;
    part.going_home = &on_going_home;
    part.left = &on_left;
    part.end = &on_end;
    coop::session::add_part(part);
    coop::waits::set_passed(&on_wait_passed);
}

void tick() {
    const uintptr_t gm = peek::global(addr::kGameMan);
    place_tick();
    // In a person's world (signfight.h) neither the team's fights nor its invasion are ours, but that one fight, and to the
    // invaders we are as safe there as who fights a boss.
    const bool elsewhere = coop::game::persons_world();
    const Fight fight = own_fight();
    g_team.set_invasion(elsewhere ? coop::invasion::View{} : coop::session::invasion());
    g_team.set_fight(elsewhere ? Fight{} : fight);
    g_team.set_sign(coop::signfight::fight(), coop::signfight::won());
    coop::session::set_boss_fight(!coop::session::invader() && (elsewhere || g_team.with_boss()));
    g_team.set_seated(coop::rests::seated());
    // (Only a load that must wait for the choice is told of it: at any other box the world goes on and answers.)
    g_team.set_choosing(coop::leaving::chooses() && g_team.anew());
    if (gm) g_team.set_respawn(peek::value<int32_t>(gm + 0xB60, 0), peek::value<uint8_t>(gm + 0xB5F, 0));
    g_team.tick();
    prompt_tick();
    coop::deadbook::tick();
    coop::deaths::tick();
    coop::rests::tick();
    coop::ringway::tick();
}

}  // namespace coop::team
