// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// See graceitem.h. Read in 2.7.2.0's code, NOT seen in the game yet.
//
// What the game does with it (goods 115). The item gives its user the effect 3226: the runes are gone (clearSoul), and each
// frame the player's own step asks for an effect that leads away (65C29B -> 58E530): kind 1 asks for the reload to GameMan's
// last grace, like a death. In a session of ours that reload is a trip already (game.cpp), and a guest's last grace is one of
// the host's world (deaths.cpp). So the way itself is the game's; what the others must know is said right before it.
//
// What bars it in a session. The item's row says no twice: enable_multi (with others in the world), and enable_white (for a
// guest's character type). Both are answered here at the place where they are asked, for this item and our sessions only; the
// row stays as it is, and so does the no to an invader. The copies of the others are asked too, for their motion.
//
// Who has no ground: stuckuse.h.
//
// The Pureblood Knight's Medal (goods 2160) is barred at the same two places, and opened there too, by the map's rules
// (multiuse.h). Its way is the game's: the effect 502160, for which the common event 922 waits, and that event's Warp Player to
// Mohgwyn Palace. The event looks at its own player alone, and in a guest's game it runs as in the host's (ownworld.cpp).
#include "graceitem.h"

#include "fpsu_buildcfg.h"
#include "game.h"
#include "goodsrow.h"
#include "invaderside.h"
#include "knell.h"
#include "log.h"
#include "multiuse.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "stuckuse.h"
#include "team.h"

#include <atomic>
#include <cstdlib>

namespace coop::graceitem {

namespace {

constexpr int32_t kGoods = multiuse::kMemory;
constexpr uint32_t kHandle = 0x40000000u | kGoods;  // as the bag names it
constexpr int kWayMemory = 1;                       // kWayBack's kind

// Here somebody of ours may use it: in the host's world, not in that of one of the story's people.
bool open_here() { return (rules::together() || invaderside::visits()) && !game::persons_world(); }
bool open_to_us() { return rules::together() && !game::persons_world(); }
std::atomic<bool> g_road{false};  // we could travel by the map in this frame. (The game asks on more than one thread.)
multiuse::Here here() { return {open_here(), g_road.load(std::memory_order_relaxed)}; }

// ---------------------------------------------------------------- may it be used
void on_multi(coop::Regs& r) {  // rsi: the character
    const int32_t goods = *reinterpret_cast<const int32_t*>(r.rsp + 0x58);
    if (goods != multiuse::kMemory && goods != multiuse::kMedal) return;
    if (multiuse::with_others(goods, r.rsi == peek::player(), here())) r.rax |= 1;
}
struct GoodsRef {
    int32_t id;
    uint32_t pad;
    uintptr_t row;
};
bool __fastcall role_may_use(const GoodsRef* goods, int type) {
    if (coop::at<bool __fastcall(const GoodsRef*, int)>(addr::kRoleMayUse)(goods, type)) return true;
    return type == multiuse::kGuest && multiuse::by_type(goods->id, type, here());
}

// ---------------------------------------------------------------- the way back
bool g_leads_away = false, g_led_away = false;  // the effect is on: in this frame, in the last one

void __fastcall way_back(uintptr_t man, int kind) {
    if (kind == kWayMemory && open_to_us()) {
        const uintptr_t gm = peek::global(addr::kGameMan);
        const int32_t grace = gm ? peek::value<int32_t>(gm + 0xB60, 0) : 0;
        const bool first = !g_leads_away && !g_led_away;
        g_leads_away = true;
        if (first && grace && !game::loading() && !game::on_trip()) {
            LOG_INFO("[coop] Memory of Grace: used: we go to our last grace here (%d), and stay in the session", grace);
            session::memory_used();
            const teamlogic::Reload how = team::logic().leaves_by_item();
            // (as after a death: hk_forget_world in deaths.cpp. A guest's lists are not the world's.)
            if (how == teamlogic::Reload::Keep && rules::state().host) coop::at<void __fastcall(bool)>(addr::kKeepWorld)(false);
        }
    }
    coop::at<void __fastcall(uintptr_t, int)>(addr::kWayBack)(man, kind);
}

// ---------------------------------------------------------------- without ground
StuckUse g_stuck;
int32_t g_bag_goods = -1;  // the bag asks about this one

// The character falls. (A rider falls when the horse does; ridden, it has a motion of its own for that.)
bool in_the_air() {
    const uintptr_t chr = peek::player(), modules = peek::ptr_at(chr ? chr + 0x190 : 0);
    const uintptr_t fall = peek::ptr_at(modules ? modules + 0x70 : 0), ride = peek::ptr_at(modules ? modules + 0xE8 : 0);
    if (!fall || !ride) return false;
    if (coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kMountOf)(ride)) return peek::value<uint8_t>(ride + 0x136, 0) != 0;
    return coop::at<bool __fastcall(uintptr_t)>(addr::kIsFalling)(fall);
}
// The game keeps the character from every item, whatever it stands on: that no stays.
bool barred() {
    const uintptr_t chr = peek::player(), actions = peek::ptr_at(peek::ptr_at(chr ? chr + 0x190 : 0) + 8);
    return !actions || (peek::value<uint32_t>(actions + 0x214, 2) & 2) != 0;
}

uint8_t __fastcall bag_asks_goods(int32_t goods, uint8_t a) {
    g_bag_goods = goods;
    return coop::at<uint8_t __fastcall(int32_t, uint8_t)>(addr::kGoodsUsableOwn)(goods, a);
}
bool __fastcall bag_asks_stance() {
    if (coop::at<bool __fastcall()>(addr::kStanceTakesUse)()) return true;
    return g_bag_goods == kGoods && open_to_us() && !barred() && in_the_air();
}
bool __fastcall bag_hands(uintptr_t use, uintptr_t line, int number) {
    const bool done = coop::at<bool __fastcall(uintptr_t, uintptr_t, int)>(addr::kBagHands)(use, line, number);
    if (done && peek::value<uint32_t>(use + 0xC, 0) == kHandle && open_to_us()) g_stuck.chosen();
    return done;
}

// The item's question, [PlayerIns+6A0h].
struct Asking {
    uintptr_t at = 0;
    Asking() {
        const uintptr_t chr = peek::player(), p = peek::ptr_at(chr ? chr + 0x6A0 : 0);
        if (p && peek::ptr_at(p) == coop::va(addr::kPlayerMenuVtable)) at = p;
    }
    template <typename... A>
    void call(int slot, A... a) const {
        const uintptr_t fn = at ? peek::ptr_at(coop::va(addr::kPlayerMenuVtable) + 8 * static_cast<uintptr_t>(slot)) : 0;
        if (fn) reinterpret_cast<void(__fastcall*)(uintptr_t, A...)>(fn)(at, a...);
    }
    void open() const { call(2, &kHandle); }
    void close() const { call(3); }
    void forget() const { call(17); }
    StuckUse::Question now() const {
        const int state = at ? peek::value<int>(at + 0x10, 0) : 0;
        if (state == 1 || state == 2) return StuckUse::Question::Open;
        const bool ours = at && peek::value<uint32_t>(at + 8, 0) == kHandle;
        return state == 3 && ours ? StuckUse::Question::Yes : state ? StuckUse::Question::No : StuckUse::Question::None;
    }
};

// The item's effect, as its row has it.
bool take_effect() {
    const uintptr_t row = goodsrow::row_of(kGoods);
    const int effect = peek::value<int32_t>(row ? row + 4 : 0, -1);  // refId_default; +3Fh refCategory, 2: an effect
    if (effect <= 0 || peek::value<uint8_t>(row + 0x3F, 0) != 2) return false;
    coop::at<void __fastcall(uintptr_t, int, bool)>(addr::kAddEffect)(peek::player(), effect, true);
    return true;
}

void stuck_tick() {
    if (g_stuck.idle()) return;
    const Asking question;
    StuckUse::Now n;
    n.can = question.at && open_to_us() && !game::loading() && !game::on_trip() && peek::health(peek::player(), 0) > 0 &&
            coop::at<uint8_t __fastcall(int32_t, uint8_t)>(addr::kGoodsUsableOwn)(kGoods, 1);
    const uintptr_t menu = peek::ptr_at(peek::global(addr::kCSMenuMan) + 8);
    n.waits = peek::value<uint8_t>(menu ? menu + 0x78 : 0, 0) != 0 && peek::value<uint32_t>(menu + 0x7C, 0) == kHandle;
    n.air = in_the_air();
    n.question = question.now();
    switch (g_stuck.next(n)) {
        case StuckUse::Do::Nothing: break;
        case StuckUse::Do::Ask:
            LOG_INFO("[coop] Memory of Grace: chosen while we fall: we ask its question ourselves");
            question.open();
            break;
        case StuckUse::Do::Close:
            LOG_INFO("[coop] Memory of Grace: nobody can answer its question any more");
            question.close();
            break;
        case StuckUse::Do::Take: {
            question.forget();
            const bool taken = take_effect();
            LOG_INFO("[coop] Memory of Grace: yes, while we fall: its effect %s", taken ? "comes at once" : "is not in the game's data");
            break;
        }
        case StuckUse::Do::No: LOG_INFO("[coop] Memory of Grace: no, while we fall"); break;
    }
}

}  // namespace

int install() {
    using rules::redirect;
    int failed = 0;
    failed += !rules::mid_hook(addr::kAskMultiUse, &on_multi);
    failed += !redirect(addr::kAskRoleUse, addr::kRoleMayUse, reinterpret_cast<const void*>(&role_may_use));
    failed += !redirect(addr::kAskWayBack, addr::kWayBack, reinterpret_cast<const void*>(&way_back));
    failed += !redirect(addr::kBagAsksGoods, addr::kGoodsUsableOwn, reinterpret_cast<const void*>(&bag_asks_goods));
    failed += !redirect(addr::kBagAsksStance, addr::kStanceTakesUse, reinterpret_cast<const void*>(&bag_asks_stance));
    failed += !redirect(addr::kBagChooses, addr::kBagHands, reinterpret_cast<const void*>(&bag_hands));
    return failed;
}

#if FPSU_DIAGNOSTICS
bool command(const std::vector<std::string>& w) {
    const uintptr_t chr = peek::player();
    if (!chr || !peek::ptr_at(chr + 0x58)) {
        LOG_INFO("[cmd] memory: we stand nowhere");
        return true;
    }
    if (w.size() == 3 && w[1] == "drop") {
        alignas(16) float at[4] = {}, turn[4] = {};
        coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrPosition)(chr, at);
        coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrTurn)(chr, turn);
        at[1] += static_cast<float>(std::atof(w[2].c_str()));
        coop::at<void __fastcall(uintptr_t, const float*, const float*)>(addr::kWarpInPlace)(chr, at, turn);
        LOG_INFO("[cmd] memory: put to height %.1f", at[1]);
        return true;
    }
    if (w.size() != 1) return false;
    const uintptr_t gm = peek::global(addr::kGameMan), data = peek::ptr_at(peek::global(addr::kGameDataMan) + 8);
    const bool usable = coop::at<uint8_t __fastcall(int32_t, uint8_t)>(addr::kGoodsUsableOwn)(kGoods, 1) != 0;
    LOG_INFO("[cmd] memory: %s now, the bag %s; we %s%s; its question %d; last grace %d; %d runes", usable ? "usable" : "NOT usable",
             coop::at<bool __fastcall()>(addr::kStanceTakesUse)() ? "takes it" : "does not take it by itself",
             in_the_air() ? "fall" : "do not fall", barred() ? ", and are kept from every item" : "", static_cast<int>(Asking().now()),
             peek::value<int32_t>(gm + 0xB60, 0), peek::value<int32_t>(data + 0x6C, 0));
    return true;
}
#else
bool command(const std::vector<std::string>&) { return false; }
#endif

void tick() {
    g_road = knell::road_is_open();
    g_led_away = g_leads_away;
    g_leads_away = false;
    stuck_tick();
}

}  // namespace coop::graceitem
