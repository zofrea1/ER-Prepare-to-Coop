// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// System > Quit Game in a Prepare to Co-op session.
//
// Elden Ring greys both items of the tab, "Quit Game" and "Return to Desktop", while the session has a member or the
// party counts two or more (kPartyOrGuests), so nobody can leave a multiplayer session through the menu. A Prepare to
// Co-op session is a game session from its first moment, even with the host alone in it: the items were grey for every
// player of it. (Dark Souls III has the same rule for its one item.)
//
// The game's rule stands while somebody else is in the session (the user, 28 December 2026, as in Dark Souls 1, whose own rule
// it is): a guest goes home and a host closes the world with the Vesper Crystal, and can quit then. So nobody leaves in the middle of
// something, and no guest stays in a world whose host is gone. Only a host whose open world has nobody else in it gets the
// answer of a player who is alone. The tab asks in five places: whether each item can be confirmed (kQuitGameCan,
// kQuitDesktopCan), whether they are grey (kQuitGrey, one function for both) and once more when one is pressed (kQuitGameGo,
// kQuitDesktopGo). Every other caller of kPartyOrGuests is untouched. What follows, the question, the save and the way to the
// title or the desktop, is the game's own, and the session ends on that way as it does with any other (session.cpp).

namespace coop::menuquit {

// From coop_install. False (with the reason in the log) when the game's code is not the expected one: the items then
// keep the game's rule.
bool install();
// The answers given so far as "not in multiplayer" (for the log and the tests).
int answered();

}  // namespace coop::menuquit
