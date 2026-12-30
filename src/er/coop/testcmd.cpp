// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring, diagnostics builds: the test commands and the packet lines (testcmd.h). What the addresses and offsets mean
// was read in 2.7.2.0's code (er-port\map-world.md sections 1, 2 and 4; FOUNDATION.md). Every read is guarded: a wrong
// offset gives "?" and no crash. The commands that change the game call the game's own functions with the arguments the
// game gives them.
#include "testcmd.h"

#include "../addr.h"
#include "blockowners.h"
#include "cutoff.h"
#include "deadbook.h"
#include "flagstore.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "gurranq.h"
#include "handout.h"
#include "hook.h"
#include "log.h"
#include "lostkeys.h"
#include "ownid.h"
#include "remote.h"
#include "rests.h"
#include "startlog.h"
#include "steam.h"
#include "ownworld.h"
#include "talk.h"
#include "worldflags.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The remote control's game-thread commands (remote.cpp).
bool er_is_game_command(const std::string& line);
void er_game_command(const std::string& line, const char* where);

#if FPSU_DIAGNOSTICS

namespace {

using coop::read;

// ---------------------------------------------------------------- reading
uintptr_t global(uintptr_t rva) {
    uintptr_t p = 0;
    return rva && coop::read_ptr(coop::va(rva), &p) ? p : 0;
}
uintptr_t ptr_at(uintptr_t addr) {
    uintptr_t p = 0;
    return addr && coop::read_ptr(addr, &p) ? p : 0;
}
template <typename T>
T value(uintptr_t addr, T none) {
    T v{};
    return addr && read(addr, &v) ? v : none;
}

std::string block_name(uint32_t b) {
    if (b == 0xFFFFFFFF) return "no block";
    char s[32];
    std::snprintf(s, sizeof(s), "m%02u_%02u_%02u_%02u", b >> 24, (b >> 16) & 0xFF, (b >> 8) & 0xFF, b & 0xFF);
    return s;
}

// The session (CSSessionManager): +8 = 0: none; +Ch our role; +10h its state; +78h..+80h the members (100h each, the
// Steam id at +10h).
struct Session {
    uintptr_t man = 0;
    int on = 0, role = 0, state = 0;
};
Session session() {
    Session s;
    s.man = global(addr::kCSSessionManager);
    if (!s.man) return s;
    s.on = value<int>(s.man + 8, 0);
    s.role = value<int>(s.man + 0xC, 0);
    s.state = value<int>(s.man + 0x10, 0);
    return s;
}
bool in_session(const Session& s) { return s.man && s.on != 0; }

std::vector<uint64_t> members(const Session& s) {
    std::vector<uint64_t> ids;
    if (!s.man) return ids;
    const uintptr_t begin = ptr_at(s.man + 0x78), end = ptr_at(s.man + 0x80);
    if (!begin || end < begin || (end - begin) % 0x100 || (end - begin) / 0x100 > 64) return ids;
    for (uintptr_t m = begin; m < end; m += 0x100) ids.push_back(value<uint64_t>(m + 0x10, 0));
    return ids;
}

// A player by the place in the session, never by its Steam id.
std::string who(uint64_t id) {
    if (!id) return "nobody";
    if (id == coop::steam::self()) return "me";
    const std::vector<uint64_t> ids = members(session());
    for (size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] == id) return "player " + std::to_string(i + 1);
    }
    return "a player who is not in the session";
}

std::string owner(const Session& s, uint32_t block) {
    if (!in_session(s)) return "-";
    using Fn = uint64_t*(__fastcall*)(uintptr_t, uint64_t*, const uint32_t*);
    uint64_t id = 0;
    coop::at<std::remove_pointer_t<Fn>>(addr::kGetBlockOwner)(s.man, &id, &block);
    return who(id);
}

// ---------------------------------------------------------------- characters
struct Chr {
    uintptr_t ins = 0;
    uint32_t block = 0xFFFFFFFF, selector = 0xFFFFFFFF;
    uint32_t entity = 0;
    int npc = 0, model = 0, team = 0, hp = 0, max_hp = 0;
    float pos[3] = {};
    bool has_pos = false;
    float distance = -1.0f;
};

uintptr_t player_ins() {
    const uintptr_t man = global(addr::kWorldChrMan);
    return man ? ptr_at(man + 0x1E508) : 0;
}
uintptr_t data_module(uintptr_t ins) { return ptr_at(ptr_at(ins ? ins + 0x190 : 0)); }

Chr describe(uintptr_t ins) {
    Chr c;
    c.ins = ins;
    c.block = value<uint32_t>(ins + 0x70, 0xFFFFFFFF);
    c.selector = value<uint32_t>(ins + 0x74, 0xFFFFFFFF);
    c.npc = value<int>(ins + 0x60, 0);
    c.model = value<int>(ins + 0x64, 0);
    c.team = value<uint8_t>(ins + 0x6C, 0);
    const uintptr_t modules = ptr_at(ins + 0x190), data = ptr_at(modules);
    c.hp = value<int>(data ? data + 0x138 : 0, -1);
    c.max_hp = value<int>(data ? data + 0x13C : 0, -1);
    const uintptr_t physics = ptr_at(modules ? modules + 0x68 : 0);
    c.has_pos = physics && read(physics + 0x70, c.pos, sizeof(c.pos));
    return c;
}

// A tree of the C++ library (std::map, std::multimap): `fn` for each node, in order. Node: left, parent, right, the byte
// at +19h is set for the head.
template <typename Fn>
void each_node(uintptr_t head, Fn fn) {
    std::vector<uintptr_t> up;
    uintptr_t at = ptr_at(head ? head + 8 : 0);
    int left = 20000;
    while (left-- > 0 && (at || !up.empty())) {
        if (at && value<uint8_t>(at + 0x19, 1) == 0) {
            up.push_back(at);
            at = ptr_at(at);
            continue;
        }
        if (up.empty()) return;
        at = up.back();
        up.pop_back();
        fn(at);
        at = ptr_at(at + 0x10);
    }
}

// Every loaded character, as the game walks them (502A10, 481590): the sets at WorldChrMan+1CC60h, 18h apart, their number
// at +1CC58h; a set's room at +10h and its entries at +18h (10h each, the character first); entity ids at +48h.
std::vector<Chr> characters() {
    std::vector<Chr> all;
    const uintptr_t man = global(addr::kWorldChrMan);
    if (!man) return all;
    const int sets = value<int>(man + 0x1CC58, 0);
    std::map<uintptr_t, bool> seen;
    for (int i = 0; i < sets && i < 0x200; ++i) {
        const uintptr_t set = ptr_at(man + 0x1CC60 + static_cast<uintptr_t>(i) * 0x18);
        if (!set) continue;
        std::map<uintptr_t, uint32_t> entity;
        each_node(ptr_at(set + 0x48), [&entity](uintptr_t node) {
            const uintptr_t ins = ptr_at(ptr_at(node + 0x28));
            if (ins) entity[ins] = value<uint32_t>(node + 0x20, 0);
        });
        const int room = value<int>(set + 0x10, 0);
        const uintptr_t entries = ptr_at(set + 0x18);
        for (int n = 0; entries && n < room && n < 0x2000; ++n) {
            const uintptr_t ins = ptr_at(entries + static_cast<uintptr_t>(n) * 0x10);
            if (!ins || seen[ins]) continue;
            seen[ins] = true;
            Chr c = describe(ins);
            const auto found = entity.find(ins);
            if (found != entity.end()) c.entity = found->second;
            all.push_back(c);
        }
    }
    const uintptr_t me = player_ins();
    if (me) {
        const Chr my = describe(me);
        for (Chr& c : all) {
            if (!my.has_pos || !c.has_pos) continue;
            const float x = c.pos[0] - my.pos[0], y = c.pos[1] - my.pos[1], z = c.pos[2] - my.pos[2];
            c.distance = std::sqrt(x * x + y * y + z * z);
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Chr& a, const Chr& b) {
        return (a.distance < 0 ? 1e30f : a.distance) < (b.distance < 0 ? 1e30f : b.distance);
    });
    return all;
}

std::vector<Chr> g_listed;  // the last `chrs`, for `health #N`

// Is it still there? A character's address may have gone to another since the list.
bool still(const Chr& c) {
    for (const Chr& now : characters()) {
        if (now.ins == c.ins) return now.block == c.block && now.selector == c.selector;
    }
    return false;
}

// ---------------------------------------------------------------- the commands
void cmd_state() {
    const uintptr_t me = player_ins();
    const uintptr_t game = global(addr::kGameMan);
    if (!me) {
        LOG_INFO("[cmd] state: no player in the world (WorldChrMan %s)", global(addr::kWorldChrMan) ? "made" : "not made");
    } else {
        const Chr c = describe(me);
        float world[3] = {};
        const bool has_world = read(me + 0x6C0, world, sizeof(world));
        LOG_INFO("[cmd] state: block %s (handle %s / %08X), at %.2f %.2f %.2f%s, +6C0h %.2f %.2f %.2f%s, health %d of %d",
                 block_name(value<uint32_t>(me + 0x6D0, 0xFFFFFFFF)).c_str(), block_name(c.block).c_str(), c.selector,
                 c.pos[0], c.pos[1], c.pos[2], c.has_pos ? "" : " (?)", world[0], world[1], world[2],
                 has_world ? "" : " (?)", c.hp, c.max_hp);
    }
    const Session s = session();
    const std::vector<uint64_t> ids = members(s);
    std::string list;
    for (uint64_t id : ids) list += (list.empty() ? "" : ", ") + who(id);
    LOG_INFO("[cmd] state: session %s, role %d%s, state %d, %zu member(s)%s%s; warp asked %d, world reset %d",
             !s.man ? "manager not made" : in_session(s) ? "on" : "none", s.role,
             s.role == 3 ? " (host)" : s.role == 6 ? " (guest)" : "", s.state, ids.size(), list.empty() ? "" : ": ",
             list.c_str(), value<uint8_t>(game ? game + 0xB5A : 0, 0xFF),
             value<int>(global(addr::kWorldChrMan) ? global(addr::kWorldChrMan) + 0x1E524 : 0, -1));
    if (in_session(s)) {
        const coop::ownid::Blocks counts = coop::ownid::blocks();
        LOG_INFO("[cmd] state: %d blocks of the map have an owner, %d of them we", counts.owned, counts.ours);
    }
    const uintptr_t server = global(addr::kCSServerInterface), user = global(addr::kCSNetworkUserManager),
                    list_man = global(addr::kCSBlockPlayerList);
    LOG_INFO("[cmd] state: login state %d (1: logged in), online bytes %d %d %d, login switch %d",
             value<int>(server ? server + 8 : 0, -1), user ? value<uint8_t>(user + 0x80, 0xFF) : -1,
             list_man ? value<uint8_t>(list_man + 0x38, 0xFF) : -1, s.man ? value<uint8_t>(s.man + 0x68, 0xFF) : -1,
             server ? value<uint8_t>(server + 0x144, 0xFF) : -1);
    const int sign_in = coop::cutoff::sign_in_state();
    LOG_INFO("[cmd] state: Steam sign-in of the session library: state %d (%s)", sign_in, coop::cutoff::sign_in_text(sign_in));
}

// The release for the Steam sessions, then the session library's sign-in (cutoff.h). It makes no session.
void cmd_signin() {
    const bool allowed = coop::cutoff::allow_steam_sessions();
    const bool started = allowed && coop::cutoff::steam_sign_in();
    const int state = coop::cutoff::sign_in_state();
    LOG_INFO("[cmd] signin: Steam sessions %s, sign-in %s; state %d (%s)", allowed ? "allowed" : "NOT allowed",
             started ? "on its way or done" : "NOT started", state, coop::cutoff::sign_in_text(state));
}

// The legs whose feet the game places on the ground, a bit for each: the last word that the behavior update 41C3E0 gave
// this character's hkbFootIkControlsModifier (C0A040 keeps it). It gives every character near enough all of them, whoever
// runs it (chr +B4h below the limit of the picture quality), but for the legs that an animation takes off; so other
// players' feet need nothing from us here, unlike in Dark Souls 1 and III.
uint32_t legs_placed(uintptr_t chr) {
    const uintptr_t graph = ptr_at(ptr_at(ptr_at(chr + 0x190) + 0x28) + 0x10);
    return graph && ptr_at(graph + 0x50) ? value<uint32_t>(graph + 0x98, 0) : 0;
}

void cmd_chrs(int most, float metres) {
    g_listed = characters();
    const Session s = session();
    const bool on = in_session(s);
    const uintptr_t me = player_ins();
    int shown = 0;
    std::map<uint32_t, int> blocks;
    for (const Chr& c : g_listed) ++blocks[c.block];
    std::string per;
    for (const auto& b : blocks) per += (per.empty() ? "" : ", ") + block_name(b.first) + " " + std::to_string(b.second);
    LOG_INFO("[cmd] chrs: %zu loaded (%s)", g_listed.size(), per.c_str());
    for (size_t i = 0; i < g_listed.size() && shown < most; ++i) {
        const Chr& c = g_listed[i];
        if (metres > 0 && (c.distance < 0 || c.distance > metres)) continue;
        ++shown;
        char net[128] = "";
        if (on) {
            using Fn = bool(__fastcall*)(uintptr_t);
            const bool runs = coop::at<std::remove_pointer_t<Fn>>(addr::kRunsChr)(c.ins);
            std::snprintf(net, sizeof(net), ", block of %s, run by %s", owner(s, c.block).c_str(), runs ? "me" : "another");
        }
        LOG_INFO("[cmd] #%zu%s %s/%08X entity %u npc %d c%04d team %d health %d/%d at %.1f %.1f %.1f, %.1f m, feet %X (rate %d)%s", i,
                 c.ins == me ? " (me)" : "", block_name(c.block).c_str(), c.selector, c.entity, c.npc, c.model, c.team, c.hp,
                 c.max_hp, c.pos[0], c.pos[1], c.pos[2], c.distance, legs_placed(c.ins) & 0xF,
                 value<int>(c.ins + 0xB4, -1), net);
    }
}

// Only two players: how a full list looks (blockowners.h), and how it is with room in it.
void cmd_blocks_room(uint32_t number) {
    uint8_t now[sizeof(coop::blockowners::kCode)] = {};
    const uintptr_t at = reinterpret_cast<uintptr_t>(coop::at<void>(addr::kBlocksWithOwner));
    if (!coop::read(at, now, sizeof(now)) || std::memcmp(now, coop::blockowners::kCode, 4) != 0) {
        LOG_ERROR("[cmd] blocks: the game's code there is not the expected one");
        return;
    }
    uint8_t then[sizeof(now)];
    std::memcpy(then, now, 4);
    std::memcpy(then + 4, &number, 4);
    const bool in = coop::patch(addr::kBlocksWithOwner, now, then, sizeof(then));
    LOG_INFO("[cmd] blocks: room for %u with an owner%s (before: %u)", number, in ? "" : " NOT made", coop::blockowners::number_in(now));
}

void cmd_blocks() {
    const Session s = session();
    if (!in_session(s)) {
        LOG_INFO("[cmd] blocks: no session, so no block has an owner");
        return;
    }
    const uintptr_t table = ptr_at(s.man + 0x30);
    int n = 0;
    each_node(ptr_at(table ? table + 8 : 0), [&n](uintptr_t node) {
        ++n;
        LOG_INFO("[cmd] block %s of %s", block_name(value<uint32_t>(node + 0x20, 0xFFFFFFFF)).c_str(),
                 who(value<uint64_t>(node + 0x28, 0)).c_str());
    });
    const coop::ownid::Blocks counts = coop::ownid::blocks();
    LOG_INFO("[cmd] blocks: %d with an entry (the game counts %d, %d of them ours)", n, counts.owned, counts.ours);
}

int flag_of(uintptr_t man, uint32_t id) {
    using Fn = bool(__fastcall*)(uintptr_t, const uint32_t*, const void*);
    const void* const name[2] = {};
    return coop::at<std::remove_pointer_t<Fn>>(addr::kIsEventFlag)(man, &id, name) ? 1 : 0;
}

void cmd_flag(const std::vector<std::string>& w) {
    const uintptr_t man = global(addr::kCSEventFlagMan);
    if (!man) {
        LOG_INFO("[cmd] flag: the game has not made its flags yet");
        return;
    }
    if (w[0] == "flag") {
        std::string line;
        for (size_t i = 1; i < w.size(); ++i) {
            const uint32_t id = std::strtoul(w[i].c_str(), nullptr, 10);
            line += " " + std::to_string(id) + "=" + std::to_string(flag_of(man, id));
        }
        LOG_INFO("[cmd] flag:%s", line.c_str());
        return;
    }
    const uint32_t id = std::strtoul(w[1].c_str(), nullptr, 10);
    const int before = flag_of(man, id);
    // The game's own calls (CSAiFunc::SetEventFlag 303400): a debug name nobody reads, 1, 0.
    using Fn = void(__fastcall*)(uintptr_t, const uint32_t*, bool, const void*, bool, bool);
    const void* const name[2] = {};
    coop::at<std::remove_pointer_t<Fn>>(addr::kSetEventFlag)(man, &id, w[2] == "1", name, true, false);
    const int after = flag_of(man, id);
    LOG_INFO("[cmd] setflag: %u was %d and is %d%s", id, before, after,
             after == (w[2] == "1" ? 1 : 0) ? "" : ": NOT SET (the game has no such flag)");
}

void cmd_give(const std::string& kind, int id, int number) {
    const uintptr_t man = global(addr::kMapItemMan);
    static const struct {
        const char* name;
        uint32_t bits;
    } kKinds[] = {{"weapon", 0}, {"armor", 0x10000000}, {"talisman", 0x20000000}, {"goods", 0x40000000}, {"ash", 0x80000000}};
    for (const auto& k : kKinds) {
        if (kind != k.name) continue;
        // One item; durability and Ash of War -1: the item's own (practice tool's call, read there as a fact).
        struct {
            uint32_t count, item;
            int32_t number, durability, gem;
        } list = {1, k.bits | static_cast<uint32_t>(id), number, -1, -1};
        int32_t from[4] = {};
        using Fn = void(__fastcall*)(uintptr_t, const void*, int32_t*, int);
        coop::at<std::remove_pointer_t<Fn>>(addr::kItemGive)(man, &list, from, 0);
        LOG_INFO("[cmd] give: %s %d x%d handed to the game (%08X)", k.name, id, number, list.item);
        return;
    }
    LOG_INFO("[cmd] give: \"%s\" is none of weapon, armor, talisman, goods, ash", kind.c_str());
}

void cmd_warp(uint32_t entity) {
    // Lua_Warp: writes only +1Ch of its object; the second argument goes on to functions that do not read it.
    alignas(16) uint8_t object[0x40] = {};
    using Fn = void(__fastcall*)(void*, void*, uint32_t);
    // The way to the Roundtable Hold is the way into Ensha's fight while Ensha waits there. The game says no to a second one, no
    // load comes, and its player stays in the motion of a departure (60260: unseen, and never dead) for good. The map is shut in
    // there, so only this command got that far (26 December 2026).
    if (coop::game::persons_world()) {
        LOG_INFO("[cmd] warp: refused, we are in a fight in a person's world: only its end leads out");
        return;
    }
    coop::at<std::remove_pointer_t<Fn>>(addr::kLuaWarp)(object, object, entity);
    const uintptr_t game = global(addr::kGameMan);
    LOG_INFO("[cmd] warp: to the grace %u asked of the game (next map %s)", entity,
             block_name(value<uint32_t>(game ? game + 0x14 : 0, 0xFFFFFFFF)).c_str());
}

// `nodeath 1`: the player's own health stops at 1. The game's own mark (437D30: health +19Ah bit 7), set again every frame,
// for a load clears it.
std::atomic<bool> g_no_death{false};
void keep_alive() {
    if (!g_no_death.load(std::memory_order_relaxed)) return;
    if (const uintptr_t data = data_module(player_ins())) *reinterpret_cast<volatile uint8_t*>(data + 0x19A) |= 0x80;
}
void cmd_nodeath(bool on) {
    g_no_death = on;
    const uintptr_t data = data_module(player_ins());
    if (data && !on) *reinterpret_cast<volatile uint8_t*>(data + 0x19A) &= 0x7F;
    LOG_INFO("[cmd] nodeath: %s", on ? "our health stops at 1" : "off");
}

void cmd_health(const std::string& target, int hp) {
    Chr c;
    const uintptr_t me = player_ins();
    if (target == "me") {
        if (me) c = describe(me);
    } else if (target[0] == '#') {
        const size_t i = std::strtoul(target.c_str() + 1, nullptr, 10);
        if (i >= g_listed.size() || !still(g_listed[i])) {
            LOG_INFO("[cmd] health: %s is not (or no longer) in the last list: `chrs` first", target.c_str());
            return;
        }
        c = g_listed[i];
    } else {
        const uint32_t entity = std::strtoul(target.c_str(), nullptr, 10);
        for (const Chr& one : characters()) {
            if (entity && one.entity == entity) {
                c = one;
                break;
            }
        }
    }
    const uintptr_t data = data_module(c.ins);
    if (!data) {
        LOG_INFO("[cmd] health: no such character is loaded (%s)", target.c_str());
        return;
    }
    const int before = value<int>(data + 0x138, -1);
    // As the health sync calls it (50DCF0): no reset of the regained part, 0, 1.0, true.
    using Fn = void(__fastcall*)(uintptr_t, int, bool, float, float, bool);
    coop::at<std::remove_pointer_t<Fn>>(addr::kSetHp)(data, hp, false, 0.0f, 1.0f, true);
    const Session s = session();
    LOG_INFO("[cmd] health: %s/%08X was %d and is %d of %d%s%s", block_name(c.block).c_str(), c.selector, before,
             value<int>(data + 0x138, -1), value<int>(data + 0x13C, -1),
             in_session(s) ? ", its block is of " : "", in_session(s) ? owner(s, c.block).c_str() : "");
}

// ---------------------------------------------------------------- packets
std::atomic<bool> g_watched[256];
std::atomic<bool> g_packets_on{true};

template <typename T>
T field(const uint8_t* data, uint32_t size, uint32_t at) {
    T v{};
    if (at + sizeof(T) <= size) std::memcpy(&v, data + at, sizeof(T));
    return v;
}

// What the packet says (map-world.md sections 1, 2 and 4). No raw bytes of an unknown one: they could hold a Steam id.
std::string packet_text(uint32_t id, const uint8_t* d, uint32_t size) {
    char s[200];
    switch (id) {
    case 0x35:
        if (size != 8) break;
        std::snprintf(s, sizeof(s), "block %s is %s there", block_name(field<uint32_t>(d, size, 0)).c_str(),
                      (field<uint32_t>(d, size, 4) & 1) ? "loaded" : "unloaded");
        return s;
    case 0x36:
        if (size != 16) break;
        std::snprintf(s, sizeof(s), "block %s is now of %s", block_name(field<uint32_t>(d, size, 8)).c_str(),
                      who(field<uint64_t>(d, size, 0)).c_str());
        return s;
    case 0x42:
        if (size != 8) break;
        std::snprintf(s, sizeof(s), "asks for the state of block %s (kind %u)", block_name(field<uint32_t>(d, size, 4)).c_str(),
                      field<uint8_t>(d, size, 0));
        return s;
    case 0x43:
        if (size < 4) break;
        std::snprintf(s, sizeof(s), "the state of block %s", block_name(field<uint32_t>(d, size, 0)).c_str());
        return s;
    case 0x45:
        if (size != 16) break;
        std::snprintf(s, sizeof(s), "a death in block %s: selector ..%03X, %u runes", block_name(field<uint32_t>(d, size, 0)).c_str(),
                      field<uint16_t>(d, size, 6), field<uint32_t>(d, size, 8));
        return s;
    case 0x31:
        if (size != 24) break;
        std::snprintf(s, sizeof(s), "event %u (slot %d, %s) has passed its wait in line %u", field<uint32_t>(d, size, 0),
                      field<int>(d, size, 8), block_name(field<uint32_t>(d, size, 12)).c_str(), field<uint32_t>(d, size, 16) - 1);
        return s;
    default:
        return "(not read)";
    }
    return "(another size than read)";
}

void packet_line(bool sent, uintptr_t man, uintptr_t member, uint32_t id, const void* data, uint32_t size) {
    if (id > 0xFF || !g_watched[id].load(std::memory_order_relaxed) || !g_packets_on.load(std::memory_order_relaxed)) return;
    const uint64_t other = value<uint64_t>(member + 0x10, 0);
    if (sent && other == coop::steam::self()) return;  // the game drops these itself
    uint8_t head[24] = {};
    const uint32_t have = std::min<uint32_t>(size, sizeof(head));
    if (!have || !read(reinterpret_cast<uintptr_t>(data), head, have)) return;
    const int state = value<int>(man + 0x10, 0);
    char early[40] = "";
    if (state != 6) std::snprintf(early, sizeof(early), " [session state %d]", state);
    // packet_text looks at the first 24 bytes and at the whole size.
    LOG_INFO("[coop] packet %02X %s %s, %u bytes: %s%s", id, sent ? "to" : "from", who(other).c_str(), size,
             size > sizeof(head) && id != 0x43 ? "(another size than read)" : packet_text(id, head, size).c_str(), early);
}

using SendFn = void(__fastcall*)(uintptr_t, uintptr_t, uint32_t, const void*, uint32_t);
using ReceiveFn = int(__fastcall*)(uintptr_t, uintptr_t, uint32_t, void*, uint32_t, bool);
SendFn g_send = nullptr;
ReceiveFn g_receive = nullptr;

void __fastcall hk_send(uintptr_t man, uintptr_t member, uint32_t id, const void* data, uint32_t size) {
    packet_line(true, man, member, id, data, size);
    g_send(man, member, id, data, size);
}
int __fastcall hk_receive(uintptr_t man, uintptr_t member, uint32_t id, void* data, uint32_t room, bool flag) {
    const int size = g_receive(man, member, id, data, room, flag);
    if (size > 0 && !coop::rests::reading()) packet_line(false, man, member, id, data, static_cast<uint32_t>(size));
    return size;
}
void read_line(uintptr_t man, uintptr_t member, uint32_t id, const void* data, uint32_t size) { packet_line(false, man, member, id, data, size); }

void cmd_packets(const std::string& what) {
    if (what == "on" || what == "off") {
        g_packets_on = what == "on";
    } else if (!what.empty()) {
        for (auto& w : g_watched) w = false;
        std::stringstream list(what);
        std::string one;
        while (std::getline(list, one, ',')) {
            const unsigned long id = std::strtoul(one.c_str(), nullptr, 16);
            if (id > 0 && id <= 0xFF) g_watched[id] = true;
        }
        g_packets_on = true;
    }
    std::string ids;
    for (int i = 0; i < 256; ++i) {
        char s[8];
        std::snprintf(s, sizeof(s), " %02X", i);
        if (g_watched[i]) ids += s;
    }
    LOG_INFO("[cmd] packets: %s, watched:%s%s", g_packets_on ? "on" : "off", ids.empty() ? " none" : ids.c_str(),
             g_send && g_receive ? "" : " (THE HOOKS ARE NOT IN)");
}

// flagstress old|new|0 [FLAG], flagstress check (flagstore.h). FLAG: else one of the map where the player stands.
void cmd_flagstress(const std::vector<std::string>& w) {
    using namespace coop;
    if (w.size() == 1) return flagstore::stress_report();
    if (w[1] == "check") {
        int blocks = 0;
        const int wrong = flagstore::homes_not_as_the_tree(&blocks);
        if (wrong < 0) return LOG_INFO("[cmd] flagstress check: only at home");
        return LOG_INFO("[cmd] flagstress check: %d blocks, %d of them NOT where our own world keeps them", blocks, wrong);
    }
    game::Place at;
    uint32_t flag = w.size() > 2 ? static_cast<uint32_t>(std::strtoul(w[2].c_str(), nullptr, 10)) : 0;
    if (!flag && game::own_place(&at)) {
        const uint32_t area = at.map >> 24, x = at.map >> 16 & 0xFF, y = at.map >> 8 & 0xFF;
        flag = area == 60 || area == 61 ? (area - 59) * 1000000000 + x * 1000000 + y * 10000 : area * 1000000 + x * 10000;
    }
    const char* why = "";
    const int way = w[1] == "old" ? 1 : w[1] == "new" ? 2 : 0;
    const bool ok = flagstore::stress(way, flag, &why);
    LOG_INFO("[cmd] flagstress %s: %s%s", w[1].c_str(), ok ? (way ? "runs, flag " : "stopped") : "refused: ",
             ok ? (way ? std::to_string(flag).c_str() : "") : why);
}

// ---------------------------------------------------------------- one line
bool number(const std::string& s) {
    return !s.empty() && s.size() <= 10 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

const char* const kUsage[] = {"state", "chrs [N] [METRES]", "blocks [room NUMBER]", "flag ID [ID ..]", "setflag ID 0|1",
                              "give weapon|armor|talisman|goods|ash ID [NUMBER]", "warp GRACE-ENTITY",
                              "health me|#N|ENTITY HP", "nodeath 0|1", "packets [on|off|HEX,HEX..]", "signin",
                              "flaglog [on|all|off|copy]", "ownworld [REGION | ENTITY METRES]",
                              "gift [lot|gesture N | told lot|gesture N | wait SECONDS]", "lostkeys [again]", "gurranq [again]", "talk state | hear PERSON ROW", "dead", "flagstress [old|new|0 [FLAG] | check]"};
constexpr const char* kNames[] = {"state", "chrs", "blocks", "flag", "setflag", "give", "warp", "health", "nodeath", "packets",
                                  "signin", "flaglog", "ownworld", "gift", "lostkeys", "gurranq", "talk", "dead", "flagstress"};
static_assert(std::size(kNames) == std::size(kUsage));

std::vector<std::string> words(const std::string& line) {
    std::vector<std::string> w;
    std::stringstream s(line);
    std::string one;
    while (s >> one) w.push_back(one);
    return w;
}

void run(const std::string& line, const char* where) {
    const std::vector<std::string> w = words(line);
    if (w.empty()) return;
    const std::string& name = w[0];
    const bool changes = name == "setflag" || name == "give" || name == "warp" || name == "health" ||
                         (name == "gift" && w.size() > 1 && w[1] != "told" && w[1] != "wait");
    if (where && *where) {
        // Not on the game's thread: nothing is called there.
        LOG_INFO("[cmd] %s: refused: the co-op's tick has not run for a second (at a load, or the co-op is off)", name.c_str());
        return;
    }
    if (name == "state" && w.size() == 1) return cmd_state();
    if (name == "chrs" && w.size() <= 3 && (w.size() < 2 || number(w[1])) && (w.size() < 3 || number(w[2]))) {
        return cmd_chrs(w.size() > 1 ? std::atoi(w[1].c_str()) : 20, w.size() > 2 ? static_cast<float>(std::atoi(w[2].c_str())) : 0);
    }
    if (name == "blocks" && w.size() == 1) return cmd_blocks();
    if (name == "blocks" && w.size() == 3 && w[1] == "room" && number(w[2])) return cmd_blocks_room(static_cast<uint32_t>(std::atoi(w[2].c_str())));
    if (name == "signin" && w.size() == 1) return cmd_signin();
    if (name == "dead" && w.size() == 1) return coop::deadbook::report();
    if (name == "flagstress" && (w.size() < 2 || w[1] == "old" || w[1] == "new" || w[1] == "0" || w[1] == "check") &&
        (w.size() < 3 || (w.size() == 3 && number(w[2])))) {
        return cmd_flagstress(w);
    }
    if (name == "packets" && w.size() <= 2) return cmd_packets(w.size() > 1 ? w[1] : "");
    if (name == "flaglog" && w.size() <= 2) return coop::worldflags::command(w);
    if (name == "ownworld" && w.size() <= 3 && std::all_of(w.begin() + 1, w.end(), number)) {
        return coop::ownworld::command(w);
    }
    if (name == "flag" && w.size() > 1 && std::all_of(w.begin() + 1, w.end(), number)) return cmd_flag(w);
    if (changes && !player_ins()) {
        LOG_INFO("[cmd] %s: refused: no player in the world", name.c_str());
        return;
    }
    if (name == "gift") return coop::handout::command(w);
    if (name == "lostkeys" && w.size() <= 2) return coop::lostkeys::command(w);
    if (name == "gurranq" && w.size() <= 2) return coop::gurranq::command(w);
    if (name == "talk" && coop::talk::command(w)) return;
    if (name == "setflag" && w.size() == 3 && number(w[1]) && (w[2] == "0" || w[2] == "1")) return cmd_flag(w);
    if (name == "give" && (w.size() == 3 || w.size() == 4) && number(w[2]) && (w.size() < 4 || number(w[3]))) {
        const int n = w.size() > 3 ? std::atoi(w[3].c_str()) : 1;
        if (n >= 1 && n <= 999 && global(addr::kMapItemMan)) return cmd_give(w[1], std::atoi(w[2].c_str()), n);
    }
    if (name == "warp" && w.size() == 2 && number(w[1])) return cmd_warp(std::strtoul(w[1].c_str(), nullptr, 10));
    if (name == "health" && w.size() == 3 && number(w[2])) return cmd_health(w[1], std::atoi(w[2].c_str()));
    if (name == "nodeath" && w.size() == 2 && number(w[1])) return cmd_nodeath(w[1] != "0");
    for (size_t i = 0; i < std::size(kNames); ++i) {
        if (name == kNames[i]) LOG_INFO("[cmd] usage: %s", kUsage[i]);
    }
}

bool guarded(const std::string& line, const char* where, unsigned long* code) {
    __try {
        run(line, where);
        return true;
    } __except (*code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

namespace coop::testcmd {

void install() {
    for (int id : {0x35, 0x36, 0x42, 0x43, 0x45}) g_watched[id] = true;
    g_send = reinterpret_cast<SendFn>(addr::detour(addr::kSessionSend, reinterpret_cast<void*>(&hk_send)));
    const char* why = g_send ? "" : coop::last_error();
    if (g_send) {
        g_receive = reinterpret_cast<ReceiveFn>(addr::detour(addr::kSessionReceive, reinterpret_cast<void*>(&hk_receive)));
        if (!g_receive) why = coop::last_error();
        else coop::rests::read_out = &read_line;
    }
    if (g_send && g_receive) {
        coop::startlog::info("[coop] Test commands: ready; packets 35, 36, 42, 43 and 45 are logged (diagnostics build)");
    } else {
        coop::startlog::error("[coop] Test commands: ready, but the packets are NOT all logged: %s", why);
    }
}

void tick() {
    keep_alive();
    remote_game_frame();
}

namespace {
Found found_of(const Chr& c) {
    return {c.ins, value<uint64_t>(c.ins + 0x70, 0), c.entity, c.npc, c.model, c.hp, c.distance, value<uint64_t>(c.ins + 8, 0)};
}
}  // namespace

std::vector<Found> found() {
    std::vector<Found> all;
    for (const Chr& c : characters()) all.push_back(found_of(c));
    return all;
}

bool pick(const std::string& name, Found* out) {
    if (name.empty()) return false;
    if (name[0] == '#') {
        const size_t i = std::strtoul(name.c_str() + 1, nullptr, 10);
        if (i >= g_listed.size() || !still(g_listed[i])) return false;
        *out = found_of(g_listed[i]);
        return true;
    }
    const size_t slash = name.find('/');
    const uint32_t entity = std::strtoul(name.c_str(), nullptr, 10);
    const int model = name[0] == 'c' ? std::atoi(name.c_str() + 1) : 0;
    for (const Chr& c : characters()) {
        char selector[16];
        std::snprintf(selector, sizeof(selector), "%08X", c.selector);
        const bool one = slash != std::string::npos
                             ? _stricmp(name.c_str() + slash + 1, selector) == 0 && (slash == 0 || name.compare(0, slash, block_name(c.block)) == 0)
                             : (model > 0 && c.model == model && c.hp > 0) || (entity && c.entity == entity);
        if (!one) continue;
        *out = found_of(c);
        return true;
    }
    return false;
}

std::string text(const Found& one) {
    char s[128];
    std::snprintf(s, sizeof(s), "%s/%08X npc %d c%04d entity %u", block_name(static_cast<uint32_t>(one.handle)).c_str(),
                  static_cast<uint32_t>(one.handle >> 32), one.npc, one.model, one.entity);
    return s;
}

std::string who(uint64_t steam_id) { return ::who(steam_id); }

bool our_block(uint64_t handle) {
    const Session s = session();
    return in_session(s) && owner(s, static_cast<uint32_t>(handle)) == "me";
}

}  // namespace coop::testcmd

bool er_is_game_command(const std::string& line) {
    const std::string name = line.substr(0, line.find(' '));
    return std::any_of(std::begin(kNames), std::end(kNames), [&name](const char* n) { return name == n; });
}

void er_game_command(const std::string& line, const char* where) {
    unsigned long code = 0;
    if (!guarded(line, where, &code)) LOG_ERROR("[cmd] %s: EXCEPTION %08lX", line.c_str(), code);
}

#else  // a release build has none of it

namespace coop::testcmd {
void install() {}
void tick() {}
}  // namespace coop::testcmd
bool er_is_game_command(const std::string&) { return false; }
void er_game_command(const std::string&, const char*) {}

#endif
