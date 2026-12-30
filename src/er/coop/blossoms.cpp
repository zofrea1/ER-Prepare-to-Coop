// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "blossoms.h"

#include "../addr.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "hook.h"
#include "items.h"
#include "lang.h"
#include "log.h"
#include "peek.h"
#include "rests.h"
#include "session.h"
#include "team.h"
#include "text.h"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace coop::blossoms {
namespace {

using coop::teamlogic::Phase;
using coop::teamlogic::Reload;

std::atomic<bool> g_pays{true};
bool g_alone = false;  // `blossom alone 1`
Rule g_rule;
int g_held = 0;
double g_count_at = 0;

// ---------------------------------------------------------------- the effect
constexpr int32_t kEffect = 500135;    // a tenth of the most health less, without an end; for whoever used the Phantom Great Rune
constexpr size_t kRowSize = 0x390;     // SP_EFFECT_PARAM_ST
constexpr size_t kPicture = 0x00, kSeconds = 0x08, kHealthRate = 0x10, kStateInfo = 0x156, kMarks = 0x162;
constexpr uint8_t kHealthStays = 0x02;  // bCurrHPIndependeMaxHP: the health does not rise with the most health
// [chr+178h] CS::SpecialEffect: +8 the first of its effects: {row*, i32 its number, ... +30h the next, +44h seconds left, 0: it ends}
constexpr uintptr_t kEffects = 0x178, kFirst = 0x08, kNumber = 0x08, kNext = 0x30, kLeft = 0x44;

alignas(16) uint8_t g_rows[kMost + 1][kRowSize];  // for none (nothing less, no picture) to five
int g_built = 0;                                  // 1: they are, -1: the game's row is not the one we know

bool rows() {
    if (g_built) return g_built > 0;
    struct {
        uintptr_t at = 0;
        int32_t id = -1;
        uint32_t found = 0;
    } row;
    coop::at<void __fastcall(void*, int32_t)>(addr::kEffectRow)(&row, kEffect);
    uint8_t game[kRowSize];
    float less = 0, seconds = 0;
    uint16_t state = 1;
    const bool read = row.at && coop::read(row.at, game, sizeof(game));
    if (read) {
        std::memcpy(&less, game + kHealthRate, 4);
        std::memcpy(&seconds, game + kSeconds, 4);
        std::memcpy(&state, game + kStateInfo, 2);
    }
    g_built = read && less > 0.85f && less < 0.95f && seconds < 0 && state == 0 ? 1 : -1;
    if (g_built < 0) {
        LOG_ERROR("[coop] Blossoms: the game's effect %d is not the one we know (x%.2f, %.0f s, %u): Crimson Blossoms cost no health",
                  kEffect, less, seconds, state);
        return false;
    }
    for (int n = 0; n <= kMost; ++n) {
        std::memcpy(g_rows[n], game, kRowSize);
        const float of = rate(n);
        std::memcpy(g_rows[n] + kHealthRate, &of, 4);
        g_rows[n][kMarks] &= static_cast<uint8_t>(~kHealthStays);
    }
    const int32_t none = -1;
    std::memcpy(g_rows[0] + kPicture, &none, 4);
    return true;
}
uintptr_t row_for(int held) { return reinterpret_cast<uintptr_t>(g_rows[held]); }
int held_by(uintptr_t row) {  // -1: not one of ours
    const uintptr_t first = row_for(0);
    return row >= first && row < first + sizeof(g_rows) ? static_cast<int>((row - first) / kRowSize) : -1;
}

struct Node {
    uintptr_t at = 0, row = 0;
};
// Ours, or one that the game has made of its own row after a load.
Node find(uintptr_t chr) {
    const uintptr_t effects = peek::ptr_at(chr + kEffects);
    uintptr_t node = effects ? peek::ptr_at(effects + kFirst) : 0;
    for (int i = 0; node && i < 512; ++i, node = peek::ptr_at(node + kNext)) {
        if (peek::value<int32_t>(node + kNumber, -1) == kEffect && peek::value<uint32_t>(node + kLeft, 0) != 0) {
            return {node, peek::ptr_at(node)};
        }
    }
    return {};
}
// `grow`: the health rises with the most health, by as much (the game's own sum).
void count_health(uintptr_t chr, bool grow) {
    const uintptr_t modules = peek::ptr_at(chr + 0x190), data = modules ? peek::ptr_at(modules) : 0;
    if (data) coop::at<void __fastcall(uintptr_t, bool)>(addr::kCountHealth)(data, grow);
}

// The effect follows the number in the bag: after a load as well, which ends every effect or gives it the game's own row.
void follow(uintptr_t me, int held) {
    Node n = find(me);
    const int now = n.at ? held_by(n.row) : 0;
    if (held == 0 ? now <= 0 : now == held) return;  // (with none in the bag, an effect of the game's own is the game's)
    if (!rows()) return;
    const int health = peek::health(me, 0), most = peek::max_health(me, 0);
    if (!n.at) {
        coop::at<void __fastcall(uintptr_t, int, bool)>(addr::kAddEffect)(me, kEffect, true);
        n = find(me);
        static bool said = false;
        if (!n.at && !said) {
            said = true;
            LOG_ERROR("[coop] Blossoms: our character did not take effect %d: they cost no health", kEffect);
        }
        if (!n.at) return;
    }
    const uintptr_t row = row_for(held);
    coop::write(n.at, &row, sizeof(row));
    count_health(me, held < now);
    if (held == 0) {
        const uint32_t ends = 0;
        coop::write(n.at + kLeft, &ends, sizeof(ends));
    }
    LOG_INFO("[coop] Blossoms: %d held: our most health is x%.1f: %d of %d, before %d of %d", held, rate(held), peek::health(me, 0),
             peek::max_health(me, 0), health, most);
}

// ---------------------------------------------------------------- the bag
bool ours() {
    const bool yes = items::is_ours(items::kBlossom);
    static bool said = false;
    if (!yes && !said) {
        said = true;
        LOG_ERROR("[coop] Blossoms: the game's data has an item of its own with the number %d, or our items are not in: there are no "
                  "Crimson Blossoms",
                  items::kBlossom);
    }
    return yes;
}
void count(double now) {
    g_held = ours() ? (std::min)(items::count(items::kBlossom), kMost) : 0;
    g_count_at = now + 0.25;
}
bool one_more(const char* what) {
    if (!ours()) return false;
    count(coop::game::now());
    if (g_held >= kMost) {
        LOG_INFO("[coop] Blossoms: none for %s: we have %d", what, g_held);
        return false;
    }
    const int before = g_held;
    const bool given = items::give({{items::kBlossom, 1}});
    count(coop::game::now());
    LOG_INFO("[coop] Blossoms: one for %s: %d held%s", what, g_held,
             given && g_held > before ? "" : given ? " (not in the bag yet)" : "; NOT GIVEN: the bag has no room");
    return given;
}
void wither(const char* why) {
    const int gone = ours() ? items::take_all(items::kBlossom) : 0;
    count(coop::game::now());
    LOG_INFO("[coop] Blossoms: %d wither: %s", gone, why);
    if (gone > 0) coop::text::show(tr(L"Your Crimson Blossoms have withered"));
}

Seen look(uintptr_t me) {
    const auto& own = coop::team::logic().own();
    Seen s;
    s.now = coop::game::now();
    s.stands = me && coop::game::standing() && !coop::game::on_trip() && !coop::game::quit_asked() && !coop::rests::resetting() &&
               peek::health(me, 0) > 0;
    s.session = (coop::session::in_session() && !coop::session::invader()) || g_alone;
    if (coop::team::logic().active()) {
        s.stands = s.stands && own.phase == Phase::Standing;
        s.falls = own.falls;
        s.kept = own.went == Reload::Keep;
        s.anew = own.went == Reload::Over || coop::team::logic().all_fell();
        s.at_sign = own.fight.sign != 0 || coop::game::persons_world();
    }
    s.pays = g_pays;
    s.held = g_held;
    return s;
}

}  // namespace

void set_pays(bool on) { g_pays = on; }
void boss_beaten() { g_rule.boss_beaten(); }
void world_put_back() { g_rule.world_put_back(); }

void tick() {
    const uintptr_t me = coop::game::in_game() ? peek::player() : 0;
    if (me && coop::game::now() >= g_count_at) count(coop::game::now());
    const Seen s = look(me);
    switch (g_rule.tick(s)) {
        case Does::Nothing: break;
        case Does::Give:
            if (one_more("our death")) coop::text::show(tr(L"Crimson Blossom received: maximum HP lowered until anyone rests"));
            break;
        case Does::Wither: wither(!s.session ? "there is no session" : s.anew ? "the world starts over, or the whole team has fallen" : "the world was put back"); break;
    }
    if (s.stands) follow(me, g_held);
}

bool price() { return !coop::session::invader() && one_more("the Death Knell"); }

#if FPSU_DIAGNOSTICS
bool command(const std::vector<std::string>& w) {
    const uintptr_t me = peek::player();
    if (w.size() == 1) {
        const Node n = me ? find(me) : Node{};
        LOG_INFO("[cmd] blossom: %d held, DeathDebuffs %s; effect %d: %s, x%.2f; health %d of %d", items::count(items::kBlossom),
                 g_pays ? "on" : "off", kEffect, !n.at ? "none" : held_by(n.row) >= 0 ? "ours" : "the game's own",
                 n.at ? peek::value<float>(n.row + kHealthRate, 0) : 1.0f, peek::health(me, -1), peek::max_health(me, -1));
    } else if (w[1] == "give" && w.size() == 2) {
        one_more("a command");
    } else if (w[1] == "wither" && w.size() == 2) {
        wither("a command");
    } else if (w[1] == "alone" && w.size() == 3) {
        g_alone = w[2] != "0";
    } else {
        return false;
    }
    return true;
}
#else
bool command(const std::vector<std::string>&) { return false; }
#endif

}  // namespace coop::blossoms
