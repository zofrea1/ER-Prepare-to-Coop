// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "gurranq.h"

#include "flagstore.h"
#include "freelists.h"
#include "game.h"
#include "ground.h"
#include "handout.h"
#include "log.h"
#include "peek.h"
#include "session.h"

#include <algorithm>
#include <iterator>

namespace coop::gurranq {
namespace {

constexpr double kEvery = 0.5;   // seconds between two looks
constexpr double kSettle = 1.0;  // the player stands that long first

double g_next = 0, g_stands_since = -1;
std::wstring g_stopped_for;  // nothing more for this character in this run of the game

class OurGame final : public Game {
public:
    bool his_map_is_loaded() override {
        constexpr uint32_t kBestialSanctum = 60u << 24 | 51u << 16 | 43u << 8;  // m60_51_43_00
        return ground::loaded(ground::tile_now(kBestialSanctum));
    }
    uint32_t journey() override {
        constexpr uintptr_t kJourney = 0x120;  // GameDataMan (B10350 counts it up)
        return peek::value<uint32_t>(peek::global(addr::kGameDataMan) + kJourney, 1);
    }
} g_game;

bool at_home() {
    return !freeplay::lists_are_aside() && !session::active() && flagstore::visiting() == 0 && !game::persons_world() && game::standing();
}

// False: the game has no such flags now.
bool see(Game& game, Seen* s) {
    bool known = true;
    const auto on = [&known](uint32_t flag) {
        bool is = false;
        known = flagstore::get(flag, &is) && known;
        return is;
    };
    const auto number = [&on](uint32_t first) {
        uint32_t n = 0;
        for (uint32_t i = 0; i < kBits; ++i) n |= static_cast<uint32_t>(on(first + i)) << i;
        return n;
    };
    const auto one_of = [&on](uint32_t first, uint32_t last) {
        uint32_t one = 0, how_many = 0;
        for (uint32_t f = first; f <= last; ++f) {
            if (!on(f)) continue;
            one = f;
            ++how_many;
        }
        return how_many == 1 ? one : 0;
    };
    s->given = number(kGiven);
    s->paid = number(kPaid);
    for (size_t i = 0; i < std::size(kMarks); ++i) s->marks |= static_cast<uint32_t>(on(kMarks[i])) << i;
    s->is = one_of(kCalm, kDead);
    s->step = one_of(kFirstStep, kGone);
    s->thanked = on(kThanked);
    s->raging = on(kRaging);
    s->first_journey = game.journey() == 0;
    return known;
}

std::string words(const Seen& s) {
    return "handed over " + std::to_string(s.given) + ", paid for " + std::to_string(s.paid) + " (" + std::to_string(s.is) + ", " +
           std::to_string(s.step) + ")";
}

// Another mod's item lots: then the marks do not say what he has paid.
bool lots_are_the_games() {
    const auto has = [](uint32_t lot, size_t first, size_t last) {
        const std::vector<uint32_t> marks = handout::marks(lot);
        return std::all_of(kMarks + first, kMarks + last, [&marks](uint32_t m) { return std::count(marks.begin(), marks.end(), m) == 1; });
    };
    return has(102300, 0, 4) && has(102310, 4, 9);
}

// False: the game has not taken a flag.
bool write(const Seen& s) {
    bool in = true;
    const auto put = [&in](uint32_t flag, bool on) { in = flagstore::set_healed(flag, on) && in; };
    for (uint32_t i = 0; i < kBits; ++i) {
        put(kGiven + i, (s.given >> i & 1) != 0);
        put(kPaid + i, (s.paid >> i & 1) != 0);
    }
    for (uint32_t f = kFirstStep; f <= kGone; ++f) put(f, f == s.step);
    if (s.is == kCalm) {
        put(kRages, false);
        put(kCalm, true);
    }
    put(kThanked, s.thanked);
    put(kRaging, s.raging);
    return in;
}

}  // namespace

void tick(Game& game) {
    const double now = game::now();
    if (now < g_next) return;
    g_next = now + kEvery;
    if (!at_home() || flagstore::taken(kLooked)) {
        g_stands_since = -1;
        return;
    }
    if (g_stands_since < 0) g_stands_since = now;
    const std::wstring who = game::own_character();
    Seen s, to;
    if (now - g_stands_since < kSettle || who.empty() || who == g_stopped_for || !see(game, &s)) return;
    const Found found = look(s, &to);
    if (found == Found::Healed && !lots_are_the_games()) {
        LOG_INFO("[world] Gurranq: %s: another mod has changed what he gives, so nobody can tell what is right. Nothing changed", words(s).c_str());
    } else if (found == Found::Healed) {
        if (game.his_map_is_loaded()) return;  // once the player is elsewhere
        if (!write(to)) {
            LOG_ERROR("[world] Gurranq: %s should be %s, and the game has NOT taken all of it", words(s).c_str(), words(to).c_str());
            g_stopped_for = who;
            return;
        }
        LOG_INFO("[world] Gurranq: an earlier build took his numbers home the wrong way round: %s. Put right: %s", words(s).c_str(),
                 words(to).c_str());
    } else if (found == Found::Unclear) {
        LOG_INFO("[world] Gurranq: %s, and %u of his rewards are had: no clear answer. Nothing changed", words(s).c_str(), rewards(s.marks));
    } else if (found == Found::Dead) {
        LOG_INFO("[world] Gurranq: %s: he is dead. Nothing changed", words(s).c_str());
    }
    flagstore::mark_taken(kLooked, nullptr);
}

void tick() { tick(g_game); }

void command(const std::vector<std::string>& w) {
    if (w.size() == 2 && w[1] == "again") {
        flagstore::mark_taken(kLooked, nullptr, false);
        g_stopped_for.clear();
        LOG_INFO("[cmd] gurranq: this character is looked at once more, at home and alone");
        return;
    }
    Seen s, to;
    if (!see(g_game, &s)) return LOG_INFO("[cmd] gurranq: his flags cannot be read now");
    const Found f = look(s, &to);
    LOG_INFO("[cmd] gurranq: %s; %u of his rewards are had; %s%s; %s, his map is %sloaded", words(s).c_str(), rewards(s.marks),
             f == Found::Right ? "as it can be" : f == Found::Healed ? "should be " : f == Found::Dead ? "dead" : "no clear answer",
             f == Found::Healed ? words(to).c_str() : "", flagstore::taken(kLooked) ? "looked at already" : "not looked at yet",
             g_game.his_map_is_loaded() ? "" : "not ");
}

}  // namespace coop::gurranq
