// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how the rest of the co-op takes part in a session (session.cpp). A part (the world's flags, the deaths and
// rests, ...) registers itself once, in its install, with the message ids that are its own (protocol.h) and with what it
// wants to be told. Everything here runs on the game's main thread, from the co-op's tick. A null member is not called.
//
// The messages go over Prepare to Co-op's own channel, never over the game's packets: reliable, and in one order for
// everything a player sends. They are handed over during loads too, so `message` may run while no world is loaded.
//
// An invader does not exist for a part: the part is not told of them, they get none of its messages, and in an invader's own
// game it is told nothing at all. A part that has something for invaders says so (`invaders`).

#include <cstdint>
#include <vector>

namespace coop::session {

enum class Role : uint8_t { None, Host, Guest, Invader };

struct Member {
    uint64_t id = 0;
    Role role = Role::None;
};

// The order of a visit. The host: begin (the game's session is up); for each guest joined (let in: our messages reach
// it, its game has not loaded this world yet), arrived (it stands in this world), left. The guest: begin and joined(host)
// (at the host's welcome, before the join and the load), load_ended (it stands in the host's world) and then
// arrived(host), going_home, end.
// The other guests' joined and arrived come to a guest as well, from the host's word. A guest whose join fails gets `end`
// after `begin` and `joined`, with nothing else between. When the session ends for ourselves, `end` stands for everybody's
// `left`.
struct Part {
    const char* name = "";
    uint8_t first = 0, last = 0;  // its message ids, `first` to `last`; 0: none
    // Invaders take part (E42: the world's lasting changes, so that doors stand right for them): the part hears joined and
    // the rest of them too (members() says who is one), `send` reaches them, and in an invader's own game it gets
    // begin(Invader), joined, ready and the rest. What an invader sends is never heard, and `send` sends nothing there.
    bool invaders = false;
    // `world`: a number that is new for each world that is opened, the same in every game of the session.
    void (*begin)(Role role, uint32_t world) = nullptr;
    void (*joined)(uint64_t id) = nullptr;
    // A guest, between the host's welcome and the join: true once the part has all it needs of the host. Asked each
    // frame; a part that is not ready in ten seconds ends the attempt (nothing of the game has changed by then).
    bool (*ready)() = nullptr;
    void (*arrived)(uint64_t id) = nullptr;
    // `data` starts with the Header (protocol.h). `from` is the host or a co-op guest.
    void (*message)(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) = nullptr;
    // A load of ours that keeps the session (a travel, a warp, a death) is asked for: before anything of it runs.
    void (*before_trip)() = nullptr;
    // Our own load is over and we stand in the world: after the arrival and after every trip, host and guest.
    void (*load_ended)() = nullptr;
    // The player leaves, or closes the world: false while something still has to be sent. Asked each frame, three
    // seconds at most.
    bool (*may_leave)() = nullptr;
    // A guest: just before the leave that takes it home. Not called when the game itself ends the session (the link is
    // lost, the title screen): then `end` alone comes.
    void (*going_home)() = nullptr;
    void (*left)(uint64_t id) = nullptr;
    // In every case, last. The guest may still stand in the host's world.
    void (*end)() = nullptr;
};
void add_part(const Part& part);

// Reliable and in order; `data` starts with the Header. `to` 0: every co-op player of the session but us, and the
// invaders when the part that owns the message's id says so. False: nobody to send to.
bool send(uint64_t to, const void* data, uint32_t size);
// The host of the session we are in, our own id when we host, 0 for none.
uint64_t host_id();
// Everybody in the session, ourselves included.
std::vector<Member> members();

}  // namespace coop::session
