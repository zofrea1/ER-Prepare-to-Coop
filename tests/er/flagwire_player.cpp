// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// One game of flagwire_test.cpp, homewire_test.cpp and ending_test.cpp, as a DLL: the co-op's own files (worldflags.cpp,
// flagsync.cpp, flagstore.cpp, flagtable.cpp, taken.cpp, takehome.cpp, homerules.cpp, homegraces.cpp, endings.cpp) with their hooks, over a
// flag manager of our own. The test loads one copy for each player, so each has its own flags, its own hooks and its own
// part of the session.
#include "../../src/er/coop/flagstore.cpp"

#include "../../src/er/coop/deaths.h"
#include "../../src/er/coop/endings.h"
#include "../../src/er/coop/game.h"
#include "../../src/er/coop/ownworld.h"
#include "../../src/er/coop/rules.h"
#include "../../src/er/coop/session.h"
#include "../../src/er/coop/takehome.h"
#include "../../src/er/coop/sessionpart.h"
#include "../../src/er/coop/steam.h"
#include "../../src/er/coop/taken.h"
#include "../../src/er/coop/guesttalks.h"
#include "../../src/er/coop/handout.h"
#include "../../src/er/coop/leavings.h"
#include "../../src/er/coop/worldflags.h"
#include "fakeflags.h"
#include "flagwire.h"

#include <thread>
#include <utility>

using namespace coop;
using namespace fake;

namespace {
uint64_t g_self = 0;
SendFn g_send = nullptr;
session::Part g_part;
std::vector<uint32_t> g_blocks;
bool g_guest = false;  // ownworld.cpp's: from the welcome until the own world's flags are in use again

std::map<uint32_t, bool> g_copied;  // what the game's copy of the host's flags holds when the visit begins
void put_bit(uint8_t* block, uint32_t flag, bool value);

void game_visiting(uintptr_t, int to) {  // 5D20C0: from now on the flags in use are another world's, or our own again
    state() = to;
    for (uint32_t b : g_blocks) {
        if (to) visit(b); else tree()[b] = {1, pool_index(b)};
    }
    for (const auto& [flag, value] : g_copied) {
        if (to) put_bit(bytes_of(flag / 1000), flag, value);
    }
    g_copied.clear();
    if (!to) visited().clear();
}

// Taking and rolling a lot, as the game does (562080, 556A90 / 555FE0, 564170, 561360).
std::vector<std::pair<uint32_t, int>> g_items;  // flag and type; the handle is the place in here
bool game_own_world() { return role() != 6 || state() == 0; }
void game_take(uintptr_t, uint32_t item, bool with_flag) {
    const auto [flag, type] = g_items[item];
    const bool visitor = role() == 6;
    if (visitor) call_at(addr::kTakeLotOwn1, &game_own_world);  // yes: wakes the scripts that wait for it
    if (!with_flag || !flag) return;
    if (visitor && !call_at(addr::kTakeLotOwn2, &game_own_world)) return;
    if (type == 1) return;
    call_at(addr::kTakeLotMark, &game_set_entry, g_man_ptr, &flag, true, nullptr, 1, 0, 0);
}
// D3F660: a player in their own world may have every lot; a white phantom only those whose row says so. No row of this test does.
bool game_lot_for(const void*, const int* type) { return *type == 0; }
bool g_guest_type = false;  // our character is a white phantom, whatever ownworld.cpp says
bool game_roll(int roll, uint32_t flag) {
    const int type = g_guest_type ? 1 : 0;
    if (!call_at(roll == 1 ? addr::kLotForAsk1 : addr::kLotForAsk2, &game_lot_for, static_cast<const void*>(nullptr), &type)) return false;
    return !call_at(roll == 1 ? addr::kLotTakenAsk1 : addr::kLotTakenAsk2, &game_get, g_man_ptr, &flag, nullptr);
}
uint32_t item(uint32_t flag, int type) {
    g_items.push_back({flag, type});
    return static_cast<uint32_t>(g_items.size() - 1);
}
void put_bit(uint8_t* block, uint32_t flag, bool value);
// Such a packet has a head, then blocks: a number (here the block's own) and its 125 bytes.
struct Blocks {
    uint32_t head[4] = {0x45464E49, 2, 1, 125}, block = 0;
    uint8_t bytes[125] = {};
    Blocks(uint32_t flag, bool value) : block(flag / 1000) {
        if (const uint8_t* const now = bytes_of(block)) std::memcpy(bytes, now, sizeof(bytes));
        put_bit(bytes, flag, value);
    }
    const void* data() const { return this; }
    static constexpr uint32_t kSize = 16 + 4 + 125;
};
bool game_packet(uintptr_t, const void* data, uint32_t) {  // 5D3890: into the blocks of the host's world
    const Blocks& p = *static_cast<const Blocks*>(data);
    const auto it = visited().find(p.block);
    if (it != visited().end()) std::memcpy(reinterpret_cast<uint8_t*>(it->second), p.bytes, sizeof(p.bytes));
    return true;
}
bool game_add_blocks(uintptr_t, const void* data, uint32_t) {  // 5D38E0: the host's block over ours, or a new one
    const Blocks& p = *static_cast<const Blocks*>(data);
    if (!bytes_of(p.block)) visit(p.block);
    std::memcpy(bytes_of(p.block), p.bytes, sizeof(p.bytes));
    return true;
}
// The event that runs: [CSEmkSystem] +0x120 -> the event, its id at +0x30, its slot at +0x38, its map at +0x7C.
uint8_t g_event[0x80], g_emk[0x128];
uint8_t* g_emk_ptr = g_emk;
uint32_t game_block_of(uintptr_t, uint32_t index) { return index; }

// A boss, as peek.h reads a character: +190h -> modules, the first of them the data: health at +138h, the most of it at +13Ch.
uint8_t g_foe[0x200], g_foe_data[0x140];
uint8_t* g_foe_modules[1] = {g_foe_data};
uint32_t g_foe_is = 0;
uint8_t g_chr_man[8];
int g_foe_runs = 0;  // 0 nobody runs it, 1 we do, 2 another game
uint8_t* g_chr_man_ptr = g_chr_man;
uintptr_t game_chr_of(uintptr_t, const uint32_t* entity) { return g_foe_is && *entity == g_foe_is ? at(g_foe) : 0; }
// Both keep the handle that they are given, as the game's do.
bool the_foe(uint32_t* handle) { return std::exchange(handle[0], 0xDEADu) == 0x1E030000 && std::exchange(handle[1], 0xDEADu) == 7; }
bool game_somebody_runs(uintptr_t, uint32_t* handle) { return the_foe(handle) && g_foe_runs != 0; }
bool game_we_run(uintptr_t, uint32_t* handle) { return the_foe(handle) && g_foe_runs == 1; }
std::vector<std::pair<uint32_t, bool>> g_told;  // CA03D0: packet 1A leaves for everybody
void game_tells(uintptr_t, const uint32_t* flag, uint8_t on) { g_told.push_back({*flag, on != 0}); }

// ---------------------------------------------------------------- the endings
int g_as = 0, g_leaves = 0;       // the session of ours: 0 none, 1 host, 2 guest, 3 invader
double g_seconds = 100;
bool g_stands = true, g_own_world = true, g_quits = false;
uint32_t g_map = 0;  // where the player stands
bool g_loading = false;
uint32_t g_last_grace = 0;  // our own world's
uint8_t g_game_man[0xAD0] = {};
uint8_t* g_game_man_ptr = g_game_man;
uint8_t g_code[4];

// InGameStep_CheckEndingRequest (AFB7E0), every frame of the loaded world. 1: an ending began, 2: the next journey.
int game_checks_endings() {
    static const uint32_t flags[] = {20, 21, 22, 23, 24, 30};
    bool on[6];
    for (int i = 0; i < 6; ++i) on[i] = game_get(g_man_ptr, &flags[i], nullptr);
    alignas(16) uint8_t frame[0x60];
    std::memset(frame, 0xCC, sizeof(frame));
    frame[0x48] = on[0];
    coop::Regs r;
    std::memset(&r, 0xCC, sizeof(r));
    r.rbp = at(frame);
    r.r13 = on[1];
    r.r12 = on[2];
    r.r15 = on[3];
    r.r14 = on[4];
    r.rdi = (r.rdi & ~uintptr_t{0xFF}) | (on[5] ? 1 : 0);  // movzx edi, al: the upper half is nobody's business
    r.rcx = g_session_ptr;
    const auto hook = g_mids.find(addr::kEndingAsked.rva);
    if (hook != g_mids.end()) hook->second(r);
    int began = 0;
    if (*reinterpret_cast<const int*>(r.rcx + 8) == 0) {
        if (on[0] || on[1] || on[2] || on[3] || on[4]) began |= 1;
        if (on[5]) began |= 2;
    }
    if (on[0] || on[1] || on[2] || on[3] || on[4] || on[5]) {
        for (uint32_t f : flags) game_calls_set(f, false);
    }
    return began;
}
bool game_volatile(uint32_t flag) {  // 5CC240: which flags packet 22 may carry
    const uint32_t digit = flag / 1000 % 10;
    if (flag >= 60000 && flag < 100000) return false;
    return flag >= 10000 && digit >= 2 && digit <= 5 && digit != 4;
}
std::vector<uint32_t> g_mine, g_loaded;  // the maps that this game owns, and those it has loaded, by their blocks of flags
bool among(const std::vector<uint32_t>& blocks, uint32_t flag) { return std::count(blocks.begin(), blocks.end(), flag / 1000) != 0; }
// Packet 22 in the host's game (C9C9D0): first all that go on, then all that go off. 5CC290: only of a map that is not loaded here.
void game_receives_22(const std::vector<uint32_t>& on_flags, const std::vector<uint32_t>& off_flags) {
    if (role() != 3) return;
    for (uint32_t f : on_flags) {
        if (game_volatile(f) && !among(g_loaded, f)) packet_22_on(hooked_set(), f);
    }
    for (uint32_t f : off_flags) {
        if (game_volatile(f) && !among(g_loaded, f)) packet_22_off(hooked_set(), f);
    }
}
void put_bit(uint8_t* block, uint32_t flag, bool value) {
    if (!block) return;
    uint8_t& x = block[flagtable::byte_of(flag)];
    x = static_cast<uint8_t>(value ? x | flagtable::bit_of(flag) : x & ~flagtable::bit_of(flag));
}
}  // namespace
namespace coop::game {
double now() { return g_seconds; }
bool own_world() { return g_own_world; }
bool in_game() { return true; }
bool standing() { return g_stands; }
bool loading() { return g_loading; }
bool own_place(Place* out) {
    out->map = g_map;
    return g_map != 0;
}
bool quit_asked() { return g_quits; }
std::wstring own_name() { return L"Nobody"; }
}  // namespace coop::game

namespace coop::session {
void add_part(const Part& part) { g_part = part; }
bool send(uint64_t to, const void* data, uint32_t size) {
    g_send(g_self, to, data, size);
    return true;
}
uint64_t host_id() { return 1; }
std::vector<Member> members() { return {}; }
bool active() { return g_as != 0; }
bool guest() { return g_as == 2; }
bool invader() { return g_as == 3; }
void leave_for_journey() { ++g_leaves; }
}  // namespace coop::session
namespace coop::rules {
State& state() {
    static State s;
    return s;
}
}  // namespace coop::rules
namespace coop::rests {
bool g_goes_yet = false;
int g_begun = 0;
bool flags_go_yet() { return g_goes_yet; }
void flags_begin_anew() { ++g_begun; }
}  // namespace coop::rests
namespace coop::helpsigns {
uint32_t g_out = 0;  // the flag of a helper who is out (er_summonlist_test.h has the rest)
void flags_cleared() {
    if (g_out) flagstore::set_owners(g_out, true);
}
}  // namespace coop::helpsigns
namespace coop::deaths {
bool own_last_grace(uint32_t entity) { return entity == g_last_grace; }
}  // namespace coop::deaths
namespace coop::gracelit {
int g_told = 0;
void lit(uint32_t) { ++g_told; }
}  // namespace coop::gracelit
namespace coop::leavings {
struct Heard {
    uint32_t flag, event, map;
};
std::vector<Heard> g_heard;  // deaths and all else that a script has put on, here or in another player's game
void changed(uint32_t flag, bool on, const flagsync::Writer& w) {
    if (on && w.by == flagsync::By::Script) g_heard.push_back({flag, w.id, w.map});
}
std::vector<uint32_t> g_unhad;  // the dead who have left something that is not had yet
bool wait(uint32_t flag) { return std::count(g_unhad.begin(), g_unhad.end(), flag) != 0; }
void fell(uint32_t lot, uint32_t dead, const char* why) {  // (leavings_test.cpp has the rest)
    handout::give(lot, why);
    g_heard.push_back({lot, 0, dead});
}
}  // namespace coop::leavings
namespace coop::steam {
uint64_t self() { return g_self; }
}  // namespace coop::steam
namespace coop::ownworld {
uint32_t g_friend_in = 0;
std::vector<uint32_t> g_here;  // what is taken for a deed of our own player's game
void changed_here(uint32_t flag, bool) { g_here.push_back(flag); }
bool friend_fights_in(uint32_t map) { return map && map == g_friend_in; }
bool guest() { return g_guest; }
}  // namespace coop::ownworld
namespace coop::guesttalks {
uint32_t g_another = 0;
void another(uint32_t talk, uint32_t) { g_another = talk; }
}  // namespace coop::guesttalks
namespace coop::handout {  // the giver, as takehome.cpp calls it: only written down
std::vector<uint32_t> g_give, g_tell, g_have;
void (*g_given)(uint32_t) = nullptr;
int g_shut = 0;
bool g_says = false, g_waits = false, g_can = false;
void give(uint32_t lot, const char*, Table) { g_give.push_back(lot); }
void tell(uint32_t lot, uint32_t) { g_tell.push_back(lot); }
void tell_mark(uint32_t mark, uint32_t) { g_tell.push_back(mark); }
bool has(uint32_t lot, Table) { return std::count(g_have.begin(), g_have.end(), lot) != 0; }
void shut_other_sides() { g_shut += !g_says; }
std::vector<gifts::Shut> g_sides;
std::vector<gifts::Shut> other_sides() { return g_sides; }
void only_say(bool yes) { g_says = yes; }
bool waits() { return g_waits; }
bool can_take() { return g_can; }
void on_given(void (*fn)(uint32_t lot)) { g_given = fn; }
}  // namespace coop::handout

extern "C" {
__declspec(dllexport) bool wire_start(uint64_t self, SendFn send) {
    g_self = self;
    g_send = send;
    set_up();
    addr::kFlagBlockOfIndex = site(&game_block_of);
    addr::kCSEmkSystem = site(&g_emk_ptr);
    addr::kFlagsVisiting = site(&game_visiting, "kFlagsVisiting");
    addr::kFlagsJoinCopy = site(&game_packet, "kFlagsJoinCopy");
    addr::kFlagsAddBlocks = site(&game_add_blocks, "kFlagsAddBlocks");
    addr::kVolatileAtRest = site(&game_rests, "kVolatileAtRest");
    addr::kTellFlag = site(&game_tells);
    static uint8_t tells[2];
    addr::kFlagTold = site(&tells[0], "kFlagTold");
    addr::kRangeTold = site(&tells[1], "kRangeTold");
    addr::kWorldChrMan = site(&g_chr_man_ptr);
    addr::kChrOfEntity = site(&game_chr_of);
    addr::kSomebodyRuns = site(&game_somebody_runs);
    addr::kWeRun = site(&game_we_run);
    const uint32_t handle[2] = {0x1E030000, 7};
    std::memcpy(g_foe + 0x70, handle, sizeof(handle));
    uint8_t** const modules = g_foe_modules;
    std::memcpy(g_foe + 0x190, &modules, sizeof(modules));
    addr::kOwnWorld = site(&game_own_world);
    addr::kTakeLot = site(&game_take);
    static uint8_t code[9];
    addr::kLotFor = site(&game_lot_for);
    addr::kLotForAsk1 = site(&code[7], "kLotForAsk1");
    addr::kLotForAsk2 = site(&code[8], "kLotForAsk2");
    addr::kTakeLotForAll = site(&code[0], "kTakeLotForAll");
    addr::kLotTakenAsk1 = site(&code[1], "kLotTakenAsk1");
    addr::kLotTakenAsk2 = site(&code[2], "kLotTakenAsk2");
    addr::kTakeLotMark = site(&code[3], "kTakeLotMark");
    addr::kRewardMark = site(&code[4], "kRewardMark");
    addr::kTakeLotOwn1 = site(&code[5], "kTakeLotOwn1");
    addr::kTakeLotOwn2 = site(&code[6], "kTakeLotOwn2");
    size_t n = 0;
    const uint32_t* b = flagtable::world_blocks(&n);
    g_blocks.assign(b, b + n);
    b = flagtable::own_blocks(&n);
    g_blocks.insert(g_blocks.end(), b, b + n);
    g_blocks.push_back(10002);  // of the moment, in Stormveil: a talk's marks for the scripts beside it
    // Of the moment too: the Roundtable's, those of which a grace's menu, a great lift or a script of every map asks for one, an
    // Evergaol's.
    g_blocks.insert(g_blocks.end(), {11102, 11105, 12012, 16002, 1033422, 1042372, 1049532, 1051362, 1054532});
    g_blocks.push_back(30032);  // a boss's dice
    g_blocks.push_back(15001);  // neither the world's nor only the player's: the taken marks of some lots, and lifts
    for (uint32_t block : g_blocks) tree()[block] = {1, pool_index(block)};
    // The marks of the graces on the map: the game leaves these blocks our own world's in a visit.
    for (uint32_t block : {7u, 71u, 72u, 73u, 76u}) tree()[block] = {1, pool_index(block)};
    on() = 1;
    role() = self == 1 ? 3 : 6;
    // A hook that is missing: named, and the co-op hears it.
    for (const char* name : {"kFlagReceived", "kTalkDoes", "kTalkSetsNumber", "kFlagsVisiting", "kFlagsJoinCopy", "kFlagsAddBlocks",
                             "kVolatileAtRest", "kFlagTold", "kRangeTold", "kOwnWorldGetFlag", "kOwnWorldSetFlag"}) {
        g_no_hook = name;
        const bool in = worldflags::install();
        g_no_hook = "";
        if (in || g_last_error_line.find(std::string("HOOK NOT IN: ") + name) == std::string::npos) return false;
        g_hooks.clear();
        flagstore::g_set = nullptr;  // as after a start of the game
    }
    for (const char* name : {"kTakeLotForAll", "kLotForAsk1", "kLotForAsk2", "kLotTakenAsk1", "kLotTakenAsk2", "kTakeLotMark", "kRewardMark",
                             "kTakeLotOwn1", "kTakeLotOwn2"}) {
        g_no_hook = name;
        const bool in = taken::install();
        g_no_hook = "";
        if (in || g_last_error_line.find(std::string("HOOK NOT IN: ") + name) == std::string::npos) return false;
        g_calls.clear();
    }
    addr::kEndingAsked = site(&g_code[0], "kEndingAsked");
    addr::kGameMan = site(&g_game_man_ptr);
    g_no_hook = "kEndingAsked";
    const bool in = endings::install();
    g_no_hook = "";
    if (in || g_last_error_line.find("HOOK NOT IN: kEndingAsked") == std::string::npos) return false;
    return worldflags::install() && taken::install() && endings::install();
}
__declspec(dllexport) void wire_begin(uint32_t world) {
    g_guest = g_guest_type = g_self != 1;
    g_part.begin(g_self == 1 ? session::Role::Host : session::Role::Guest, world);
}
__declspec(dllexport) void wire_joined(uint64_t id) { g_part.joined(id); }
__declspec(dllexport) bool wire_ready() { return g_part.ready(); }
__declspec(dllexport) void wire_load(int to) {
    call(&game_visiting, g_man_ptr, to);
    if (!to) g_guest = g_guest_type = false;
    g_part.load_ended();
}
__declspec(dllexport) void wire_end() { g_part.end(); }
__declspec(dllexport) void wire_message(uint64_t from, const void* data, uint32_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    g_part.message(from, p[4], p, size);
}
__declspec(dllexport) void wire_tick() { worldflags::tick(); }
__declspec(dllexport) void wire_script(uint32_t flag, bool value) {
    uint8_t *running = nullptr, *const some = g_event;
    std::memcpy(&running, g_emk + 0x120, sizeof(running));
    if (running || flagtable::of(flag).group != flagtable::kMachine) return game_calls_set(flag, value);
    const uint32_t id = 90005882;  // what is each game's own nobody sets but a script that runs
    std::memcpy(g_event + 0x30, &id, sizeof(id));
    std::memcpy(g_emk + 0x120, &some, sizeof(some));
    game_calls_set(flag, value);
    std::memcpy(g_emk + 0x120, &running, sizeof(running));
}
// 2003[63] and [69]: the setter, then the packet for everybody, one flag after the other. (2003[17] sets, and that is all: script().)
__declspec(dllexport) void wire_script_told(uint32_t first, uint32_t last, bool value) {
    const addr::Site& call = first == last ? addr::kFlagTold : addr::kRangeTold;
    for (uint32_t f = first; f <= last; ++f) {
        game_calls_set(f, value);
        call_at(call, &game_tells, uintptr_t{0}, static_cast<const uint32_t*>(&f), value);
    }
}
__declspec(dllexport) int wire_told(uint32_t* flags, bool* on, int room) {
    int n = 0;
    for (const auto& [flag, value] : std::exchange(g_told, {})) {
        if (n < room) flags[n] = flag, on[n++] = value;
    }
    return n;
}
__declspec(dllexport) void wire_foe(uint32_t entity, int health, int most, int runs) {
    g_foe_is = entity;
    g_foe_runs = runs;
    std::memcpy(g_foe_data + 0x138, &health, sizeof(health));
    std::memcpy(g_foe_data + 0x13C, &most, sizeof(most));
}
__declspec(dllexport) void wire_helper(uint32_t flag) { coop::helpsigns::g_out = flag; }
__declspec(dllexport) bool wire_owners(uint32_t flag, bool on) { return flagstore::set_owners(flag, on); }
__declspec(dllexport) void wire_rests() { coop::rests::g_goes_yet = true; }
__declspec(dllexport) int wire_flags_go() {
    call(&game_rests, g_man_ptr);
    coop::rests::g_goes_yet = false;
    return std::exchange(coop::rests::g_begun, 0);
}
__declspec(dllexport) void wire_talk(uint32_t flag, bool value) { talk_sets(flag, value); }
__declspec(dllexport) void wire_object(uint32_t flag, bool value) { object_sets(flag, value); }
__declspec(dllexport) void wire_talk_counts(uint32_t first, uint32_t bits, uint32_t value) { talk_counts(first, bits, value); }
__declspec(dllexport) void wire_script_counts(uint32_t first, uint32_t bits, uint32_t value) { script_counts(first, bits, value); }
__declspec(dllexport) uint64_t wire_writer(uint32_t flag, uint32_t* by) {
    const flagsync::Writer w = worldflags::writer(flag);
    by[0] = static_cast<uint32_t>(w.by), by[1] = w.id, by[2] = w.map, by[3] = w.slot;
    return w.who;
}
__declspec(dllexport) void wire_event(uint32_t id) {
    uint8_t* const event = id ? g_event : nullptr;
    const uint32_t slot = id % 7, map = 0x3C2A2400;
    std::memcpy(g_event + 0x30, &id, sizeof(id));
    std::memcpy(g_event + 0x38, &slot, sizeof(slot));
    std::memcpy(g_event + 0x7C, &map, sizeof(map));
    std::memcpy(g_emk + 0x120, &event, sizeof(event));
}
__declspec(dllexport) void wire_packet_1a(uint32_t flag, bool value) { packet_1a(flag, value); }
__declspec(dllexport) void wire_map(uint32_t block, bool loaded, bool mine) {
    for (auto [blocks, in] : {std::pair{&g_loaded, loaded}, std::pair{&g_mine, mine}}) {
        blocks->erase(std::remove(blocks->begin(), blocks->end(), block), blocks->end());
        if (in) blocks->push_back(block);
    }
}
__declspec(dllexport) void wire_script_22(uint32_t flag, bool value) {  // an event with the sync bit: its flags are queued
    game_set_entry(g_man_ptr, &flag, value, nullptr, 1, 0, 0);
}
__declspec(dllexport) int wire_sends_22(uint32_t* flags, bool* on, int room) {  // 5D3140, CA5500: the frame's end
    int n = 0;
    for (const auto& [flag, value] : std::exchange(g_queue, {})) {
        if (role() == 3 || !game_volatile(flag) || !among(g_mine, flag) || n == room) continue;
        flags[n] = flag, on[n++] = value;
    }
    return n;
}
__declspec(dllexport) void wire_packet_22(const uint32_t* flags, const bool* on, int n) {
    std::vector<uint32_t> set, cleared;
    for (int i = 0; i < n; ++i) (on[i] ? set : cleared).push_back(flags[i]);
    game_receives_22(set, cleared);
}
__declspec(dllexport) int wire_here(uint32_t flag) {
    const std::vector<uint32_t> here = std::exchange(ownworld::g_here, {});
    return static_cast<int>(std::count(here.begin(), here.end(), flag));
}
__declspec(dllexport) void wire_packet_43(uint32_t flag, bool value) {
    const Blocks p(flag, value);
    call(&game_add_blocks, g_man_ptr, p.data(), p.kSize);
}
__declspec(dllexport) void wire_packet_10(uint32_t flag, bool value) {
    const Blocks p(flag, value);
    call(&game_packet, g_man_ptr, p.data(), p.kSize);
}
__declspec(dllexport) void wire_block_away(uint32_t block) { tree().erase(block); }
__declspec(dllexport) void wire_memory(uint32_t flag, bool value) {
    if (state() || role() == 3) return put_bit(bytes_of(flag / 1000), flag, value);
    g_copied[flag] = value;
}
__declspec(dllexport) bool wire_get(uint32_t flag) {
    const uint8_t* b = bytes_of(flag / 1000);
    return b && (b[flagtable::byte_of(flag)] & flagtable::bit_of(flag)) != 0;
}
__declspec(dllexport) bool wire_lies(uint32_t flag, int roll) {
    return game_roll(roll, flag);
}
__declspec(dllexport) void wire_take(uint32_t flag, int type) { game_take(0, item(flag, type), true); }
__declspec(dllexport) void wire_gone(uint32_t flag, int type) {
    call_at(addr::kTakeLotForAll, &game_take, uintptr_t{0}, item(flag, type), true);
}
__declspec(dllexport) bool wire_reward(uint32_t flag) {
    if (!game_roll(1, flag)) return false;
    call_at(addr::kRewardMark, &game_set_entry, g_man_ptr, &flag, true, nullptr, 1, 0, 0);
    return true;
}
__declspec(dllexport) bool wire_own(uint32_t flag) { return game_get_own(g_man_ptr, &flag); }
__declspec(dllexport) bool wire_before_us(uint32_t flag) { return worldflags::before_us(flag); }
__declspec(dllexport) bool wire_alarm() { return flagstore::alarm(); }
__declspec(dllexport) int wire_errors() { return g_errors; }
__declspec(dllexport) int wire_lines(const char* with) {
    int n = 0;
    for (const std::string& line : g_home_lines) n += line.rfind(with, 0) == 0;
    return n;
}

__declspec(dllexport) void wire_session_is(int as) { g_as = as; }
__declspec(dllexport) void wire_begin_as(int as, uint32_t world) {
    if (as == 2) g_guest = true;  // ownworld.cpp: until the load home
    g_part.begin(static_cast<session::Role>(as), world);
}
__declspec(dllexport) void wire_game_session(int up, int as) {
    on() = up;
    role() = as;
}
__declspec(dllexport) void wire_way(int way, uint32_t flag, bool value) {
    wire_event(way == kByScript ? 19000100 : 0);
    if (way == kByScript || way == kByTalk) game_calls_set(flag, value);
    if (way == kByOwnWorld) call(&game_set_own, g_man_ptr, &flag, value, nullptr);
    if (way == kBy1A) packet_1a(flag, value);
    if (way == kBy22) value ? game_receives_22({flag}, {}) : game_receives_22({}, {flag});
    if (way == kByCopy && state()) {
        const auto it = visited().find(flag / 1000);
        if (it != visited().end()) put_bit(reinterpret_cast<uint8_t*>(it->second), flag, value);
    }
    if (way == kByMemory) put_bit(bytes_of(flag / 1000), flag, value);
    if (way == kByReceived) {
        using As = flagstore::Received::As;
        flagstore::Received(g_self == 1 ? As::Host : As::Guest).write(flag, value);
    }
    if (way == kByAsking && value) flagstore::ask_for_ending(flag);
    wire_event(0);
}
__declspec(dllexport) int wire_step(double seconds) {
    g_seconds += seconds;
    const int began = game_checks_endings();
    worldflags::tick();
    endings::tick();
    return began;
}
__declspec(dllexport) void wire_world_is(bool stands, bool own, bool quits, int slot) {
    g_stands = stands;
    g_own_world = own;
    g_quits = quits;
    std::memcpy(g_game_man + 0xAC0, &slot, sizeof(slot));
}
__declspec(dllexport) void wire_no_home(bool yes) { worldflags::no_home_writes(yes); }
__declspec(dllexport) void wire_friend_in_there(bool yes) { worldflags::friend_in_there(yes); }
__declspec(dllexport) void wire_stands_at(uint32_t map) { g_map = map; }
__declspec(dllexport) void wire_friend_in(uint32_t map) { ownworld::g_friend_in = map; }
__declspec(dllexport) bool wire_fights() { return worldflags::in_a_fight(); }
__declspec(dllexport) void wire_loads(bool yes) { g_loading = yes; }
__declspec(dllexport) void wire_event_in(uint32_t id, uint32_t map) {
    wire_event(id);
    std::memcpy(g_event + 0x7C, &map, sizeof(map));
}
__declspec(dllexport) void wire_by_talk(uint32_t flag, bool value) { talk_sets(flag, value); }
__declspec(dllexport) void wire_by_object(uint32_t flag, bool value) { object_sets(flag, value); }
__declspec(dllexport) void wire_other_thread(uint32_t flag, bool value) {
    std::thread([=] { game_calls_set(flag, value); }).join();
}
__declspec(dllexport) void wire_own_flags_in_use() { game_visiting(g_man_ptr, 0); }
__declspec(dllexport) void wire_going_home() { g_part.going_home(); }
__declspec(dllexport) bool wire_home_counts() { return takehome::on(); }
__declspec(dllexport) bool wire_shuts_a_way(uint32_t mark) { return takehome::shuts_a_way(mark); }
__declspec(dllexport) bool wire_pays(uint32_t talk, uint32_t item) { return takehome::pays(talk, item); }
__declspec(dllexport) uint32_t wire_another() { return std::exchange(guesttalks::g_another, 0); }
__declspec(dllexport) void wire_clock(double seconds) { g_seconds = seconds; }
__declspec(dllexport) void wire_at_grace(uint32_t flag) { takehome::grace(flag); }
__declspec(dllexport) bool wire_lit_by_another(uint32_t flag) { return takehome::lit_by_another(flag); }
__declspec(dllexport) int wire_tells_of_graces() { return std::exchange(gracelit::g_told, 0); }
__declspec(dllexport) bool wire_saved(uint32_t flag) {
    const takehome::InSave as_at_the_end;
    return game_get_own(g_man_ptr, &flag);
}
__declspec(dllexport) void wire_side(uint32_t flag, bool on) {
    handout::g_sides.clear();
    if (flag) handout::g_sides.push_back({flag, on});
}
__declspec(dllexport) void wire_last_grace(uint32_t entity) { g_last_grace = entity; }
__declspec(dllexport) void wire_leaving(bool yes) { rules::state().leaving = yes; }
__declspec(dllexport) void wire_paid(uint32_t flag) { handout::g_given(flag); }
__declspec(dllexport) void wire_talks(uint32_t talk) { g_talk = talk; }
__declspec(dllexport) void wire_has_lot(uint32_t lot) { handout::g_have.push_back(lot); }
__declspec(dllexport) void wire_unhad(uint32_t flag, bool yes) {
    std::vector<uint32_t>& v = leavings::g_unhad;
    v.erase(std::remove(v.begin(), v.end(), flag), v.end());
    if (yes) v.push_back(flag);
}
__declspec(dllexport) int wire_heard(uint32_t flag, uint32_t event, uint32_t map) {
    const std::vector<leavings::Heard> heard = std::exchange(leavings::g_heard, {});
    return static_cast<int>(std::count_if(heard.begin(), heard.end(), [&](const leavings::Heard& h) {
        return h.flag == flag && h.event == event && h.map == map;
    }));
}
__declspec(dllexport) uint32_t wire_lot(int which) {
    std::vector<uint32_t>& v = which == 0 ? handout::g_give : handout::g_tell;
    if (v.empty()) return 0;
    const uint32_t lot = v.front();
    v.erase(v.begin());
    return lot;
}
__declspec(dllexport) void wire_waits(bool yes) { handout::g_waits = yes; }
__declspec(dllexport) void wire_can_take(bool yes) { handout::g_can = yes; }
__declspec(dllexport) int wire_shuts() { return std::exchange(handout::g_shut, 0); }
__declspec(dllexport) int wire_packets() {
    int n = 0;  // a talk's and an object's own call asks for one, and that is the game's business
    for (uint32_t f : g_packets) n += g_calls_made == 0 || !visited().count(f / 1000) || !wire_get(f);
    return n;
}
__declspec(dllexport) int wire_leaves() { return std::exchange(g_leaves, 0); }
__declspec(dllexport) uint32_t wire_held() { return endings::held(); }
__declspec(dllexport) uint64_t wire_own_flags() {
    uint64_t sum = 14695981039346656037u;
    for (uint8_t b : g_pool) sum = (sum ^ b) * 1099511628211u;
    return sum;
}
}
