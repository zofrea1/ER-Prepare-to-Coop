// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Prepare to Co-op's texts on the game's own ways (er-port/map-ui.md 5): short lines in the notice below the middle of the
// screen, where the game says "Furled Finger X summoned as a cooperator"; texts for our own items and questions, given
// when the game asks its message repository for them; and the game's notices about co-operators, which do not fit a
// Prepare to Co-op session, are left out during one.

#include <cstddef>
#include <cstdint>
#include <string>

namespace coop::text {

// Which kind of text the game asks for.
enum class Fmg { Other, GoodsName, GoodsInfo, GoodsCaption };
// The ids for our own texts that are not an item's: no text of the game's has one of these in any table.
constexpr uint32_t kOwnFirst = 77000000, kOwnLast = 77099999;

bool install();
bool gives_texts();  // the hook that hands out our own texts is in
// (id, kind) -> the text of an item, or null: the game's. Asked for every item; any thread.
void set_item_text(const wchar_t* (*fn)(uint32_t id, Fmg kind));
// id (below 256) of an item of the game's -> a sentence of ours its description begins with, or null. Any thread; the
// sentence must stay valid.
void set_item_note(const wchar_t* (*fn)(uint32_t id));
// id (kOwnFirst..kOwnLast) -> the text of a question or a menu line, or null.
void set_dialog_text(const wchar_t* (*fn)(uint32_t id));
// What the banner of a death says (deathtext.cpp), or null: the game's YOU DIED. The text must stay valid.
void set_death_text(const wchar_t* text);
// Spirits can be called where we are: the game's sentence that they cannot in multiplayer is left out of its three texts
// (spirittext.h). The game's main thread, each frame.
void set_spirits_allowed(bool allowed);
// What the Finger Severer asks before it is used (severer.cpp), or null: the game's "Return to your world?". As above.
void set_leave_question(const wchar_t* text);

// A line in the game's notice. `times` (1 to 3): how many times running it is shown; the game shows its own three times.
// 3 for what the player must not miss, 2 for the session's news, 1 for the rest. The line waits here while the game would
// throw it away: in a load, and under a more important notice. `passing`: a line about what goes on right now (we look for
// a world, we join one). The next of them takes the place of one that still waits, and a load ends it for good. The game's
// main thread.
void show(const std::wstring& line, int times = 1, bool passing = false);
// The notice says something, the game's or ours, or a line waits for it. The game's main thread.
bool line_up();
std::wstring widen(const std::string& utf8);

// In a Prepare to Co-op session, and for a minute after it, the game's notices about co-operators are not shown, and to an
// invader of ours none about the end of their invasion: our own lines say what happened (notices.h).
void set_seamless_active(bool active, bool invader);
// A character's or a boss's name as the game shows it, in the game's language; empty: it has none. The game's main thread.
std::wstring npc_name(int id);
void tick();  // each frame, the game's main thread

// A menu or a box is open, by the game's own test.
bool menu_open();

// Test commands (the remote control; carried out in tick): `coopnotice TEXT`, `coopnotice row N [TYPE]` (the game's own
// notice of that NetworkMsgParam row, for a character of TYPE, 1 a co-operator), `coopnotice burst N`, `coopnotice state`.
// False: not one of these.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::text
