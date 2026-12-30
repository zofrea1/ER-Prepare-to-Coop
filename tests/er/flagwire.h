// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// What flagwire_test.cpp, homewire_test.cpp and ending_test.cpp call in each player's copy of flagwire_player.cpp.

#include <cstdint>
#include <string>
#include <type_traits>

#include <windows.h>

using SendFn = void (*)(uint64_t from, uint64_t to, const void* data, uint32_t size);

struct Wire {
    bool (*start)(uint64_t self, SendFn send);  // the co-op's install; player 1 hosts
    void (*begin)(uint32_t world);
    void (*joined)(uint64_t id);
    bool (*ready)();
    void (*load)(int visiting);  // a load into the host's world (1) or home (0)
    void (*end)();
    void (*message)(uint64_t from, const void* data, uint32_t size);
    void (*tick)();
    void (*script)(uint32_t flag, bool on);     // the game's own script sets a flag
    void (*event)(uint32_t id);                 // ... and this is the event that runs (0: none)
    void (*script_told)(uint32_t first, uint32_t last, bool on);  // ... with an instruction that tells everybody itself
    int (*told)(uint32_t* flags, bool* on, int room);  // what left as packet 1A since the last question
    void (*foe)(uint32_t entity, int health, int most, int runs);  // the only character of this game; 0: none. Who runs it: 0 nobody, 1 this game, 2 another
    void (*helper)(uint32_t flag);              // a helper of the story is out: their flag, 0 nobody
    bool (*owners)(uint32_t flag, bool on);     // flagstore::set_owners
    void (*rests)();                            // a rest begins here
    int (*flags_go)();                          // ... and comes to the flags of the moment. How often the marker went out behind it
    void (*talk)(uint32_t flag, bool on);       // a talk of this player sets a flag
    void (*object)(uint32_t flag, bool on);     // a door, a lever
    void (*talk_counts)(uint32_t first, uint32_t bits, uint32_t value);    // a talk writes a number over several flags
    void (*script_counts)(uint32_t first, uint32_t bits, uint32_t value);  // a script does
    uint64_t (*writer)(uint32_t flag, uint32_t* by);  // by: kind, id, map, slot
    void (*packet_1a)(uint32_t flag, bool on);  // the game's own packet comes
    void (*map)(uint32_t block, bool loaded, bool mine);  // the map of these flags: is it loaded here, does this game own it
    void (*script_22)(uint32_t flag, bool on);  // script(), by an event whose flags the game queues for the host
    int (*sends_22)(uint32_t* flags, bool* on, int room);              // a guest's frame ends: what packet 22 has in it
    void (*packet_22)(const uint32_t* flags, const bool* on, int n);   // ... and it comes
    int (*here)(uint32_t flag);                 // how often this was taken for our own game's deed, since the last question
    void (*packet_43)(uint32_t flag, bool on);  // ... the one with the host's blocks: in it, this flag is so
    void (*packet_10)(uint32_t flag, bool on);  // ... the whole copy of the host's flags once more, in the visit
    void (*block_away)(uint32_t block);
    void (*memory)(uint32_t flag, bool on);     // it is so in the save that is loaded, in the copy of the host's flags
    bool (*get)(uint32_t flag);
    // The items of the world, as this game makes them for its player. `flag`: the mark of the lot.
    bool (*lies)(uint32_t flag, int roll);  // the map is loaded and rolls the lot (the game has two such functions)
    void (*take)(uint32_t flag, int type);  // what lay there is taken: 1 laid down by a player, 2 an enemy's, 3 treasure
    void (*gone)(uint32_t flag, int type);  // the game's packet 2C: the host says that it is gone
    bool (*reward)(uint32_t flag);          // a script gives the lot; true: there was something to give
    bool (*own)(uint32_t flag);             // the flag in this player's own world
    bool (*before_us)(uint32_t flag);       // on in the host's world since before this player came
    bool (*alarm)();
    int (*errors)();

    // The endings (ending_test.cpp). `as`: 0 nobody's session, 1 host, 2 guest, 3 invader.
    void (*session_is)(int as);                 // what the session's part of the co-op says of us
    void (*begin_as)(int as, uint32_t world);
    void (*game_session)(int up, int role);     // the game's own: CSSessionManager +8 and +0Ch
    void (*way)(int way, uint32_t flag, bool on);
    int (*step)(double seconds);                // one frame of the world: 1 an ending began, 2 the next journey, 0 nothing
    void (*world_is)(bool stands, bool own, bool quits, int slot);
    int (*leaves)();                            // how often the session was told to close since the last question
    uint32_t (*held)();
    uint64_t (*own_flags)();                    // a sum over all flags of this player's own world

    // What goes home (homewire_test.cpp).
    void (*no_home)(bool yes);                     // the test key TestNoHomeWrites
    void (*stands_at)(uint32_t map);               // 0: nowhere
    void (*friend_in)(uint32_t map);               // where another player is in a fight, as this game knows it; 0: none is
    bool (*fights)();                              // whether this game says so of its own player
    void (*loads)(bool yes);                       // a load runs; the game still names the old place
    void (*event_in)(uint32_t id, uint32_t map);   // the event that runs and its map
    void (*by_talk)(uint32_t flag, bool on);
    void (*by_object)(uint32_t flag, bool on);
    void (*other_thread)(uint32_t flag, bool on);  // script(), on a thread of its own
    void (*own_flags_in_use)();                    // as in the middle of a load, and nobody is told of it
    void (*going_home)();
    bool (*home_counts)();                         // what is done now can count at home
    void (*clock)(double seconds);
    void (*paid)(uint32_t flag);                   // the giver's word: this lot's own flag has just gone on in the own world
    void (*talks)(uint32_t talk);                  // whose talk by_talk() and talk() are, from now on
    void (*has_lot)(uint32_t lot);                 // this player has had it
    void (*unhad)(uint32_t flag, bool yes);        // whoever this flag says is dead has left something that is not had yet
    int (*heard)(uint32_t flag, uint32_t event, uint32_t map);  // how often leavings.cpp was told of it, since the last question
    uint32_t (*lot)(int which);                    // the next one that this player is to be given (0), that the others are told of (1)
    void (*waits)(bool yes);                       // the giver still has something for this player
    void (*can_take)(bool yes);                    // the player stands and can be given something
    int (*shuts)();                                // how often the other sides were shut, since the last question
    void (*at_grace)(uint32_t flag);               // the player touches the grace, or sits down there
    bool (*lit_by_another)(uint32_t flag);         // another player's message says that they lit it: is it done with
    int (*tells_of_graces)();                      // how many graces the others were to be told of, since the last question
    bool (*saved)(uint32_t flag);                  // the own world's flag, as a save made now has it
    void (*side)(uint32_t flag, bool on);          // what shuts the other side of a gift, at the visit's end; 0: nothing
    void (*last_grace)(uint32_t entity);           // the own world's last grace
    void (*leaving)(bool yes);                     // the session is over, or its end was asked for
    int (*packets)();                              // what the game was asked to send of flags that went home
    int (*lines)(const char* with);                // how many lines of the log on the own world began so
    bool (*shuts_a_way)(uint32_t mark);
    bool (*pays)(uint32_t talk, uint32_t item);    // a talk takes something out of the bag: may it
    uint32_t (*another)();                         // the talk of another player that has changed something, since the last question
    void (*friend_in_there)(bool yes);             // the host is in a fight at a sign, and a friend too
};

// How a flag can be turned on, as far as we know. The numbers of the game's functions: map-events.md.
enum Way {
    kByScript,    // an event script (EMEVD 2003), through 5D3410
    kByTalk,      // a talk script, an object, the engine: 5D3410 with no event running
    kByOwnWorld,  // 5D3600: into the own world's flags from inside a visit
    kBy1A,        // the game's packet 1A, from anybody in the session
    kBy22,        // the game's packet 22, from a guest to the host
    kByCopy,      // the host's flags copied over ours: packets 10 and 43
    kByMemory,    // written where the flags in use lie, past 5D3410 (5D3540, 5D27E0, 5D2CA0)
    kByReceived,  // our own way in for another game's flag, asked for this one
    kByAsking,    // our own question for an ending that waited
    kWaysInGame,
    kByMessage = kWaysInGame,  // a broken or forged message of ours: a change (the test makes it)
    kByOurCopy,                // the same: the full copy
    kWays
};

inline bool load_wire(int id, const std::string& folder, const char* name, Wire* w) {
    const std::string copy = folder + "/" + name + std::to_string(id) + ".dll";
    if (!CopyFileA((folder + "/flagwire_player.dll").c_str(), copy.c_str(), FALSE)) return false;
    const HMODULE m = LoadLibraryA(copy.c_str());
    if (!m) return false;
    const auto get = [m](const char* what, auto* fn) {
        *fn = reinterpret_cast<std::remove_pointer_t<decltype(fn)>>(GetProcAddress(m, what));
        return *fn != nullptr;
    };
    return get("wire_start", &w->start) && get("wire_begin", &w->begin) && get("wire_joined", &w->joined) &&
           get("wire_ready", &w->ready) && get("wire_load", &w->load) && get("wire_end", &w->end) &&
           get("wire_message", &w->message) && get("wire_tick", &w->tick) && get("wire_script", &w->script) &&
           get("wire_helper", &w->helper) && get("wire_owners", &w->owners) && get("wire_rests", &w->rests) && get("wire_flags_go", &w->flags_go) && get("wire_talk", &w->talk) && get("wire_object", &w->object) && get("wire_talk_counts", &w->talk_counts) &&
           get("wire_script_counts", &w->script_counts) && get("wire_writer", &w->writer) &&
           get("wire_event", &w->event) && get("wire_map", &w->map) && get("wire_script_22", &w->script_22) &&
           get("wire_sends_22", &w->sends_22) && get("wire_packet_22", &w->packet_22) && get("wire_here", &w->here) &&
           get("wire_packet_43", &w->packet_43) && get("wire_packet_10", &w->packet_10) &&
           get("wire_block_away", &w->block_away) && get("wire_memory", &w->memory) && get("wire_packet_1a", &w->packet_1a) && get("wire_get", &w->get) &&
           get("wire_alarm", &w->alarm) && get("wire_errors", &w->errors) && get("wire_lies", &w->lies) &&
           get("wire_take", &w->take) && get("wire_gone", &w->gone) && get("wire_reward", &w->reward) &&
           get("wire_own", &w->own) && get("wire_before_us", &w->before_us) &&
           get("wire_session_is", &w->session_is) && get("wire_begin_as", &w->begin_as) &&
           get("wire_game_session", &w->game_session) && get("wire_way", &w->way) && get("wire_step", &w->step) &&
           get("wire_world_is", &w->world_is) && get("wire_leaves", &w->leaves) && get("wire_held", &w->held) &&
           get("wire_own_flags", &w->own_flags) && get("wire_no_home", &w->no_home) &&
           get("wire_waits", &w->waits) && get("wire_can_take", &w->can_take) && get("wire_stands_at", &w->stands_at) && get("wire_friend_in", &w->friend_in) && get("wire_fights", &w->fights) &&
           get("wire_loads", &w->loads) && get("wire_event_in", &w->event_in) && get("wire_by_talk", &w->by_talk) &&
           get("wire_by_object", &w->by_object) && get("wire_other_thread", &w->other_thread) &&
           get("wire_own_flags_in_use", &w->own_flags_in_use) && get("wire_going_home", &w->going_home) && get("wire_home_counts", &w->home_counts) &&
           get("wire_clock", &w->clock) && get("wire_paid", &w->paid) && get("wire_talks", &w->talks) &&
           get("wire_has_lot", &w->has_lot) && get("wire_unhad", &w->unhad) && get("wire_heard", &w->heard) && get("wire_lot", &w->lot) && get("wire_shuts", &w->shuts) && get("wire_packets", &w->packets) &&
           get("wire_at_grace", &w->at_grace) && get("wire_lit_by_another", &w->lit_by_another) && get("wire_tells_of_graces", &w->tells_of_graces) && get("wire_saved", &w->saved) && get("wire_side", &w->side) && get("wire_last_grace", &w->last_grace) && get("wire_leaving", &w->leaving) &&
           get("wire_lines", &w->lines) && get("wire_shuts_a_way", &w->shuts_a_way) &&
           get("wire_pays", &w->pays) && get("wire_another", &w->another) &&
           get("wire_friend_in_there", &w->friend_in_there) && get("wire_script_told", &w->script_told) &&
           get("wire_told", &w->told) && get("wire_foe", &w->foe);
}
