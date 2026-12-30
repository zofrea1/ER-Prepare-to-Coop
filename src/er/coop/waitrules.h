// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: which waits of the map scripts are one player's own, and who a script's "player" is. Plain logic; waits.cpp
// puts it into the game, tests/er/waits_test.cpp plays it through.
//
// In a session every script runs in every game, and they are kept in step by packet 31: a main wait that passes in one game is
// passed in every game whose script stands at the same line. 10000, "the player", is from then on the one who passed it: the
// others see that player turn and pull the lever, and their door opens too. When a game passes the next wait by itself, a mere
// second's wait too, 10000 is its own player again.
//
// The game has lines that only the owner of the world ever comes to, and there a script may do things to whoever runs it: a
// warp, a scene, a question, a gift, a thing taken away. In our session every guest comes to these lines. So:
//
//   Own      the wait is each player's own: its packet is neither sent nor taken. What it changes in the world comes by its
//            flags. Also for scripts that would go round for ever: "is the player near?", "is the player away?", with one player
//            near and one away, each lets the other past, again and again;
//   Stays    a wait for a time after which 10000 stays the one who let us past the last wait: a player lights a torch with
//            its collision off, and it comes on again for the same player. No packet here either: each game counts the time
//            itself, and the packet of a third one would make that one the player;
//   Asks     the stone of an Evergaol: a box asks whoever pressed it, and carries them into the ring. The packet goes out, and
//            only who stands beside the stone and is free takes it: they are asked too, with a box of their own, and from then
//            on the script runs for them. Who says no, or is not there, stays, and can press the stone for themselves;
//   Phantom  a wait at which the game's phantoms follow the owner, and its script has its own words for them: who is let past
//            by another hears "this is another's world" until the script begins again.
//
// All others are as the game has them. And one packet is sent again and again: an Evergaol's script brings the boss out when a
// player is 12 m from the middle or hits it, and the packet of that moment lets out the boss of all who are in there. Who comes
// into the ring later would see a teammate fight against nothing until they have gone the 12 m themselves. So as long as the
// boss is out in our game and not beaten, the packet goes out twice a second (waits.cpp): a script that stands at that wait goes
// on, all others have long passed it, and the game leaves them alone. The flag for it is each game's own (rings.h).

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace coop::waitrules {

enum class Kind : uint8_t { Shared, Own, Stays, Asks, Phantom };
struct Row {
    uint32_t event;
    uint16_t line;  // of the wait, from 0; packet 31 names the one after it
    Kind kind;
};
const Row* rows(size_t* count);  // by event, then line
Kind at(uint32_t event, uint32_t line);

constexpr uint32_t kSelf = 20000;  // who a script's player is: our own ...
constexpr uint32_t kOthers = 10001;  // ... or player n: this and n
constexpr bool another(uint32_t who) { return who >= kOthers && who < kSelf; }

// Packet 31 for this wait is neither sent nor taken in a session of ours.
inline bool alone(uint32_t event, uint32_t line) {
    const Kind k = at(event, line);
    return k == Kind::Own || k == Kind::Stays;
}
inline bool asks(uint32_t event, uint32_t line) { return at(event, line) == Kind::Asks; }
constexpr float kBeside = 3.0f;       // metres from the stone; the box shuts by itself farther away (the script's own number)
constexpr uint32_t kStoneIn = 20;     // where in the script's parameters the stone stands
// The ring's script brings the boss out after this wait, and puts the flag on that stands there in its parameters.
constexpr bool brings_boss(uint32_t event, uint32_t line) { return event == 90005882 && line == 39; }
constexpr uint32_t kBossOutIn = 16, kRingWonIn = 0;  // ... and the ring's own flag, on once its boss is dead: nobody stands there any more
// The one gaol like them has its boss stand there at once, without a will of his own: whose game runs him while its script still
// waits has him stand still for all. Its script has no parameters: the two flags are in rings.cpp.
constexpr uint32_t kGaol = 2049440800;
constexpr bool brings_gaols_boss(uint32_t event, uint32_t line) { return event == 2049442802 && line == 36; }
// This script, let past its wait by `who`, is to be told that it runs in another's world.
bool as_phantom(uint32_t event, uint32_t who);

// Who let the scripts with a Stays line past their last wait. `script` is any number that names a running script.
class Doers {
public:
    void released(uint64_t script, uint32_t event, uint32_t who);
    // Our own game has passed the wait in `line`. The player that 10000 stays, or 0: our own, as the game has it.
    uint32_t passed(uint64_t script, uint32_t event, uint32_t line);
    void clear() {
        if (!who_.empty()) who_.clear();
    }

private:
    struct Doer {
        uint32_t event, who;
    };
    std::unordered_map<uint64_t, Doer> who_;
};

}  // namespace coop::waitrules
