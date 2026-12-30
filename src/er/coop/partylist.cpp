// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: the party record (CS::PartyMemberInfo, [GameMan+D90h]) with 72 entries, as the other editions have it.
//
// The game makes one of 1A8h bytes with GameMan: the vtable; +8 the friends', +Ch the invaders' and +14h all entries in use;
// +28h six entries of 30h; and from +148h on its own fields (five handles of summoned characters, their count +170h, the fight
// of a sign from +174h on). More entries need the room of those fields, so they move in front of the record: its memory is 60h
// longer there, the game's pointer is 60h into it, and what the game has at +o it finds at +o - 1A8h. Every access has a
// 32-bit displacement, so only that number of the instruction changes. The entries are gone through by index or by a pointer
// that goes on by 30h; each such walk has its six (or five, where the last one moves up) as a number: 66 more.
//
// partysites.inc has the places. They were found by following the record through every function that gets it, from what the
// getter (67B5D0) returns, from GameMan's own update and from the constructor, switches included; and the other way round: every
// access to +148h..+1A7h in the record's own functions that is not in the list was looked at and belongs to another object.
// (Dark Souls III taught that: two small functions among the party's were a character's.) Not in the list because nothing
// limits them: readers by index, which go by +14h.
#include "partylist.h"

#include "log.h"
#include "peek.h"
#include "undo.h"

#include <iterator>

namespace coop::partylist {
namespace {

struct Place {
    const addr::Site* site;
    uint8_t at, size;  // the number in the instruction
    bool field;        // a displacement; else a bound
};
const Place kPlaces[] = {
#define FIELD(name, at) {&addr::name, at, 4, true},
#define ENTRIES(name, at, size) {&addr::name, at, size, false},
#include "partysites.inc"
#undef FIELD
#undef ENTRIES
};
constexpr int kOwn = 5;  // the places below that have a function of ours

bool g_wide = false, g_npc_test = false;
Undo g_undo;
uintptr_t g_allocate = 0, g_allocator_of = 0;

// The record's memory, with the game's pointer behind the fields that moved.
uintptr_t hk_allocate(uintptr_t, uintptr_t align, uintptr_t heap, uintptr_t r9) {
    const uintptr_t block = reinterpret_cast<uintptr_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t)>(g_allocate)(kBytes, align, heap, r9);
    LOG_INFO("[coop] Party record: the game has made it, with %d entries", kWide);
    return block ? block + kBefore : 0;
}
// At the game's end both ask for the memory as it was given.
uintptr_t hk_allocator_of(uintptr_t record) {
    return reinterpret_cast<uintptr_t (*)(uintptr_t)>(g_allocator_of)(record ? record - kBefore : 0);
}
void hk_free(Regs& r) {
    if (r.rdx) r.rdx -= kBefore;
}

// kPartyAdd, rcx = rdi the record, rdx the handle, esi the kind: is there room?
void hk_room(Regs& r) {
    const uintptr_t record = r.rdi;
    int used = 0;
    for (int i = 0; i < kWide; ++i) used += peek::value<uint32_t>(record + kEntries + i * kEntry, ~0u) != ~0u;
    const uint64_t handle = r.rdx;
    bool has = g_npc_test;
    for (int i = 0; i < kNpcHandles; ++i) has |= peek::value<uint64_t>(record + field(kFieldsFrom + 8 * i), ~0ull) == handle;
    const bool room = room_for(used, static_cast<int>(r.rsi), peek::value<int>(record + field(0x170), 0), has);
    const addr::Site& s = addr::kPartyRoom;  // cmp ebx,[rax+170h] (6 bytes) ; jge rel32
    int32_t no = 0;
    std::memcpy(&no, s.code + 8, 4);
    jump_rva(r, s.rva + s.size + (room ? 0 : static_cast<intptr_t>(no)));
}

bool matches() {
    int bad = 0;
    const auto look = [&bad](const addr::Site& s) {
        if (!addr::matches(s) && ++bad <= 5) LOG_ERROR("[coop] Party record: %s has other bytes than expected", s.name);
    };
    for (const Place& p : kPlaces) look(*p.site);
    for (const addr::Site* s : {&addr::kPartyAlloc, &addr::kPartyAllocCall, &addr::kPartyHeapCall, &addr::kPartyFree, &addr::kPartyRoom}) look(*s);
    if (addr::kPartyRoom.size != 12) ++bad;
    if (bad) LOG_ERROR("[coop] Party record: %d place(s) differ; it keeps the game's %d entries", bad, kGameEntries);
    return !bad;
}

bool change(const Place& p) {
    int32_t v = 0;
    std::memcpy(&v, p.site->code + p.at, p.size);
    v += p.field ? -static_cast<int32_t>(kFieldsEnd) : kWide - kGameEntries;
    return g_undo.change(*p.site, p.at, &v, p.size);  // (the low bytes)
}

}  // namespace

bool install() {
    if (!matches()) return false;
    const uint32_t size = kBytes;
    bool ok = g_undo.redirect_call(addr::kPartyAllocCall, addr::kAllocate, reinterpret_cast<const void*>(&hk_allocate), &g_allocate) &&
              g_undo.redirect_call(addr::kPartyHeapCall, addr::kAllocatorOf, reinterpret_cast<const void*>(&hk_allocator_of), &g_allocator_of) &&
              g_undo.change(addr::kPartyAlloc, 1, &size, sizeof(size)) && g_undo.mid_hook(addr::kPartyFree, &hk_free) &&
              g_undo.mid_hook(addr::kPartyRoom, &hk_room);
    for (const Place& p : kPlaces) ok = ok && change(p);
    if (!ok) {
        LOG_ERROR("[coop] Party record: %s could not be changed (%s); it keeps the game's %d entries", g_undo.last(), last_error(), kGameEntries);
        put_back();
        return false;
    }
    g_wide = true;
    return true;
}

void put_back() {
    g_undo.put_back();
    g_wide = false;
}

int entries() { return g_wide ? kWide : kGameEntries; }
int field(int offset) { return g_wide ? moved(offset) : offset; }
int sites() { return static_cast<int>(std::size(kPlaces)) + kOwn; }
void set_npc_test(bool on) { g_npc_test = on; }

}  // namespace coop::partylist
