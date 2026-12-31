// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The list of the game's own summoned characters (summonlist.h). Read in the game's code of 2.7.2.0: 9FD460 (the list's
// frame), B08780 (a guest's three packets), 9FC150 (a load empties it), 9FCF70 (the host names them all to one player), 6F4470 (the places for them),
// 9FBD00 (an entry goes at once, and its flag for "has gone" comes on), 9FD200 (packet 33). A rest (5F48C0) does not look at the list.
#include "summoned.h"

#include "../addr.h"
#include "../protocol.h"
#include "game.h"
#include "hook.h"
#include "partylist.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "summonlist.h"
#include "team.h"

#include "log.h"

#include <array>
#include <cstring>
#include <mutex>
#include <set>
#include <vector>

namespace coop::summoned {
namespace {

namespace proto = coop::protocol;

using namespace summonlist;

// The party record's entries (map-ui.md 9.1): 30h each, from +28h (six; more: partylist.h).
constexpr uintptr_t kPartyOfGameMan = 0xD90, kEntry = 0x28, kEntrySize = 0x30, kEntryKind = 0x8, kEntryState = 0xC, kEntryType = 0x20;
constexpr int kKindSummoned = 2;
constexpr uint64_t kNobody = ~0ull;
constexpr uintptr_t kInvaders = 0xC;
constexpr int kVisit = 0x174, kPerson = 0x178;

struct Packet {  // 6C, as it came: the handle, their level, whether they pay by it
    alignas(16) std::array<uint8_t, 16> bytes{};
};
constexpr size_t kPacketLevel = 8, kPacketPays = 12;

#pragma pack(push, 1)
struct FellMsg {
    proto::Header h;
    uint64_t handle;
    int32_t level;
    uint8_t pays;
};
#pragma pack(pop)
static_assert(sizeof(FellMsg) == 5 + 8 + 4 + 1, "FellMsg on the wire");

std::mutex g_lock;  // (the packets come in the game's network step; of the game only lookups run under it)
Words<Packet> g_words;
std::set<uint64_t> g_owed;  // the host: whom the list is still to be told to
Falls g_falls;              // a friend's, the game's main thread alone, as the next
Heard<Packet> g_heard;      // the host's
Loads g_loads;
EndsFirst g_ends;

uintptr_t party() {
    const uintptr_t man = peek::global(addr::kGameMan);
    return man ? peek::ptr_at(man + kPartyOfGameMan) : 0;
}
uintptr_t chr_of(uint64_t handle) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &handle) : 0;
}
template <typename Fn>
void each_summoned(Fn&& fn) {  // fn(entry, handle)
    const uintptr_t record = party();
    for (int i = 0; record && i < partylist::entries(); ++i) {
        const uintptr_t entry = record + kEntry + i * kEntrySize;
        const uint64_t handle = peek::value<uint64_t>(entry, kNobody);
        if (static_cast<uint32_t>(handle) == 0xFFFFFFFF || peek::value<int>(entry + kEntryKind, 0) != kKindSummoned) continue;
        fn(entry, handle);
    }
}
uintptr_t entry_of(uint64_t handle) {
    uintptr_t found = 0;
    each_summoned([&](uintptr_t entry, uint64_t h) {
        if (h == handle) found = entry;
    });
    return found;
}
uint64_t handle_in(const void* packet) {
    uint64_t handle = kNobody;
    coop::at<uint64_t* __fastcall(const void*, uint64_t*)>(addr::kPacketHandle)(packet, &handle);
    return handle;
}
bool invades(uintptr_t entry) { return coop::at<bool __fastcall(uintptr_t)>(addr::kTypeInvades)(entry + kEntryType); }
void drop(uintptr_t record, uint64_t handle) {
    coop::at<uint64_t __fastcall(uintptr_t, uint64_t, int)>(addr::kPartyDrop)(record, handle, 0);
}
unsigned high(uint64_t handle) { return static_cast<unsigned>(handle >> 32); }
unsigned low(uint64_t handle) { return static_cast<unsigned>(handle); }

// Our world is another person's, or we are on the way there or back: that one stands in the list as well.
bool with_a_person() {
    const uintptr_t record = party();
    return coop::game::persons_world() || coop::game::sign_begins() ||
           (record && (peek::value<int>(record + partylist::field(kVisit), 0) || peek::value<int>(record + partylist::field(kPerson), 0)));
}

// ---------------------------------------------------------------- a friend's game
bool __fastcall hk_fell_allowed(const uint8_t* packet) {
    if (coop::at<bool __fastcall(const uint8_t*)>(addr::kFellAllowed)(packet)) return true;
    if (!rules::together_as_guest() || with_a_person()) return false;
    const uint64_t handle = handle_in(packet);
    if (!entry_of(handle)) return false;  // (our own copy has fallen, and the game has seen it out)
    Packet p;
    std::memcpy(p.bytes.data(), packet, p.bytes.size());
    const std::lock_guard<std::mutex> hold(g_lock);
    g_words.fell(handle, p);
    return false;  // carried out in our tick
}
bool __fastcall hk_joins(uintptr_t record, uint64_t handle, int type, int kind, const int* on, const int* off, int a, int text,
                         uint8_t b, uint8_t c) {
    bool open = false;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        open = g_words.comes(handle);
    }
    // The same one again, while the last entry is still on its way out.
    const uintptr_t old = entry_of(handle);
    const Entry was{old ? peek::value<int>(old + kEntryState, 0) : 0, 0};
    if (old_one_goes(old ? &was : nullptr, open)) drop(record, handle);
    return coop::at<bool __fastcall(uintptr_t, uint64_t, int, int, const int*, const int*, int, int, uint8_t, uint8_t)>(
        addr::kPartyAdd)(record, handle, type, kind, on, off, a, text, b, c);
}
// The scripts of a friend's game run as in a world of their own (ownworld.h), and send an invader home when their player is
// far from him. He is the host's: the host's game says when he goes.
void __fastcall hk_script_sends_home(uintptr_t record, uint64_t handle, int by_menu) {
    const uintptr_t entry = entry_of(handle);
    if (rules::together_as_guest() && entry && !with_a_person() && invades(entry)) {
        LOG_INFO("[coop] Summoned: our scripts would send the invader %08X/%08X home: the host's game says when", high(handle), low(handle));
        return;
    }
    coop::at<void __fastcall(uintptr_t, uint64_t, int)>(addr::kSendHome)(record, handle, by_menu);
}

const char* whose() { return rules::state().host ? "a friend's" : "the host's"; }
void carry_out(uint64_t handle, const Words<Packet>::One& one, Do what) {
    const uintptr_t record = party(), chr = chr_of(handle);
    switch (what) {
        case Do::Fall:
            LOG_INFO("[coop] Summoned: %08X/%08X has fallen in %s game: here too", high(handle), low(handle), whose());
            if (chr) coop::at<void __fastcall(uintptr_t, uint8_t)>(addr::kHealthGone)(chr, 0);
            break;
        case Do::Ended:
            LOG_INFO("[coop] Summoned: %08X/%08X has fallen in %s game, and is not here: the game's end for that",
                     high(handle), low(handle), whose());
            coop::at<void __fastcall(uintptr_t, const uint8_t*)>(addr::kSummonedFell)(record, one.packet.bytes.data());
            if (rules::state().host) {  // (as the game tells it at the end of a fall that it has seen itself)
                int32_t level = 0;
                std::memcpy(&level, one.packet.bytes.data() + kPacketLevel, sizeof(level));
                coop::at<void __fastcall(uintptr_t, uint64_t, int32_t, uint8_t)>(addr::kTellSummonedFell)(
                    record, handle, level, one.packet.bytes[kPacketPays]);
            }
            break;
        case Do::Leave:
            LOG_INFO("[coop] Summoned: %08X/%08X is not in the host's world any more, and goes here too", high(handle), low(handle));
            coop::at<void __fastcall(uintptr_t, uint64_t, int, uint32_t, uint8_t)>(addr::kSummonedLeft)(record, handle, -1, 0, 0);
            break;
        default: break;
    }
}
void do_words() {
    struct Task {
        uint64_t handle;
        Words<Packet>::One one;
        Do what;
    };
    std::vector<Task> tasks;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        if (g_words.empty()) return;
        Entry e;
        g_words.tick(
            [&](uint64_t handle) -> const Entry* {
                const uintptr_t entry = entry_of(handle);
                if (!entry) return nullptr;
                e.state = peek::value<int>(entry + kEntryState, 0);
                e.health = peek::health(chr_of(handle), 0);
                return &e;
            },
            [&](uint64_t handle, const Words<Packet>::One& one, Do what) { tasks.push_back({handle, one, what}); });
    }
    for (const Task& t : tasks) carry_out(t.handle, t.one, t.what);
}
// What a fall is worth, as the game takes it (9FDDB0).
Packet worth(uint64_t handle) {
    int32_t level = 0;
    uint8_t pays = 0;
    if (const uintptr_t chr = chr_of(handle)) {
        const uintptr_t vtable = peek::ptr_at(chr);
        if (reinterpret_cast<bool(__fastcall*)(uintptr_t)>(peek::ptr_at(vtable + 0x118))(chr)) {
            pays = 1;
            const uintptr_t data = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(peek::ptr_at(vtable + 0x168))(chr);
            level = data ? peek::value<int32_t>(data + 0x68, 0) : 0;
        }
    }
    Packet p;
    std::memcpy(p.bytes.data(), &handle, sizeof(handle));
    std::memcpy(p.bytes.data() + kPacketLevel, &level, sizeof(level));
    p.bytes[kPacketPays] = pays;
    return p;
}
int32_t level_in(const Packet& p) {
    int32_t level = 0;
    std::memcpy(&level, p.bytes.data() + kPacketLevel, sizeof(level));
    return level;
}
// One of them falls where we are, and the host may be far away.
void tell_the_host() {
    if (with_a_person()) return;
    each_summoned([](uintptr_t entry, uint64_t handle) {
        if (!g_falls.begins(handle, peek::value<int>(entry + kEntryState, 0))) return;
        const Packet p = worth(handle);
        const FellMsg m{{proto::kMagic, proto::kSummonedFell}, handle, level_in(p), p.bytes[kPacketPays]};
        LOG_INFO("[coop] Summoned: %08X/%08X falls here (level %d): the host's game is told", high(handle), low(handle), m.level);
        coop::session::send(coop::session::host_id(), &m, sizeof(m));
    });
}
void guest_tick() {
    tell_the_host();
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.id != coop::session::host_id() || g_loads.tick(p.id, p.loading) != Loads::Edge::Begins || with_a_person()) continue;
        each_summoned([](uintptr_t, uint64_t handle) {
            const std::lock_guard<std::mutex> hold(g_lock);
            g_words.left(handle);
        });
    }
    do_words();
}

// ---------------------------------------------------------------- the host's game
void on_message(uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
    FellMsg m;
    if (size != sizeof(m) || !rules::state().host) return;
    std::memcpy(&m, data, sizeof(m));
    if (with_a_person() || !entry_of(m.handle)) return;  // (we have seen it ourselves)
    Packet p;
    std::memcpy(p.bytes.data(), &m.handle, sizeof(m.handle));
    std::memcpy(p.bytes.data() + kPacketLevel, &m.level, sizeof(m.level));
    p.bytes[kPacketPays] = m.pays != 0;
    g_heard.add(m.handle, p, coop::game::now());
}
void hear_the_friends() {
    if (coop::game::loading() || with_a_person()) {
        g_heard.clear();
        const std::lock_guard<std::mutex> hold(g_lock);
        return g_words.clear();
    }
    g_heard.tick(coop::game::now(), [](uint64_t handle, const Packet& p) {
        if (!entry_of(handle)) return;
        const std::lock_guard<std::mutex> hold(g_lock);
        g_words.fell(handle, p);
    });
    do_words();
}
// Asked wherever a sign is shown or used (6F3440). In a friend's game the signs stay shut, by the game's own rule for guests.
int __fastcall hk_places_taken(uintptr_t signs) {
    const int whites = coop::at<int __fastcall(uintptr_t)>(addr::kWhitesHere)(signs);
    if (!whites || !rules::together()) return whites;
    constexpr uint8_t kGoldSign = 0, kWhitePhantom = 1;  // as the friends of a session come in
    return places_taken(whites, coop::at<int __fastcall(uintptr_t, uint8_t, uint8_t)>(addr::kSignsOfKind)(signs, kGoldSign, kWhitePhantom));
}
// Reads each one's character without asking whether there is one, and the open world takes them away when nobody is near.
bool all_here() {
    bool all = true;
    each_summoned([&](uintptr_t, uint64_t handle) { all = all && chr_of(handle); });
    return all;
}
void __fastcall hk_own_summoned(uintptr_t record, const uint64_t* id) {
    if (all_here()) return coop::at<void __fastcall(uintptr_t, const uint64_t*)>(addr::kTellSummoned)(record, id);
    LOG_INFO("[coop] Summoned: one of them is not loaded here: a player hears of them later");
    const std::lock_guard<std::mutex> hold(g_lock);
    g_owed.insert(*id);
}
void host_tick() {
    hear_the_friends();
    std::vector<uint64_t> now;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            if (g_loads.tick(p.id, p.loading) == Loads::Edge::Ends && p.arrived) g_owed.insert(p.id);
            const teamlogic::Team& team = team::logic();
            const teamlogic::Status* const s = team.status(p.id);
            const uint32_t ours = team.own().reset;
            if (g_owed.count(p.id) && may_hear(!p.loading && p.arrived, s ? s->reset : ours, ours, team.begun())) now.push_back(p.id);
        }
        if (now.empty()) return;
    }
    bool any = false;
    each_summoned([&](uintptr_t, uint64_t) { any = true; });
    if (coop::game::loading() || (any && !all_here())) return;
    if (any) LOG_INFO("[coop] Summoned: %d player(s) back from a load hear who is summoned here", static_cast<int>(now.size()));
    for (const uint64_t id : now) {
        if (any) coop::at<void __fastcall(uintptr_t, const uint64_t*)>(addr::kTellSummoned)(party(), &id);
        const std::lock_guard<std::mutex> hold(g_lock);
        g_owed.erase(id);
    }
}

}  // namespace

int invaders() {
    const uintptr_t record = party();
    return record ? peek::value<int>(record + kInvaders, 0) : 0;
}

bool falls_end_first() {
    std::vector<uint64_t> falling;
    if (party() && !with_a_person()) {
        each_summoned([&](uintptr_t entry, uint64_t handle) {
            const uintptr_t chr = invades(entry) ? chr_of(handle) : 0;
            if (!chr) return;
            const std::lock_guard<std::mutex> hold(g_lock);
            const bool told = g_words.fallen(handle) || g_heard.fallen(handle);
            if (fell_before_rest({peek::value<int>(entry + kEntryState, 0), peek::health(chr, 0)}, true, told)) falling.push_back(handle);
        });
    }
    for (const uint64_t handle : falling) {
        if (!g_ends.begun()) LOG_INFO("[coop] Summoned: a rest while the invader %08X/%08X falls: his end comes first", high(handle), low(handle));
        if (const uintptr_t chr = chr_of(handle)) coop::at<void __fastcall(uintptr_t)>(addr::kDeathDone)(chr);
    }
    return g_ends.waits(!falling.empty());
}

void world_put_back() {
    const uintptr_t record = party();
    if (!record || with_a_person()) return;
    const bool tells = rules::together() && rules::state().host;
    std::vector<uint64_t> invaders;  // (the list closes up as one goes)
    each_summoned([&](uintptr_t entry, uint64_t handle) {
        if (invades(entry)) invaders.push_back(handle);
    });
    for (const uint64_t handle : invaders) {
        const uintptr_t entry = entry_of(handle), chr = chr_of(handle);
        const Entry e{peek::value<int>(entry + kEntryState, 0), peek::health(chr, 0)};
        Packet said;
        bool told = false;
        {
            const std::lock_guard<std::mutex> hold(g_lock);
            const Packet* p = g_words.fallen(handle);
            if (!p) p = g_heard.fallen(handle);
            if (p) said = *p, told = true;
            g_words.comes(handle);
        }
        g_heard.forget(handle);
        if (fell_before_rest(e, chr != 0, told)) {
            const Packet p = told ? said : worth(handle);
            const int waits = kWaits;  // (the game's end of a fall that is told, 9FC6B0, looks for an entry whose character is not here)
            if (coop::write(entry + kEntryState, &waits, sizeof(waits))) {
                LOG_INFO("[coop] Summoned: a rest while the invader %08X/%08X falls, and is not here: the game's end for that", high(handle), low(handle));
                coop::at<void __fastcall(uintptr_t, const uint8_t*)>(addr::kSummonedFell)(record, p.bytes.data());
                if (tells) {
                    coop::at<void __fastcall(uintptr_t, uint64_t, int32_t, uint8_t)>(addr::kTellSummonedFell)(record, handle, level_in(p),
                                                                                                            p.bytes[kPacketPays]);
                }
                continue;
            }
        }
        LOG_INFO("[coop] Summoned: a rest while the invader %08X/%08X is here: he goes, and may come again", high(handle), low(handle));
        drop(record, handle);
        // Every game does this for itself. The word is for who has just been told of him, and for older versions of the mod.
        if (tells) coop::at<void __fastcall(uintptr_t, uint64_t, int, uint32_t, uint8_t)>(addr::kTellSummonedLeft)(record, handle, -1, ~0u, 0);
    }
}

void tick() {
    if (rules::together_as_guest()) return guest_tick();
    if (rules::together()) return host_tick();
    g_loads.clear();
    g_falls.clear();
    g_heard.clear();
    const std::lock_guard<std::mutex> hold(g_lock);
    g_words.clear();
    g_owed.clear();
}

int install() {
    coop::session::Part part;
    part.name = "the story's summoned characters";
    part.first = part.last = proto::kSummonedFell;
    part.message = &on_message;
    coop::session::add_part(part);
    int failed = 0;
    failed += !rules::redirect(addr::kAskFellAllowed, addr::kFellAllowed, reinterpret_cast<const void*>(&hk_fell_allowed));
    failed += !rules::redirect(addr::kSummonedJoins, addr::kPartyAdd, reinterpret_cast<const void*>(&hk_joins));
    failed += !rules::redirect(addr::kScriptSendsHome, addr::kSendHome, reinterpret_cast<const void*>(&hk_script_sends_home));
    failed += !rules::redirect(addr::kSlotsAskWhites, addr::kWhitesHere, reinterpret_cast<const void*>(&hk_places_taken));
    failed += !rules::redirect(addr::kOwnSummoned, addr::kTellSummoned, reinterpret_cast<const void*>(&hk_own_summoned));
    return failed;
}

}  // namespace coop::summoned
