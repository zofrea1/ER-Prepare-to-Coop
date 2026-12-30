// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// For the offline tests: the hook toolkit without a game, and a flag manager in the game's layout (std::map's nodes are
// the game's trees) with the game's functions replaced by our own. The test includes flagstore.cpp itself, before this.

#include <intrin.h>

#include <cstdarg>
#include <cstdio>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <vector>

#define DEFINE_SITE(name) addr::Site addr::name{};
ER_ADDRESSES(DEFINE_SITE)
#undef DEFINE_SITE

namespace fake {
inline int g_errors = 0;                    // LOG_ERROR lines
inline std::map<uintptr_t, void*> g_hooks;  // the function -> what is hooked in front of it
inline std::map<uintptr_t, uintptr_t> g_bodies;  // a function with an entry of its own (below) -> what it does unhooked
inline const char* g_no_hook = "";          // the site of this name takes no hook
inline std::string g_last_error_line;
inline std::vector<std::string> g_home_lines;  // what the log says of our own world
inline std::vector<std::string>* g_lines = nullptr;  // for every line of the log
struct Redirected {
    uintptr_t target;
    const void* to;
};
inline std::map<uintptr_t, Redirected> g_calls;  // the call instruction -> where it goes now
inline std::map<uintptr_t, coop::MidFn> g_mids;  // the instruction -> what looks at the registers before it
}  // namespace fake

void log_write(const char* level, const char* fmt, ...) {
    const bool error = level[0] == 'e';
    const bool home = std::strncmp(fmt, "[home]", 6) == 0;
    if (!error && !home && !fake::g_lines) return;
    char s[1000];
    va_list a;
    va_start(a, fmt);
    std::vsnprintf(s, sizeof(s), fmt, a);
    va_end(a);
    if (fake::g_lines) fake::g_lines->push_back(s);
    if (home && !error) fake::g_home_lines.push_back(s);
    if (!error) return;
    ++fake::g_errors;
    fake::g_last_error_line = s;
    std::printf("   log: %s\n", s);
}
namespace core {
uintptr_t image() { return 0; }
const char* last_error() { return "the bytes there are not the expected ones"; }
bool bytes_match(uintptr_t, const void* name, size_t) {
    return !*fake::g_no_hook || std::strcmp(static_cast<const char*>(name), fake::g_no_hook) != 0;
}
bool redirect_call(uintptr_t site, uintptr_t target, const void* fn, uintptr_t*) {
    fake::g_calls[site] = {target, fn};
    return true;
}
bool mid_hook(uintptr_t rva, const uint8_t* name, size_t, MidFn fn) {
    if (*fake::g_no_hook && std::strcmp(reinterpret_cast<const char*>(name), fake::g_no_hook) == 0) return false;
    fake::g_mids[rva] = fn;
    return true;
}
bool read(uintptr_t at, void* out, size_t n) {
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(at), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void* detour(uintptr_t rva, const uint8_t* name, size_t, void* hook) {
    if (*fake::g_no_hook && std::strcmp(reinterpret_cast<const char*>(name), fake::g_no_hook) == 0) return nullptr;
    fake::g_hooks[rva] = hook;
    const auto it = fake::g_bodies.find(rva);
    return reinterpret_cast<void*>(it == fake::g_bodies.end() ? rva : it->second);  // "the original"
}
}  // namespace core

namespace fake {
using namespace coop;

template <class T>
uintptr_t at(T p) {
    return reinterpret_cast<uintptr_t>(p);
}
// A site whose expected "bytes" are its name (detour, above).
template <class T>
addr::Site site(T p, const char* name = "test") {
    return addr::Site{at(p), reinterpret_cast<const uint8_t*>(name), 5, false, name};
}
// The game's code calls `fn`: through the hook in front of it.
template <class R, class... A, class... B>
R call(R (*fn)(A...), B... a) {
    const auto it = g_hooks.find(at(fn));
    return (it == g_hooks.end() ? fn : reinterpret_cast<R (*)(A...)>(it->second))(static_cast<A>(a)...);
}

// The call instruction at `site`, which calls `fn` in the game's code.
template <class R, class... A, class... B>
R call_at(const addr::Site& site, R (*fn)(A...), B... a) {
    const auto it = g_calls.find(site.rva);
    if (it == g_calls.end()) return call(fn, static_cast<A>(a)...);
    if (it->second.target != at(fn)) std::abort();  // the redirect was made for another function
    return reinterpret_cast<R (*)(A...)>(const_cast<void*>(it->second.to))(static_cast<A>(a)...);
}

struct Slot {
    uint32_t type = 0;
    uintptr_t at = 0;
};
using Tree = std::map<uint32_t, Slot>;
using Visited = std::map<uint32_t, uintptr_t>;
static_assert(sizeof(Tree) == 16 && sizeof(Visited) == 16);

alignas(16) inline uint8_t g_man[0x270];
alignas(16) inline uint8_t g_session[0x100];
inline uintptr_t g_man_ptr = at(g_man), g_session_ptr = at(g_session);
inline std::vector<uint8_t> g_pool(size_t{0x394B} * 125);
inline std::vector<std::unique_ptr<uint8_t[]>> g_buffers;
inline Tree& tree() { return *reinterpret_cast<Tree*>(g_man + 0x38); }
// The manager that the game's code was called with, which may be a copy of ours (flagstore's OwnView). 0: ours.
inline Tree& tree_of(uintptr_t man) { return man ? *reinterpret_cast<Tree*>(man + 0x38) : tree(); }
inline int g_tree_changes = 0;  // how often the game has put a block to another place
inline Visited& visited() { return *reinterpret_cast<Visited*>(g_man + 0x158); }
inline Visited& fight_store() { return *reinterpret_cast<Visited*>(g_man + 0x170); }  // a person's world, state 2
inline Visited& far_store() { return *reinterpret_cast<Visited*>(g_man + 0x188); }     // own blocks without a place in the pool
inline int& state() { return *reinterpret_cast<int*>(g_man + 0x78); }
inline int& role() { return *reinterpret_cast<int*>(g_session + 0xC); }
inline int& on() { return *reinterpret_cast<int*>(g_session + 0x8); }

inline bool g_liar = false;    // the game's "is it own" says no when it is
inline bool g_astray = false;  // the game's function writes into the pool as well
inline std::map<uint32_t, uint32_t> g_own_index;  // block -> its place in the pool

inline uint32_t pool_index(uint32_t block) {
    return g_own_index.emplace(block, static_cast<uint32_t>(g_own_index.size())).first->second;
}
// 5D4B90 and 5D4CC0: the digits of a flag -> where its block lies in our own world's store.
inline uint32_t game_index(uintptr_t, uint32_t a, uint32_t b, uint32_t c) {
    const auto it = g_own_index.find((a * 100 + b) * 10 + c);
    return it == g_own_index.end() ? ~0u : it->second;
}
inline uint32_t game_index_of_tile(uintptr_t, uint32_t world, uint32_t size, uint32_t a, uint32_t b, uint32_t c) {
    const auto it = g_own_index.find(((world * 10 + size) * 100 + a) * 1000 + b * 10 + c);
    return it == g_own_index.end() ? ~0u : it->second;
}
inline uint8_t* bytes_of(uint32_t block, uintptr_t man = 0) {
    Tree& all = tree_of(man);
    const auto it = all.find(block);
    if (it == all.end()) return nullptr;
    return it->second.type == 1 ? g_pool.data() + it->second.at * 125 : reinterpret_cast<uint8_t*>(it->second.at);
}
inline std::vector<uint32_t> g_packets;  // what the game was asked to tell the others (a guest: packet 22)
inline std::vector<std::pair<uint32_t, bool>> g_queue;  // the same with its value, until the frame's end (5D3140)
inline void game_set(uintptr_t man, const uint32_t* flag, uint8_t value, const void*, uint8_t everyone, uint64_t, uint64_t) {
    if (everyone) g_packets.push_back(*flag);
    if (everyone) g_queue.push_back({*flag, value != 0});
    if (everyone && man) ++*reinterpret_cast<uint64_t*>(man + 0xD0);  // the list's own count
    if (g_astray) g_pool[4321] ^= 1;
    uint8_t* b = bytes_of(*flag / 1000, man);
    if (!b) return;
    uint8_t& x = b[flagtable::byte_of(*flag)];
    x = static_cast<uint8_t>(value ? x | flagtable::bit_of(*flag) : x & ~flagtable::bit_of(*flag));
}
// 5D3410 where it is called: our own code calls it by its address too, and goes through the hook like the game.
inline void game_set_entry(uintptr_t man, const uint32_t* flag, uint8_t value, const void* name, uint8_t everyone,
                           uint64_t a6, uint64_t a7) {
    const auto it = g_hooks.find(at(&game_set_entry));
    (it == g_hooks.end() ? &game_set : reinterpret_cast<decltype(&game_set)>(it->second))(man, flag, value, name,
                                                                                          everyone, a6, a7);
}
// An object's call of 5D3410: the hook looks where it returns to. So the call is made here, straight to the hook, and what
// it returns to is asked of a stand-in once (set_up).
inline uintptr_t g_returns_to = 0;
inline volatile int g_calls_made = 0;  // a talk's and an object's, each of which asks for a packet
__declspec(noinline) inline void asks_where(uintptr_t, const uint32_t*, uint8_t, const void*, uint8_t, uint64_t, uint64_t) {
    g_returns_to = reinterpret_cast<uintptr_t>(_ReturnAddress());
}
__declspec(noinline) inline void an_objects_call(decltype(&game_set) fn, uint32_t flag, bool value) {
    fn(g_man_ptr, &flag, value, nullptr, 1, 0, 0);
    g_calls_made = g_calls_made + 1;
}
inline decltype(&game_set) hooked_set() {
    const auto it = g_hooks.find(at(&game_set_entry));
    return it == g_hooks.end() ? &game_set : reinterpret_cast<decltype(&game_set)>(it->second);
}
inline void object_sets(uint32_t flag, bool value) { an_objects_call(hooked_set(), flag, value); }
// Packet 22's two calls of 5D3410 (C9CC05 puts on, C9CD18 takes off), each a place of its own to return to.
__declspec(noinline) inline void packet_22_on(decltype(&game_set) fn, uint32_t flag) {
    fn(g_man_ptr, &flag, 1, nullptr, 0, 0, 0);
    g_calls_made = g_calls_made + 1;
}
__declspec(noinline) inline void packet_22_off(decltype(&game_set) fn, uint32_t flag) {
    fn(g_man_ptr, &flag, 0, nullptr, 0, 0, 0);
    g_calls_made = g_calls_made + 1;
}
// 5D3530: a number over several flags, the first one its lowest bit (5FB550); not through 5D3410.
inline void game_set_number(uintptr_t man, const uint32_t* flag, uint32_t bits, uint32_t value, const void*) {
    for (uint32_t i = 0; i < bits; ++i) {
        const uint32_t f = *flag + i;
        game_set(man, &f, (value >> i) & 1, nullptr, 0, 0, 0);
    }
}
inline void script_counts(uint32_t first, uint32_t bits, uint32_t value) { game_set_number(g_man_ptr, &first, bits, value, nullptr); }
// EA87F0, one command of a talk: 0 sets a flag, else a number over so many. The talk knows its owner, the owner its number.
struct Command {
    uint32_t flag, bits, value;
};
inline uint32_t g_talk = 226006000;
inline uintptr_t game_talk_does(uintptr_t, uintptr_t command) {
    const Command& c = *reinterpret_cast<const Command*>(command);
    if (c.bits) {
        call_at(addr::kTalkSetsNumber, &game_set_number, g_man_ptr, &c.flag, c.bits, c.value, nullptr);
    } else {
        hooked_set()(g_man_ptr, &c.flag, c.value != 0, nullptr, 1, 0, 0);
        g_calls_made = g_calls_made + 1;
    }
    return 77;
}
inline void talk_does(Command c) {
    alignas(8) uint8_t owner[0x28] = {};
    std::memcpy(owner + 0x20, &g_talk, 4);
    const uintptr_t talk[2] = {0, reinterpret_cast<uintptr_t>(owner)};
    call(&game_talk_does, reinterpret_cast<uintptr_t>(talk), reinterpret_cast<uintptr_t>(&c));
}
inline void talk_sets(uint32_t flag, bool value) { talk_does({flag, 0, value}); }
inline void talk_counts(uint32_t first, uint32_t bits, uint32_t value) { talk_does({first, bits, value}); }
inline void game_calls_set(uint32_t flag, bool value) { game_set_entry(g_man_ptr, &flag, value, nullptr, 0, 0, 0); }
inline void game_received(uintptr_t, const uint32_t* flag, uint8_t value) { game_calls_set(*flag, value != 0); }
inline void packet_1a(uint32_t flag, bool value) { call(&game_received, g_man_ptr, &flag, value); }
inline bool game_is_own(uintptr_t man, const uint32_t* flag) {
    if (g_liar) return false;
    const Tree& all = tree_of(man);
    const auto it = all.find(*flag / 1000);
    if (!state() || it == all.end() || it->second.type != 2) return true;
    const auto index = g_own_index.find(*flag / 1000);  // (one without a place in the pool is known by its buffer)
    const auto far_one = index == g_own_index.end() ? far_store().end() : far_store().find(index->second);
    return far_one != far_store().end() && far_one->second == it->second.at;
}
// 5FADF0, 5FAE70: the block's node out, a new one in. A piece of memory that the game's heap has back begins with the way to
// the next free one, or 0: a look-up that still stands on the node goes left into nothing.
inline void game_put(uintptr_t man, uint32_t block, const Slot& to) {
    Tree& all = tree_of(man);
    ++g_tree_changes;
    if (auto node = all.extract(block)) *reinterpret_cast<uintptr_t*>(at(&node.key()) - 0x20) = 0;
    all.emplace(block, to);
}
inline void game_to_own(uintptr_t man, const uint32_t* flag) {
    const uint32_t block = *flag / 1000, index = pool_index(block);
    const auto far_one = far_store().find(index);
    game_put(man, block, far_one == far_store().end() ? Slot{1, index} : Slot{2, far_one->second});
}
inline bool game_get(uintptr_t man, const uint32_t* flag, const void*) {
    const uint8_t* b = bytes_of(*flag / 1000, man);
    return b && (b[flagtable::byte_of(*flag)] & flagtable::bit_of(*flag)) != 0;
}
inline void game_to_visited(uintptr_t man, uint32_t block) {
    const auto it = visited().find(block);
    if (it != visited().end()) game_put(man, block, {2, it->second});
}
inline bool game_get_own(uintptr_t man, const uint32_t* flag) {  // 5D2660
    if (!*flag) return false;
    const bool is_own = game_is_own(man, flag);
    if (!is_own) game_to_own(man, flag);
    const bool value = call(&game_get, man, flag, nullptr);
    if (!is_own) game_to_visited(man, *flag / 1000);
    return value;
}
inline int g_own_set_broken = 0;  // 5D3600 does not do its work: 1 no write, 2 into both worlds, 3 the block stays our own
inline void game_set_own(uintptr_t man, const uint32_t* flag, bool value, const void* name) {  // 5D3600
    if (!*flag) return;
    const bool is_own = game_is_own(man, flag);
    if (g_own_set_broken == 2) game_set(g_man_ptr, flag, value, name, 0, 0, 0);
    if (!is_own) game_to_own(man, flag);
    if (g_own_set_broken != 1) game_set_entry(man, flag, value, name, 1, 0, 0);
    if (!is_own) game_to_visited(man, *flag / 1000);
    if (g_own_set_broken == 3) game_to_own(g_man_ptr, flag);
}
// 5D2B70 (a rest): 0 over the blocks of the moment in the pool, also when the flags in use lie elsewhere.
inline void game_rests(uintptr_t) {
    for (const auto& [block, index] : g_own_index) {
        if (!flagtable::saved(block * 1000)) std::memset(g_pool.data() + size_t{index} * 125, 0, 125);
    }
}
inline void visit(uint32_t block) {
    g_buffers.push_back(std::make_unique<uint8_t[]>(125));
    const uintptr_t to = at(g_buffers.back().get());
    visited()[block] = to;
    tree()[block] = {2, to};
}
inline void set_up() {
    new (g_man + 0x38) Tree;
    new (g_man + 0x158) Visited;
    new (g_man + 0x170) Visited;
    new (g_man + 0x188) Visited;
    *reinterpret_cast<uint32_t*>(g_man + 0x1C) = 1000;
    *reinterpret_cast<uint32_t*>(g_man + 0x20) = 125;
    *reinterpret_cast<uintptr_t*>(g_man + 0x28) = at(g_pool.data());
    addr::kCSEventFlagMan = site(&g_man_ptr);
    addr::kCSSessionManager = site(&g_session_ptr);
    addr::kSetEventFlag = site(&game_set_entry, "kSetEventFlag");
    g_bodies[at(&game_set_entry)] = at(&game_set);
    addr::kFlagReceived = site(&game_received, "kFlagReceived");
    addr::kFlagBlockIsOwn = site(&game_is_own);
    addr::kFlagBlockToOwn = site(&game_to_own);
    addr::kIsEventFlag = site(&game_get);
    addr::kFlagIndex = site(&game_index);
    addr::kFlagIndexOfTile = site(&game_index_of_tile);
    addr::kOwnWorldGetFlag = site(&game_get_own, "kOwnWorldGetFlag");
    addr::kOwnWorldSetFlag = site(&game_set_own, "kOwnWorldSetFlag");
    addr::kSetFlagNumber = site(&game_set_number);
    static uint8_t number_call;
    addr::kTalkSetsNumber = site(&number_call, "kTalkSetsNumber");
    addr::kTalkDoes = site(&game_talk_does, "kTalkDoes");
    an_objects_call(&asks_where, 0, false);
    addr::kObjectSetsFlag = addr::Site{g_returns_to - 5, nullptr, 5, false, "kObjectSetsFlag"};
    packet_22_on(&asks_where, 0);
    addr::kPacket22On = addr::Site{g_returns_to - 5, nullptr, 5, false, "kPacket22On"};
    packet_22_off(&asks_where, 0);
    addr::kPacket22Off = addr::Site{g_returns_to - 5, nullptr, 5, false, "kPacket22Off"};
}

}  // namespace fake
