// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the save of a host who lies dead and waits (deaths.cpp). No game code here: tests/er_fallensave_test.h.
//
// In the game a death is over in seconds; here it can wait for minutes, and the game saves meanwhile, with a health of 0. Who
// quits then, or loses the game's process, has to wake up at home as if that death had ended:
//  - In the fight at a sign nobody pays for a fall: whole, beside the sign (the game itself saves the place they went in at),
//    with their runes and the Rune Arc.
//  - In their own world, watching a boss fight or the fight with an invader, a death costs the same whether that fight is won
//    or lost: the runes lie where the player fell, the Rune Arc is out (the game marks that at once, and the load does it),
//    and they rise at the last grace. So the save has it that way: quitting costs nothing more, and spares nothing.
// Only the save has it. What the game goes on with is put back behind the write.

#include <cstdint>

namespace coop::fallensave {

enum class Lies : uint8_t { No, AtSign, AtHome };

struct Stain {  // GameDataMan's record of the lost runes ([+48h], 40h bytes); every save has it, and every load takes it
    float pos[3];
    float angles[3];
    uint8_t between[0x18];
    int32_t other;  // (the player's record +60h, lost with the runes)
    int32_t runes;
    uint32_t map;
    uint8_t blight;  // killed by death blight: not told here, it is another look of the place
    uint8_t end[3];
};
static_assert(sizeof(Stain) == 0x40);

struct Ground {  // where the player last stood on good ground: there the game lays the runes
    bool known = false;
    float pos[3] = {};
    float yaw = 0;
    uint32_t map = 0xFFFFFFFF;
};

struct Values {
    uint8_t recovers;   // GameDataMan+8Ch: the load ends with a full recovery, as after every death
    uint8_t whole;      // +8Dh: ... with full health
    int32_t stain_on;   // +50h: what the runes lie on, -1 the ground
    Stain stain;
    int32_t runes, other;  // the player's record +6Ch, +60h
    float coming;          // +94h: runes that are still being counted up
    uint8_t rises;         // GameMan+B5Eh: at the last grace
    int32_t place;         // GameMan+B68h: ... at another place
};

struct Grace {  // GameMan+B60h, +B5Fh
    int32_t respawn = 0;
    bool flag = false;
};

// What the save has to hold. `keeps`: an effect spares the player the loss of the runes.
inline Values to_save(Lies lies, const Values& now, const Ground& ground, const Grace& grace, bool keeps) {
    Values v = now;
    if (lies == Lies::AtSign) v.whole = 1;
    if (lies != Lies::AtHome || now.recovers) return v;  // (recovers: the game's own last step of the death has done all this)
    v.recovers = 1;
    if (grace.respawn) {  // (595BF0)
        v.rises = grace.flag;
        v.place = grace.flag ? 0 : grace.respawn - 1000 - 970;
    }
    if (keeps || !ground.known) return v;
    v.stain_on = -1;  // (5FD3C0)
    for (int i = 0; i < 3; ++i) v.stain.pos[i] = ground.pos[i];
    v.stain.angles[0] = v.stain.angles[2] = 0;
    v.stain.angles[1] = ground.yaw;
    v.stain.map = ground.map;
    v.stain.blight = 0;
    v.stain.runes = now.runes + static_cast<int32_t>(now.coming);
    v.stain.other = now.other;
    v.runes = v.other = 0;
    v.coming = 0;
    return v;
}

}  // namespace coop::fallensave
