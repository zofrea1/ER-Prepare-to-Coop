// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// See nameplate.h. Read in 2.7.2.0's code. The words are made on the game thread and put behind the name where the game fills
// its screen's data, which need not be the same thread.
#include "nameplate.h"

#include "game.h"
#include "hook.h"
#include "lang.h"
#include "log.h"
#include "netrate.h"
#include "peek.h"
#include "session.h"
#include "team.h"

#include <atomic>
#include <cwchar>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace coop::nameplate {

namespace {

constexpr uintptr_t kHandle = 0x08, kModules = 0x190, kRide = 0xE8, kWalker = 0x588;  // of a character

std::atomic<int> g_mode{kMost};

struct Plate {
    uint64_t chr = 0;    // the character's handle
    std::wstring words;  // " (level 34, 45 ms)"
};
std::mutex g_lock;
std::vector<Plate> g_plates;

std::map<uint64_t, Behind> g_behind;  // by player
std::map<uint64_t, int> g_margin;     // by player: netrate.h's, -1 at the game's own rate, where g_behind measures

std::wstring number(const wchar_t* pattern, int n) {
    wchar_t text[64];
    _snwprintf_s(text, _TRUNCATE, pattern, n);
    return text;
}

// A rider sits on their horse: it is the horse that is walked.
int look_at(uintptr_t chr, Behind& b) {
    const uintptr_t ride = peek::ptr_at(peek::ptr_at(chr + kModules) + kRide);
    const uintptr_t mount = ride ? coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kMountOf)(ride) : 0;
    const uintptr_t walker = peek::ptr_at((mount ? mount : chr) + kWalker), kind = peek::ptr_at(walker);
    if (kind == coop::va(addr::kPacketWalkVtable)) {
        const uint32_t packet = peek::value<uint16_t>(peek::ptr_at(walker + 0xC8) + 8, 0);
        b.frame(walker, packet, peek::value<float>(walker + 0x148, 0), 1.05f);
    } else if (kind == coop::va(addr::kPlaceWalkVtable)) {
        if (netrate::every(mount ? mount : chr) == 1) b.frame(walker, 0, peek::value<float>(walker + 0x104, 0), 1.1f);
    } else {
        b = Behind{};
        return -1;
    }
    return netrate::smoothing_ms(walker);
}

std::wstring words_for(const session::PeerInfo& p, const Parts& show, int lerp) {
    std::wstring s;
    const auto add = [&s](const std::wstring& part) { s += (s.empty() ? L"" : L", ") + part; };
    if (show.level && p.soul_level > 0) add(number(tr(L"Lv: %d"), p.soul_level));
    if (show.deaths) {
        const teamlogic::Status* status = team::logic().status(p.id);  // (nobody counts an invader's)
        if (status) add(number(tr(L"deaths: %d"), static_cast<int>(status->falls)));
    }
    const int ping = p.rtt_ms >= 0 ? p.rtt_ms : p.ping_ms;
    if (show.ping && ping >= 0) add(number(tr(L"%d ms"), ping));
    if (show.lerp && lerp >= 0) add(number(tr(L"lerp %d ms"), lerp));
    return s.empty() ? s : L" (" + s + L")";
}

bool words_of(uintptr_t chr, std::wstring* out) {
    const uint64_t handle = peek::value<uint64_t>(chr + kHandle, 0);
    const std::lock_guard<std::mutex> lock(g_lock);
    for (const Plate& p : g_plates) {
        if (p.chr != handle || p.words.empty()) continue;
        *out = p.words;
        return true;
    }
    return false;
}

// The name of a character for the screen. The game's string: a text of its files (null: none), then one of its own.
struct Name {
    const wchar_t* text;
    struct Own {
        void* memory;
        union {
            wchar_t here[8];
            const wchar_t* there;
        };
        uint64_t length, room;
    } own;
};
static_assert(sizeof(Name) == 0x30);

Name* __fastcall name_of(Name* out, uintptr_t chr, uint8_t how) {
    coop::at<Name* __fastcall(Name*, uintptr_t, uint8_t)>(addr::kCharacterName)(out, chr, how);
    std::wstring words;
    if (!chr || !words_of(chr, &words)) return out;
    const wchar_t* name = out->text ? out->text : out->own.room < 8 ? out->own.here : out->own.there;
    if (!*name) return out;
    const std::wstring line = name + words;
    coop::at<void* __fastcall(Name::Own*, const wchar_t*, uint64_t)>(addr::kStringAssign)(&out->own, line.c_str(), line.size());
    out->text = nullptr;
    static std::atomic<bool> told{false};
    if (!told.exchange(true)) LOG_INFO("[coop] A player's name was given its details for the first time (%u characters)", static_cast<unsigned>(line.size()));
    return out;
}

// Does this player have a tag over their head? (Only over a foe's may none stand: a friend would go to the list at the left.)
constexpr uintptr_t kFoeBars = 0x59F0, kFoeBarSize = 0x40, kFoeBarShown = 0x34;  // of CSFeMan
bool __fastcall tag_of(void* screen, uintptr_t own, uintptr_t chr) {
    if (!coop::at<bool __fastcall(void*, uintptr_t, uintptr_t)>(addr::kTagMayStand)(screen, own, chr)) return false;
    const uintptr_t fe = peek::global(addr::kCSFeMan);
    if (!fe || !own || !chr || chr == own) return true;
    const int bar = coop::at<int __fastcall(uintptr_t, uint64_t)>(addr::kFoeBarOf)(fe, peek::value<uint64_t>(chr + kHandle, 0));
    if (bar < 0 || !peek::value<uint8_t>(fe + kFoeBars + bar * kFoeBarSize + kFoeBarShown, 0)) return true;
    const bool stands = tag_stands(true, coop::at<int __fastcall(uintptr_t, uintptr_t)>(addr::kAreFoes)(own, chr) != 0, true);
    static std::atomic<bool> told{false};
    if (!stands && !told.exchange(true)) LOG_INFO("[coop] A foe's tag stands aside for the game's bar over the same head for the first time");
    return stands;
}

}  // namespace

void install() {
    const auto in = [](const addr::Site& call, uintptr_t target = addr::kCharacterName, const void* ours = reinterpret_cast<const void*>(&name_of)) {
        if (addr::matches(call) && coop::redirect_call(call, target, ours)) return true;
        LOG_ERROR("[coop] The players' names: %s (eldenring.exe+%X) is not the expected game code", call.name, static_cast<unsigned>(call.rva));
        return false;
    };
    const bool head = in(addr::kNameHead), bar = in(addr::kNameBar);
    in(addr::kTagAsks, addr::kTagMayStand, reinterpret_cast<const void*>(&tag_of));
    if (head && bar) LOG_INFO("[coop] More can stand beside a player's name (OverheadPlayerDisplay = %d)", g_mode.load());
}

int lerp_of(uint64_t player) {
    const auto margin = g_margin.find(player);
    return margin != g_margin.end() && margin->second >= 0 ? margin->second : g_behind[player].ms();
}

void set_mode(int mode) { g_mode = mode >= 0 && mode <= kMost ? mode : kMost; }

void tick() {
    static double next = 0;
    static std::vector<std::pair<uint64_t, uint64_t>> shown;  // player, character
    static int shown_mode = -1;
    const Parts show = parts_of(g_mode);
    std::vector<std::pair<uint64_t, uint64_t>> here;
    std::map<uint64_t, Behind> behind;
    std::map<uint64_t, int> margin;
    if (session::active() && !game::loading()) {
        for (const session::PeerInfo& p : session::peers()) {
            const uintptr_t chr = game::player_of(p.id);
            if (!chr) continue;
            here.emplace_back(p.id, peek::value<uint64_t>(chr + kHandle, 0));
            const auto was = g_behind.find(p.id);
            Behind& b = behind[p.id];
            if (was != g_behind.end()) b = was->second;
            if (show.lerp) margin[p.id] = look_at(chr, b);
        }
    }
    g_behind.swap(behind);
    g_margin.swap(margin);
    // Four times a second, as the ping is measured in the other editions: numbers that change each frame cannot be read.
    if (game::now() < next && here == shown && g_mode == shown_mode) return;
    next = game::now() + 0.25;
    shown_mode = g_mode;
    std::vector<Plate> plates;
    for (const session::PeerInfo& p : session::peers()) {
        for (const auto& [id, chr] : here) {
            if (id == p.id) plates.push_back({chr, words_for(p, show, lerp_of(id))});
        }
    }
    shown.swap(here);
    const std::lock_guard<std::mutex> lock(g_lock);
    g_plates.swap(plates);
}

}  // namespace coop::nameplate
