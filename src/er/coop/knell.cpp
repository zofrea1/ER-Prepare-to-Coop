// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "knell.h"

#include "extension.h"
#include "../playerinput.h"
#include "../protocol.h"
#include "behavior.h"
#include "blossoms.h"
#include "coop.h"
#include "deaths.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "ground.h"
#include "invaderside.h"
#include "items.h"
#include "knellarrive.h"
#include "knellask.h"
#include "knellhold.h"
#include "knellview.h"
#include "knellway.h"
#include "lang.h"
#include "log.h"
#include "mapscreen.h"
#include "overlay.h"
#include "peek.h"
#include "rests.h"
#include "rules.h"
#include "session.h"
#include "settingspage.h"
#include "signs.h"
#include "spectate.h"
#include "team.h"
#include "text.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <random>

namespace coop::knell {

namespace {

using coop::game::Place;
namespace proto = coop::protocol;

// The map's own lock (combat closes it and keeps it shut). When it cannot be asked, the answer is yes. Not for the Knell itself
// (knellway.h).
bool in_combat() {
    const uintptr_t sound = peek::global(addr::kCSSound);
    return !sound || coop::at<bool __fastcall(uintptr_t)>(addr::kInCombat)(sound);
}
std::vector<uint64_t> g_stand_ins;  // diagnostics: characters in the place of teammates, their Id is 1, 2, ...

struct Real {
    bool alone_too = false;  // the test commands'
    bool to_a_sign = false;
    bool thrown = false;     // the bell has thrown us up

    Situation situation() const {
        Situation s;
        const bool invading = coop::invaderside::here();
        s.together = alone_too || invading || coop::deaths::staying();
        s.standing = coop::game::standing() && !coop::game::on_trip();
        const teamlogic::Status& own = coop::team::logic().own();
        s.down = peek::health(peek::player(), 0) <= 0 || (coop::team::logic().active() && teamlogic::down(own.phase));
        s.boss_fight = !invading && (own.fight.with_boss() || coop::game::persons_world());
        s.invaded = coop::session::no_travel();
        s.combat = in_combat();
        return s;
    }
    Body body() const {
        Body b;
        b.resting = coop::rests::seated();
        b.resetting = coop::rests::resetting();
        b.off_ground = ground::off_ground();
        b.thrown = thrown;
        // (The test commands go without the item too. Alone the co-op says no to it, for there is no teammate; with stand-ins
        // it says yes, and then an item in the bag is asked about.)
        b.item_refused = (!alone_too || (!g_stand_ins.empty() && coop::items::count(coop::items::kKnell) > 0)) &&
                         !coop::at<bool __fastcall(int32_t, uint8_t)>(addr::kGoodsUsableOwn)(coop::items::kKnell, 0);
        return b;
    }
    bool is_place(const Place& p) const {
        return p.map != 0xFFFFFFFF && std::isfinite(p.pos[0]) && std::isfinite(p.pos[1]) && std::isfinite(p.pos[2]) &&
               std::isfinite(p.angle);
    }
    Ground ground(const Place& p) const {
        Ground g;
        alignas(16) float there[4] = {}, hit[4] = {};
        g.mounted = coop::ground::mounted(peek::player());
        g.known = coop::ground::loaded(p.map) && coop::ground::in_world(p, there) && coop::ground::under(there, hit);
        for (int i = 0; i < 3; ++i) g.at[i] = hit[i];
        // Who left the sign stood there; in a loaded block that finds nothing the ground has gone since. (A teammate stands there
        // now: with them a load settles it.)
        g.nothing = to_a_sign && !g.known && coop::ground::loaded(p.map) && coop::ground::in_world(p, there);
        return g;
    }
    void put(const Ground& there, const Place& p) const {
        const uintptr_t chr = peek::player();
        alignas(16) const float at[4] = {there.at[0], there.at[1], there.at[2], 1.0f};
        alignas(16) const float turn[4] = {0.0f, p.angle, 0.0f, 1.0f};
        coop::at<void __fastcall(uintptr_t, const float*, const float*)>(addr::kWarpInPlace)(chr, at, turn);
        // (the scripts' warp, 5F8B90, sets this bit behind it)
        const uint8_t bits = static_cast<uint8_t>(peek::value<uint8_t>(chr + 0x1C4, 0) | 2);
        coop::write(chr + 0x1C4, &bits, 1);
        // The height of a fall counts from where we last stood (44E320: the physics' +154h), and the bell has us in the air: it
        // counts from the lower of the two places, so that going down is no fall.
        const uintptr_t body = coop::behavior::module_of(chr, 0x68);
        const float stood = peek::value<float>(body + 0x154, there.at[1]);
        if (body && there.at[1] < stood) coop::write(body + 0x154, &there.at[1], 4);
    }
    bool own_world() const { return coop::game::own_world(); }
    void keep_world() const { coop::at<void __fastcall(bool)>(addr::kKeepWorld)(false); }
    // An invader's own way to another place of the world it has invaded (move_to) is the same load, and the others are told.
    bool load(const Place& p) const { return coop::session::invader() ? coop::game::move_to(p) : coop::game::reload_to(p); }
};

// What came of it, for the log.
struct Check {
    bool on = false, left = false;
    Way way = Way::Best;
    Place to;
    double since = 0;
} g_check;

void look_after() {
    if (!g_check.on) return;
    const double waited = coop::game::now() - g_check.since;
    if (!coop::game::standing() || coop::game::on_trip()) {
        g_check.left = true;
        if (waited > 200) g_check.on = false;
        return;
    }
    if (waited < 2 || (g_check.way == Way::Load && !g_check.left && waited < 20)) return;
    g_check.on = false;
    const uintptr_t chr = peek::player();
    alignas(16) float want[4] = {}, have[4] = {};
    Place at;
    coop::game::own_place(&at);
    if (!chr || !ground::in_world(g_check.to, want)) {
        LOG_INFO("[coop] Knell: %.1f s later we stand in %s, and the place is not in this world", waited,
                 coop::game::map_name(at.map).c_str());
        return;
    }
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(chr, have);
    LOG_INFO("[coop] Knell: %.1f s later we stand in %s, %.1f m beside the place and %.1f m above it, health %d of %d, last grace %u%s",
             waited, coop::game::map_name(at.map).c_str(), std::hypot(have[0] - want[0], have[2] - want[2]), have[1] - want[1],
             peek::health(chr, -1), peek::max_health(chr, -1), coop::game::last_grace(),
             g_check.way == Way::Load && !g_check.left ? "; NO LOAD CAME" : "");
}

// ---------------------------------------------------------------- the arrival and its price
Motion motion_of(uintptr_t chr) {
    Motion m;
    coop::behavior::each_motion(chr, [&](int id, float at) {
        if (id != kRise && !appearing(id)) return;
        // (one that has just been left is still noted: an arrival counts before the game's own rise)
        if (id == m.id ? at > m.at : !m.id || m.id == kRise) m = {id, at};
    });
    return m;
}
// As a script asks for it (EMEVD 2003[18]). The others see it by the game's own sync of what our character does.
void ask_motion(int motion) {
    const uintptr_t events = coop::behavior::module_of(peek::player(), 0x58);
    if (events) coop::at<void __fastcall(uintptr_t, const int*, bool)>(addr::kEventAnim)(events, &motion, false);
}
// As the behavior scripts do when a hit lands on us.
bool fire(const wchar_t* event) { return coop::behavior::fire(peek::player(), event); }
// The stagger of a heavy hit, and the stab of a riposte (the motions of our character have that sound, and so do those of the
// other editions). The sound is heard here only.
const wchar_t* const kStagger = L"W_DamageLv3_Large";
// On the way out: thrown up by a hit from below (knellhold.h), as in the other editions.
const wchar_t* const kLaunch = L"W_DamageLv9_Upper";
constexpr uint32_t kOurs = 10000, kSoundOfCharacter = 1, kStab = 999999992;

// The runes lie in one place, wherever that is: the place itself, a flag that there is one, and how many (5B1060 takes them up).
int halve_runes(int* were) {
    const uintptr_t data = peek::global(addr::kGameDataMan), place = peek::ptr_at(data + 0x48);
    *were = peek::value<int>(place + 0x34, 0);
    const int left = half_left(place && peek::value<uint8_t>(data + 0x40, 0) != 0, *were);
    if (left >= 0) coop::write(place + 0x34, &left, sizeof(left));
    return left;
}
// A Crimson Blossom as well, none when we have five. (The other editions draw between that and a Bloody Mary, which this one has not.)
void pay() {
    if (coop::session::invader()) {
        LOG_INFO("[coop] Knell: an invader pays nothing");
        return;
    }
    const uintptr_t chr = peek::player();
    const bool stands = chr && !ground::off_ground() && !ground::mounted(chr);
    const bool staggers = stands && fire(kStagger);
    coop::at<bool __fastcall(uintptr_t, const uint32_t*, uint32_t, uint32_t)>(addr::kPlaySound)(0, &kOurs, kSoundOfCharacter, kStab);
    int were = 0;
    const int left = halve_runes(&were);
    LOG_INFO("[coop] Knell: the price: %s; %s", staggers ? "we stagger" : stands ? "NO STAGGER" : "no stagger off the ground",
             left < 0 ? "no runes of ours lie anywhere" : ("our lost runes halved, " + std::to_string(were) + " to " + std::to_string(left)).c_str());
    const bool blossom = coop::blossoms::price();
    std::wstring what = blossom ? tr(L"a Crimson Blossom") : L"";
    if (left >= 0) what += (blossom ? L"; " : L"") + (tr(L"your lost runes halved (") + std::to_wstring(left) + tr(L" runes left)"));
    if (!what.empty()) coop::text::show(tr(L"The Death Knell's price: ") + what);
}

struct Appear {
    bool standing() const { return coop::game::standing() && !coop::game::on_trip(); }
    bool fallen() const {
        return peek::health(peek::player(), 0) <= 0 || (coop::team::logic().active() && teamlogic::down(coop::team::logic().own().phase));
    }
    bool visitor() const { return coop::rules::together_as_guest() || coop::session::invader(); }
    Motion motion() const { return motion_of(peek::player()); }
    void appear(int motion) const {
        LOG_INFO("[coop] Knell: we appear, motion %d", motion);
        ask_motion(motion);
    }
    void over(Arrived how) const {
        const Motion m = motion();
        LOG_INFO("[coop] Knell: the arrival is over: %s (motion %d at %.1f s)", arrived_name(how), m.id, m.at);
        if (how == Arrived::Paid) pay();
    }
};
Appear g_appear;
Arrival<Appear> g_arrival(g_appear);
int any_motion() {
    if (coop::session::invader()) return kAppearing[0].motion;  // (theirs in RoleParam)
    static std::mt19937 dice{std::random_device{}()};
    return kAppearing[std::uniform_int_distribution<size_t>(0, std::size(kAppearing) - 1)(dice)].motion;
}

// The light around who appears: an event of the motion names one for each kind of player, and none for who is in their own
// body, as a host is. Those get the summoned friend's. Only the arrivals have an event with a light for the friend and none for
// the host. (On every PC, for the character of whoever arrives.)
int32_t* __fastcall hk_glow(int32_t* request, const int32_t* lights, uintptr_t chr) {
    int32_t* const r = coop::at<int32_t* __fastcall(int32_t*, const int32_t*, uintptr_t)>(addr::kGlowOf)(request, lights, chr);
    if (r[1] == 0 && lights[0] == 0 && (coop::rules::together() || !g_arrival.idle())) r[1] = lights[2];
    return r;
}

Went take_us(const Place& to, Way way, bool alone_too, bool to_a_sign, bool thrown = false) {
    Real game;
    game.alone_too = alone_too;
    game.to_a_sign = to_a_sign;
    game.thrown = thrown;
    const Went w = go(game, to, way);
    if (!w.began) {
        LOG_INFO("[coop] Knell: we do not go: %s", w.no == No::None ? "the game did not begin the load" : no_name(w.no));
        return w;
    }
    LOG_INFO("[coop] Knell: we go to %s at %.1f, %.1f, %.1f, %s", coop::game::map_name(to.map).c_str(), to.pos[0], to.pos[1],
             to.pos[2], w.way == Way::InPlace ? "in place" : "through a load");
    g_check = Check{true, false, w.way, to, coop::game::now()};
    if (w.way == Way::InPlace) coop::team::set_down();
    g_arrival.begin(w.way == Way::Load, any_motion(), coop::game::now());
    return w;
}

struct Carried : Real {
    Situation situation() const {
        Situation s = Real::situation();
        s.together = coop::deaths::staying();
        s.boss_fight = false;
        return s;
    }
};

// ---------------------------------------------------------------- held in the ring (knellhold.h)
// Each frame a character's behavior graph is given its step (41DD30), and there the game asks for a stop of its own, a tool of
// its makers that nothing sets. At a step of 0 the pose and the time stand still; what the motion does and allows at that time
// goes on (430F40, 26523D0: a step without length is meant to be). It is asked on whatever thread steps the character.
Still g_still;
bool g_can_hold = false;
bool __fastcall hk_stands(uintptr_t helper) {
    if (g_still.any() && g_still.holds(peek::value<uintptr_t>(helper + 8, 0), coop::game::now())) return true;
    return coop::at<bool __fastcall(uintptr_t)>(addr::kGraphStands)(helper);
}
Hold g_hold;
Others g_others;
double g_say_at = 0;
void say_held(bool on);
float ring_of(uintptr_t chr) {
    if (coop::behavior::second_of(chr, kHurtFrom, kHurtTo) >= 0) return -1;
    return coop::behavior::second_of(chr, kRingFrom, kRingTo);
}
void let_go(const char* why) {
    if (!g_hold.on()) return;
    LOG_INFO("[coop] Knell: let go after %.1f s in the ring: %s", coop::game::now() - g_hold.since(), why);
    g_hold.let_go();
    g_still.free(peek::player());
    say_held(false);
}

// ---------------------------------------------------------------- the view on the teammates
// A hit that costs our character health ends it. Poison and the like take health without one. The game works every hit on a
// player's character out in one function (CSPlayerDamageModule's slot 7); whatever thread that runs on, we only count.
using HitFn = void(__fastcall*)(uintptr_t module, uintptr_t attacker, uintptr_t hit);
HitFn g_hit = nullptr;
bool g_hit_known = false;
std::atomic<long> g_hits{0};
void __fastcall hk_hit(uintptr_t module, uintptr_t attacker, uintptr_t hit) {
    g_hit(module, attacker, hit);
    if (peek::value<int>(hit + 0x228, 0) > 0 && peek::ptr_at(module + 8) == peek::player()) ++g_hits;
}
long hits() {
    // (without that function: whatever costs health)
    static int health = 0;
    const int now = peek::health(peek::player(), 0);
    if (!g_hit_known && now < health) ++g_hits;
    health = now;
    return g_hits;
}

// The keys: D-pad left and right or the arrows, A or Enter, B or Esc. The game does not see them while the view is open
// (settingsmenu.cpp asks for this mask at each of its reads): they would jump, roll, change the weapon and open the menu. Nor up
// and down, which change the spell and the item: that is no action, and the ring does not stop it.
constexpr uint16_t kPadUp = 0x0001, kPadDown = 0x0002, kPadLeft = 0x0004, kPadRight = 0x0008, kPadA = 0x1000, kPadB = 0x2000;
DsrInputMask g_mask = {};
std::atomic<bool> g_hide{false};
const DsrInputMask* input_mask() { return g_hide ? &g_mask : nullptr; }
void make_mask() {
    g_mask.xinput_buttons = kPadUp | kPadDown | kPadLeft | kPadRight | kPadA | kPadB;
    for (int k : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_ESCAPE}) g_mask.vk[k >> 3] |= static_cast<unsigned char>(1u << (k & 7));
    // up, down, left, right, Enter, the number pad's Enter, Esc
    for (int k : {0xC8, 0xD0, 0xCB, 0xCD, 0x1C, 0x9C, 0x01}) g_mask.dik[k >> 3] |= static_cast<unsigned char>(1u << (k & 7));
}

uint64_t stand_in(Id id) { return id && id <= g_stand_ins.size() ? g_stand_ins[static_cast<size_t>(id) - 1] : 0; }
uintptr_t chr_of_handle(uint64_t handle) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man && handle ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &handle) : 0;
}

const coop::session::PeerInfo* peer(const std::vector<coop::session::PeerInfo>& all, Id id) {
    for (const coop::session::PeerInfo& p : all) {
        if (p.id == id) return &p;
    }
    return nullptr;
}
// From us to a player: x, y, z. By their character, else by what their game says of its place.
bool way_to(const coop::session::PeerInfo* p, uintptr_t chr, float way[3]) {
    const uintptr_t me = peek::player();
    alignas(16) float here[4] = {}, there[4] = {};
    if (!me || !peek::ptr_at(me + 0x58)) return false;
    const auto where = coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition);
    where(me, here);
    if (chr && peek::ptr_at(chr + 0x58)) {
        where(chr, there);
    } else {
        if (!p || p->loading || p->map == -1) return false;
        Place at;
        at.map = static_cast<uint32_t>(p->map);
        std::copy(std::begin(p->pos), std::end(p->pos), std::begin(at.pos));
        if (!ground::in_world(at, there)) return false;
    }
    for (int i = 0; i < 3; ++i) way[i] = there[i] - here[i];
    return true;
}
// ... and to a summon sign.
bool way_to(const signs::Sign& s, float way[3]) {
    const uintptr_t me = peek::player();
    alignas(16) float here[4] = {}, there[4] = {};
    if (!me || !peek::ptr_at(me + 0x58) || !ground::in_world(s.at, there)) return false;
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(me, here);
    for (int i = 0; i < 3; ++i) way[i] = there[i] - here[i];
    return true;
}
float length(const float way[3]) { return std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]); }

std::vector<Mate> mates() {
    std::vector<Mate> all;
    float way[3];
    const bool invading = coop::session::invader();
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.invader || !p.arrived || (invading && (p.down || p.loading))) continue;
        Mate m;
        m.id = p.id;
        m.seen = coop::spectate::can_show(p.id);
        if (way_to(&p, m.seen ? coop::game::player_of(p.id) : 0, way)) m.metres = length(way);
        const teamlogic::Status* const s = coop::team::logic().status(p.id);
        m.hindrance = invading                                                    ? Hindrance::Watched
                      : p.loading || !s || s->phase == teamlogic::Phase::Loading ? Hindrance::Loading
                      : teamlogic::down(s->phase)                                ? Hindrance::Fallen
                      : s->fight.with_boss()                                     ? Hindrance::BossFight
                                                                                 : Hindrance::None;
        all.push_back(m);
    }
    std::sort(all.begin(), all.end(), [](const Mate& a, const Mate& b) { return a.id < b.id; });
    // Then the signs of the others. An invader may go to them.
    for (const signs::Sign& s : signs::others()) {
        Mate m;
        m.id = signs::id_of(s);
        m.sign = true;
        m.seen = coop::spectate::can_show(s.at);
        if (way_to(s, way)) m.metres = length(way);
        if (signs::closed(s)) m.hindrance = Hindrance::BossFight;
        all.push_back(m);
    }
    for (Id id = g_stand_ins.size(); id > 0; --id) {
        const uintptr_t chr = chr_of_handle(stand_in(id));
        Mate m;
        m.id = id;
        m.seen = chr != 0;
        if (chr && way_to(nullptr, chr, way)) m.metres = length(way);
        if (chr && peek::health(chr, 0) <= 0) m.hindrance = Hindrance::Fallen;
        all.insert(all.begin(), m);
    }
    return all;
}

std::string name_for_log(Id id) {
    if (signs::is_sign(id)) {
        const signs::Sign* const s = signs::find(id);
        return s ? signs::name_for_log(*s) : "a summon sign that is gone";
    }
    return stand_in(id) ? "stand-in " + std::to_string(id) : coop::team::name(id);
}
std::wstring how_far(const float way[3]) {
    std::wstring where = std::to_wstring(std::max<long>(1, std::lround(length(way)))) + tr(L" m away");
    if (std::fabs(way[1]) >= 3) {
        where += L", " + std::to_wstring(std::lround(std::fabs(way[1]))) + (way[1] > 0 ? tr(L" m above you") : tr(L" m below you"));
    }
    return where;
}

struct Sight : Eyes {
    void look_at(Id who) override {
        LOG_INFO("[coop] Knell: the camera goes %s", who ? ("to " + name_for_log(who)).c_str() : "back to us");
        if (stand_in(who)) return coop::spectate::look_at_character(stand_in(who));
        if (signs::is_sign(who)) {
            if (const signs::Sign* const s = signs::find(who)) return coop::spectate::look_at_place(s->at);
            who = 0;
        }
        coop::spectate::look_at(who);
    }
    // Who, where, and the keys. In the words of the other editions where they have some.
    void prompt(const Mate& m, size_t number, size_t of) override {
        const LangPage own_text;  // the overlay draws with a font of its own: the INI's Language (lang.h)
        if (m.sign) return prompt_sign(m, number, of);
        const std::vector<coop::session::PeerInfo> all = coop::session::peers();
        const coop::session::PeerInfo* const p = peer(all, m.id);
        const std::wstring who = !p ? L"Test " + std::to_wstring(m.id)
                                 : p->char_name.empty() ? coop::text::widen(p->name) : p->char_name;
        const bool watched = m.hindrance == Hindrance::Watched;
        std::vector<std::wstring> lines{(watched ? tr(L"Watching ") : tr(L"Summon yourself to ")) + who};
        float way[3];
        std::wstring where = tr(L"Far away");
        if (way_to(p, m.seen ? (p ? coop::game::player_of(m.id) : chr_of_handle(stand_in(m.id))) : 0, way)) {
            where = how_far(way);
        }
        const std::wstring grace = !watched && !m.seen && p && p->last_grace ? coop::mapscreen::grace_name(p->last_grace) : L"";
        if (!grace.empty()) where += L". " + (tr(L"Last grace: ") + grace);
        lines.push_back(where);
        if (m.hindrance == Hindrance::BossFight) lines.push_back(tr(L"In a boss fight: you cannot go to them now"));
        if (m.hindrance == Hindrance::Loading) lines.push_back(tr(L"Loading: you cannot go to them now"));
        if (m.hindrance == Hindrance::Fallen) lines.push_back(tr(L"Fallen: you cannot go to them now"));
        lines.push_back(keys(m, number, of));
        coop::overlay::set_prompt(lines);
    }
    static void prompt_sign(const Mate& m, size_t number, size_t of) {
        const signs::Sign* const s = signs::find(m.id);
        if (!s) return;  // (gone in this frame: the next one shows another)
        std::vector<std::wstring> lines{tr(L"Summon yourself to ") + (signs::name(*s) + tr(L"'s summon sign"))};
        float way[3];
        std::wstring where = way_to(*s, way) ? how_far(way) : tr(L"Far away");
        const std::wstring grace = !m.seen && s->grace ? coop::mapscreen::grace_name(s->grace) : L"";
        if (!grace.empty()) where += L". " + (tr(L"Last grace: ") + grace);
        lines.push_back(where);
        if (m.hindrance == Hindrance::BossFight) lines.push_back(tr(L"A boss fight is going on there: you cannot go there now"));
        lines.push_back(keys(m, number, of));
        coop::overlay::set_prompt(lines);
    }
    static std::wstring keys(const Mate& m, size_t number, size_t of) {
        std::wstring line;
        if (of > 1) line = tr(L"Left / Right: ") + std::to_wstring(number) + tr(L" of ") + std::to_wstring(of) + L"        ";
        if (m.hindrance == Hindrance::None) line += tr(L"A or Enter: go        ");
        return line + tr(L"B or Esc: back");
    }
    void no_prompt() override { coop::overlay::set_prompt({}); }
    void hide_keys(bool on) override { g_hide = on; }
    void opened() override { LOG_INFO("[coop] Knell: the view is open"); }
    void ended(End why) override {
        LOG_INFO("[coop] Knell: the view is over: %s", end_name(why));
        if (unasked(why)) coop::text::show(tr(L"The Death Knell falls silent"));
    }
};
Sight g_sight;
View g_view(g_sight);
bool g_ticks = false;       // install() has run: without it nobody would close the view again
bool g_view_alone = false;  // opened by the test command without a session
Place g_stood;              // where we stood when it opened, or when the ring took hold of us

// The world map, the pause menu, a shop, a grace's menu: each runs in the job of CSPopupMenu, from the frame in which it is
// asked for until it is done (7F1E80, 7AA930). text::menu_open() has the boxes as well.
bool menu_open() {
    const uintptr_t menus = peek::global(addr::kCSMenuMan), popup = menus ? peek::ptr_at(menus + 0x80) : 0;
    return coop::text::menu_open() || (popup && peek::ptr_at(popup + 0xB0)) || settingspage_is_open();
}

Frame frame() {
    Frame f;
    f.now = coop::game::now();
    const uint16_t pad = player_input::pad_buttons();  // (nothing while our page is open or another window is in front)
    f.left = (pad & kPadLeft) || player_input::key(VK_LEFT);
    f.right = (pad & kPadRight) || player_input::key(VK_RIGHT);
    f.go = (pad & kPadA) || player_input::key(VK_RETURN);
    f.back = (pad & kPadB) || player_input::key(VK_ESCAPE);
    f.other = (pad & (kPadUp | kPadDown)) || player_input::key(VK_UP) || player_input::key(VK_DOWN);
    Real game;
    game.alone_too = g_view_alone;
    f.no = refusal(game.situation());
    f.menu = menu_open();
    f.hits = hits();
    f.torn = g_hold.torn();
    Place at;
    if (coop::game::own_place(&at) && at.map == g_stood.map) {
        const float way[3] = {at.pos[0] - g_stood.pos[0], at.pos[1] - g_stood.pos[1], at.pos[2] - g_stood.pos[2]};
        f.walked = length(way);
    } else {
        f.walked = 1e9f;  // (another block)
    }
    if (f.no == No::None) f.mates = mates();
    return f;
}
void open_view(bool alone_too) {
    if (!g_ticks) return;
    g_view_alone = alone_too;
    coop::game::own_place(&g_stood);
    const Frame f = frame();
    if (g_view.open(f)) return;
    LOG_INFO("[coop] Knell: the view does not open: %s", g_view.is_open()  ? "it is open"
                                                         : f.no != No::None ? no_name(f.no)
                                                         : f.menu           ? "a menu or the map is open"
                                                                            : "there is nobody to go to");
}

// ---------------------------------------------------------------- the question to their game, and theirs to ours
#pragma pack(push, 1)
struct KnellMsg {
    proto::Header h;
    uint8_t kind;     // kAsk, kAnswer, kHeld, kFree
    uint32_t number;  // the question's, and the same in its answer
    uint8_t word;     // Word, in an answer
    proto::Place at;  // ... and with Come: where they stand
};
#pragma pack(pop)
static_assert(sizeof(KnellMsg) == 5 + 1 + 4 + 1 + 20, "KnellMsg");
constexpr uint8_t kAsk = 0, kAnswer = 1;
// We stand held in the ring (to everybody, each second), and it is over. The rest of the message is 0. An older version
// passes them over, as it does with every kind but the two above: it sees us ring and stand up.
constexpr uint8_t kHeld = 2, kFree = 3;
void say_held(bool on) {
    KnellMsg m = {{proto::kMagic, proto::kKnell}, on ? kHeld : kFree, 0, 0, {}};
    coop::session::send(0, &m, sizeof(m));
    g_say_at = coop::game::now() + kSay;
}

// What our game says to whoever wants to come to us. `alone_too`: to ourselves, without a session.
KnellMsg our_answer(uint32_t number, bool alone_too) {
    Side s;
    s.stays = alone_too || coop::deaths::staying();
    s.standing = coop::game::standing() && !coop::game::on_trip();
    const teamlogic::Status& own = coop::team::logic().own();
    s.down = peek::health(peek::player(), 0) <= 0 || (coop::team::logic().active() && teamlogic::down(own.phase));
    s.boss_fight = own.fight.with_boss() || coop::game::persons_world();
    s.off_ground = s.standing && ground::off_ground();
    Place at;
    if (!coop::game::own_place(&at)) s.standing = false;
    KnellMsg m = {{proto::kMagic, proto::kKnell}, kAnswer, number, static_cast<uint8_t>(word(s)), {}};
    m.at.map = at.map;
    std::copy(std::begin(at.pos), std::end(at.pos), m.at.pos);
    m.at.angle = at.angle;
    return m;
}

Place g_mark;               // the test command's
uint32_t g_ask_ourselves = 0;  // a stand-in or a summon sign has been chosen: our own game answers this question in the next frame

struct Trip {
    bool alone_too = false;
    double chosen_at = 0;
    bool to_a_sign = false;
    mutable bool thrown = false;

    No situation() const { return refusal(real().situation()); }
    No body() const { return refusal(real().body()); }
    bool here(Id who) const {
        if (stand_in(who)) return true;
        if (signs::is_sign(who)) return signs::find(who) != nullptr;
        const std::vector<coop::session::PeerInfo> all = coop::session::peers();
        const coop::session::PeerInfo* const p = peer(all, who);
        return p && p->arrived && !p->invader && !coop::session::on_the_way_out(who);
    }
    void ask(Id who, uint32_t number) const {
        if (!signs::is_sign(who)) LOG_INFO("[coop] Knell: question %u to %s: may we come", number, name_for_log(who).c_str());
        if (stand_in(who) || signs::is_sign(who)) {
            g_ask_ourselves = number;
            return;
        }
        const KnellMsg m = {{proto::kMagic, proto::kKnell}, kAsk, number, 0, {}};
        coop::session::send(who, &m, sizeof(m));
    }
    No road(const Place& to) const { return plan(real(), to).no; }
    // The game's own reaction to a hit from below, without the hit: no health, no stamina, and no fall is counted before its second
    // 1.0. The others see it by the game's own sync. A rider keeps the saddle.
    bool launch() const {
        const uintptr_t chr = peek::player();
        const bool rides = ground::mounted(chr);
        let_go("the bell throws us up");
        thrown = !rides && fire(kLaunch);
        LOG_INFO("[coop] Knell: %s", thrown ? "the bell throws us up" : rides ? "we ride: the bell throws nobody up" : "NO LAUNCH");
        return thrown;
    }
    float risen() const { return coop::behavior::second_of(peek::player(), kLaunchFrom, kLaunchTo); }
    Went go(const Place& to) const {
        if (thrown) LOG_INFO("[coop] Knell: %.2f s after the choice, second %.2f of the launch", coop::game::now() - chosen_at, risen());
        return take_us(to, Way::Best, alone_too, to_a_sign, thrown);
    }
    // Where the player cannot see the reason, a line says it.
    void lost(Id who, Lost why, Word theirs, No ours) const {
        static const char* const kWhy[] = {"no: ", "something is in our way: ", to_a_sign ? "it is gone" : "they have left", "no answer in time",
                                           "the game did not begin the load"};
        LOG_INFO("[coop] Knell: we do not go to %s, %.1f s after the choice: %s%s", name_for_log(who).c_str(), coop::game::now() - chosen_at,
                 kWhy[static_cast<int>(why)], why == Lost::TheirNo ? word_name(theirs) : why == Lost::Ours ? no_name(ours) : "");
        if (ours == No::NoSession || ours == No::NotHere || ours == No::Down) return;
        if (to_a_sign && ours != No::Invader) {
            return coop::text::show(why == Lost::Gone            ? tr(L"The summon sign is gone")
                                    : theirs == Word::BossFight ? tr(L"A boss fight is going on there: you cannot go there now")
                                    : ours == No::NoGround      ? tr(L"The Death Knell cannot find the summon sign")
                                                                : tr(L"The Death Knell falls silent"));
        }
        coop::text::show(ours == No::Invader         ? tr(L"Not while an invader is in your world")
                         : theirs == Word::BossFight ? tr(L"In a boss fight: you cannot go to them now")
                         : theirs == Word::Loading ? tr(L"Loading: you cannot go to them now")
                         : theirs == Word::Fallen  ? tr(L"Fallen: you cannot go to them now")
                                                   : tr(L"The Death Knell falls silent"));
    }

private:
    Real real() const {
        Real r;
        r.alone_too = alone_too;
        r.to_a_sign = to_a_sign;
        r.thrown = thrown;
        return r;
    }
};
Trip g_trip;
Errand<Trip, Place> g_errand(g_trip);
long g_trip_hits = 0;

void take_answer(uint64_t from, const KnellMsg& m) {
    Place at;
    at.map = m.at.map;
    std::copy(std::begin(m.at.pos), std::end(m.at.pos), at.pos);
    at.angle = m.at.angle;
    const Word theirs = m.word < kWords ? static_cast<Word>(m.word) : Word::Leaves;
    LOG_INFO("[coop] Knell: %s's answer to question %u: %s", name_for_log(from).c_str(), m.number, word_name(theirs));
    if (!g_errand.answer(from, m.number, theirs, at, coop::game::now())) LOG_INFO("[coop] Knell: nobody waits for it any more");
}
void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    KnellMsg m;
    if (type != proto::kKnell || size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    if (m.kind == kAnswer) return take_answer(from, m);
    if (m.kind == kHeld || m.kind == kFree) return g_others.told(from, m.kind == kHeld, coop::game::now());
    if (m.kind != kAsk) return;
    const KnellMsg answer = our_answer(m.number, false);
    LOG_INFO("[coop] Knell: %s asks to come to us (question %u): %s", name_for_log(from).c_str(), m.number,
             word_name(static_cast<Word>(answer.word)));
    coop::session::send(from, &answer, sizeof(answer));
    if (static_cast<Word>(answer.word) == Word::Come) coop::session::comes_to_us(from);
}
void errand_tick() {
    if (!g_errand.who()) return;
    g_errand.tick(coop::game::now(), hits() != g_trip_hits || g_hold.torn() || menu_open());
    if (const uint32_t number = std::exchange(g_ask_ourselves, 0)) {
        if (const signs::Sign* const s = signs::find(g_errand.who())) {
            // Its place is known, and no other game has to be asked.
            g_errand.answer(g_errand.who(), number, signs::closed(*s) ? Word::BossFight : Word::Come, s->at, coop::game::now());
            return;
        }
        KnellMsg m = our_answer(number, true);
        m.at.map = g_mark.map;
        std::copy(std::begin(g_mark.pos), std::end(g_mark.pos), m.at.pos);
        m.at.angle = g_mark.angle;
        take_answer(g_errand.who(), m);
    }
}

void view_tick() {
    if (g_view.idle()) return;
    g_view.tick(frame());
    if (const Id who = g_view.take_chosen()) {
        g_trip.alone_too = g_view_alone;
        g_trip.to_a_sign = signs::is_sign(who);
        g_trip.chosen_at = coop::game::now();
        g_trip.thrown = false;
        g_trip_hits = hits();
        g_errand.begin(who, g_trip.chosen_at);
    }
}

// Ours, from the ring to the launch or the end of view and question; and those of the others who have said so.
void hold_tick() {
    const double now = coop::game::now();
    if (g_others.any()) {
        g_others.each(now, [now](Id who) {
            const uintptr_t chr = coop::game::player_of(who);
            if (chr && !ground::mounted(chr) && ring_of(chr) >= kStill) g_still.keep(chr, now);
        });
    }
    const bool wanted = g_can_hold && (g_view.is_open() || g_errand.who());
    if (!wanted && !g_hold.on()) {
        g_hold.tick(now, false, {});
        return;
    }
    Stance s;
    s.chr = peek::player();
    s.mounted = s.chr && ground::mounted(s.chr);
    s.ring = s.chr ? ring_of(s.chr) : -1;
    const bool was = g_hold.on();
    const double since = g_hold.since();
    if (g_hold.tick(now, wanted, s)) {
        g_still.keep(s.chr, now);
        if (!was) {
            LOG_INFO("[coop] Knell: held in the ring, second %.2f", s.ring);
            coop::game::own_place(&g_stood);
        }
        if (!was || now >= g_say_at) say_held(true);
        return;
    }
    if (!was) return;
    g_still.free(s.chr);
    say_held(false);
    // What was pressed meanwhile does not come now (the ring takes a press ahead, and would do it as it ends).
    const uintptr_t presses = coop::behavior::module_of(s.chr, 0x80);
    if (presses && !g_hold.torn()) coop::at<void __fastcall(uintptr_t)>(addr::kResetInput)(presses);
    LOG_INFO("[coop] Knell: let go after %.1f s in the ring: %s", now - since,
             !wanted ? "the view and the question are over" : g_hold.torn() ? "something else has our character" : "that is long enough");
}

}  // namespace

bool fighting() { return in_combat(); }
bool road_is_open() { return coop::rules::together() && road(Real{}.situation()); }
bool menu_is_open() { return menu_open(); }

bool can_use() {
    if (!g_arrival.idle()) return false;  // (one price after the other)
    Real game;
    game.alone_too = !g_stand_ins.empty();
    if (refusal(game.situation()) != No::None) return false;
    if (!g_stand_ins.empty() || !signs::others().empty()) return true;
    const std::vector<coop::session::PeerInfo> all = coop::session::peers();
    return std::any_of(all.begin(), all.end(), [](const coop::session::PeerInfo& p) { return p.arrived && !p.invader; });
}
void use() {
    if (!can_use()) return;
    open_view(!g_stand_ins.empty() && !coop::rules::together());
}
bool view_is_open() { return g_view.is_open(); }

bool install() {
    g_ticks = true;
    make_mask();
    coop_set_input_mask(&input_mask);
    g_hit = coop::at<void __fastcall(uintptr_t, uintptr_t, uintptr_t)>(addr::kPlayerHit);
    g_hit_known = coop::swap_pointer(addr::kPlayerDamageVtable + 7 * 8, addr::kPlayerHit, reinterpret_cast<const void*>(&hk_hit));
    coop::session::Part part;
    part.name = "Death Knell";
    part.first = part.last = proto::kKnell;
    part.message = &on_message;
    part.before_trip = [] { g_errand.over(No::NotHere); };
    part.load_ended = part.before_trip;  // (the game's own loads are not always asked for through us)
    part.going_home = [] {
        g_errand.over(No::NoSession);
        g_others.clear();
    };
    part.end = part.going_home;
    coop::session::add_part(part);
    if (!coop::rules::redirect(addr::kAskGlow, addr::kGlowOf, reinterpret_cast<const void*>(&hk_glow))) {
        LOG_ERROR("[coop] Knell: who arrives in their own body does so without a light");
    }
    g_can_hold = coop::rules::redirect(addr::kGraphStandsCall, addr::kGraphStands, reinterpret_cast<const void*>(&hk_stands));
    if (!g_can_hold) LOG_ERROR("[coop] Knell: nobody is held in the ring while the view is open");
    if (!g_hit_known) LOG_ERROR("[coop] Knell: hits are not known (%s): any loss of health ends the view", coop::last_error());
    return true;
}
void tick() {
    look_after();
    g_arrival.tick(coop::game::now());  // (before the errand: a motion comes the frame after the warp, as in the scripts)
    errand_tick();
    view_tick();
    hold_tick();
}
bool on_the_way() { return !g_arrival.idle(); }

bool carry(const Place& to, bool load, bool* loads) {
    Carried game;
    game.alone_too = true;  // (the item is not asked)
    const Went w = go(game, to, load ? Way::Load : Way::Best);
    if (!w.began) {
        LOG_INFO("[coop] Knell: the co-op cannot set us down there now: %s", w.no == No::None ? "the game did not begin the load" : no_name(w.no));
        return false;
    }
    *loads = w.way == Way::Load;
    g_check = Check{true, false, w.way, to, coop::game::now()};
    if (!*loads) coop::team::set_down();
    return true;
}
void set_soul_level_price(bool) {}

#if FPSU_DIAGNOSTICS
bool command(const std::vector<std::string>& w) {
    if (signs::command(w)) return true;
    Place& mark = g_mark;
    const std::string what = w.size() > 1 ? w[1] : "", how = w.size() > 2 ? w[2] : "";
    if (what == "mark" && w.size() == 2) {
        if (coop::game::own_place(&mark)) {
            LOG_INFO("[cmd] knell: marked %s at %.1f, %.1f, %.1f, angle %.2f", coop::game::map_name(mark.map).c_str(), mark.pos[0],
                     mark.pos[1], mark.pos[2], mark.angle);
        } else {
            LOG_INFO("[cmd] knell: we stand nowhere");
        }
        return true;
    }
    if (what == "go" && w.size() <= 3 && (how.empty() || how == "place" || how == "load")) {
        take_us(mark, how == "place" ? Way::InPlace : how == "load" ? Way::Load : Way::Best, true, false);
        return true;
    }
    if (what == "arrive" && w.size() <= 3) {
        const int motion = how.empty() ? any_motion() : std::atoi(how.c_str());
        if (!appearing(motion)) return false;
        g_arrival.begin(false, motion, coop::game::now());
        return true;
    }
    if (what == "price" && w.size() == 2) {
        pay();
        return true;
    }
    if (what == "stagger" && w.size() == 3) {
        const bool fired = fire(coop::text::widen(how).c_str());
        LOG_INFO("[cmd] knell: %s %s", how.c_str(), fired ? "fired" : "NOT FIRED");
        return true;
    }
    if (what == "view" && w.size() == 2) {
        open_view(!coop::rules::together());
        return true;
    }
    if (what == "mates" && w.size() == 3) {
        g_view.close(End::Nobody);  // (the camera may be on one of the old ones)
        g_stand_ins = coop::spectate::nearest(static_cast<size_t>(std::clamp(std::atoi(how.c_str()), 0, 8)));
        LOG_INFO("[cmd] knell: %zu characters stand in for teammates", g_stand_ins.size());
        return true;
    }
    if (!what.empty()) return false;
    Real game;
    const No session = refusal(game.situation());
    game.alone_too = true;
    const Situation s = game.situation();
    LOG_INFO("[cmd] knell: %s%s; combat %s, boss fight %s, an invader near %s", no_name(refusal(s)),
             session == No::NoSession ? " (but there is no session)" : "", s.combat ? "yes" : "no", s.boss_fight ? "yes" : "no",
             s.invaded ? "yes" : "no");
    if (!s.standing || !game.is_place(mark)) {
        LOG_INFO("[cmd] knell: %s", s.standing ? "no place is marked (`knell mark`)" : "no way is looked for now");
        return true;
    }
    if (const No now = refusal(game.body()); now != No::None) LOG_INFO("[cmd] knell: right now: %s", no_name(now));
    const Ground g = game.ground(mark);
    LOG_INFO("[cmd] knell: marked %s at %.1f, %.1f, %.1f: block %s, %s%s", coop::game::map_name(mark.map).c_str(), mark.pos[0], mark.pos[1],
             mark.pos[2], ground::loaded(mark.map) ? "loaded" : "not loaded", g.known ? "ground there, in place" : "no ground known, a load",
             g.mounted ? " (we ride: a load)" : "");
    return true;
}
#else
bool command(const std::vector<std::string>&) { return false; }
#endif

}  // namespace coop::knell
