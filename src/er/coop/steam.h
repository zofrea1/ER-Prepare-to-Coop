// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Prepare to Co-op's own use of Steam (lobbies, friends, its messages), and the filter in front of the game's.
//
// - Our messages go over a peer-to-peer channel of our own (kChannel), sent and read on a thread of ours: reliable ones
//   in the order they were given, whatever the game is doing. The game thread takes what came in poll().
// - The game's session library sends its frames itself, on a channel of its own (30), unreliable and up to 1,200 bytes: no
//   room for a header of ours, so they are not carried by our channel as in the other editions. Instead the library is
//   given an object that passes everything on to Steam's, except frames to and from players the session has not let in
//   (admit()): those are dropped. So a stranger who knows a player's Steam id reaches none of the game's code.
// - No Steam id is written to the log: tag() names a player there.

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace coop::steam {

constexpr int kChannel = 9;       // ours
constexpr int kGameChannel = 30;  // the game's session library's

// The process is about to end without the game's own SteamAPI_Shutdown: the goodbye, our threads' end, and that call.
void shut_down();

// Before the game's code runs: the import hooks (the tick is the game's SteamAPI_RunCallbacks). `game_tag`,
// `game_net_log`: not used in this edition.
bool install_early(uint32_t app_id, void (*tick)(), const std::string& game_tag, bool game_net_log);
// After dearxan has run, before the game's library may sign in: the filter. False: it is not in (the log says why), and
// there must be no session.
bool install_filter();
// The co-op is installed: the tick runs from here on.
void activate();
// `goodbye` runs when the game shuts Steam down, before our thread sends its last messages.
bool install_close(void (*goodbye)());

bool ready();  // the interfaces are there (asked each frame until they are)
uint32_t app_id();
uint64_t self();
bool online();  // the connection to Steam stands
uint32_t server_time();  // Steam's clock, the same in every game; 0: not known
std::string tag(uint64_t id);  // a short name for the log, "#5d1f": the same in every player's log

// ---------------------------------------------------------------- the filter
// The players whose frames the game's library may send and get. Main thread; up to 16.
void admit(uint64_t id);
void dismiss(uint64_t id);
struct FilterCounts {
    bool used = false;  // the library has asked for its interface
    uint64_t sent = 0, received = 0, send_dropped = 0, receive_dropped = 0, refused = 0;
};
FilterCounts filter_counts();

// ---------------------------------------------------------------- lobbies
using LobbyResult = std::function<void(bool ok, uint64_t lobby)>;
void create_lobby(int max_members, LobbyResult done);  // invisible: found by a search, not shown to friends
using KeyValues = std::vector<std::pair<std::string, std::string>>;
// `answered` false: Steam did not answer (which is not "no such lobby").
// `aside`: the answer is only news for the player. It never keeps another search waiting: when one is asked for that is not aside,
// this one is dropped and its `done` is not called.
void find_lobbies(const KeyValues& equal, int max_results, std::function<void(bool answered, std::vector<uint64_t> lobbies)> done,
                  bool aside = false);
void join_lobby(uint64_t lobby, LobbyResult done);
void leave_lobby(uint64_t lobby);
bool set_lobby_data(uint64_t lobby, const char* key, const char* value);
std::string lobby_data(uint64_t lobby, const char* key);
uint64_t lobby_owner(uint64_t lobby);
std::vector<uint64_t> lobby_members(uint64_t lobby);
bool in_lobby(uint64_t lobby);
void on_lobby_member(std::function<void(uint64_t lobby, uint64_t user, bool entered)> fn);
// A word to everybody in the lobby, through Steam's servers: it needs no link between two players. Up to 4 KB.
bool say_in_lobby(uint64_t lobby, const void* data, uint32_t size);
void on_lobby_word(std::function<void(uint64_t lobby, uint64_t from, const uint8_t* data, uint32_t size)> fn);

// ---------------------------------------------------------------- our messages
bool send(uint64_t to, const void* data, uint32_t size, bool reliable = true);
void poll(const std::function<void(uint64_t from, const uint8_t* data, uint32_t size)>& fn);
// Who may open a link to us: asked at a request, and again (accept_waiting) for the ones that came too early.
void set_accept_check(std::function<bool(uint64_t peer)> fn);
void accept_waiting();
void close(uint64_t peer);  // our channel with this player
const char* link_kind(uint64_t peer);  // for the log: "direct", "over Steam's relay", ...
std::string link_queue(uint64_t peer);  // ... and what of ours still lies there. A join can fail because nothing large gets through
void on_p2p_failed(std::function<void(uint64_t peer, int error)> fn);

// ---------------------------------------------------------------- friends
std::string persona(uint64_t id);  // for the screen, never for the log
bool is_friend(uint64_t id);
void test_stranger(const std::string& tag);  // diagnostics builds: this account counts as no friend of ours (tag(), "" ends it)
bool is_blocked(uint64_t id);  // we have blocked this player, on Steam's list
std::vector<uint64_t> friends();
uint32_t friend_app(uint64_t id);  // the app a friend plays, 0 none
void set_presence(const char* key, const char* value);
void clear_presence();
std::string friend_presence(uint64_t id, const char* key);
bool invite_to_lobby(uint64_t lobby, uint64_t id);
void request_lobby_data(uint64_t lobby);
void on_lobby_invite(std::function<void(uint64_t from, uint64_t lobby)> fn);
void on_join_request(std::function<void(uint64_t from, uint64_t lobby)> fn);
bool open_web(const char* url, bool modal);

}  // namespace coop::steam
