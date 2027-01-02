// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Our own items (items.h, itemrows.h). Read in the game's code of 2.7.2.0 (er-port/items-design.md).
#include "items.h"

#include "behavior.h"
#include "../addr.h"
#include "game.h"
#include "hook.h"
#include "itempics.h"
#include "itemrows.h"
#include "itemuse.h"
#include "knell.h"
#include "signs.h"
#include "peek.h"
#include "rests.h"
#include "session.h"
#include "text.h"

#include "lang.h"
#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>

namespace coop::items {

namespace {

using itemrows::kCount;
using itemrows::kDefs;

// ---------------------------------------------------------------- the rows
// What the lookup writes: the id it was asked for, a word of the table, and the row or null.
struct GoodsRow {
    int32_t id;
    uint32_t word;
    const uint8_t* row;
};
using RowFn = uintptr_t(__fastcall*)(GoodsRow* out, int32_t id);
RowFn g_row = nullptr;
// Made before the hook goes in and never changed after it: the lookup runs on several threads of the game's.
alignas(16) uint8_t g_rows[kCount][itemrows::kRowSize];

// The Taunter's Tongue, for whoever hosts: our copy of the game's row, made when the game first looks for it.
bool g_use_hooked = false;  // both hooks of the use are in; without them no row of ours can be used
const uint8_t* tongue_row(int32_t id, const uint8_t* games) {
    alignas(16) static uint8_t rows[2][itemrows::kRowSize];
    static std::once_flag made[2];
    const int i = id == 108 ? 0 : 1;
    std::call_once(made[i], [&] { itemrows::tongue(games, rows[i]); });
    return rows[i];
}

uintptr_t __fastcall hk_row(GoodsRow* out, int32_t id) {
    const uintptr_t r = g_row(out, id);
    if (out->row && itemrows::is_tongue(id) && g_use_hooked) out->row = tongue_row(id, out->row);
    if (out->row) return r;  // a row of the game's own always wins
    const int i = itemrows::index_of(id);
    if (i >= 0) out->row = g_rows[i];
    return r;
}

const wchar_t* item_text(uint32_t id, text::Fmg kind) {
    const int i = itemrows::index_of(static_cast<int32_t>(id));
    if (i < 0) return nullptr;
    switch (kind) {
        case text::Fmg::GoodsName: return tr(kDefs[i].name);
        case text::Fmg::GoodsInfo: return tr(kDefs[i].info);
        case text::Fmg::GoodsCaption: return tr(kDefs[i].caption);
        default: return nullptr;
    }
}
const wchar_t* item_note(uint32_t id) {
    const wchar_t* const note = itemrows::note_for(id);
    return note ? tr(note) : nullptr;
}

// ---------------------------------------------------------------- the bag and the box
constexpr uint32_t kGoods = 0x40000000;
// GameDataMan+8: our PlayerGameData. In it the bag, and a pointer to the storage box.
constexpr uintptr_t kEquip = 0x2B0, kBag = kEquip + 0x158, kBox = 0x8D0;

uintptr_t own_data() {
    const uintptr_t man = peek::global(addr::kGameDataMan);
    return man && game::in_game() ? peek::ptr_at(man + 8) : 0;
}
int number_in(uintptr_t inventory, int32_t id) {
    if (!inventory) return 0;
    const uint32_t item = kGoods | static_cast<uint32_t>(id);
    const int place = coop::at<int __fastcall(uintptr_t, const uint32_t*)>(addr::kItemSlot)(inventory, &item);
    return place < 0 ? 0 : coop::at<int __fastcall(uintptr_t, int)>(addr::kItemNumber)(inventory, place);
}

// Our row for this item is what the game finds: no update of the game's and no other mod has one with its number.
bool row_is_ours(int i) {
    if (!g_row) return false;
    GoodsRow found{};
    coop::at<uintptr_t __fastcall(GoodsRow*, int32_t)>(addr::kGoodsRow)(&found, kDefs[i].id);
    return found.row == g_rows[i];
}

// Whether the bag takes so many more of it: a full bag does not.
bool has_room(const Thing& t) {
    const uintptr_t data = own_data();
    const uint32_t item = kGoods | static_cast<uint32_t>(t.id);
    return data && coop::at<int __fastcall(uintptr_t, const uint32_t*)>(addr::kItemRoom)(data + kBag, &item) >= t.number;
}

struct Award {  // of the game's: kItemGive
    uint32_t count;
    struct {
        uint32_t item;
        int32_t number, durability, gem;
    } list[10];
};
bool award(int i) { return give({{kDefs[i].id, 1}}); }

// ---------------------------------------------------------------- the use
itemuse::Uses g_uses;
std::atomic<bool> g_can_taunt{false}, g_taunts{false};  // as Uses, for the Taunter's Tongue
void (*g_act)(coopmenu::Action) = nullptr;

itemuse::Now ask() {
    return {session::active(), knell::can_use(), signs::can_leave(), session::can_use_tome(), session::invader() ? !session::hunt_refusal() : session::can_group_invade()};
}

// The game's own answer first: not on a ladder, not in a talk, not without the item. Another player's character is asked about
// too, for its animation: what its own game allowed is not ours to refuse.
using UsableFn = uintptr_t(__fastcall*)(int32_t goods, uintptr_t chr, uintptr_t effects, uint32_t team, uint32_t right,
                                        uint32_t left, uint8_t flag);
UsableFn g_usable = nullptr;
uintptr_t __fastcall hk_usable(int32_t goods, uintptr_t chr, uintptr_t effects, uint32_t team, uint32_t right, uint32_t left,
                               uint8_t flag) {
    // (The game asks the online session whether the Tongue may be used, by its number and not by its row, 68FB93: always no here. So
    // it is asked about an item of ours that every player has, whose row allows the same.)
    if (itemrows::is_tongue(goods) && chr == peek::player()) {
        return g_can_taunt ? g_usable(kHost, chr, effects, team, right, left, flag) : 0;
    }
    const uintptr_t r = g_usable(goods, chr, effects, team, right, left, flag);
    const int i = itemrows::index_of(goods);
    if (i < 0 || !(r & 0xFF) || chr != peek::player() || g_uses.can(i)) return r;
    return 0;
}

// In place of the game's effect, which our rows do not have. Yes: the game ends the use as any other; the row says that
// nothing is used up.
using EffectFn = uintptr_t(__fastcall*)(const uintptr_t* of, int32_t goods, const void* event, uint8_t a, uint8_t first, float at);
uintptr_t __fastcall use_effect(const uintptr_t* of, int32_t goods, const void* event, uint8_t a, uint8_t first, float at) {
    if (itemrows::is_tongue(goods)) {
        if (*of != peek::player() || !first || !g_can_taunt) return 0;
        g_taunts = true;
        return 1;
    }
    const int i = itemrows::index_of(goods);
    if (i < 0) return coop::at<uintptr_t __fastcall(const uintptr_t*, int32_t, const void*, uint8_t, uint8_t, float)>(
        addr::kGoodsEffect)(of, goods, event, a, first, at);
    if (*of != peek::player()) return 0;  // another player's: that player's game does what it does
    return g_uses.event(i, first != 0);
}

bool hook_use() {
    if (!addr::matches(addr::kGoodsEffectCall) ||
        !coop::redirect_call(addr::kGoodsEffectCall, addr::kGoodsEffect, reinterpret_cast<const void*>(&use_effect))) {
        LOG_ERROR("[coop] Items: %s was not changed: %s; our own items cannot be used", addr::kGoodsEffectCall.name, last_error());
        return false;
    }
    g_usable = reinterpret_cast<UsableFn>(addr::detour(addr::kGoodsUsable, reinterpret_cast<void*>(&hk_usable)));
    if (!g_usable) {
        LOG_ERROR("[coop] Items: %s was not hooked: %s; our own items cannot be used", addr::kGoodsUsable.name, last_error());
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- the question before it
// The Hearth Bell and the Pilgrim's Lantern ask before they open a world to everyone, as in the other editions. The number of the
// words stands in the row from the beginning; whether there is a question is one byte, which another thread may read at any time.
std::atomic<const wchar_t*> g_asks[2] = {};  // the Hearth Bell's words, the Lantern's
const wchar_t* question_text(uint32_t id) {
    return id == itemrows::kAskHost ? g_asks[0].load() : id == itemrows::kAskJoin ? g_asks[1].load() : nullptr;
}
void watch_questions() {
    static ULONGLONG made[2] = {};
    static int was[2] = {-1, -1};
    for (const int lantern : {0, 1}) {
        const worldwords::Question q = session::question(lantern != 0);
        const int i = itemrows::index_of(lantern ? kJoin : kHost);
        const bool asks = q.what != worldwords::Question::None && text::gives_texts();
        const int kind = asks ? q.what : 0;
        // (Again every half second: the count changes, and the language of the texts may.)
        if (kind == was[lantern] && GetTickCount64() - made[lantern] < 500) continue;
        made[lantern] = GetTickCount64();
        if (asks) g_asks[lantern] = worldwords::kept(worldwords::words(q));
        reinterpret_cast<volatile uint8_t&>(g_rows[i][itemrows::kMenuType]) = asks ? 1 : 0;
        was[lantern] = kind;
    }
}

// The game's main thread. Each of them asks again by itself; asked here too, so that the log says what became of a use.
void act(int i) {
    const int32_t id = kDefs[i].id;
    if (!itemuse::usable(id, ask())) {
        LOG_INFO("[coop] Items: %ls used, and there is nothing for it to do any more", kDefs[i].name);
        return;
    }
    LOG_INFO("[coop] Items: %ls used", kDefs[i].name);
    switch (id) {
        case kHost: g_act(coopmenu::Action::kHost); break;
        case kJoin: g_act(coopmenu::Action::kJoin); break;
        case kInvade: g_act(coopmenu::Action::kInvade); break;
        case kLeave: g_act(coopmenu::Action::kLeave); break;
        case kKnell: knell::use(); break;
        case kVigil: signs::leave(); break;
        case kTome: session::use_tome(); break;
        default: break;
    }
}

// The Lantern is raised, and acts 1.2 s later: Steam's first word with the host's game takes longer than all else on the way in.
void watch_lantern() {
    constexpr uintptr_t kInUse = 0x164;                  // of a character: the item in use, which stays there after it
    constexpr int kUsesFrom = 50000, kUsesTo = 50999;    // the motions of the uses
    static bool raised = false;
    const uintptr_t me = peek::player();
    const bool now = me && peek::value<uint32_t>(me + kInUse, 0) == (kGoods | static_cast<uint32_t>(kJoin)) &&
                     behavior::second_of(me, kUsesFrom, kUsesTo) >= 0;
    if (now && !raised && g_uses.can(itemrows::index_of(kJoin))) session::look_ahead();
    raised = now;
}

// ---------------------------------------------------------------- at a site of grace
itemuse::Giving g_giving;

// Another co-op mod's items, which the game does not know, out of the bag and the storage box: each place whole, as the game itself
// takes one item out of both (257940).
void take_out_left_over() {
    static const bool known = addr::matches(addr::kBagErase) && addr::matches(addr::kInventoryErase);
    const uintptr_t data = own_data();
    if (!known || !data || !g_row) return;
    const uintptr_t box = peek::ptr_at(data + kBox);
    std::string from_bag, from_box;
    for (int32_t id = itemuse::kLeftOverFirst; id <= itemuse::kLeftOverLast; ++id) {
        const uint32_t item = kGoods | static_cast<uint32_t>(id);
        const auto place_in = [&item](uintptr_t inventory) {
            return inventory ? coop::at<int __fastcall(uintptr_t, const uint32_t*)>(addr::kItemSlot)(inventory, &item) : -1;
        };
        if (place_in(data + kBag) < 0 && place_in(box) < 0) continue;
        GoodsRow found{};
        coop::at<uintptr_t __fastcall(GoodsRow*, int32_t)>(addr::kGoodsRow)(&found, id);
        if (!itemuse::left_over(id, found.row != 0)) continue;
        for (int n = 0, at; n < 8 && (at = place_in(data + kBag)) >= 0; ++n) {
            coop::at<bool __fastcall(uintptr_t, int, bool, bool)>(addr::kBagErase)(data + kEquip, at, true, true);
            if (n == 0) from_bag += " " + std::to_string(id);
        }
        for (int n = 0, at; n < 8 && (at = place_in(box)) >= 0; ++n) {
            coop::at<int __fastcall(uintptr_t, int, int)>(addr::kInventoryErase)(box, at, 1);
            if (n == 0) from_box += " " + std::to_string(id);
        }
    }
    if (from_bag.empty() && from_box.empty()) return;
    LOG_INFO("[coop] Items: another co-op mod's, which the game does not know, are taken out: bag%s; storage box%s",
             from_bag.empty() ? " none" : from_bag.c_str(), from_box.empty() ? " none" : from_box.c_str());
}

void give_missing() {
    std::string given, no_room;
    for (int i = 0; i < kCount; ++i) {
        int box = 0;
        const int carried = count(kDefs[i].id, &box);
        if (!itemuse::gives(kDefs[i], row_is_ours(i), carried, box)) continue;
        std::string& names = award(i) ? given : no_room;  // one by one: each takes a place in the bag
        char name[64];
        std::snprintf(name, sizeof(name), "%s%ls", names.empty() ? "" : ", ", kDefs[i].name);
        names += name;
    }
    if (!given.empty()) LOG_INFO("[coop] Items: given at the site of grace: %s", given.c_str());
    if (!no_room.empty()) LOG_INFO("[coop] Items: the bag has no room; not given at the site of grace: %s", no_room.c_str());
}

// ---------------------------------------------------------------- the test commands
std::mutex g_test_lock;
std::string g_test;  // the words behind `coopitem`

// "all": every item that has a row; "": those a site of grace gives; a number: this one.
int chosen(const std::string& which, int (&out)[kCount]) {
    int n = 0;
    const int one = std::atoi(which.c_str());
    for (int i = 0; i < kCount; ++i) {
        if (which == "all" || (which.empty() ? kDefs[i].given : kDefs[i].id == one)) out[n++] = i;
    }
    return n;
}
void test_state() {
    LOG_INFO("[diag] coopitem: rows %s, texts %s, use %s, pictures %s", g_row ? "in" : "NOT IN",
             text::gives_texts() ? "in" : "NOT IN", g_use_hooked ? "in" : "NOT IN", itempics::report().c_str());
    for (int i = 0; i < kCount; ++i) {
        LOG_INFO("[diag] coopitem: %d %ls: row %s, picture %s, usable %s, %s", kDefs[i].id, kDefs[i].name,
                 row_is_ours(i) ? "ours" : "NOT OURS", itempics::known(kDefs[i].icon) ? "there" : "MISSING",
                 g_rows[i][0x48] & 1 ? "yes" : "no", kDefs[i].given ? "given" : "not given");
    }
}
// The co-op's answer, and the whole one, as the game's menus get it (it is no without the item in the bag).
void test_can() {
    if (!own_data() || !peek::player()) {
        LOG_INFO("[diag] coopitem can: no character");
        return;
    }
    for (int i = 0; i < kCount; ++i) {
        const bool whole = (coop::at<uintptr_t __fastcall(int32_t, uint8_t)>(addr::kGoodsUsableOwn)(kDefs[i].id, 0) & 0xFF) != 0;
        LOG_INFO("[diag] coopitem can: %d %ls: the co-op says %s, with the game %s", kDefs[i].id, kDefs[i].name,
                 g_uses.can(i) ? "yes" : "no", whole ? "yes" : "no");
    }
}
// What the animation's event does, without the animation.
void test_use(const std::string& which) {
    int one[kCount];
    if (chosen(which, one) != 1) {
        LOG_INFO("[diag] coopitem use: one number of ours, please");
        return;
    }
    const bool taken = g_uses.event(one[0], true);
    LOG_INFO("[diag] coopitem use: %ls: %s", kDefs[one[0]].name, taken ? "taken" : "cannot be used now");
}
// Another animation for one item, until the game ends (diagnostics: to look at them; one byte, so no reader sees half of it).
void test_anim(const std::string& words) {
    int one[kCount];
    const size_t space = words.find(' ');
    if (space == std::string::npos || chosen(words.substr(0, space), one) != 1) {
        LOG_INFO("[diag] coopitem anim: ID and a number (goodsUseAnim), please");
        return;
    }
    const int anim = std::atoi(words.c_str() + space + 1);
    reinterpret_cast<volatile uint8_t&>(g_rows[one[0]][0x42]) = static_cast<uint8_t>(anim);
    LOG_INFO("[diag] coopitem anim: %ls has the animation %d", kDefs[one[0]].name, anim & 0xFF);
}
// What a use of one item shows, until the game ends: hand, burst, body (itemrows.h), -1 for nothing.
void test_shown(const std::string& words) {
    int one[kCount], id = 0;
    int32_t fx[3] = {-1, -1, -1};
    if (sscanf_s(words.c_str(), "%d %d %d %d", &id, &fx[0], &fx[1], &fx[2]) != 4 || chosen(std::to_string(id), one) != 1) {
        LOG_INFO("[diag] coopitem shown: ID HAND BURST BODY, please");
        return;
    }
    std::memcpy(g_rows[one[0]] + itemrows::kShownAt, fx, sizeof(fx));
    LOG_INFO("[diag] coopitem shown: %ls shows %d %d %d", kDefs[one[0]].name, fx[0], fx[1], fx[2]);
}
void test_count() {
    if (!own_data()) {
        LOG_INFO("[diag] coopitem count: no character");
        return;
    }
    for (int i = 0; i < kCount; ++i) {
        int box = 0;
        const int carried = count(kDefs[i].id, &box);
        LOG_INFO("[diag] coopitem count: %d %ls: %d carried, %d in the box", kDefs[i].id, kDefs[i].name, carried, box);
    }
}
void test_give(const std::string& which) {
    int all[kCount], n = 0;
    const int asked = chosen(which, all);
    if (!own_data() || !g_row || !text::gives_texts()) {
        LOG_INFO("[diag] coopitem give: not done: %s", own_data() ? "a hook is not in" : "no character");
        return;
    }
    for (int k = 0; k < asked; ++k) {
        int box = 0;
        if (row_is_ours(all[k]) && count(kDefs[all[k]].id, &box) + box == 0) n += award(all[k]);
    }
    LOG_INFO("[diag] coopitem give: %d asked for, %d given", asked, n);
}
void test_take(const std::string& which) {
    int all[kCount], taken = 0;
    const int asked = chosen(which.empty() ? "all" : which, all);
    for (int k = 0; k < asked; ++k) taken += row_is_ours(all[k]) ? take_all(kDefs[all[k]].id) : 0;
    LOG_INFO("[diag] coopitem take: %d taken", taken);
}
void run(const std::string& words) {
    const size_t space = words.find(' ');
    const std::string what = words.substr(0, space), which = space == std::string::npos ? "" : words.substr(space + 1);
    if (what == "state") test_state();
    if (what == "count") test_count();
    if (what == "can") test_can();
    if (what == "use") test_use(which);
    if (what == "anim") test_anim(which);
    if (what == "shown") test_shown(which);
    if (what == "give") test_give(which);
    if (what == "take") test_take(which);
}

}  // namespace

int count(int32_t id, int* box) {
    const uintptr_t data = own_data();
    if (box) *box = data ? number_in(peek::ptr_at(data + kBox), id) : 0;
    return data ? number_in(data + kBag, id) : 0;
}

// What the bag has no room for the game would lay on the ground (the box takes none of ours: no isDeposit).
bool give(const std::vector<Thing>& things) {
    const uintptr_t man = peek::global(addr::kMapItemMan);
    Award a{};
    if (!man || things.empty() || things.size() > std::size(a.list) || !std::all_of(things.begin(), things.end(), &has_room)) return false;
    for (const Thing& t : things) a.list[a.count++] = {kGoods | static_cast<uint32_t>(t.id), t.number, -1, -1};
    int32_t from[4] = {};
    coop::at<void __fastcall(uintptr_t, const Award*, int32_t*, int)>(addr::kItemGive)(man, &a, from, 0);
    return true;
}

bool is_ours(int32_t id) {
    const int i = itemrows::index_of(id);
    return i >= 0 && row_is_ours(i);
}

int take_all(int32_t id) {
    const int n = count(id);
    if (n <= 0) return 0;
    coop::at<void __fastcall(uint32_t, int32_t, int)>(addr::kItemTake)(kGoods, id, -n);
    return n - count(id);
}

bool given() { return g_row && g_use_hooked && text::gives_texts(); }

bool install(void (*act)(coopmenu::Action)) {
    g_act = act;
    g_use_hooked = act && hook_use();
    for (int i = 0; i < kCount; ++i) itemrows::build(kDefs[i], g_use_hooked, g_rows[i]);
    for (const int lantern : {0, 1}) {
        const uint32_t id = lantern ? itemrows::kAskJoin : itemrows::kAskHost;
        std::memcpy(g_rows[itemrows::index_of(lantern ? kJoin : kHost)] + itemrows::kQuestionId, &id, 4);
    }
    text::set_dialog_text(&question_text);
    text::set_item_text(&item_text);
    text::set_item_note(&item_note);
    g_row = reinterpret_cast<RowFn>(addr::detour(addr::kGoodsRow, reinterpret_cast<void*>(&hk_row)));
    if (!g_row) {
        LOG_ERROR("[coop] Items: %s was not hooked: %s; our own items are not in", addr::kGoodsRow.name, last_error());
        return false;
    }
    LOG_INFO("[coop] Items: the rows of our own %d items are in%s%s", kCount, text::gives_texts() ? "" : "; their texts are NOT",
             g_use_hooked ? "" : "; they CANNOT be used");
    return true;
}

void tick() {
    itempics::tick();
    const int used = g_uses.take();
    if (used >= 0) act(used);
    if (g_taunts.exchange(false)) session::taunt();
    g_can_taunt = session::can_taunt();
    g_uses.feed(ask());  // after the use: what it began is part of the answer
    watch_questions();
    watch_lantern();
    const bool ready = own_data() && game::standing() && !game::on_trip() && !rests::resetting() && peek::health(peek::player(), 0) > 0;
    if (g_giving.now(given() && rests::seated(), ready, game::quit_asked())) {
        take_out_left_over();
        give_missing();
    }
    std::string words;
    {
        std::lock_guard<std::mutex> lock(g_test_lock);
        words.swap(g_test);
    }
    if (!words.empty()) run(words);
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "coopitem", 8) != 0 || (line[8] && line[8] != ' ')) return false;
    const std::string words = line[8] ? line + 9 : "";
    const std::string what = words.substr(0, words.find(' '));
    if (what != "state" && what != "count" && what != "give" && what != "take" && what != "can" && what != "use" && what != "anim" &&
        what != "shown") {
        std::snprintf(reply, size, "coopitem state | count | give [all | ID] | take [all | ID] | can | use ID | anim ID N | "
                                   "shown ID HAND BURST BODY");
        return true;
    }
    std::lock_guard<std::mutex> lock(g_test_lock);
    g_test = words;
    std::snprintf(reply, size, "coopitem %s: in the next frame", what.c_str());
    return true;
}

}  // namespace coop::items
