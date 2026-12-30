// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a co-op guest passes time at a grace ("Until morning", "Until noon", "Until nightfall"), and it is that hour for
// everybody.
//
// The world's clock is the host's. A game sets no clock in another player's world (644750), and the host's packet 53h keeps the
// guests' clocks with it, over a jump at once. So the guest's game tells the host which of the menu's three hours it was, the
// host's game sets its clock to it as after its own menu, and that packet brings the hour to all. Nothing is put back with it:
// the menu's command leaves the world as it is, for a player alone too (the rest was sitting down). What goes by the hour comes
// and goes by itself: the enemies of the night by the clock of whoever owns their block, the scripts by each game's own.
//
// The terms are a rest's: not while a teammate fights a boss, who may be one of the night, nor with an invader near. The host's
// game says no as well while a script holds its clock. Then it stays as it is; whoever chose reads who is in the boss fight.
// The host's own menu waits for the same: a boss of the night would be gone from under a guest's fight.

#include "../protocol.h"

#include <cstdint>
#include <cstring>

namespace coop::passtime {

// ---------------------------------------------------------------- the rules
struct Time {
    uint8_t hour, minute, second;
    bool operator==(const Time& o) const { return hour == o.hour && minute == o.minute && second == o.second; }
};
constexpr int kChoices = 3;  // morning, noon, nightfall
constexpr int kNone = -1;
constexpr const char* kNames[kChoices] = {"morning", "noon", "nightfall"};

// Which of them the clock is set to. None: a rest goes through the same step and sets the clock to what it is. (In one of these
// very seconds it asks the host for the hour that it is.)
inline int choice_of(const Time (&menu)[kChoices], const Time& t) {
    for (int i = 0; i < kChoices; ++i) {
        if (menu[i] == t) return i;
    }
    return kNone;
}
// The message says which of them it is, never an hour: each game has them from its own data.
inline int read(const uint8_t* data, uint32_t size) {
    protocol::HourMsg m;
    if (size < sizeof(m)) return kNone;
    std::memcpy(&m, data, sizeof(m));
    return m.choice < kChoices ? m.choice : kNone;
}

// The host: what a guest has asked for last, until our game can do it. A load of ours is waited for, though not for long: then it
// would come out of the blue.
class Asked {
public:
    static constexpr double kKeep = 15;  // seconds
    void hear(uint64_t from, int choice, double now) { from_ = from, choice_ = choice, at_ = now; }
    void clear() { choice_ = kNone; }
    bool waits() const { return choice_ != kNone; }
    uint64_t from() const { return from_; }
    // Our game stands in its world. The choice that is due now, and none after that.
    int take(bool ready, double now) {
        if (choice_ == kNone || (!ready && now - at_ < kKeep)) return kNone;
        const int due = choice_;
        choice_ = kNone;
        return ready ? due : kNone;
    }

private:
    uint64_t from_ = 0;
    int choice_ = kNone;
    double at_ = 0;
};

// ---------------------------------------------------------------- in the game
bool install();  // after dearxan
void tick();     // each frame, the game's main thread

}  // namespace coop::passtime
