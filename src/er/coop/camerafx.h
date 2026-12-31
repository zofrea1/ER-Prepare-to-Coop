// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the air is full of (the Erdtree's golden leaves at night, ash, snow, spores) is drawn around the camera of
// whoever looks. The maps' scripts give it to the own player as an effect without an end, and every game does that for itself.
//
// But the game tells the others of every effect (3F6000, packet 26), and not that a script has taken it away again (5EE850).
// So each friend's leaves came too, around OUR camera, and stayed until the friend's next load: several swarms through one another,
// each, by its effect file, on a way of its own that turns with the friend's character. (Leaves that moved back and forth were seen
// near Agheel on 30 December 2026.)
//
// The game has a mark for such an effect, "not to be told" (SpEffectParam +259h bit 4, isDisableNetSync): nobody tells of it
// (3F6000), and nobody takes it when told (CA91C0). The expansion's snow has it (20004220, 20004221), the older ones do not.
// They get it here. All of them are a picture and nothing else; the leaves' runes are an effect of their own (4201), as before.

#include <cstdint>

namespace coop::camerafx {

struct Row {
    int32_t effect, picture;  // (the picture: SpEffectVfxParam, whose effect file hangs on the camera, action 46)
};
constexpr Row kRows[] = {{4200, 200000},      {4202, 200002},      {4205, 200005},      {4210, 200010},      {4211, 200011},
                         {4212, 200012},      {4213, 200013},      {20004210, 20200010}, {20004211, 20200011}, {20004230, 20200030}};

constexpr uint32_t kPicture = 0x170, kStateInfo = 0x156, kTold = 0x259;  // SP_EFFECT_PARAM_ST (vfxId, stateInfo)
constexpr uint8_t kNotTold = 0x10;

// Once a frame. The rows are looked at every few seconds: they come with the game's data, and may come anew.
void tick();

}  // namespace coop::camerafx
