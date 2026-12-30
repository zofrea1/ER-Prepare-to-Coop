// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: more than six players in a session.
//
// The game has no table of players that could not be longer. Each is a number in a constructor or a block of memory sized by one,
// and what goes through it asks for the count, or has it once more as a number:
//   - the session's limit is the argument of its own create and join (game.cpp gives it): nothing to change;
//   - the numbers of the players, a list of six: the three functions over it are replaced;
//   - GameDataMan: five records of others, five state bytes, and five bytes inside the object, which move to an array here;
//   - WorldChrMan: the set of player characters, and the one of their horses and spirits (roomlogic.h);
//   - the party record (partylist.cpp);
//   - the HUD: the health last seen of five others (moved), and the tags over the heads: the nearest six;
//   - a joiner's list of those who are there, 16;
//   - the time that the hand-out of the enemies takes (shareout.h);
//   - the game's memory for the network.
// The places, and what was looked at and left alone: map-players.md of the port's workspace. What takes its size from the number
// of blocks of the map, not from the players, is in blockowners.h, and the library's own room for what is sent in sendroom.h.
//
// Only with MaxPlayers above six, and only before the game makes any of it. Then all of the tables are for 64 (roomlogic.h says
// why), and MaxPlayers is only the session's limit and the network's memory.
#include "players.h"

#include "game.h"
#include "shareout.h"
#include "log.h"
#include "partylist.h"
#include "peek.h"
#include "undo.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <vector>

#define NOMINMAX
#include <windows.h>

namespace coop::players {
namespace {

int g_room = kGamePlayers;
int g_asked = kGamePlayers;
bool g_wide = false;
Undo g_undo;

// ---------------------------------------------------------------- numbers in the game's code
struct Number {
    const addr::Site* site;
    uint8_t at, size;
    uint32_t was, now;
};
const Number kNumbers[] = {
    // GameDataMan's constructor
    {&addr::kPlayerSlotsAlloc, 1, 4, kSlotsHead + 5 * kSlotBytes, kSlotsHead + kSlots * kSlotBytes},
    {&addr::kPlayerSlotsLoop, 3, 1, 5, kSlots},
    {&addr::kPlayerSlotsCount, 4, 4, 5, kSlots},
    // a slot against the last one
    {&addr::kSlotOther, 2, 1, 4, kSlots - 1},
    {&addr::kSlotFree, 2, 1, 4, kSlots - 1},
    {&addr::kSlotOfMember, 2, 1, 4, kSlots - 1},
    {&addr::kSlotOfNumber, 2, 1, 4, kSlots - 1},
    {&addr::kSlotByteAskSlot, 2, 1, 4, kSlots - 1},
    {&addr::kSlotByteSetSlot, 2, 1, 4, kSlots - 1},
    {&addr::kSlotTake, 2, 1, 4, kSlots - 1},
    // the number of slots
    {&addr::kSlotCount, 1, 4, 5, kSlots},
    {&addr::kSlotFindFree, 3, 1, 5, kSlots},
    {&addr::kSlotOfNumberEnd, 2, 1, 5, kSlots},
    {&addr::kSlotByteAskEnd, 2, 1, 5, kSlots},
    {&addr::kSlotByteSetEnd, 2, 1, 5, kSlots},
    {&addr::kSlotsFreedLobby, 2, 1, 5, kSlots},
    {&addr::kSlotsFreedHost, 2, 1, 5, kSlots},
    {&addr::kSlotsFreedJoin, 2, 1, 5, kSlots},
    // WorldChrMan's two sets, 10h an entry
    {&addr::kPlayerSetCount, 1, 4, kGamePlayers, kMaxPlayers},
    {&addr::kHelperSetAlloc, 1, 4, 80 * 16, kHelpers * 16},
    {&addr::kHelperSetCount, 1, 4, 80, kHelpers},
    {&addr::kHelperSetClear, 2, 4, 80 * 16, kHelpers * 16},
    // whose spirits have a place
    {&addr::kSpiritPlaces, 1, 1, kGamePlayers, kMaxPlayers},
};
static_assert(kSlots <= 127 && kMaxPlayers <= 127, "most of these are signed bytes");

bool as_known(const Number& n) {
    uint32_t v = 0;
    if (!addr::matches(*n.site) || n.at + n.size > static_cast<int>(n.site->size)) return false;
    std::memcpy(&v, n.site->code + n.at, n.size);
    return v == n.was;
}
bool change(const Number& n) { return g_undo.change(*n.site, n.at, &n.now, n.size); }

// Three where the second number is made from the first by a lea.
//   kPlayerStatesAlloc: mov edx,5 ; lea r8d,[rdx-4]    the bytes, and 1 for the alignment
constexpr uint8_t kStates[] = {0xBA, kSlots, 0, 0, 0, 0x44, 0x8D, 0x42, static_cast<uint8_t>(1 - kSlots)};
//   kPlayerSetAlloc: mov edx,60h ; lea r8d,[rdx-58h]   -> mov edx,400h ; push 8 ; pop r8
constexpr uint32_t kSetBytes = kMaxPlayers * 16;
constexpr uint8_t kSetAlloc[] = {0xBA, kSetBytes & 0xFF, kSetBytes >> 8 & 0xFF, 0, 0, 0x6A, 0x08, 0x41, 0x58};
//   kPlayerSetClear: lea r8d,[rdi+5Ah] (rdi: the count) -> imul r8d,edi,10h
constexpr uint8_t kSetClear[] = {0x44, 0x6B, 0xC7, 0x10};

// ---------------------------------------------------------------- the five bytes inside GameDataMan
// +DAh + slot: a byte for each other player's record. Four functions use it, each after its own test of the slot; the hooks do
// the instruction's work on g_slot_bytes and go on behind it.
uint8_t g_slot_bytes[kSlots] = {};

void store(Regs& r, uintptr_t slot, uint8_t value, const addr::Site& s) {
    if (slot < std::size(g_slot_bytes)) g_slot_bytes[slot] = value;
    jump_rva(r, s.rva + s.size);
}
void hk_byte_free(Regs& r) { store(r, r.rbx, 0, addr::kSlotByteFree); }
void hk_byte_take(Regs& r) { store(r, r.rdx, 0, addr::kSlotByteTake); }
void hk_byte_set(Regs& r) { store(r, r.rcx, 1, addr::kSlotByteSet); }
void hk_byte_ask(Regs& r) {
    r.rax = r.rcx < std::size(g_slot_bytes) ? g_slot_bytes[r.rcx] : 0;
    jump_rva(r, addr::kSlotByteAsk.rva + addr::kSlotByteAsk.size);
}
// GameDataMan's constructor (rbx) has cleared the first five state bytes one by one and is about to clear its five inside.
void hk_slots_made(Regs& r) {
    std::memset(g_slot_bytes, 0, sizeof(g_slot_bytes));
    const uintptr_t states = peek::ptr_at(r.rbx + 0x20);
    const uint8_t none = 0;
    for (int s = kGamePlayers - 1; states && s < kSlots; ++s) write(states + static_cast<uintptr_t>(s), &none, 1);
    LOG_INFO("[coop] More players: the game has made its records of other players, %d of them", kSlots);
}

// ---------------------------------------------------------------- the health last seen of each slot
int32_t g_slot_health[kSlots] = {};
void hk_slot_health(Regs& r) {
    r.rdi = reinterpret_cast<uintptr_t>(g_slot_health);
    jump_rva(r, addr::kSlotHealth.rva + addr::kSlotHealth.size);
}

// ---------------------------------------------------------------- the players' numbers
// The game's object keeps the next number; its list stays empty.
std::mutex g_numbers_lock;
Numbers g_numbers;

void hk_numbers_clear(int* numbers) {
    std::lock_guard<std::mutex> lock(g_numbers_lock);
    numbers[0] = 1;
    g_numbers.clear();
}
int* hk_numbers_take(int* numbers, int* out) {
    std::lock_guard<std::mutex> lock(g_numbers_lock);
    *out = g_numbers.take(numbers, [](int n) { return coop::at<uintptr_t __fastcall(int)>(addr::kRecordOfNumber)(n) != 0; });
    return out;
}
void hk_numbers_drop(int*, int number) {
    std::lock_guard<std::mutex> lock(g_numbers_lock);
    g_numbers.drop(number);
}

// ---------------------------------------------------------------- horses
// The host makes the handle of a new member's horse, with the member's place in the session for its place in the set, and every
// game makes the horse there.
using HandleFn = uint32_t* (*)(uint32_t* out, const uint32_t* who, int set, int place);
uint32_t* hk_horse_handle(uint32_t* out, const uint32_t* who, int set, int place) {
    return coop::at<std::remove_pointer_t<HandleFn>>(addr::kMakeNetHandle)(out, who, set, horse_place(place));
}
// cmp esi,6 ; jge none
void hk_horse_place(Regs& r) {
    const addr::Site& s = addr::kHorsePlace;
    int32_t none = 0;
    std::memcpy(&none, s.code + 5, 4);
    jump_rva(r, s.rva + 9 + (horse_at(static_cast<int>(r.rsi)) ? 0 : static_cast<intptr_t>(none)));
}
// Is this place a player's spirit's? Then its owner's game runs who stands there, else the host's.
bool hk_spirit_slot(const uint32_t* handle) {
    const uintptr_t sets = peek::ptr_at(peek::global(addr::kWorldChrMan) + 0x10D90);
    const uint32_t which = handle[1];
    return sets && which != ~0u && static_cast<int>(which >> 11 & 0xFF) == peek::value<int>(sets + 0x140, -100) + 2 &&
           spirit_at(static_cast<int>(which & 0x7FF));
}

// ---------------------------------------------------------------- everybody at a join
// A joiner's game takes the members of the session it has joined from the library's request, into an array of 16. With more it
// gets none (the library's answer is not looked at) and would add 16 blank ones, without a host among them. So with more than
// 16 the work of that loop is done here.
void hk_join_members(Regs& r) {
    constexpr uint32_t kGames = 16, kMost = kMaxPlayers + 8;
    constexpr size_t kMember = 0xD8, kIsHost = 0xD0;
    alignas(16) static uint8_t members[kMost][kMember];  // (the game's main thread)
    const uintptr_t requests = r.r12, session = r.r14, ask = peek::ptr_at(peek::ptr_at(requests) + 0x18);
    if (!ask) return;
    const auto make = coop::at<void* __fastcall(void*)>(addr::kMemberMake);
    const auto drop = coop::at<void __fastcall(void*)>(addr::kMemberDrop);
    for (auto& m : members) make(m);
    uint32_t count = kMost;
    const uint32_t request = peek::value<uint32_t>(session + 0x28, 0);
    const bool all = reinterpret_cast<bool (*)(uintptr_t, uint32_t, void*, uint32_t*)>(ask)(requests, request, members, &count);
    if (all && count > kGames && count <= kMost) {
        for (uint32_t i = 0; i < count; ++i) {
            coop::at<void __fastcall(uintptr_t, void*)>(addr::kMemberAdd)(session, members[i]);
            if (!members[i][kIsHost]) continue;
            uint64_t id = 0;
            coop::at<void __fastcall(uintptr_t, uint64_t*)>(addr::kMemberIsHost)(session, coop::at<uint64_t* __fastcall(void*, uint64_t*)>(addr::kMemberSteamId)(members[i], &id));
        }
        jump_rva(r, addr::kJoinMembersDone.rva);
        LOG_INFO("[coop] More players: joined a session with %u members", count);
    }
    for (auto& m : members) drop(m);
}

// ---------------------------------------------------------------- the hand-out of the enemies
// rsi: the owner's lists, +1398h the players' bids. Behind the loop is the end of the function.
void hk_share_out(Regs& r) {
    static shareout::ShareOut out;  // (the game's main thread)
    static int most = kGamePlayers;
    auto* const head = reinterpret_cast<shareout::Link*>(peek::ptr_at(r.rsi + 0x1398));
    if (!head) return;
    const double from = game::now();
    if (!out.run(head)) return;
    if (out.players > most) {
        most = out.players;
        LOG_INFO("[coop] More players: the enemies of our blocks are shared out among %d players, %zu bids, in %.3f ms", most, out.bids, (game::now() - from) * 1000);
    }
    jump_rva(r, addr::kShareOutPairs.rva + addr::kShareOutPairs.size);
}

// ---------------------------------------------------------------- the tags over the heads
// Both that fill a tag and that look for a character's tag ask for the party record's entry of the tag's number.
std::mutex g_tags_lock;
Tags g_tags{};
bool g_tags_chosen = false;
uintptr_t g_entry = 0;
uint64_t* hk_tag_entry(uintptr_t party, uint64_t* out, int32_t index) {
    {
        std::lock_guard<std::mutex> lock(g_tags_lock);
        if (g_tags_chosen && index >= 0) {
            *out = index < kTags ? g_tags[static_cast<size_t>(index)] : kNoTag;
            return out;
        }
    }
    return reinterpret_cast<uint64_t* (*)(uintptr_t, uint64_t*, int32_t)>(g_entry)(party, out, index);
}

void tags_tick() {
    static double last = 0;
    const double now = game::now();
    if (now - last < 0.25) return;
    last = now;
    const uintptr_t me = peek::player(), man = peek::global(addr::kGameMan), world = peek::global(addr::kWorldChrMan);
    const uintptr_t party = man ? peek::ptr_at(man + 0xD90) : 0;
    std::vector<Other> others;
    int count = 0;
    for (int i = 0; party && me && world && !game::loading() && i < partylist::entries(); ++i) {
        const uintptr_t e = party + partylist::kEntries + static_cast<uintptr_t>(i) * partylist::kEntry;
        const uint64_t handle = peek::value<uint64_t>(e, kNoTag);
        if (static_cast<uint32_t>(handle) == ~0u) continue;
        ++count;
        if (peek::value<int>(e + 8, 0) == 0) continue;  // ourselves
        const uintptr_t chr = coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(world, &handle);
        const float metres = chr ? peek::metres_between(me, chr) : -1;
        others.push_back({handle, metres < 0 ? 1e12f : metres * metres});
    }
    const bool choose = count > kTags;  // else everybody has one: the game's own order
    std::lock_guard<std::mutex> lock(g_tags_lock);
    if (!g_tags_chosen) g_tags.fill(kNoTag);
    if (choose) g_tags = choose_tags(g_tags, std::move(others));
    g_tags_chosen = choose;
}

// ---------------------------------------------------------------- the network's memory
constexpr int kAreas = 22, kNetwork = 16, kRows = 2;  // (the rows of a PC: Win64 and Win64Debug)
constexpr uint64_t kNetworkWas = 0xF00000;
uintptr_t network_size(int row) { return addr::kMemorySizes.rva + static_cast<uintptr_t>(row * kAreas + kNetwork) * 8; }
bool network_known() {
    wchar_t name[8] = {};
    const uintptr_t at = peek::ptr_at(va(addr::kMemoryNames) + kNetwork * 8);
    bool ok = at && read(at, &name) && !name[7] && !std::wcscmp(name, L"NETWORK");
    for (int row = 0; row < kRows; ++row) ok = ok && peek::value<uint64_t>(va(network_size(row)), 0) == kNetworkWas;
    if (!ok) LOG_ERROR("[coop] More players: the game's table of memory areas is not as known");
    if (peek::global(addr::kNetworkMemory)) {
        LOG_ERROR("[coop] More players: the game has made its memory for the network already");
        ok = false;
    }
    return ok;
}

// ---------------------------------------------------------------- the install
bool matches() {
    int bad = 0;
    const auto differs = [&bad](const addr::Site& s) {
        if (++bad <= 5) LOG_ERROR("[coop] More players: %s has other bytes than expected", s.name);
    };
    for (const Number& n : kNumbers) {
        if (!as_known(n)) differs(*n.site);
    }
    struct Sized {
        const addr::Site* site;
        uint32_t size;  // the hook takes the place of so many bytes; 0: of none
    };
    for (const Sized& s : std::initializer_list<Sized>{{&addr::kPlayerStatesAlloc, sizeof(kStates)}, {&addr::kPlayerSetAlloc, sizeof(kSetAlloc)},
             {&addr::kPlayerSetClear, 0}, {&addr::kPlayerSlotsMade, 0}, {&addr::kSlotByteFree, 8}, {&addr::kSlotByteAsk, 9}, {&addr::kSlotByteSet, 9},
             {&addr::kSlotByteTake, 8}, {&addr::kSlotHealth, 7}, {&addr::kNumbersClear, 0}, {&addr::kNumbersTake, 0}, {&addr::kNumbersDrop, 0},
             {&addr::kHorsePlace, 9}, {&addr::kJoinMembers, 7}, {&addr::kHorseHandleCall, 0}, {&addr::kSpiritSlot, 0}, {&addr::kTagEntryCall, 0}, {&addr::kHurtEntryCall, 0}, {&addr::kShareOutPairs, 77}, {&addr::kShareOutRule, 0}}) {
        if (!addr::matches(*s.site) || (s.size && s.site->size != s.size)) differs(*s.site);
    }
    if (!network_known()) ++bad;
    if (bad) LOG_ERROR("[coop] More players: %d place(s) are not as known; a session holds the game's %d", bad, kGamePlayers);
    return !bad;
}

bool change_all() {
    if (!partylist::install()) return false;
    const auto fn = [](auto* f) { return reinterpret_cast<void*>(f); };
    bool ok = g_undo.mid_hook(addr::kSlotByteFree, &hk_byte_free) && g_undo.mid_hook(addr::kSlotByteTake, &hk_byte_take) &&
              g_undo.mid_hook(addr::kSlotByteSet, &hk_byte_set) && g_undo.mid_hook(addr::kSlotByteAsk, &hk_byte_ask) &&
              g_undo.mid_hook(addr::kPlayerSlotsMade, &hk_slots_made) && g_undo.mid_hook(addr::kSlotHealth, &hk_slot_health) &&
              g_undo.detour(addr::kNumbersClear, fn(&hk_numbers_clear)) && g_undo.detour(addr::kNumbersTake, fn(&hk_numbers_take)) &&
              g_undo.detour(addr::kNumbersDrop, fn(&hk_numbers_drop)) &&
              g_undo.redirect_call(addr::kHorseHandleCall, addr::kMakeNetHandle, fn(&hk_horse_handle)) &&
              g_undo.mid_hook(addr::kHorsePlace, &hk_horse_place) && g_undo.mid_hook(addr::kJoinMembers, &hk_join_members) &&
              g_undo.detour(addr::kSpiritSlot, fn(&hk_spirit_slot)) && g_undo.mid_hook(addr::kShareOutPairs, &hk_share_out) &&
              g_undo.redirect_call(addr::kTagEntryCall, addr::kPartyEntry, fn(&hk_tag_entry), &g_entry) &&
              g_undo.redirect_call(addr::kHurtEntryCall, addr::kPartyEntry, fn(&hk_tag_entry), &g_entry) &&
              g_undo.change(addr::kPlayerStatesAlloc, 0, kStates, sizeof(kStates)) &&
              g_undo.change(addr::kPlayerSetAlloc, 0, kSetAlloc, sizeof(kSetAlloc)) &&
              g_undo.change(addr::kPlayerSetClear, 0, kSetClear, sizeof(kSetClear));
    for (const Number& n : kNumbers) ok = ok && change(n);
    for (int row = 0; row < kRows; ++row) {
        ok = ok && g_undo.swap_value(network_size(row), kNetworkWas, static_cast<uintptr_t>(network_bytes(g_asked)), "the network's memory");
    }
    if (!ok) LOG_ERROR("[coop] More players: %s could not be changed (%s)", g_undo.last(), last_error());
    return ok;
}
void put_all_back() {
    g_undo.put_back();
    partylist::put_back();
}

// TestFailPatch = -1: each change in turn is made to fail, and after each the game's code and its table of memory areas are
// compared with what they were.
void test_every_failure() {
    const uintptr_t base = image();
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    struct Part {
        const uint8_t* at;
        std::vector<uint8_t> was;
    };
    std::vector<Part> parts;
    const auto note = [&parts](uintptr_t at, size_t n) {
        const auto* p = reinterpret_cast<const uint8_t*>(at);
        parts.push_back({p, std::vector<uint8_t>(p, p + n)});
    };
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        if ((s->Characteristics & IMAGE_SCN_MEM_EXECUTE) && (s->Characteristics & IMAGE_SCN_MEM_READ)) note(base + s->VirtualAddress, s->Misc.VirtualSize);
    }
    note(va(addr::kMemorySizes), sizeof(uint64_t) * kAreas * kRows);
    int failed = 0, differ = 0;
    for (int n = 1; n < 1000; ++n) {
        UndoTest::fail_at = n;
        UndoTest::asked = 0;
        const bool in = change_all();
        put_all_back();
        if (!in) ++failed;
        for (const Part& p : parts) differ += std::memcmp(p.at, p.was.data(), p.was.size()) != 0;
        if (in) break;
    }
    UndoTest::fail_at = 0;
    LOG_INFO("[coop] TestFailPatch: each of the %d changes failed once, and all of them were taken out once: the game's code "
             "differed from its own %d time(s)", failed, differ);
}

uint64_t network_free() {
    const uintptr_t area = peek::global(addr::kNetworkMemory), table = peek::ptr_at(area);
    const uintptr_t ask = table ? peek::ptr_at(table + 0x30) : 0;
    return ask ? reinterpret_cast<uint64_t (*)(uintptr_t)>(ask)(area) : 0;
}

}  // namespace

bool install_early(int asked, int test_fail) {
    g_asked = std::min(std::max(kGamePlayers, asked), kMaxPlayers);
    if (g_asked == kGamePlayers) return true;
    if (!matches()) return false;
    if (FPSU_DIAGNOSTICS && test_fail == -1) test_every_failure();
    if (FPSU_DIAGNOSTICS && test_fail > 0) {
        UndoTest::asked = 0;
        UndoTest::fail_at = test_fail;
    }
    g_wide = change_all();
    UndoTest::fail_at = 0;
    if (!g_wide) {
        put_all_back();
        LOG_ERROR("[coop] More players: everything is as it was, and a session holds the game's %d", kGamePlayers);
        return false;
    }
    g_room = g_asked;
    return true;
}

int room() { return g_room; }
bool wide() { return g_wide; }

void tick() {
    if (g_wide) tags_tick();
}

void log_status() {
    if (g_wide) {
        LOG_INFO("[coop] More players: up to %d in a session (%d records of others, %d places in the party, %d for horses and spirits; %llu MB for the network, "
                 "the game: 15)", g_room, kSlots, partylist::entries(), kHelpers, static_cast<unsigned long long>(network_bytes(g_room) >> 20));
    } else if (g_asked > kGamePlayers) {
        LOG_ERROR("[coop] Players in a session: the game's own %d at most: the room for %d could not be made", kGamePlayers, g_asked);
    } else {
        LOG_INFO("[coop] Players in a session: the game's own %d at most, nothing of it is changed for that", kGamePlayers);
    }
}

bool has_tag(uint64_t character) {
    const std::lock_guard<std::mutex> lock(g_tags_lock);
    return g_tags_chosen && std::find(g_tags.begin(), g_tags.end(), character) != g_tags.end();
}

std::string describe() {
    size_t numbers = 0;
    {
        std::lock_guard<std::mutex> lock(g_numbers_lock);
        numbers = g_numbers.count();
    }
    char line[240];
    std::snprintf(line, sizeof(line), "room for %d (%s); party record %d entries; %zu player numbers out; tags %s; network memory %llu KB free",
                  g_room, g_wide ? "the game's tables are ours, for 64" : "the game's own tables", partylist::entries(), numbers,
                  g_tags_chosen ? "for the nearest six" : "in the party's order", static_cast<unsigned long long>(network_free() / 1024));
    return line;
}

}  // namespace coop::players
