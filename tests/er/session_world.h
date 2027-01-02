// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The offline test of the Elden Ring session (session_test.cpp): what the players' DLLs and the test program share. Each
// player is one copy of session_player.dll, which is src/er/coop/session.cpp with stand-ins for Steam, the game, the
// cut-off and the texts (session_player.cpp). The stand-ins ask this world, which the program plays.

#include "../../src/er/coop/roomlogic.h"
#include "../../src/er/coop/game.h"
#include "../../src/er/coop/invasion.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

struct World {
    virtual double now() = 0;
    virtual void log(int me, const char* level, const char* line) = 0;
    virtual void shown(int me, const std::wstring& line) = 0;
    virtual void session_of_ours(int me, bool active, bool invader) = 0;  // for the game's own notices (notices.h)
    virtual void part(int me, const char* what, uint64_t id, uint32_t number) = 0;  // a call of the test's own part
    virtual void plain_part(int me, const char* what, uint64_t id) = 0;  // ... and of the one that knows no invaders
    virtual bool part_ready(int me) = 0;
    virtual bool part_may_leave(int me) = 0;
    virtual bool part_talks(int me) = 0;  // the part sends numbered messages
    // Steam
    virtual bool online(int me) = 0;
    virtual void admit(int me, uint64_t id, bool in) = 0;
    virtual void create_lobby(int me, int room, std::function<void(bool, uint64_t)> done) = 0;
    virtual void find_lobbies(int me, std::vector<std::pair<std::string, std::string>> equal,
                              std::function<void(bool, std::vector<uint64_t>)> done, bool aside) = 0;
    virtual void join_lobby(int me, uint64_t lobby, std::function<void(bool, uint64_t)> done) = 0;
    virtual void leave_lobby(int me, uint64_t lobby) = 0;
    virtual bool set_lobby_data(int me, uint64_t lobby, const char* key, const char* value) = 0;
    virtual std::string lobby_data(uint64_t lobby, const char* key) = 0;
    virtual std::vector<uint64_t> lobby_members(int me, uint64_t lobby) = 0;  // the owner first
    virtual bool say_in_lobby(int me, uint64_t lobby, const void* data, uint32_t size) = 0;
    virtual void lobby_words(int me, std::function<void(uint64_t, uint64_t, const uint8_t*, uint32_t)> fn) = 0;
    virtual bool send(int me, uint64_t to, const void* data, uint32_t size, bool reliable) = 0;
    virtual void poll(int me, const std::function<void(uint64_t, const uint8_t*, uint32_t)>& fn) = 0;
    virtual void accept_check(int me, std::function<bool(uint64_t)> fn) = 0;
    virtual void accept_waiting(int me) = 0;
    virtual void close(int me, uint64_t peer) = 0;
    virtual bool is_friend(int me, uint64_t id) = 0;
    virtual void invited(int me, uint64_t from) = 0;  // the session hands on a friend's invitation
    // The game
    struct View {
        bool in_game, loading, standing, own_world, quit, on_trip;
        int state, protocol;
        coop::game::Place at;
        uint32_t grace;
        int level;
        bool down, boss, combat, closed, travels;
        int storys;
        bool sign, persons;  // on the way into a fight at a sign; in there
    };
    virtual View view(int me) = 0;
    virtual bool data(int me, uint32_t* regulation, int* maps) = 0;
    virtual bool member(int me, uint64_t id) = 0;
    virtual std::vector<uint64_t> game_members(int me) = 0;  // of the game's session, ourselves too
    virtual int last_place(int me) = 0;  // the highest place that somebody has in the game's session
    virtual bool create(int me, int max) = 0;
    virtual bool invitation(int me, uint8_t out[8]) = 0;
    virtual bool join(int me, const uint8_t invitation[8], const coop::game::Place& at, int max, bool invader) = 0;
    virtual bool spot(int me, bool whatever_boss, coop::game::Place* out) = 0;
    virtual float metres(int me, const coop::game::Place& a, const coop::game::Place& b) = 0;
    virtual bool move(int me, const coop::game::Place& to) = 0;
    virtual bool rune_arcs(int me, int n) = 0;
    virtual std::vector<coop::invasion::Held> blocks_of(int me, uint64_t owner) = 0;
    virtual bool give_block(int me, uint32_t block, uint64_t to) = 0;
    virtual bool is_blocked(int me, uint64_t id) = 0;
    virtual void undo_join(int me) = 0;
    virtual void leave(int me) = 0;
    virtual void abort(int me) = 0;
    virtual bool ask_way_home(int me) = 0;
    virtual bool way_home_counted(int me) = 0;
    virtual bool fallen(int me) = 0;
    virtual bool scene_plays(int me) = 0;
    virtual void send_away(int me, uint64_t id) = 0;
    virtual bool travel(int me, uint32_t grace) = 0;
    virtual void rules(int me, const coop::game::Rules& rules) = 0;
    virtual void game_tick(int me) = 0;
    virtual bool allow_sessions(int me) = 0;
    virtual int sign_in_state(int me) = 0;
    virtual bool sign_in(int me) = 0;
    // Free play's hold on the game (freeplay.h)
    virtual bool vault_there(int me) = 0;
    virtual void arm(int me) = 0;
    virtual int arming(int me) = 0;  // as freeplay::Arming
    virtual void give_up(int me) = 0;
    virtual bool request_title(int me) = 0;
    virtual unsigned title_entries(int me) = 0;
};

inline uint64_t id_of(int player) { return 0x0110000100000000ull + 1 + static_cast<uint64_t>(player); }
inline int player_of_id(uint64_t id) { return static_cast<int>(id - 0x0110000100000000ull) - 1; }

struct PeerView {
    uint64_t id;
    std::wstring name;
    bool arrived, loading;
    uint32_t grace;
    int rtt;
    uint32_t region;
    bool travels;
    bool invader;
};
struct Player {  // what session_player.dll gives the program
    void (*configure)(const char* password, int max_players, bool free_play, int test_protocol);
    void (*friends)(const char* password, int max_players, int test_protocol, bool list, bool join, bool only);  // configure, too
    void (*tick)();
    void (*host)();
    void (*join)();
    void (*look_ahead)();
    void (*leave)();
    void (*leave_for_journey)();
    bool (*free_entry)();
    bool (*active)();
    bool (*in_session)();
    bool (*with_others)();
    bool (*hosting)();
    bool (*offer)(uint64_t* who, uint32_t* grace);
    bool (*travel_to)(uint32_t grace);
    bool (*join_friend)(uint64_t id);
    bool (*join_there)(uint64_t id);  // the world this friend is a guest in
    bool (*door)();                   // friend_world().door
    bool (*invite)(uint64_t id);
    void (*world)(bool* hosting, bool* open, bool* guest, int* players);  // friend_world
    bool (*rules_active)();
    void (*peers)(std::vector<PeerView>* out);
    // Invasions.
    void (*invasions)(bool allow, int gap, int extra, int cooldown, bool rewards);  // configure, too
    void (*invade)();
    bool (*invader)();
    const coop::invasion::View& (*invasion)();
    bool (*no_travel)();
    bool (*no_rest)();
    bool (*fallen_waits)();
    void (*rest_begins)();
    void (*memory_used)();
    void (*fingers)(bool on);
    bool (*tome)();                    // the Ominous Tome is used; false: it cannot be
    int (*law)();                      // session::law: the page, + 16 in free play, + 32 our hand is up
    int (*hand)(uint64_t id);          // the others': 0, 1; -1 not here
    const char* (*hunt_refusal)();
    void (*rules)(bool* host, bool* guest, bool* invader);
    void (*set_net)(int rate, bool ready);  // configure, too
    int (*net)();
    // Free play.
    void (*free_play)(const char* realm, bool test_machine);  // configure, too: FreePlay on, no password
    void (*settings)(const char* password, bool free_play, bool invaders);  // the settings page (reconfigure)
    bool (*free_in)();
    bool (*free_world)();
    bool (*friends_see_free)();  // friend_world
    bool (*free_rules)();        // what the co-op was told (set_free_rules)
    bool (*lists_aside)();
    int (*discovery)();                                    // item_discovery
    void (*open_to)(bool invaders, bool bonus);            // the settings page: AllowInvaders, InvasionDiscoveryBonus
    void (*friend_lines)(bool looked, bool entering, bool elsewhere);  // what the friends list says (set_friend_lines)
    void (*tell_elsewhere)();
    // session::question: what (worldwords.h), and the open worlds and players it would name; -1: not known.
    int (*question)(bool lantern, int* worlds, int* players);
};
using GetPlayer = const Player* (*)(World* world, int me);
