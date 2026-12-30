// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Steam friends on the Co-op page. Friends who are playing Prepare to Co-op are listed there; choosing one
// whose world is open joins it without the password, and a host chooses one who is in no world to invite them.
//
// How the games find each other: each leaves one line of words for its Steam friends (Steam's "rich presence", which Steam
// shows to the player's friends who play the same game, and to nobody else): that Prepare to Co-op runs, its version, and
// whether its world is open. No search, no lobby and no server of ours is asked, so nobody but a friend learns anything,
// and no lobby says who a host is. The way in is the friend's knock at the host (session.h, join_friend), and an invitation
// is our own message to the friend's game. Nothing stands in Steam's own friends window, and Steam's own invitations are not
// used: Steam would start the game for them with Easy Anti-Cheat and without the mod.
//
// ShowFriends off: nothing is left for friends, nothing is read, nobody is listed, and no friend's knock is answered.

#include <cstddef>
#include <cstdint>
#include <string>

namespace coop::friends {

constexpr int kSlots = 6;  // friends listed at once

struct Settings {
    bool on = false;         // ShowFriends
    bool see_where = false;  // FriendsSeeWhere: the words also say our last grace and how many are in our world (as host)
    std::string mod;         // our version, and the protocol we speak
    uint32_t protocol = 0;
};
void start(const Settings& s);
void tick();  // the co-op tick (game thread)

// The join button. An invitation, the latest, is taken first (false: there is none). Game thread.
bool join_invited();
// "Who can join" on friends alone: joins a friend who invited us, else the first friend whose world is open; says so when
// there is none. Game thread.
void join_best();

// For session::FriendLines. looked: the friends have all been looked at once since the game started (true also with the list
// off). entry_notice: a friend is playing, and the player reads so (whom notices() has no line for is told of here).
// tell_open_worlds: after a join that found no world, whose world is open to us.
bool looked();
bool entry_notice();
void tell_open_worlds();

// The Co-op page's lines (SettingsMenuRow). The summary line is always there; a friend's line while there is one.
void row_summary(wchar_t* out, int size);
void help_summary(wchar_t* out, int size);
bool slot_shown(int slot);
void slot_label(int slot, wchar_t* out, int size);
void slot_value(int slot, wchar_t* out, int size);
void slot_help(int slot, wchar_t* out, int size);
void slot_action(int slot);
template <int N> bool shown() { return slot_shown(N); }
template <int N> void label(wchar_t* out, int size) { slot_label(N, out, size); }
template <int N> void value(wchar_t* out, int size) { slot_value(N, out, size); }
template <int N> void help(wchar_t* out, int size) { slot_help(N, out, size); }
template <int N> void action() { slot_action(N); }

// Diagnostics: `friends` writes what the game sees to the log; `friends fake NAME KIND` a stand-in friend for a test on one
// PC (KIND: idle, open, asks, full, guest, old, invite); `friends clear`; `friends choose N` is A on line N. Stand-ins need
// ShowFriends and are never joined.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::friends
