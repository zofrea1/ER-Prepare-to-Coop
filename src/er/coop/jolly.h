// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: jolly cooperation. Two co-op players who make the gesture The Ring or Ring of Miquella together, side by side, are
// each given the warmth of Blessing's Boon (the incantation's own effect, 1643000: 8 HP a second for 90 seconds) and the line
// "Jolly cooperation!". One may make the one and the other the other. In the Dark Souls editions it takes Praise the Sun and gives
// Replenishment.
//
// Nothing is sent for it: the game shows each player's gestures to the others, and each game gives the warmth to its own
// player only, by what it sees: both began within kWindow of each other, and stand within kReach. Once every kCooldown.
// Invaders have no part in it.
//
// Of the healings of this kind (SpEffectParam, spCategory 161) the game keeps one, and the newest takes the place of any other,
// a stronger or a longer one too: Blessing of the Erdtree, a Crimsonburst Crystal Tear. So who has one running gets the line
// alone, and the quarter of an hour does not begin.
//
// Every player is given both gestures (Hint): that they are there is the only hint at all this (the user, 2026-12-25).
//
// The rules are without game code (tests/er_jolly_test.h).

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace coop::jolly {

// c0000's motions 80000 to 81999: 80000 + ten times the gesture (GestureParam), +1 while it is held, +2 its end.
constexpr int kNoGesture = -1;
constexpr int kNotNoted = -2;  // the game noted no motion in this frame: whatever it was goes on
constexpr int begins(int motion) {
    const int plain = motion < 0 ? -1 : motion % 1000000;
    return plain >= 80000 && plain < 82000 && plain % 10 == 0 ? (plain - 80000) / 10 : kNoGesture;
}

// GestureParam has each of the two twice: for who has bought the early edition (108, 113), and for who has it from such a player,
// by a boss they beat together (109, 116). c0000's script makes 108 of 109, and 110 of 113 and 116.
constexpr int kTheRing = 108, kRingOfMiquella = 110;
constexpr bool counts(int gesture) { return gesture == kTheRing || gesture == kRingOfMiquella; }

constexpr double kWindow = 3;      // seconds between the two beginnings
constexpr float kReach = 10;       // metres
constexpr double kCooldown = 900;  // seconds between two rewards for one player, as in Dark Souls III
constexpr uint16_t kHealings = 161;

// One player, as our game draws them.
class Player {
public:
    // Each frame: the gesture that begins to play (its first motion), and how far that motion is.
    void see(int gesture, float second, double now) {
        if (gesture == kNotNoted) return;
        if (counts(gesture) && (gesture != was_ || second < second_ - 0.02f)) {
            made_ = true;
            at_ = now;
        }
        was_ = gesture;
        second_ = second;
    }
    bool made(double now) const { return made_ && now >= at_ && now - at_ <= kWindow; }
    void forget() { made_ = false; }

private:
    int was_ = kNoGesture;
    bool made_ = false;  // one of the two
    float second_ = 0;
    double at_ = 0;
};

class Together {
public:
    enum class Said { Nothing, Thanks, Warmth };  // the line alone (too soon for more, or warm already), or the warmth too
    struct Seen {
        uint64_t id;
        int gesture;
        float second;
        float metres;  // from us, below 0: not known
    };
    // Each frame with our player in the world: us, and the co-op players whose characters are here. `with`: who it was.
    // `heals`: a healing of this kind is at work on our player. Asked only when it matters.
    Said tick(double now, int gesture, float second, const std::vector<Seen>& others, uint64_t* with, bool (*heals)()) {
        us_.see(gesture, second, now);
        std::map<uint64_t, Player> here;
        for (const Seen& o : others) {
            Player& p = here[o.id] = others_[o.id];
            p.see(o.gesture, o.second, now);
        }
        others_.swap(here);  // who is not here any more is forgotten
        if (!us_.made(now)) return Said::Nothing;
        for (const Seen& o : others) {
            Player& p = others_[o.id];
            if (!p.made(now) || o.metres < 0 || o.metres > kReach) continue;
            *with = o.id;
            us_.forget();
            p.forget();
            if ((given_ && now >= at_ && now - at_ < kCooldown) || heals()) return Said::Thanks;
            given_ = true;
            at_ = now;
            return Said::Warmth;
        }
        return Said::Nothing;
    }
    // A load, or no session: what was made before counts no more.
    void rest() {
        us_ = {};
        others_.clear();
    }

private:
    Player us_;
    std::map<uint64_t, Player> others_;
    bool given_ = false;
    double at_ = 0;
};

// The game gives The Ring and Ring of Miquella with an early edition, and to who beats a boss beside somebody who has it. For the
// latter a won fight puts a mark on, and in the player's own world a script of the game (common 1401, 1403) turns that mark into
// the gesture. The same mark is put on here, once a load at the most, so the gesture, its own mark and the window are the game's
// doing, and who has the early edition's gesture gets no second one (the script again).
struct Hint {
    uint32_t early, has, won;  // flags: the early edition's owner, the gesture is had, the mark
};
constexpr Hint kHints[] = {{6950, 60850, 7680}, {6952, 60865, 7681}};
constexpr bool lacks(const Hint& h, bool (*on)(uint32_t)) { return !on(h.early) && !on(h.has) && !on(h.won); }

// [PrepareToCoopDetails] JollyCooperation (on). Any thread.
void set_enabled(bool on);
// Each frame on the game's main thread, after the session's tick.
void tick();
// Tests (diagnostics builds): `jolly alone 0|1`: with 1 our own gesture counts as another player's too, and no session is
// needed; `jolly again`: the fifteen minutes are over.
bool command(const std::vector<std::string>& words);

}  // namespace coop::jolly
