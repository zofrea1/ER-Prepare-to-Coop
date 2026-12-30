// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "fightstart.h"

#include <algorithm>
#include <iterator>

namespace coop::fightstart {

using teamlogic::Boss;
using teamlogic::Fight;

namespace {

#include "fightstarts.inc"

constexpr double kLooks = 0.25;

void add(Fight* f, const Boss& boss) {
    for (const Boss& b : f->boss) {
        if (b.same(boss)) return;
    }
    for (Boss& b : f->boss) {
        if (b.name != -1) continue;
        b = boss;
        return;
    }
}
bool shows(const Fight& bars, const Boss& boss) {
    return std::any_of(std::begin(bars.boss), std::end(bars.boss), [&](const Boss& b) { return b.same(boss); });
}
bool begins(const Start& s, uint32_t event, uint32_t line) {
    return s.event == event && line && std::count(std::begin(s.line), std::end(s.line), line) != 0;
}
bool has(const Start& s, int32_t bar) {
    return std::any_of(std::begin(s.boss), std::end(s.boss), [bar](const auto& one) { return one.chr && one.bar == bar; });
}
// Is this the bar of a later form of the same fight?
bool later(const Start& s, int32_t bar) {
    if (bar == -1 || has(s, bar)) return false;
    return std::any_of(&s + 1, std::end(kStarts), [&](const Start& next) { return next.won == s.won && has(next, bar); });
}
int32_t later_up(const Start& s, const Fight& bars) {
    for (const Boss& b : bars.boss) {
        if (later(s, b.name)) return b.name;
    }
    return -1;
}
bool deep(uint32_t won) {
    return std::any_of(std::begin(kStarts), std::end(kStarts), [won](const Start& s) { return s.won == won && s.deep; });
}

}  // namespace

const Start* starts(size_t* count) {
    *count = std::size(kStarts);
    return kStarts;
}
const Door* doors(size_t* count) {
    *count = std::size(kDoors);
    return kDoors;
}
bool watched(uint32_t event, uint32_t line) {
    return std::any_of(std::begin(kDoors), std::end(kDoors), [&](const Door& d) { return d.event == event && d.line == line; }) ||
           std::any_of(std::begin(kStarts), std::end(kStarts), [&](const Start& s) { return begins(s, event, line); });
}

bool later_form(uint32_t event, int32_t bar, int32_t shown) {
    return std::any_of(std::begin(kStarts), std::end(kStarts), [&](const Start& s) { return s.event == event && has(s, bar) && later(s, shown); });
}

void Starts::passed(uintptr_t script, uint32_t event, uint32_t line, bool own) {
    for (const Door& d : kDoors) {
        if (!own || d.event != event || d.line != line) continue;
        const auto number = [&](uint32_t n) { return n < 100 ? eyes_.parameter(script, n) : n; };
        Walk w;
        w.script = script;
        w.event = event;
        w.line = line;
        w.won = number(d.won);
        w.region = number(d.region);
        w.at = eyes_.now();
        if (!w.won || eyes_.flag(w.won)) return;  // (the script waits for the button, or for the end of its boss)
        const bool same = walk_.script && walk_.event == event && walk_.won == w.won;
        if (d.inside && eyes_.stands_in(d.inside)) {
            // No walk: the script goes back to its beginning at once, and lets us past again in every turn of the fight. Of a walk
            // that has led in here it says that it is over.
            if (same && walk_.ended < 0) walk_.ended = w.at, walk_.through = true;
            return;
        }
        if (same && eyes_.stands_in(walk_.region)) return;  // (we are through already)
        walk_ = w;
        eyes_.log("we go through the mist: the fight begins", static_cast<int32_t>(w.won));
        return;
    }
    for (const Start& s : kStarts) {
        if (!begins(s, event, line) || eyes_.flag(s.won)) continue;
        const auto again = std::find_if(begun_.begin(), begun_.end(), [&](const Begun& b) {
            return b.start == &s && b.script == script && b.line == line && eyes_.now() - b.at < kTurn;
        });
        if (again != begun_.end()) {  // (in one turn after the other: nothing new, and the seconds to the bar go on)
            again->at = eyes_.now();
            continue;
        }
        begun_.erase(std::remove_if(begun_.begin(), begun_.end(), [&](const Begun& b) { return b.start == &s; }), begun_.end());
        if (const int32_t up = later_up(s, bars_); up != -1) {
            eyes_.log("we come late, his fight goes on", up);
        } else {
            begun_.push_back({&s, script, line, eyes_.now(), 0});
            eyes_.log(own ? "the fight begins, by our own game" : "the fight begins, by another player's game", s.boss[0].bar);
        }
        Boss b;
        if (s.near <= 0 || !eyes_.boss(s.boss[0].chr, s.boss[0].bar, &b)) continue;
        const float metres = eyes_.metres_to(b);
        if (metres >= 0 && metres <= s.near + 1) eyes_.in_room(b);
    }
}

void Starts::begins_anew() {
    begun_.clear();
    bars_ = Fight{};
    walk_ = Walk{};
}
void Starts::load_begins(bool fighting) {
    walk_ = Walk{};
    bars_ = Fight{};
    if (!fighting) begun_.clear();
    // A form without a bar would last until he falls, wherever we are taken. Its fight has no scene of its own: the one that takes
    // us elsewhere comes when he has fallen, and by then the next form's script has begun.
    begun_.erase(std::remove_if(begun_.begin(), begun_.end(), [](const Begun& b) { return !b.start->bar; }), begun_.end());
}

// Is this script no longer behind the wait that it has passed? (While it waits there, the line after it is its next one.)
bool Starts::back(uintptr_t script, uint32_t event, uint32_t line, double at, bool* ended) {
    if (!look_ || eyes_.now() - at < kTurn) return false;
    const int next = eyes_.next_line(script, event);
    *ended = next < 0;
    return next < 0 || static_cast<uint32_t>(next) <= line + 1;
}

const char* Starts::over(Begun& b, const Fight& bars) {
    if (eyes_.flag(b.start->won)) return "he is beaten";
    bool here = false;
    for (const auto& one : b.start->boss) {
        Boss boss;
        if (!one.chr || !eyes_.boss(one.chr, one.bar, &boss)) continue;
        here = true;
        if (shows(bars, boss)) return "";
    }
    if (later_up(*b.start, bars) != -1) return "";
    if (!b.start->bar) return here ? nullptr : "";
    bool ended = false;
    if (back(b.script, b.start->event, b.line, b.at, &ended)) {
        return ended ? "his script has ended without a bar: it is no fight" : "his script begins anew: it is no fight";
    }
    return b.spent > kToBar ? "his bar does not come: it is no fight" : nullptr;
}

const char* Starts::walk_over(const Fight& bars) {
    const double now = eyes_.now();
    if (eyes_.flag(walk_.won)) return "he is beaten";
    if (!walk_.through) walk_.through = eyes_.stands_in(walk_.region);
    bool ended = false;
    if (walk_.ended < 0 && (back(walk_.script, walk_.event, walk_.line, walk_.at, &ended) || now - walk_.at > kWalk)) walk_.ended = now;
    if (walk_.ended < 0) return nullptr;
    if (!walk_.through) return "we have not come through the mist";
    // From here on the fight itself says that it is on.
    const bool begun = std::any_of(begun_.begin(), begun_.end(), [this](const Begun& b) { return b.start->won == walk_.won; });
    const std::vector<Boss> bosses = behind(walk_.won, bars);
    const bool up = std::any_of(bosses.begin(), bosses.end(), [&](const Boss& b) { return shows(bars, b); });
    if (now - walk_.ended > kThrough && (begun || up)) return "";
    if (now - walk_.ended > (deep(walk_.won) ? kDeep : kThrough)) return "we are through the mist, and he does not begin";
    return nullptr;
}

void Starts::tick(const Fight& bars) {
    bars_ = bars;
    const double now = eyes_.now();
    const double since = last_ < 0 ? 0 : std::clamp(now - last_, 0.0, 1.0);
    const bool scene = eyes_.scene();
    const double passed = scene ? 0 : since;
    last_ = now;
    look_ = now - looked_ >= kLooks || now < looked_;
    if (look_) looked_ = now;
    for (size_t i = 0; i < begun_.size();) {
        begun_[i].spent += passed;
        const char* const why = over(begun_[i], bars);
        if (!why) {
            ++i;
            continue;
        }
        if (*why) eyes_.log(why, begun_[i].start->boss[0].bar);
        begun_.erase(begun_.begin() + static_cast<ptrdiff_t>(i));
    }
    if (!walk_.script) return;
    if (scene) {  // whoever comes late sees the boss's first scene on the way in, and is set down behind the mist after it
        walk_.at += since;
        if (walk_.ended >= 0) walk_.ended += since;
        return;
    }
    if (const char* const why = walk_over(bars)) {
        if (*why) eyes_.log(why, static_cast<int32_t>(walk_.won));
        walk_ = Walk{};
    }
}

Fight Starts::with_begun(const Fight& bars) const {
    Fight f = bars;
    for (const Begun& b : begun_) {
        for (const auto& one : b.start->boss) {
            Boss boss;
            if (one.chr && eyes_.boss(one.chr, one.bar, &boss)) add(&f, boss);
        }
    }
    return f;
}

// Who is fought behind this wall now: whose bar is up already, else the first form that is not over.
std::vector<Boss> Starts::behind(uint32_t won, const Fight& bars) const {
    std::vector<Boss> up, first;
    bool over = true;
    for (const Start& s : kStarts) {
        if (s.won != won) continue;
        std::vector<Boss> these;
        for (const auto& one : s.boss) {
            Boss boss;
            if (!one.chr || !eyes_.boss(one.chr, one.bar, &boss)) continue;
            these.push_back(boss);
            if (shows(bars, boss)) up.push_back(boss);
        }
        if (these.empty() || !over) continue;
        const bool spent = std::all_of(std::begin(s.boss), std::end(s.boss), [this](const auto& one) { return !one.chr || eyes_.spent(one.chr); });
        if (first.empty() || !spent) first = these;
        over = spent;
    }
    return up.empty() ? first : up;
}

void Starts::on_the_way(const Fight& bars, Fight* f) const {
    if (!walk_.script) return;
    for (const Boss& b : behind(walk_.won, bars)) add(f, b);
}

}  // namespace coop::fightstart
