// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the world map in a session (DECISIONS E40; er-port/map-ui.md, section 8).
//
//   - After a teammate's travel the map opens on the grace they went to, for as long as the offer stands (the session
//     says so, 20 seconds). At other times it opens as the game opens it.
//   - The list "Sites of grace" has a group on top with every teammate's last grace and the teammate's name.
//   - On the map itself those graces have the game's own sign that somebody is there: the portrait on the icon, and the
//     name under the grace's.
//   - A grace in the room of a boss who lives in the host's world is not on a guest's map, lit or not at home: he would be warped into
//     the fight. It is there again once the boss is beaten, and at home.
//   - The game marks everyone in a multiplayer session with an effect that forbids travelling by map (4271, "Cannot travel
//     in multiplayer"), and the talk script of a grace shuts its menu. Neither holds for the co-op players of a session
//     of ours; an invader keeps the game's bans, and so does a co-op player in the fight with one: the map opens, its graces
//     have the forbidden sign, and the game says "Cannot travel to a site of grace during multiplayer".
//
// Everything else is the game's own: Select, its question, the travel, and every other refusal (combat shuts the map, the
// places that forbid travel still do). The session hears of the travel by its own hook on it.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace coop::mapscreen {

struct Mate {
    std::wstring name;
    uint32_t grace = 0;  // the entity of their last grace (graces.tsv, grace_entity); 0: none yet
};

// The hooks. After dearxan (Arxan puts some of the code back), before the game makes its menus.
bool install();

// Each co-op tick, on the game thread: whether we are a co-op player in a session of ours (not an invader), the teammates
// in our world, and the grace of the travel that can be followed now (0: none). `held`: we are in the fight with an invader
// (session::no_travel) and do not travel.
void feed(bool session, bool held, const std::vector<Mate>& mates, uint32_t offer);
// Whether a grace that is lit (its mark's flag) is shut in the world we are in. Asked on the game thread while the map is open.
void set_shut(bool (*shut)(uint32_t flag));

// A grace's name as the map has it, in the game's language; empty when there is none. Game thread.
std::wstring grace_name(uint32_t grace);
// The group a grace has in the list of the map (BonfireWarpSubCategoryParam: 61000 Limgrave, 10000 Stormveil Castle), 0: not known.
uint32_t grace_area(uint32_t grace);

// Diagnostics (the remote control), so that all of it can be tried alone in the world. False: another command.
//   mapscreen mate NAME ENTITY     an invented teammate whose last grace this is
//   mapscreen offer ENTITY [S]     an invented teammate has just travelled there; it stands S seconds (20)
//   mapscreen session 0|1          as if we were in a session of ours (effect 4271, the talk scripts)
//   mapscreen clear                takes the inventions away
//   mapscreen open                 opens the map in the game's own way, with its test for combat
//   mapscreen graces               the graces on the map, to the log: entity, layer, lit, name
//   mapscreen                      what the hooks did last
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::mapscreen
