// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "rings.h"

#include <cstring>
#include <iterator>

namespace coop::rings {
namespace {

// (The boss himself has the number of his flag.)
constexpr Ring evergaol(uint32_t boss, int32_t bar) { return {boss, boss + 5, boss + 2000, boss + 2006, boss, bar, true, 0}; }
constexpr Ring kAll[] = {
    evergaol(1033420800, 902100521), evergaol(1033450800, 904600520), evergaol(1036500800, 903600520),
    evergaol(1038410800, 900000520), evergaol(1039500800, 904750520), evergaol(1042330800, 907100520),
    evergaol(1042370800, 902500520), evergaol(1044350800, 904290520), evergaol(1049390850, 903704520),
    evergaol(1053560800, 130401),
    {2049440800, 2049440801, 2049442810, 2049442805, 2049440710, 142501, false, 2049442702},  // the gaol
};
static_assert(std::size(kAll) == kRings);

struct Way {
    uint32_t event;
    uint32_t boss;  // 0: the event's first parameter
};
constexpr Way kWays[] = {
    {90005881, 0},   {90005883, 0},    // the stone, and its light
    {1039502575, 0}, {1039502576, 0},  // two stones that ask for something first
    {1042332575, 0}, {1042332576, 0},
    {2049442801, 2049440800},
};
constexpr Way kNamesItself[] = {  // the gaol's scripts have no parameters
    {2049442801, 2049440800}, {2049442802, 2049440800},
};
// What our player's own deed sets, and nothing else may.
struct Deed {
    int of;
    uint32_t flag;
};
constexpr bool a_ring(int ring) { return ring >= 0 && ring < static_cast<int>(kRings); }

}  // namespace

const Ring* rings() { return kAll; }
const Ring* of_boss(uint32_t boss) {
    for (const Ring& r : kAll) {
        if (r.boss == boss) return &r;
    }
    return nullptr;
}

uint32_t boss_behind(uint32_t event, const uint8_t* args, size_t size) {
    for (const Way& w : kWays) {
        if (w.event != event) continue;
        if (w.boss) return w.boss;
        uint32_t boss = 0;
        if (args && size >= sizeof(boss)) std::memcpy(&boss, args, sizeof(boss));
        return boss;
    }
    return 0;
}

bool asks_way_in(uint32_t event, const uint8_t* args, size_t size, const Ring& ring) {
    for (const Way& w : kNamesItself) {
        if (w.event == event) return w.boss == ring.boss;
    }
    for (size_t at = 0; args && at + sizeof(uint32_t) <= size; at += sizeof(uint32_t)) {
        uint32_t flag = 0;
        std::memcpy(&flag, args + at, sizeof(flag));
        if (flag == ring.going_in) return true;
    }
    return false;
}

bool OwnWay::ours(size_t ring, Of which) {
    const std::lock_guard<std::mutex> hold(lock_);
    return ours_[ring][which];
}
void OwnWay::ours(size_t ring, Of which, bool on) {
    const std::lock_guard<std::mutex> hold(lock_);
    ours_[ring][which] = on;
}

void OwnWay::asks_for(int ring) {
    const std::lock_guard<std::mutex> hold(lock_);
    asked_for_ = ring;
}
int OwnWay::asked_for() {
    const std::lock_guard<std::mutex> hold(lock_);
    return asked_for_;
}

void OwnWay::set_here(uint32_t flag, bool on, bool by_script) {
    for (size_t i = 0; i < kRings; ++i) {
        if (on && kAll[i].going_in == flag) asks_for(static_cast<int>(i));
        if (on && by_script && kAll[i].inside == flag) asks_for(-1);
        if (kAll[i].going_in == flag) ours(i, GoingIn, on);
        if (kAll[i].answered == flag) ours(i, Answered, on);
        if (kAll[i].inside == flag) ours(i, Inside, on && by_script);
        if (kAll[i].boss_out == flag) ours(i, BossOut, on && by_script);
    }
}

void OwnWay::copy_comes() {
    for (size_t i = 0; i < kRings; ++i) {
        before_[i][0] = flags_->get(kAll[i].inside) == 1 && ours(i, Inside);
        before_[i][1] = flags_->get(kAll[i].boss_out) == 1 && ours(i, BossOut);
    }
}

void OwnWay::copy_came() {
    const auto keep = [this](uint32_t flag, bool on) {
        const int now = flags_->get(flag);
        if (now >= 0 && (now == 1) != on) flags_->put(flag, on, "a copy of the host's flags had changed it");
    };
    for (size_t i = 0; i < kRings; ++i) {
        // The block may have been away since the stone was pressed: that we pressed counts, not what was there before.
        keep(kAll[i].going_in, ours(i, GoingIn));
        if (kAll[i].answered) keep(kAll[i].answered, ours(i, Answered));
        keep(kAll[i].inside, before_[i][0]);
        keep(kAll[i].boss_out, before_[i][1]);
    }
}

void OwnWay::other_flags() {
    {
        const std::lock_guard<std::mutex> hold(lock_);
        std::memset(ours_, 0, sizeof(ours_));
        asked_for_ = -1;
    }
    for (size_t i = 0; i < kRings; ++i) off(i, "it was another player's, or left on by a lost link");
}

void OwnWay::off(size_t ring, const char* why) {
    const Ring& r = kAll[ring];
    for (const uint32_t flag : {r.going_in, r.answered, r.inside, r.boss_out}) {
        if (flag && flags_->get(flag) == 1) flags_->put(flag, false, why);
    }
    const std::lock_guard<std::mutex> hold(lock_);
    std::memset(ours_[ring], 0, sizeof(ours_[ring]));
    if (asked_for_ == static_cast<int>(ring)) asked_for_ = -1;
}

void OwnWay::tick() {
    for (size_t i = 0; i < kRings; ++i) {
        // (What is of the moment the game takes back by itself, at a rest and with the map.)
        if (flags_->get(kAll[i].inside) == 0) ours(i, Inside, false);
        if (flags_->get(kAll[i].boss_out) == 0) ours(i, BossOut, false);
        for (const Deed& d : {Deed{GoingIn, kAll[i].going_in}, Deed{Answered, kAll[i].answered}}) {
            const int now = d.flag ? flags_->get(d.flag) : -1;
            if (now < 0) continue;
            if (now == 0) {
                ours(i, static_cast<Of>(d.of), false);  // (another save has been loaded)
            } else if (!ours(i, static_cast<Of>(d.of))) {
                flags_->put(d.flag, false, "our player has not asked for it: left on by a lost link");
            }
        }
    }
}

int OwnWay::on_the_way() {
    for (size_t i = 0; i < kRings; ++i) {
        if (ours(i, GoingIn) && flags_->get(kAll[i].going_in) == 1) return static_cast<int>(i);
    }
    return -1;
}
int OwnWay::inside() {
    for (size_t i = 0; i < kRings; ++i) {
        if (ours(i, Inside) && flags_->get(kAll[i].inside) == 1) return static_cast<int>(i);
    }
    return -1;
}
bool OwnWay::beaten(int ring) { return a_ring(ring) && flags_->get(kAll[ring].boss) == 1; }

void OwnWay::takes_in(int ring) {
    if (!a_ring(ring)) return;
    const size_t i = static_cast<size_t>(ring);
    for (const uint32_t flag : {kAll[i].inside, kAll[i].boss_out}) {
        if (flags_->get(flag) == 1) flags_->put(flag, false, "its scripts begin anew");
    }
    asks_for(ring);
    ours(i, GoingIn, true);
    if (flags_->get(kAll[i].going_in) == 0) flags_->put(kAll[i].going_in, true, "its scripts begin anew, and are to take our player in");
}
void OwnWay::lets_go(int ring) {
    if (a_ring(ring)) off(static_cast<size_t>(ring), "nobody takes our player in any more");
}
void OwnWay::load_begins() {
    for (size_t i = 0; i < kRings; ++i) off(i, "our player leaves the place");
}
void OwnWay::load_seen() {
    for (size_t i = 0; i < kRings; ++i) ours(i, Inside, false), ours(i, BossOut, false);
    asks_for(-1);
}

// ---------------------------------------------------------------- WayIn
void WayIn::pressed() {
    const int ring = g_.asked_for();
    if (ring < 0) {  // (what is under way for a friend's reset goes on)
        const int in = g_.inside();
        g_.log(in, in >= 0 ? "our way in has come to its end, and a friend's reset has taken our player in already"
                           : "a scene puts the world back, and our player is on the way into none");
        return;
    }
    if (ring == ring_ && since_ >= 0) return;  // (it is about to take them in, and is watched)
    ring_ = ring;
    since_ = -1;
    due_ = again_ = false;
}

void WayIn::world_put_back(double now) {
    if (ring_ < 0) ring_ = g_.inside();
    if (ring_ < 0) ring_ = g_.asked_for();  // (they kneel still, and our own game has not asked yet)
    if (ring_ < 0) return;
    if (g_.beaten(ring_)) {
        if (g_.inside() == ring_) ring_ = -1;  // the fight is over, and the scripts that begin anew take the wall away
    } else {
        g_.takes_in(ring_);
    }
    since_ = now;
    due_ = again_ = false;
}

void WayIn::goes_on() { due_ = ring_ >= 0 && since_ < 0; }

void WayIn::anew(double now) {
    if (!g_.beaten(ring_)) g_.takes_in(ring_);
    g_.begin_anew(ring_);
    since_ = now;
}

void WayIn::tick(bool resetting, double now) {
    if (resetting) {  // the scripts begin anew at its end, and what they said before does not count
        if (since_ >= 0) since_ = now;
        return;
    }
    const int in = g_.inside();
    if (ring_ >= 0 && in == ring_) {
        g_.log(ring_, "our player is in the ring");
        ring_ = -1;
        since_ = -1;
        due_ = false;
        in_since_ = now;
    }
    // Two press the stone a second apart: the first one's reset ends the other's script while they kneel down, 0.2 s before its
    // end. The ring's script took them in and asked for the rise, the game let that go by, and they knelt until the boss struck
    // them (seen on 2026-12-26).
    if (in < 0) in_since_ = -1;
    if (in_since_ >= 0 && now - in_since_ >= kStands) {
        in_since_ = -1;
        if (g_.kneels()) {
            g_.log(in, "our player kneels still: they are asked to stand up once more");
            g_.stand_up();
            in_since_ = now;
        }
    }
    if (due_) {
        due_ = false;
        g_.log(ring_, "a fight goes on in there: its scripts alone begin anew, in our game, and take our player in");
        anew(now);
        return;
    }
    if (ring_ >= 0 && since_ >= 0 && now - since_ >= kTakes) {
        const bool won = g_.beaten(ring_);
        if (again_ || won) {
            g_.log(ring_, won ? "the boss is beaten: nobody goes in any more, and our player is free"
                              : "NOBODY takes our player in: they are free, outside");
            const int ring = ring_;
            ring_ = -1;
            g_.lets_go(ring);
            // (The stone's script and its light ended when they began anew with our player on the way in.)
            if (!won) g_.begin_anew(ring);
        } else {
            g_.log(ring_, "our player is not in the ring yet: once more");
            again_ = true;
            anew(now);
        }
    }
    if (in < 0 || !g_.beaten(in)) {
        won_since_ = -1;
    } else if (won_since_ < 0) {
        won_since_ = now;
    } else if (now - won_since_ >= kLeaves) {
        g_.log(in, "the boss is beaten, and NOBODY has carried our player out: the ring opens");
        won_since_ = -1;
        g_.begin_anew(in);  // (its script takes the wall away)
        g_.lets_go(in);
    }
}

}  // namespace coop::rings
