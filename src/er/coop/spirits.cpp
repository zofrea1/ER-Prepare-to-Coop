// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Spirit ashes in our session (spirits.h). The places in the game are described in er-port, map-ui.md.
#include "spirits.h"

#include "../protocol.h"
#include "flagstore.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "players.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "spiritbook.h"
#include "spiritlist.h"
#include "steam.h"
#include "team.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace coop::spirits {
namespace {

namespace proto = coop::protocol;
using coop::session::Role;
using spiritbook::Record;

constexpr uintptr_t kSpiritMan = 0x1E538;  // WorldChrMan+: the spirits' manager
constexpr uintptr_t kSpiritMark = 0x1C9;   // ChrIns+: bit 2, set where a spirit is made (4BAF80)
constexpr uintptr_t kOwner = 0x218;        // ChrIns+: the Steam id of the player it belongs to
constexpr uintptr_t kHandle = 0x8;         // ChrIns+: the character set and the slot in it
constexpr uintptr_t kNetHandle = 0x70;     // ChrIns+: u32[2], the same for the packets
constexpr uintptr_t kNetParts = 0x1E0;     // ChrIns+: u32, what of it is sent (4BC687 sets FFFh)
constexpr uintptr_t kNetSync = 0x1E5E0;    // WorldChrMan+: CSNetChrSync*
constexpr uintptr_t kSet = 0x30;           // the spirits' manager+: their character set: +8 its number, +18h its slots
constexpr uintptr_t kLists = 0x78;         // the spirits' manager+: the living spirits by player number (spiritlist.h)
constexpr uintptr_t kPlayerData = 0x580;   // PlayerIns+: PlayerGameData*: +8 int, the player number
constexpr uintptr_t kGroupFoes = 0x7E8;    // an AI group+: u32, the monument's enemies
constexpr uintptr_t kFieldBlocks = 0x18;   // CS::FieldArea+: the blocks' resources
constexpr uintptr_t kBlockLoaded = 0xB8;   // a block's resources+: u8, it is loaded
constexpr uint32_t kTargetHost = 0x52, kTargetOwnPlayer = 0x15;  // kinds of kAiTarget

// ---------------------------------------------------------------- the messages (kSpirits)
// The game has packets of its own for the colosseum's spirits (4E made, 4F gone, 50 sent away). They do not say who sent
// them, and one that comes during a load is lost, so our session uses this channel instead and none of the three.
enum Kind : uint8_t {
    kSetting = 1,  // host -> guests: whether spirits may be called in its world, and who has which ten slots
    kMade = 2,     // owner -> all, or to the one who asked: a living spirit of mine
    kGone = 3,     // owner -> all: this one is no more
    kNone = 4,     // owner -> all: I have none (a load of mine begins)
    kAsk = 5,      // everyone -> all: I have loaded, tell me your spirits
};
#pragma pack(push, 1)
struct KindMsg {  // kNone, kAsk
    proto::Header h;
    uint8_t kind;
};
struct SettingMsg {
    proto::Header h;
    uint8_t kind;
    uint8_t allowed;
    uint8_t count;
    struct Entry {
        uint64_t id;
        uint8_t group;  // 0 the host, 1 to 63
    } of[proto::kPlayers];  // sent as far as it is used, and never less than kListed
};
constexpr uint32_t setting_size(int n) {
    return static_cast<uint32_t>(offsetof(SettingMsg, of) + (n > proto::kListed ? n : proto::kListed) * sizeof(SettingMsg::Entry));
}
struct MadeMsg {
    proto::Header h;
    uint8_t kind;
    Record record;
};
struct GoneMsg {
    proto::Header h;
    uint8_t kind;
    uint64_t handle;
};
#pragma pack(pop)
static_assert(sizeof(KindMsg) == 6 && setting_size(0) == 62 && sizeof(MadeMsg) == 78 && sizeof(GoneMsg) == 14);

bool g_in = false;                // the hooks are in
std::atomic<bool> g_own{true};    // our setting
std::atomic<bool> g_free{false};  // we are in free play, where everybody has them
bool own() { return g_own || g_free; }
std::atomic<bool> g_hosts{false}; // the host's, as a guest
std::atomic<bool> g_told{false};  // ... and it has come
std::atomic<Role> g_role{Role::None};
int g_sent = -1;                  // host: what the guests know (-1 nothing)
int g_said = -1;                  // what the log last said about the monuments

std::mutex g_lock;
std::vector<uint32_t> g_called;   // the monuments' flags that a call of our own set (under g_lock)
uint32_t g_used = 0;              // ... the last of them that the log has said so of (under g_lock)

// The others see our spirits, and we theirs (TestSpiritsSeen = 0 turns this half off alone).
bool g_seen = true;
struct Outgoing {
    uint64_t to = 0;
    Kind kind = kNone;
    Record record{};      // kMade
    uint64_t handle = 0;  // kGone
};
std::mutex g_book_lock;  // what follows: the messages come on the main thread, the spirits' own step may be another
spiritbook::Groups g_groups;
int groups() { return players::wide() ? spiritbook::kPlayers : spiritbook::kGames; }  // how many players' spirits have a place here
spiritbook::Mine g_mine;
std::vector<Outgoing> g_out;
std::map<uint64_t, uint32_t> g_blocks;  // where the others stand, as they said last
// Somebody makes our spirits new: their whole state goes out once more, at once and after two seconds. (It takes another
// way than our word, and may come before the copy is there.)
double g_tell_whole[2] = {};
double g_looked = 0;        // the last look at the slots
double g_ask_again = 0;
DWORD g_main_thread = 0;    // whose tick() is
int g_dropped = 0;          // the game's packets 50 in our session
// The game makes or takes out another player's spirit for us, in this thread, and g_book_lock is held. None of our hooks
// below may take that lock then. By reading none is reached on that way.
thread_local bool t_copy = false;
struct CopyWork {
    CopyWork() { t_copy = true; }
    ~CopyWork() { t_copy = false; }
};
bool reentered(const char* what) {
    if (!t_copy) return false;
    static std::atomic<bool> told{false};
    if (!told.exchange(true)) LOG_ERROR("[coop] Spirit ashes: the game asks %s while it handles a copy: not expected", what);
    return true;
}

uintptr_t spirit_man() {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? peek::ptr_at(man + kSpiritMan) : 0;
}
bool ours() { return rules::together(); }
// Our Steam id as the game itself compares it with a spirit's owner (509950).
uint64_t own_id() {
    const uintptr_t man = peek::global(addr::kCSNetworkUserManager);
    uint64_t id = 0;
    if (man) coop::at<void __fastcall(uintptr_t, uint64_t*)>(addr::kOwnUserId)(man, &id);
    return id;
}
// The game's answer is 0 without a session, so a spirit is ours by the co-op's own knowledge of our id.
bool own_spirit(uintptr_t chr) {
    return is_spirit(chr) && spiritbook::is_own(peek::value<uint64_t>(chr + kOwner, 0), coop::steam::self());
}

// ---------------------------------------------------------------- the monuments
// GetIsRealMultiplayer, asked by the monuments' script alone: "yes" and there is no marker, so no spirit can be called.
bool __fastcall ask_monument(uintptr_t session_man) {
    const bool game = coop::at<bool __fastcall(uintptr_t)>(addr::kRealMultiplayer)(session_man);
    if (!game || !ours()) {
        g_said = -1;
        return game;
    }
    const bool allowed = allowed_here();
    if (g_said != (allowed ? 1 : 0)) {
        g_said = allowed ? 1 : 0;
        LOG_INFO(allowed ? "[coop] Spirit ashes: a monument is near, and may be used in our session"
                         : "[coop] Spirit ashes: a monument is near; the host does not allow spirits (SpiritAshes)");
    }
    return !allowed;
}

// A spirit was called: the game sets the monument's flag.
void on_flag_set(coop::Regs& r) {
    const uint32_t flag = peek::value<uint32_t>(r.rbp - 0x7C, 0);
    if (!flag) return;
    {
        std::lock_guard<std::mutex> hold(g_lock);
        if (std::find(g_called.begin(), g_called.end(), flag) == g_called.end()) g_called.push_back(flag);
    }
    LOG_INFO("[coop] Spirit ashes: called at a monument (flag %u)", flag);
}

// GetBuddyStoneSummonedEventFlag: rax is the monument's flag. In our session a flag that is on without a call of our own
// came from the block's owner; the script then gets "no flag" (-1), which it takes as "not called here".
void on_flag_asked(coop::Regs& r) {
    const uint32_t flag = static_cast<uint32_t>(r.rax);
    bool on = false;
    if (!flag || flag == 0xFFFFFFFF || !flagstore::get(flag, &on)) return;
    std::lock_guard<std::mutex> hold(g_lock);
    const auto at = std::find(g_called.begin(), g_called.end(), flag);
    if (!on) {
        if (at != g_called.end()) g_called.erase(at);  // a rest or a load has cleared it
    } else if (at == g_called.end() && ours() && allowed_here()) {
        r.rax = 0xFFFFFFFF;
    } else if (at != g_called.end() && ours() && g_used != flag) {
        g_used = flag;
        LOG_INFO("[coop] Spirit ashes: we have called at this monument (flag %u): not again before a rest or a load", flag);
    }
}

// ---------------------------------------------------------------- whom a spirit follows
// Its AI's target "the host" is the session's host as soon as there are others. For a spirit of our own it is our player.
uintptr_t(__fastcall* g_ai_target)(uintptr_t ai, uint32_t kind) = nullptr;
uintptr_t __fastcall hk_ai_target(uintptr_t ai, uint32_t kind) {
    if (kind == kTargetHost && ours() && own_spirit(peek::ptr_at(ai))) kind = kTargetOwnPlayer;
    return g_ai_target(ai, kind);
}
// Four questions in the code that brings spirits back to their master when they are too far away: "are there others?", and
// then the host is the master. That code runs for our own spirits only.
bool __fastcall ask_master(void* party) {
    return !ours() && coop::at<bool __fastcall(void*)>(addr::kPartyOrGuests)(party);
}

// ---------------------------------------------------------------- our spirits when the session begins and ends
// Our player number changes then, and by it the game knows whose the living spirits are: it would take ours out in the same
// frame (spiritlist.h). Both of its steps look the list up, so before each of them the list takes the new number. Their AI
// group goes by the number too: it is made anew where the game makes it itself, in the first step.
int g_number = -1;                        // in the last step; -1 while we have no character
bool g_regroup = false;
int g_group_from = 0, g_group_to = 0;
void follow_number(uintptr_t man) {
    const uintptr_t me = peek::player(), data = me ? peek::ptr_at(me + kPlayerData) : 0;
    const int from = g_number, to = data ? peek::value<int>(data + 8, -1) : -1;
    g_number = to;
    if (from == to || !spiritlist::stays(from, to) || coop::at<bool __fastcall()>(addr::kSpiritsNet)()) return;
    auto* const lists = reinterpret_cast<spiritlist::Node*>(peek::ptr_at(man + kLists));
    if (!lists) return;
    const int moved = spiritlist::move(lists, from, to, [](uintptr_t chr) { return own_spirit(chr); });
    if (moved < 0) {
        LOG_ERROR("[coop] Spirit ashes: the game's list of ours is not as expected: they go as our number changes");
    } else if (moved) {
        LOG_INFO("[coop] Spirit ashes: %d of ours stay while our player number goes from %d to %d", moved, from, to);
        g_regroup = true;
        g_group_from = from;
        g_group_to = to;
    }
}
void regroup(uintptr_t man) {
    if (!g_regroup) return;
    g_regroup = false;
    const uintptr_t ai = peek::global(addr::kCSWorldAiManager);
    if (!ai) return;
    const auto group = [ai](int number) {
        uint32_t key[2] = {0xFFFFFFFF, 30000u + static_cast<uint32_t>(number)};
        return coop::at<uintptr_t __fastcall(uintptr_t, uint32_t*)>(addr::kAiGroupOf)(ai, key);
    };
    const uintptr_t old = group(g_group_from);
    const uint32_t foes = old ? peek::value<uint32_t>(old + kGroupFoes, 0) : 0;
    const auto make = coop::at<void __fastcall(uintptr_t, const int*)>(addr::kSpiritsGroup);
    make(man, &g_group_from);  // (its list is empty now)
    make(man, &g_group_to);
    const uintptr_t now = group(g_group_to);
    if (now && foes) coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kAiGroupFoes)(now, &foes);
}
void __fastcall on_step(uintptr_t man, float seconds) {
    follow_number(man);
    regroup(man);
    coop::at<void __fastcall(uintptr_t, float)>(addr::kSpiritsStep)(man, seconds);
}
void __fastcall on_ends(uintptr_t man, float seconds) {
    follow_number(man);
    coop::at<void __fastcall(uintptr_t, float)>(addr::kSpiritsEnds)(man, seconds);
}

// ---------------------------------------------------------------- the others' spirits in our world
bool world_up() { return coop::game::in_game() && !coop::game::world_gone() && spirit_man(); }
uintptr_t chr_of(uint64_t handle) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &handle) : 0;
}

bool owner_of(uint64_t handle, uint64_t* owner) {
    const uintptr_t chr = chr_of(handle);
    return is_spirit(chr) && coop::read(chr + kOwner, owner);
}

class GameWorld final : public spiritbook::World {
public:
    int slot(uint64_t handle) override {
        const uintptr_t man = spirit_man(), set = man ? peek::ptr_at(man + kSet) : 0;
        if (!set || (handle >> 28 & 0xF) != 1) return -1;
        if (coop::at<int __fastcall(const uint64_t*)>(addr::kHandleSet)(&handle) != peek::value<int>(set + 8, -1)) return -1;
        return coop::at<int __fastcall(const uint64_t*)>(addr::kHandleSlot)(&handle);
    }
    bool row_matches(const Record& r) override {
        if (r.spirit < 0) return false;
        struct {
            uint32_t id = 0, pad = 0;
            uintptr_t row = 0;
        } at;
        // A number of a monument that the data does not have would only leave the copy without that monument's distance; but
        // no spirit is ever called without one.
        coop::at<void __fastcall(void*, int)>(addr::kMonumentRow)(&at, r.monument);
        if (!at.row) return false;
        coop::at<void __fastcall(void*, int)>(addr::kSpiritRow)(&at, r.spirit);
        return at.row && peek::value<int32_t>(at.row + 0x8, -2) == r.npc && peek::value<int32_t>(at.row + 0xC, -2) == r.think &&
               peek::value<int32_t>(at.row + 0x54, -2) == r.init;
    }
    bool exists(uint64_t handle) override { return chr_of(handle) != 0; }
    bool player_here(uint64_t id) override { return coop::game::player_of(id) != 0; }
    uint32_t block_of(uint64_t id) override {
        const auto at = g_blocks.find(id);
        return at == g_blocks.end() ? 0xFFFFFFFF : at->second;
    }
    // The game's own two questions (4DF450). The making asks the first alone, which a block passes before it is loaded.
    bool block_here(uint32_t block) override {
        const uintptr_t field = peek::global(addr::kFieldArea), all = field ? peek::ptr_at(field + kFieldBlocks) : 0;
        if (!all || block == 0xFFFFFFFF) return false;
        const uintptr_t one = coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kBlockRes)(all, &block);
        return one && peek::value<uint8_t>(one + kBlockLoaded, 0) != 0;
    }
    void ask(uint64_t owner) override { g_out.push_back({owner, kAsk, {}, 0}); }
    bool make(const Record& r) override {
        Record copy = r;
        const CopyWork work;
        coop::at<void __fastcall(uintptr_t, Record*)>(addr::kSpiritMake)(spirit_man(), &copy);
        return true;
    }
    void remove(uint64_t handle) override {
        const uintptr_t chr = chr_of(handle);
        if (!is_spirit(chr) || own_spirit(chr)) return;
        const CopyWork work;
        coop::at<void __fastcall(uintptr_t, const uint64_t*)>(addr::kSpiritRemove)(spirit_man(), &handle);
    }
    void log(const std::string& line) override { LOG_INFO("[coop] Spirit ashes: %s", line.c_str()); }
    std::string name(uint64_t id) override { return coop::team::name(id); }
};
GameWorld g_world;
spiritbook::Copies g_copies(&g_world);

void queue(uint64_t to, Kind kind) { g_out.push_back({to, kind, {}, 0}); }
void queue_gone(uint64_t handle) { g_out.push_back({0, kGone, {}, handle}); }

// Every slot of the others: a character there that the book does not know has no owner any more. Only in a session: alone
// all spirits are our own.
void look_at_slots() {
    if (g_role == Role::None) return;
    const uintptr_t set = peek::ptr_at(spirit_man() + kSet), slots = set ? peek::ptr_at(set + 0x18) : 0;
    if (!slots) return;
    const uint64_t self = own_id();
    const int group = g_role == Role::Host ? 0 : g_groups.of(coop::steam::self());
    if (!self || group < 0) return;
    for (int i = spiritbook::kFirstSlot; i < spiritbook::first_slot(groups()); ++i) {
        const uintptr_t chr = peek::ptr_at(slots + static_cast<uintptr_t>(i) * 0x10);
        if (!chr || !is_spirit(chr)) continue;
        const uint64_t owner = peek::value<uint64_t>(chr + kOwner, 0), handle = peek::value<uint64_t>(chr + kHandle, 0);
        if (spiritbook::is_own(owner, self) || !handle || spiritbook::slot_in_group(i, group) || g_copies.knows(handle)) continue;
        LOG_INFO("[coop] Spirit ashes: a spirit of %s (slot %d) without its owner's word: removed",
                 coop::team::name(owner).c_str(), i);
        g_world.remove(handle);
    }
}

// Our own spirits' whole state to the others, whose copies are new.
void tell_whole() {
    const uintptr_t man = peek::global(addr::kWorldChrMan), sync = man ? peek::ptr_at(man + kNetSync) : 0;
    if (!sync) return;
    for (const Record& r : g_mine.list()) {
        const uintptr_t chr = chr_of(r.handle);
        uint32_t handle[2], again[2];
        if (!own_spirit(chr) || !coop::read(chr + kNetHandle, handle, sizeof(handle))) continue;
        std::memcpy(again, handle, sizeof(again));
        coop::at<void __fastcall(uintptr_t, uint32_t*, uint8_t)>(addr::kNetKnown)(sync, handle, 1);
        coop::at<void __fastcall(uintptr_t, uint32_t*, uint32_t)>(addr::kNetWhole)(sync, again, 0xFFF);
        const uint32_t parts = 0xFFF;
        coop::write(chr + kNetParts, &parts, sizeof(parts));
    }
}

bool colosseum() { return coop::at<bool __fastcall()>(addr::kSpiritsNet)(); }

// Each frame, where the game itself takes the colosseum's packets 4E and 4F and makes the copies.
uint64_t(__fastcall* g_receive)(uintptr_t world_man) = nullptr;
uint64_t __fastcall hk_receive(uintptr_t world_man) {
    const uint64_t took = g_receive(world_man);
    static bool told = false;
    if (!told && g_main_thread) {
        told = true;
        LOG_INFO("[coop] Spirit ashes: the game's step for spirits runs on %s thread",
                 GetCurrentThreadId() == g_main_thread ? "the main" : "ANOTHER");
    }
    if (!g_seen || !world_up() || colosseum() || rules::state().invader) return took;
    std::lock_guard<std::mutex> hold(g_book_lock);
    const double now = coop::game::now();
    for (double& at : g_tell_whole) {
        if (!at || now < at) continue;
        at = 0;
        tell_whole();
    }
    g_copies.step(now);
    if (now - g_looked < 1.0) return took;
    g_looked = now;
    look_at_slots();
    // One of ours that is gone without a word (it was taken out by something else than its own end).
    for (const uint64_t handle : g_mine.look(coop::steam::self(), &owner_of)) {
        if (ours()) queue_gone(handle);
    }
    return took;
}

// ---------------------------------------------------------------- the colosseum's questions
// kSpiritsNet is asked in 14 places. Five get another answer in our session, each at its own call; the others (the
// colosseum's effects on spirits, the caller's team for them, where the large ones appear) keep the game's.
bool __fastcall ask_dead_master() { return colosseum() || ours(); }  // our player dead: our spirits go
bool __fastcall ask_known() { return colosseum() || (g_seen && ours()); }
// Outside a session too: a host's spirits may be there already when somebody joins.
bool __fastcall ask_tell() { return colosseum() || (g_seen && !rules::state().invader); }
// Yes: the spirit is not brought back to our own player when it is far away.
bool __fastcall ask_follow() { return colosseum() || t_copy; }

void __fastcall on_tell(void* out, const Record* r) {
    if (colosseum()) return coop::at<void __fastcall(void*, const Record*)>(addr::kSpiritTell)(out, r);
    if (reentered("to tell of a spirit")) return;  // (a copy is never ours to tell)
    if (ours() && r->owner != coop::steam::self()) {
        LOG_ERROR("[coop] Spirit ashes: the game gives our spirit another owner than us: the others will refuse it");
    }
    std::lock_guard<std::mutex> hold(g_book_lock);
    g_mine.made(*r);
    if (ours()) g_out.push_back({0, kMade, *r, 0});
}
void __fastcall on_gone(void* out, const uint64_t* handle) {
    if (colosseum()) return coop::at<void __fastcall(void*, const uint64_t*)>(addr::kSpiritGone)(out, handle);
    if (reentered("to tell that a spirit is gone")) return;
    std::lock_guard<std::mutex> hold(g_book_lock);
    if (g_mine.gone(*handle) && ours()) queue_gone(*handle);
}
// Packet 50: in our session it is neither sent (the spirit's own animation is, and then our kGone) nor taken: nobody else
// sends our spirits away.
void __fastcall on_away(void* out, const uint64_t* handle) {
    if (!ours()) coop::at<void __fastcall(void*, const uint64_t*)>(addr::kSpiritAway)(out, handle);
}
bool __fastcall on_away_in(void* out, uint64_t* handle) {
    const auto take = coop::at<bool __fastcall(void*, uint64_t*)>(addr::kSpiritAwayIn);
    if (!ours()) return take(out, handle);
    for (int i = 0; i < 64 && take(out, handle); ++i) {
        if (++g_dropped <= 5) LOG_INFO("[coop] Spirit ashes: the game's packet 50 is dropped: no player of ours sends one");
    }
    return false;
}

// Our ten slots. The game takes its session's player number, which grows with every join and is no use above 5.
uint8_t __fastcall own_number(uintptr_t session_man) {
    if (!ours() || reentered("for our number")) return coop::at<uint8_t __fastcall(uintptr_t)>(addr::kOwnNumber)(session_man);
    if (g_role == Role::Host) return 0;
    std::lock_guard<std::mutex> hold(g_book_lock);
    const int group = g_groups.of(coop::steam::self());
    if (group < 0) LOG_ERROR("[coop] Spirit ashes: the host has given us no place for spirits: none appears");
    return group < 0 ? 0xFF : static_cast<uint8_t>(group);
}

// ---------------------------------------------------------------- the session
void send_setting(uint64_t also) {
    SettingMsg m{};
    m.h = {proto::kMagic, proto::kSpirits};
    m.kind = kSetting;
    uint32_t bytes = 0;
    m.allowed = own() ? 1 : 0;
    {
        std::lock_guard<std::mutex> hold(g_book_lock);
        m.of[m.count++] = {coop::steam::self(), 0};
        for (const auto& [id, group] : g_groups.all()) {
            if (m.count < proto::kPlayers) m.of[m.count++] = {id, static_cast<uint8_t>(group)};
        }
        bytes = setting_size(m.count);
    }
    bool told = false;
    for (const coop::session::Member& who : coop::session::members()) {
        if (who.role != Role::Guest) continue;
        coop::session::send(who.id, &m, bytes);
        told = told || who.id == also;
    }
    if (also && !told) coop::session::send(also, &m, bytes);
}

void flush() {
    std::vector<Outgoing> out;
    {
        std::lock_guard<std::mutex> hold(g_book_lock);
        out.swap(g_out);
    }
    for (const Outgoing& o : out) {
        const proto::Header h = {proto::kMagic, proto::kSpirits};
        if (o.kind == kMade) {
            MadeMsg m = {h, kMade, o.record};
            coop::session::send(o.to, &m, sizeof(m));
        } else if (o.kind == kGone) {
            GoneMsg m = {h, kGone, o.handle};
            coop::session::send(o.to, &m, sizeof(m));
        } else {
            KindMsg m = {h, o.kind};
            coop::session::send(o.to, &m, sizeof(m));
        }
    }
}

// A load: our world goes, our spirits and the copies with it. Asked each frame, from the moment the load is asked for.
void world_goes() {
    {
        // A load puts a monument's flag off. On a visit the owner's word may have it on again before the script looks: then it is
        // somebody else's call, and ours are still to come.
        std::lock_guard<std::mutex> hold(g_lock);
        g_called.clear();
        g_used = 0;
    }
    std::lock_guard<std::mutex> hold(g_book_lock);
    if (g_seen && ours() && !g_mine.list().empty()) queue(0, kNone);
    g_mine.clear();
    g_copies.world_new();
}

void on_begin(Role role, uint32_t) {
    g_role = role;
    g_told = false;
    g_hosts = false;
    g_sent = -1;
    std::lock_guard<std::mutex> hold(g_book_lock);
    g_groups.clear();
    g_out.clear();
    g_ask_again = 0;
}
void on_joined(uint64_t id) {
    if (g_role != Role::Host) return;
    {
        std::lock_guard<std::mutex> hold(g_book_lock);
        if (g_groups.give(id, groups()) < 0) LOG_ERROR("[coop] Spirit ashes: no place is left for another player's spirits");
    }
    send_setting(id);
    if (own()) return;
    if (const uintptr_t man = spirit_man()) {
        LOG_INFO("[coop] Spirit ashes: not allowed in our world (SpiritAshes); ours leave now that somebody joins");
        coop::at<void __fastcall(uintptr_t)>(addr::kSpiritsDismiss)(man);
    }
}
bool on_ready() { return g_told; }
void on_message(uint64_t from, uint8_t type, const uint8_t* data, uint32_t size) {
    if (type != proto::kSpirits || size < sizeof(proto::Header) + 1) return;
    switch (data[sizeof(proto::Header)]) {
        case kSetting: {
            SettingMsg m{};
            if (size < setting_size(0) || g_role != Role::Guest || from != coop::session::host_id()) return;
            std::memcpy(&m, data, std::min<size_t>(size, sizeof(m)));
            if (!g_told || g_hosts != (m.allowed != 0)) {
                LOG_INFO("[coop] Spirit ashes: the host %s them in its world", m.allowed ? "allows" : "does not allow");
            }
            g_hosts = m.allowed != 0;
            g_told = true;
            std::lock_guard<std::mutex> hold(g_book_lock);
            g_groups.clear();
            for (int i = 0; i < m.count && i < proto::kPlayers; ++i) {  // (0 behind the end: no id)
                if (m.of[i].group < groups()) g_groups.set(m.of[i].id, m.of[i].group);
            }
            return;
        }
        case kMade: {
            MadeMsg m;
            // While our world is not there a spirit cannot be checked; after the load we ask for all of them.
            if (size < sizeof(m) || !g_seen || !allowed_here() || !world_up()) return;
            std::memcpy(&m, data, sizeof(m));
            std::lock_guard<std::mutex> hold(g_book_lock);
            g_copies.told(from, from == coop::session::host_id() ? 0 : g_groups.of(from), m.record,
                          coop::game::now());
            return;
        }
        case kGone: {
            GoneMsg m;
            if (size < sizeof(m)) return;
            std::memcpy(&m, data, sizeof(m));
            std::lock_guard<std::mutex> hold(g_book_lock);
            g_copies.gone(from, m.handle);
            return;
        }
        case kNone: {
            std::lock_guard<std::mutex> hold(g_book_lock);
            g_copies.none(from, "its owner loads, or has none any more");
            return;
        }
        case kAsk: {
            coop::game::Place at;
            const bool place = coop::game::own_place(&at);
            std::lock_guard<std::mutex> hold(g_book_lock);
            for (Record r : g_mine.tell(coop::steam::self())) {
                // They are never far from us: it appears where we stand, and the next packets bring it to its place.
                if (place) {
                    r.block = at.map;
                    std::memcpy(r.pos, at.pos, sizeof(r.pos));
                    r.angle = at.angle;
                }
                g_out.push_back({from, kMade, r, 0});
                g_tell_whole[0] = coop::game::now();
                g_tell_whole[1] = coop::game::now() + 2.0;
            }
            return;
        }
        default: return;
    }
}
void ask_all() {
    if (!g_seen) return;
    std::lock_guard<std::mutex> hold(g_book_lock);
    queue(0, kAsk);
    g_ask_again = coop::game::now() + 5.0;
}
void on_arrived(uint64_t id) {
    std::lock_guard<std::mutex> hold(g_book_lock);
    if (g_seen) queue(id, kAsk);
}
void on_left(uint64_t id) {
    std::lock_guard<std::mutex> hold(g_book_lock);
    g_copies.none(id, "its owner has left the session");
    g_groups.drop(id);
}
void on_end() {
    g_role = Role::None;
    g_told = false;
    std::lock_guard<std::mutex> hold(g_book_lock);
    g_copies.end_all("the session is over");
    g_groups.clear();
    g_out.clear();
    g_ask_again = 0;
}

bool redirect(const addr::Site& call, const addr::Site& target, const void* fn) {
    if (addr::matches(call) && coop::redirect_call(call, target, fn)) return true;
    LOG_ERROR("[coop] Spirit ashes: %s was not changed: %s", call.name,
              addr::matches(call) ? coop::last_error() : "the game's code there is not the expected one");
    return false;
}

}  // namespace

bool is_spirit(uintptr_t chr) { return chr && (peek::value<uint8_t>(chr + kSpiritMark, 0) & 4) != 0; }

int last_place() {
    const std::lock_guard<std::mutex> hold(g_book_lock);
    return g_groups.last();
}
bool allowed_here() {
    const Role role = g_role;
    return g_in && ours() && (role == Role::Host ? own() : role == Role::Guest && g_told && g_hosts);
}

bool allowed_with_us() { return g_in && (ours() ? allowed_here() : own()); }

bool install() {
    coop::session::Part part;
    part.name = "spirit ashes";
    part.first = part.last = proto::kSpirits;
    part.begin = &on_begin;
    part.joined = &on_joined;
    part.ready = &on_ready;
    part.arrived = &on_arrived;
    part.message = &on_message;
    part.load_ended = &ask_all;
    part.left = &on_left;
    part.end = &on_end;
    coop::session::add_part(part);

    // The monuments' question goes in last: a monument that lets a spirit be called needs all the others.
    const addr::Site* const masters[] = {&addr::kSpiritMaster1, &addr::kSpiritMaster2, &addr::kSpiritMaster3,
                                         &addr::kSpiritMaster4};
    for (const addr::Site* site : masters) {
        if (!redirect(*site, addr::kPartyOrGuests, reinterpret_cast<const void*>(&ask_master))) return false;
    }
    const auto fn = [](auto* f) { return reinterpret_cast<const void*>(f); };
    if (!redirect(addr::kSpiritsStepCall, addr::kSpiritsStep, fn(&on_step)) ||
        !redirect(addr::kSpiritsEndsCall, addr::kSpiritsEnds, fn(&on_ends)) ||
        !redirect(addr::kOwnNumberCall, addr::kOwnNumber, fn(&own_number)) ||
        !redirect(addr::kSpiritDeadMaster, addr::kSpiritsNet, fn(&ask_dead_master))) {
        return false;
    }
    g_ai_target =
        reinterpret_cast<decltype(g_ai_target)>(addr::detour(addr::kAiTarget, reinterpret_cast<void*>(&hk_ai_target)));
    if (!g_ai_target || !addr::mid_hook(addr::kSpiritFlagSet, &on_flag_set) ||
        !addr::mid_hook(addr::kMonumentFlag, &on_flag_asked)) {
        LOG_ERROR("[coop] Spirit ashes: a hook did not go in: %s", coop::last_error());
        return false;
    }
    if (!redirect(addr::kMonumentAsk, addr::kRealMultiplayer, reinterpret_cast<const void*>(&ask_monument))) return false;
    g_in = true;
    LOG_INFO("[coop] Spirit ashes can be called in our session: %s (SpiritAshes)", own() ? "yes" : "no");
    if (!g_seen) {
        LOG_INFO("[coop] Spirit ashes: the others do not see them (TestSpiritsSeen = 0)");
        return true;
    }
    // The others see them. The receiver first: without it no copy is ever made or taken out.
    g_receive = reinterpret_cast<decltype(g_receive)>(addr::detour(addr::kSpiritsReceive, reinterpret_cast<void*>(&hk_receive)));
    if (!g_receive || !redirect(addr::kSpiritFollowAsk, addr::kSpiritsNet, fn(&ask_follow)) ||
        !redirect(addr::kSpiritAwayCall, addr::kSpiritAway, fn(&on_away)) ||
        !redirect(addr::kSpiritAwayIn1, addr::kSpiritAwayIn, fn(&on_away_in)) ||
        !redirect(addr::kSpiritAwayIn2, addr::kSpiritAwayIn, fn(&on_away_in)) ||
        !redirect(addr::kSpiritGoneCall, addr::kSpiritGone, fn(&on_gone)) ||
        !redirect(addr::kSpiritTellCall, addr::kSpiritTell, fn(&on_tell)) ||
        !redirect(addr::kSpiritGoneAsk, addr::kSpiritsNet, fn(&ask_tell)) ||
        !redirect(addr::kSpiritKnownAsk, addr::kSpiritsNet, fn(&ask_known)) ||
        !redirect(addr::kSpiritTellAsk, addr::kSpiritsNet, fn(&ask_tell))) {
        LOG_ERROR("[coop] Spirit ashes: the others do not see them: %s", coop::last_error());
        g_seen = false;
    }
    return true;
}

void configure(bool allowed, bool seen) {
    g_own = allowed;
    g_seen = seen || !FPSU_DIAGNOSTICS;
}
void allow(bool allowed) { g_own = allowed; }
void free_rules(bool on) { g_free = on; }

void tick() {
    g_main_thread = GetCurrentThreadId();
    if (coop::game::world_gone()) world_goes();
    if (ours() && world_up()) {  // (here: this is the game's main thread)
        std::lock_guard<std::mutex> hold(g_book_lock);
        const int named = g_mine.name(own_id(), &owner_of, [](uint64_t handle, uint64_t self) {
            coop::write(chr_of(handle) + kOwner, &self, sizeof(self));
        });
        if (named) LOG_INFO("[coop] Spirit ashes: %d of ours, called before the session, bear our name now", named);
    }
    if (g_seen && g_role != Role::None) {
        std::lock_guard<std::mutex> hold(g_book_lock);
        g_blocks.clear();
        for (const coop::session::PeerInfo& p : coop::session::peers()) g_blocks[p.id] = static_cast<uint32_t>(p.map);
    }
    if (g_seen && g_role != Role::None) {
        if (g_ask_again && coop::game::now() >= g_ask_again) {
            std::lock_guard<std::mutex> hold(g_book_lock);
            g_ask_again = 0;
            queue(0, kAsk);  // (an answer may have come before our world was there)
        }
        flush();
    }
    if (g_role != Role::Host || g_sent == (own() ? 1 : 0)) return;
    if (g_sent >= 0) {
        LOG_INFO("[coop] Spirit ashes: %s in our world from now on", own() ? "allowed" : "not allowed");
        send_setting(0);
    }
    g_sent = own() ? 1 : 0;
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strcmp(line, "spirits") != 0) return false;
    size_t called = 0;
    {
        std::lock_guard<std::mutex> hold(g_lock);
        called = g_called.size();
    }
    const Role role = g_role;
    std::lock_guard<std::mutex> hold(g_book_lock);
    // Each spirit in our world, our own and the copies: the same lines in two games are to have the same numbers.
    int shown = 0;
    for (const auto& [id, block] : g_blocks) {
        LOG_INFO("[coop] spirits: %s stands in %s, %s here", coop::team::name(id).c_str(),
                 block == 0xFFFFFFFF ? "no block" : coop::game::map_name(block).c_str(),
                 g_world.block_here(block) ? "loaded" : "not loaded");
    }
    const uintptr_t man = spirit_man(), set = man ? peek::ptr_at(man + kSet) : 0, slots = set ? peek::ptr_at(set + 0x18) : 0;
    for (int i = spiritbook::kFirstSlot; slots && i < spiritbook::first_slot(groups()); ++i) {
        const uintptr_t chr = peek::ptr_at(slots + static_cast<uintptr_t>(i) * 0x10);
        if (!chr) continue;
        const uint64_t owner = peek::value<uint64_t>(chr + kOwner, 0);
        ++shown;
        LOG_INFO("[coop] spirits: slot %d of %s: health %d of %d, %.1f m from us, %.1f m from its owner%s", i,
                 coop::team::name(owner).c_str(), peek::health(chr, -1), peek::max_health(chr, -1),
                 peek::metres_between(chr, peek::player()),
                 peek::metres_between(chr, owner == own_id() ? peek::player() : coop::game::player_of(owner)),
                 is_spirit(chr) ? "" : " (NOT marked as a spirit)");
    }
    std::snprintf(reply, size,
                  "spirits: %s, our setting %s, %s, in this session %s, seen by the others: %s; monuments used since the "
                  "last rest: %zu; here %d (ours %zu, of the others %d told and %d made), refused %d, packets 50 dropped %d",
                  g_in ? "hooks in" : "HOOKS NOT IN", own() ? "on" : "off",
                  role == Role::Host ? "host" : role == Role::Guest ? "guest" : "no session",
                  !ours() ? "-" : allowed_here() ? "allowed" : "not allowed", g_seen ? "yes" : "NO", called, shown,
                  g_mine.list().size(), g_copies.told_count(), g_copies.made_count(), g_copies.refused(), g_dropped);
    LOG_INFO("[coop] %s", reply);
    return true;
}

}  // namespace coop::spirits
