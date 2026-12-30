// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the death of an invader while another invader still stands: it waits and they watch, as the co-op players who
// have fallen in that fight do (teamlogic.h, no part of which runs in an invader's game). When the invasion is decided, or
// nobody of their side stands any more, the death goes the game's own way, and that is home. No game code: deaths.cpp gives
// it the game, tests/er_invaderfall_test.h a made-up one.

#include "invasion.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace coop::deaths {

// The eyes: bool can_show(uint64_t id); void show(uint64_t id), 0: back to our own body; void waits(bool), news.
template <class E>
class InvaderFall {
public:
    using Id = uint64_t;
    static constexpr double kShowAfter = 3, kLimit = 600;  // seconds, as in teamlogic.h

    explicit InvaderFall(E& eyes) : eyes_(eyes) {}

    // The game asks for the start of our death, in every frame until it has run. True: not yet. `lies`: we are an invader in
    // the host's world, dead, and nothing takes us away.
    bool waits(bool lies, const invasion::View& v, Id self, double now) {
        gone_on_ = gone_on_ && lies;
        const bool yes = lies && holds(v, self, now);
        if (yes && since_ < 0) {
            since_ = now;
            last_ = 0;
            eyes_.waits(true);
        }
        if (!yes) over();
        return yes;
    }
    // Each frame.
    void tick(bool lies, const invasion::View& v, Id self, double now) {
        gone_on_ = gone_on_ && lies;
        if (since_ < 0) return;
        if (!lies || !holds(v, self, now)) return over();
        if (now - since_ < kShowAfter) return;
        const std::vector<Id> can = choices(v, self);
        if (!std::count(can.begin(), can.end(), shown_)) show(after(can, last_));
    }
    Id shown() const { return shown_; }
    // Whom the camera can go to, by their ids.
    std::vector<Id> choices(const invasion::View& v, Id self) const {
        std::vector<Id> can;
        for (const invasion::Fighter& f : v.who) {
            if (since_ >= 0 && ours(f, self) && eyes_.can_show(f.id)) can.push_back(f.id);
        }
        std::sort(can.begin(), can.end());
        return can;
    }
    void next(int step, const invasion::View& v, Id self) {
        if (!shown_) return;
        std::vector<Id> can = choices(v, self);
        if (step < 0) std::reverse(can.begin(), can.end());
        const auto at = std::find(can.begin(), can.end(), shown_);
        if (at != can.end() && can.size() > 1) show(at + 1 == can.end() ? can.front() : *(at + 1));
    }

private:
    static bool ours(const invasion::Fighter& f, Id self) { return f.id != self && f.invader && f.fights && !f.fell; }
    // (Our own fall may not have come to the host yet: only the others are asked about.)
    bool holds(const invasion::View& v, Id self, double now) const {
        return v.undecided() && !gone_on_ && (since_ < 0 || now - since_ < kLimit) &&
               std::any_of(v.who.begin(), v.who.end(), [&](const invasion::Fighter& f) { return ours(f, self); });
    }
    static Id after(const std::vector<Id>& can, Id last) {
        const auto next = std::upper_bound(can.begin(), can.end(), last);
        return can.empty() ? 0 : next == can.end() ? can.front() : *next;
    }
    void show(Id who) {
        if (who == shown_) return;
        if (shown_) last_ = shown_;
        eyes_.show(shown_ = who);
    }
    void over() {
        if (since_ < 0) return;
        show(0);  // (first of all the camera is ours again)
        since_ = -1;
        gone_on_ = true;
        eyes_.waits(false);
    }

    E& eyes_;
    double since_ = -1;     // when we fell, below 0: nothing waits
    bool gone_on_ = false;  // this death has waited, and does no more
    Id shown_ = 0, last_ = 0;
};

}  // namespace coop::deaths
