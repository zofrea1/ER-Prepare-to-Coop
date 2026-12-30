// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: the summon signs of the Vigil Soapstone in the game and in the session (signs.h). Read in the game's code of
// 2.7.2.0: the picture is made as the game makes the one of a sign that a player has put down (60BB00).
#include "signs.h"

#include "../protocol.h"
#include "bossrooms.h"
#include "deaths.h"
#include "fpsu_buildcfg.h"
#include "ground.h"
#include "invaderside.h"
#include "knell.h"
#include "lang.h"
#include "log.h"
#include "overlay.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "steam.h"
#include "team.h"
#include "text.h"

#include <cmath>
#include <cstring>

namespace coop::signs {

namespace {

namespace proto = coop::protocol;

bool g_mine = false;  // diagnostics: ours counts as another's

uint64_t self() { return coop::steam::self(); }

// ---------------------------------------------------------------- the picture
// RoleParam 1, the Tarnished's Furled Finger: what the others see of such a sign, and what its owner sees of it. Both lie in
// the effects that are always loaded (sfxbnd_commoneffects).
constexpr int kOthersSign = 30001, kOwnSign = 30000;

struct Game {
    bool where(const Place& p, float at[3]) const {
        alignas(16) float to[4] = {};
        if (!ground::loaded(p.map) || !ground::in_world(p, to)) return false;
        std::copy(to, to + 3, at);
        return true;
    }
    uint64_t make(bool own, const float at[3], float angle) const {
        const uintptr_t effects = peek::global(addr::kCSSfx), group = peek::global(addr::kSfxGroup);
        if (!effects || !group) return 0;
        const int effect = own ? kOwnSign : kOthersSign;
        uint64_t made = 0;
        coop::at<uint64_t* __fastcall(uintptr_t, uint64_t*, const int*, uintptr_t)>(addr::kSfxMake)(effects, &made, &effect, group + 0x30);
        if (made) move(made, at, angle);
        return made;
    }
    bool alive(uint64_t& effect) const { return coop::at<bool __fastcall(uint64_t*)>(addr::kSfxAlive)(&effect); }
    void move(uint64_t& effect, const float at[3], float angle) const {
        const float c = std::cos(angle), s = std::sin(angle);
        alignas(16) const float m[16] = {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, at[0], at[1], at[2], 1};
        coop::at<void __fastcall(uint64_t*, const float*)>(addr::kSfxPlace)(&effect, m);
    }
    void end(uint64_t& effect) const {
        coop::at<void __fastcall(uint64_t*)>(addr::kSfxEnd)(&effect);
        coop::at<void __fastcall(uint64_t*)>(addr::kSfxLetGo)(&effect);
    }
};
Game g_game;
Pictures<Game, uint64_t> g_pictures(g_game);

// ---------------------------------------------------------------- the message
#pragma pack(push, 1)
struct SignMsg {
    proto::Header h;
    uint32_t world;   // the session's (Part::begin): what is left of another one is not ours
    uint32_t serial;  // 0: my sign is taken away
    proto::Place at;
    uint32_t region;
    uint32_t grace;
    uint8_t invaded;
};
#pragma pack(pop)
static_assert(sizeof(SignMsg) == 5 + 4 + 4 + 20 + 4 + 4 + 1, "SignMsg");

struct Net {
    uint64_t self() const { return signs::self(); }
    void send(uint64_t to, uint32_t world, const Sign& s) const {
        SignMsg m = {{proto::kMagic, proto::kSign}, world, s.serial, {}, s.region, s.grace, s.invaded};
        m.at.map = s.at.map;
        std::copy(std::begin(s.at.pos), std::end(s.at.pos), m.at.pos);
        m.at.angle = s.at.angle;
        coop::session::send(to, &m, sizeof(m));
    }
};
Net g_net;
Shared<Net> g_shared(g_net);
const Book& book() { return g_shared.book(); }

// Ours to see and to go to: judged anew each time, for a region's answer can change with the world's flags.
bool for_us(const Sign& s) {
    const bool invading = coop::session::invader();
    return offered(s, invading, invading && coop::game::invaders_may_come(s.region));
}

std::string place_for_log(const Place& p) {
    char text[96];
    std::snprintf(text, sizeof(text), "%s at %.1f, %.1f, %.1f", coop::game::map_name(p.map).c_str(), p.pos[0], p.pos[1], p.pos[2]);
    return text;
}
void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    SignMsg m;
    if (type != proto::kSign || size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    Sign s;
    s.serial = m.serial;
    s.at.map = m.at.map;
    std::copy(std::begin(m.at.pos), std::end(m.at.pos), s.at.pos);
    s.at.angle = m.at.angle;
    s.region = m.region;
    s.grace = m.grace;
    s.invaded = m.invaded != 0;
    const bool is_place = s.at.map != 0xFFFFFFFF && std::isfinite(s.at.pos[0]) && std::isfinite(s.at.pos[1]) &&
                          std::isfinite(s.at.pos[2]) && std::isfinite(s.at.angle);
    if (!is_place) s.serial = 0;
    if (!g_shared.heard(from, m.world, s)) return;
    if (s.serial) {
        LOG_INFO("[coop] Signs: %s has left one, number %u, in %s", coop::team::name(from).c_str(), s.serial, place_for_log(s.at).c_str());
    } else {
        LOG_INFO("[coop] Signs: %s has none any more", coop::team::name(from).c_str());
    }
}

bool fallen() {
    return peek::health(peek::player(), 0) <= 0 || (coop::team::logic().active() && teamlogic::down(coop::team::logic().own().phase));
}

// ---------------------------------------------------------------- leaving one
// `spot`: the ground we stand on is asked too (not each frame), and this is where the sign goes.
No refusal_now(bool alone_too, Place* spot) {
    Placing p;
    p.invading = coop::session::invader();
    p.together = alone_too || p.invading || coop::deaths::staying();
    p.standing = coop::game::standing() && !coop::game::on_trip();
    p.down = fallen();
    p.boss_fight = coop::team::logic().own().fight.with_boss();
    p.elsewhere = coop::game::persons_world() || coop::game::sign_begins();
    if (p.standing && spot) {
        alignas(16) float here[4] = {}, hit[4] = {};
        p.off_ground = ground::off_ground();
        // (What the Knell asks for before it sets somebody down there.)
        p.floor = ground::stands_where_a_sign_may_lie() && coop::game::own_place(spot) && ground::in_world(*spot, here) &&
                  ground::under(here, hit);
        if (p.floor) {
            // A rider's place is the saddle's.
            alignas(16) float feet[4] = {here[0], here[1], here[2], 1.0f};
            if (const uintptr_t horse = ground::mount_of(peek::player())) {
                coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(horse, feet);
            }
            const Footing on = footing(here[1], feet[1], hit[1]);
            if (!on.stands && !p.off_ground) LOG_INFO("[coop] Signs: we are %.2f m above the floor", feet[1] - hit[1]);
            p.off_ground |= !on.stands;
            spot->pos[1] += on.down;
        }
    }
    return refusal(p);
}
void leave_one(bool alone_too) {
    Sign s;
    const No no = refusal_now(alone_too, &s.at);
    if (no != No::None) {
        LOG_INFO("[coop] Signs: none is left here: %s", no_name(no));
        if (no == No::OffGround || no == No::Floor) coop::text::show(tr(L"A summon sign cannot be placed here"));
        return;
    }
    s.at.map = ground::tile_now(s.at.map);
    s.region = coop::game::own_region();
    s.invaded = coop::game::invaders_may_come();
    s.grace = coop::game::last_grace();
    const bool had = book().of(self()) != nullptr;
    s = g_shared.leave(s);
    LOG_INFO("[coop] Signs: ours is left, number %u%s, in %s, region %u%s", s.serial, had ? " (in place of the last)" : "",
             place_for_log(s.at).c_str(), s.region, s.invaded ? "" : ", where no invader comes");
    coop::text::show(tr(L"Summon sign placed: the others' Death Knell can bring them here"));
}

// Whoever has a sign in a place that the world has lost takes it away: the ground may be another, and a load would go to nothing.
void see_our_place() {
    const Sign* const s = book().of(self());
    if (!s) return;
    constexpr uint32_t kTreeHasBurned = 118;
    const uintptr_t flags = peek::global(addr::kCSEventFlagMan);
    using IsOn = bool __fastcall(uintptr_t, const uint32_t*, const void*);
    const void* const name[2] = {};
    const bool burned = flags && coop::at<IsOn>(addr::kIsEventFlag)(flags, &kTreeHasBurned, name);
    const uint32_t tile = ground::tile_now(s->at.map);
    if (!place_is_gone(s->at, tile, burned)) return;
    LOG_INFO("[coop] Signs: %s has changed, and our sign there is gone", coop::game::map_name(s->at.map).c_str());
    g_shared.take_away();
}

// ---------------------------------------------------------------- the name of a sign beside us
// The game names the player of a sign in the line that it shows whoever stands at one. This is the same line, without a button.
constexpr float kNamed = 2.5f, kNamedHeight = 2.0f;

std::wstring name_beside_us() {
    if (!coop::game::standing() || coop::game::on_trip() || coop::knell::menu_is_open()) return {};
    const uintptr_t me = peek::player();
    if (!me || !peek::ptr_at(me + 0x58)) return {};
    alignas(16) float here[4] = {};
    coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(me, here);
    const Sign* best = nullptr;
    float nearest = kNamed;
    for (const Sign& s : book().all()) {
        float at[3];
        // (An invader's pictures are of those that are for them.)
        if ((s.owner == self() && !g_mine) || !g_pictures.shows(id_of(s)) || !g_game.where(s.at, at)) continue;
        const float metres = std::hypot(at[0] - here[0], at[2] - here[2]);
        if (metres > nearest || std::fabs(at[1] - here[1]) > kNamedHeight) continue;
        nearest = metres;
        best = &s;
    }
    const LangPage own_text;  // the overlay draws with a font of its own: the INI's Language (lang.h)
    return best ? name(*best) + tr(L"'s summon sign") : L"";
}

}  // namespace

bool can_leave() { return !greys(refusal_now(false, nullptr)); }
void leave() { leave_one(false); }

std::vector<Sign> others() {
    std::vector<Sign> theirs;
    for (const Sign& s : book().all()) {
        if ((s.owner != self() || g_mine) && for_us(s)) theirs.push_back(s);
    }
    return theirs;
}
const Sign* find(uint64_t id) {
    const Sign* const s = book().find(id);
    return s && for_us(*s) ? s : nullptr;
}
std::wstring name(const Sign& s) {
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.id == s.owner) return p.char_name.empty() ? coop::text::widen(p.name) : p.char_name;
    }
    return coop::game::own_name();  // (only ours has nobody there: a test)
}
std::string name_for_log(const Sign& s) {
    return (s.owner == self() ? "our own" : coop::team::name(s.owner) + "'s") + " summon sign " + std::to_string(s.serial);
}
bool closed(const Sign& s) {
    const auto fought = [&s](uint32_t region, const Place& at) {
        Fighter f;
        f.region = region;
        f.same_map = at.map == s.at.map;
        f.metres = at.map == 0xFFFFFFFF ? -1
                   : f.same_map ? std::hypot(at.pos[0] - s.at.pos[0], at.pos[1] - s.at.pos[1], at.pos[2] - s.at.pos[2])
                                : coop::game::metres(at, s.at);
        return fought_at(s, f);
    };
    Place at;
    if (bossrooms::in_a_hall(coop::team::logic().own().fight) && coop::game::own_place(&at) && fought(coop::game::own_region(), at)) return true;
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        // (Who is in the world of one of the story's people fights there, not here.)
        if (p.invader || !p.arrived || p.elsewhere) continue;
        // An invader's game is told which players fight a boss, not which boss it is.
        const teamlogic::Status* const status = coop::team::logic().status(p.id);
        if (coop::session::invader() ? !p.boss_fight : !status || !bossrooms::in_a_hall(status->fight)) continue;
        at.map = static_cast<uint32_t>(p.map);
        std::copy(std::begin(p.pos), std::end(p.pos), at.pos);
        if (fought(p.region, at)) return true;
    }
    return false;
}

bool install() {
    coop::session::Part part;
    part.name = "Summon signs";
    part.first = part.last = proto::kSign;
    part.invaders = true;  // (they see the co-op players' signs, and what they send is heard by nobody)
    part.begin = [](coop::session::Role, uint32_t world) { g_shared.begin(world); };
    part.arrived = [](uint64_t id) { g_shared.arrived(id); };
    part.message = &on_message;
    part.left = [](uint64_t id) {
        if (g_shared.left(id)) LOG_INFO("[coop] Signs: %s has left, and the sign is gone", coop::team::name(id).c_str());
    };
    part.end = [] {
        if (!book().all().empty()) LOG_INFO("[coop] Signs: the session is over, all %zu are gone", book().all().size());
        g_shared.end();
    };
    coop::session::add_part(part);
    return true;
}

void tick(bool view_open) {
    const bool here = coop::game::standing() && !coop::game::on_trip() && !coop::game::persons_world() && !coop::game::sign_begins();
    const double now = coop::game::now();
    const size_t before = g_pictures.many();
    if (here) see_our_place();
    std::vector<Sign> to_draw;
    for (const Sign& s : book().all()) {
        if (for_us(s)) to_draw.push_back(s);
    }
    g_pictures.tick(to_draw, self(), g_mine, here, now);
    if (g_pictures.many() != before) LOG_INFO("[coop] Signs: %zu of %zu are drawn here", g_pictures.many(), book().all().size());

    static NameLine line;
    static double next = 0;
    const bool notice = coop::text::line_up();
    if (!view_open && !(notice && line.on()) && (now < next || (book().all().empty() && !line.on()))) return;
    next = view_open ? 0 : now + 0.1;
    const std::wstring name = view_open || fallen() || notice ? std::wstring() : name_beside_us();
    switch (line.tick(view_open, fallen(), !name.empty(), notice)) {
        case NameLine::Do::Show: coop::overlay::set_prompt({name}); break;
        case NameLine::Do::Empty: coop::overlay::set_prompt({}); break;
        case NameLine::Do::Nothing: break;
    }
}

#if FPSU_DIAGNOSTICS
bool command(const std::vector<std::string>& w) {
    const std::string what = w.size() > 1 ? w[1] : "", how = w.size() > 2 ? w[2] : "";
    if (what == "sign" && w.size() == 2) {
        leave_one(!coop::rules::together());
        return true;
    }
    if (what == "sign" && w.size() == 3 && how == "take") {
        const bool had = g_shared.take_away();
        LOG_INFO("[cmd] knell: %s", had ? "our sign is taken away" : "we have no sign");
        return true;
    }
    if (what == "sign" && w.size() == 4 && how == "mine") {
        g_mine = w[3] == "1";
        LOG_INFO("[cmd] knell: our sign is %s", g_mine ? "another player's for our own game" : "ours again");
        return true;
    }
    if (what != "signs" || w.size() != 2) return false;
    const uintptr_t chr = peek::player(), horse = chr ? ground::mount_of(chr) : 0, floor_of = horse ? horse : chr;
    Place spot;
    LOG_INFO("[cmd] knell: %zu signs, %zu drawn; one may be left here: %s (floor: byte 2E7h %02X, byte 1C7h %02X; region %u, %s)",
             book().all().size(), g_pictures.many(), no_name(refusal_now(!coop::rules::together(), &spot)), peek::value<uint8_t>(floor_of + 0x2E7, 0),
             peek::value<uint8_t>(floor_of + 0x1C7, 0), coop::game::own_region(),
             coop::game::invaders_may_come() ? "invaders may come" : "no invaders");
    for (const Sign& s : book().all()) {
        float at[3];
        LOG_INFO("[cmd] knell: %s in %s, grace %u, region %u%s: %s, %s", name_for_log(s).c_str(), place_for_log(s.at).c_str(), s.grace,
                 s.region, s.invaded ? "" : " (no invaders)",
                 g_pictures.shows(id_of(s)) ? "drawn" : g_game.where(s.at, at) ? "NOT DRAWN" : "its block is not loaded",
                 closed(s) ? "closed: a boss is fought there" : "open");
    }
    return true;
}
#else
bool command(const std::vector<std::string>&) { return false; }
#endif

}  // namespace coop::signs
