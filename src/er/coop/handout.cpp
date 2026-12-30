// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "handout.h"

#include "../addr.h"
#include "../protocol.h"
#include "flagstore.h"
#include "freelists.h"
#include "game.h"
#include "gifts.h"
#include "hook.h"
#include "invaderside.h"
#include "log.h"
#include "peek.h"
#include "sessionpart.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace coop::handout {
namespace {

namespace proto = coop::protocol;
using coop::session::Role;
using gifts::Gift;
using gifts::Kind;

#pragma pack(push, 1)
struct GiftMsg {
    proto::Header h;
    uint8_t kind;   // gifts::Kind
    uint32_t id;
    uint32_t by;    // the script or the talk that gave it, for the log
};
#pragma pack(pop)
static_assert(sizeof(GiftMsg) == 14, "GiftMsg");

constexpr uintptr_t kRowMark = 0x80;  // ItemLotParam_map: the flag of the row
constexpr uint32_t kMaxRows = 64;     // of one lot; the longest in the game's data has 20

struct Given {
    Gift gift;
    uint32_t by;
};

std::atomic<Role> g_role{Role::None};
std::mutex g_lock;            // the next two
std::vector<Given> g_given;   // by the game, in its scripts and talks: the tick tells the others
std::vector<Gift> g_asked;    // give()
std::vector<void (*)(uint32_t)> g_on_given;
gifts::Owed g_owed;           // the tick's thread alone, as all below
std::wstring g_character;     // whose list it is
bool g_only_say = false;
double g_wait_until = 0;      // the test command's

const char* word(Kind kind) {
    static const char* const kWords[] = {"lot", "gesture", "mark", "an enemy's lot"};
    return kWords[static_cast<uint8_t>(kind) & 3];
}

// ---------------------------------------------------------------- the game
using AwardFn = void __fastcall(uintptr_t, uint32_t, uint32_t, uint32_t);
using GestureFn = void __fastcall(int);
using LotRollFn = void* __fastcall(void* out, uint32_t lot, uint8_t table, float discovery, uint8_t e);  // (item discovery: xmm3)
using LotRowFn = void* __fastcall(void* out, uint32_t lot, uint8_t table, int lap);

// The award has the number of ItemLotParam_map written into its code, twice: for its roll and for the row that it notes with the
// thing. While it works for us on an enemy's lot, on this thread, both get that table instead.
thread_local bool t_enemys = false;
uint8_t table_for(uint8_t games) { return t_enemys ? static_cast<uint8_t>(Table::Enemy) : games; }
void* __fastcall hk_award_roll(void* out, uint32_t lot, uint8_t table, float discovery, uint8_t e) {
    return coop::at<LotRollFn>(addr::kLotRoll)(out, lot, table_for(table), discovery, e);
}
void* __fastcall hk_award_row(void* out, uint32_t lot, uint8_t table, int lap) {
    return coop::at<LotRowFn>(addr::kLotRow)(out, lot, table_for(table), lap);
}

// The marks of a lot: one for each of its rows. Empty: it has none, or not for all of it.
std::vector<uint32_t> marks_of(uint32_t lot, Table table) {
    struct {
        uint32_t id = 0xFFFFFFFF, kind = 0;
        uintptr_t row = 0;
    } at;
    std::vector<uint32_t> out;
    for (uint32_t i = 0; i < kMaxRows; ++i) {
        at = {};
        coop::at<LotRowFn>(addr::kLotRow)(&at, lot + i, static_cast<uint8_t>(table), -1);
        if (!at.row) break;
        const uint32_t mark = peek::value<uint32_t>(at.row + kRowMark, 0);
        if (!mark || mark == 0xFFFFFFFF) return {};
        out.push_back(mark);
    }
    return out;
}
std::vector<uint32_t> marks_of(const Gift& g) {
    if (g.kind == Kind::Lot || g.kind == Kind::EnemyLot) return marks_of(g.id, g.kind == Kind::Lot ? Table::Map : Table::Enemy);
    uint32_t other = 0;
    const uint32_t mark = g.kind == Kind::Gesture ? gifts::gesture_mark(g.id) : gifts::fought(g.id, &other) ? g.id : 0;
    return mark ? std::vector<uint32_t>{mark} : std::vector<uint32_t>{};
}

bool g_enemys_in = false;  // both calls of the award are ours
bool call_award(uint32_t lot, Table table) {
    const uintptr_t man = peek::global(addr::kMapItemMan);
    if (!man || (table == Table::Enemy && !g_enemys_in)) return false;
    bool ok = false;
    t_enemys = table == Table::Enemy;
    __try {
        coop::at<AwardFn>(addr::kAwardLot)(man, lot, 4, 2);  // as the talks and the scripts do
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    t_enemys = false;
    return ok;
}
bool call_gesture(uint32_t gesture) {
    __try {
        coop::at<GestureFn>(addr::kAwardGesture)(static_cast<int>(gesture));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void give_us(const Gift& g) {
    if (g.kind == Kind::Mark) return flagstore::mark_taken(g.id, nullptr);
    if (!(g.kind == Kind::Gesture ? call_gesture(g.id) : call_award(g.id, g.kind == Kind::Lot ? Table::Map : Table::Enemy))) {
        LOG_ERROR("[world] The game failed at giving us %s %u", word(g.kind), g.id);
    } else if (g.kind == Kind::Gesture) {
        // The game leaves the gesture's flag to its caller.
        flagstore::mark_taken(gifts::gesture_mark(g.id), nullptr);
    }
}

bool have(const Gift& g) {
    const std::vector<uint32_t> marks = marks_of(g);
    return !marks.empty() && std::all_of(marks.begin(), marks.end(), &flagstore::taken) && !gifts::shut(marks, &flagstore::taken);
}

bool excluded(const Gift& g) {
    uint32_t other = 0;
    if (g.kind == Kind::Mark) return gifts::fought(g.id, &other) && flagstore::taken(other);
    return gifts::other_side(marks_of(g), &flagstore::taken);
}

class OurGame final : public gifts::Game {
public:
    bool stands() override { return can_take(); }
    bool has(const Gift& g) override { return have(g); }
    bool excluded(const Gift& g) override { return handout::excluded(g); }
    void give(const Gift& g) override { give_us(g); }
};

// ---------------------------------------------------------------- what our game gives
// On whatever thread the game runs its scripts and talks.
void note(Kind kind, uint32_t id, uint32_t by) {
    const Role role = g_role;
    // A guest who is still on the way in gives, and gets, in their own world.
    if (role != Role::Host && !(role == Role::Guest && flagstore::visiting() > 0)) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    g_given.push_back({{kind, id}, by});
}

// At home it is the player's own journey, and the game's own rules: there only what the end of a visit has shut.
bool not_for_us(uint32_t lot) {
    if (flagstore::visiting() > 0 ? !excluded({Kind::Lot, lot}) : !gifts::shut(marks_of(lot, Table::Map), &flagstore::taken)) {
        return false;
    }
    LOG_INFO("[world] Lot %u is not for us: we have the other side's reward", lot);
    return true;
}

void __fastcall hk_talk_lot(uintptr_t man, uint32_t lot, uint32_t c, uint32_t d) {
    if (invaderside::visits()) return;
    if (!not_for_us(lot)) coop::at<AwardFn>(addr::kAwardLot)(man, lot, c, d);
    tell(lot, flagstore::talk_at_work());
}
void __fastcall hk_talk_gesture(int gesture) {
    if (invaderside::visits()) return;
    coop::at<GestureFn>(addr::kAwardGesture)(gesture);
    tell_gesture(static_cast<uint32_t>(gesture), flagstore::talk_at_work());
}
void __fastcall hk_script_gesture(int gesture) {
    if (invaderside::visits()) return;
    coop::at<GestureFn>(addr::kAwardGesture)(gesture);
    constexpr uintptr_t kEmkRunning = 0x120, kEventId = 0x30;  // the running event of CSEmkSystem (rewards.cpp)
    const uint32_t event = peek::value<uint32_t>(peek::ptr_at(peek::global(addr::kCSEmkSystem) + kEmkRunning) + kEventId, 0);
    if (gifts::told(event)) tell_gesture(static_cast<uint32_t>(gesture), event);
}

void send_given() {
    std::vector<Given> given;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        given.swap(g_given);
    }
    for (const auto& [g, by] : given) {
        // Without a mark it is an exchange, or a thing of which one can have many: it was meant for who asked for it.
        if (marks_of(g).empty()) continue;
        const GiftMsg m{{proto::kMagic, proto::kGifts}, static_cast<uint8_t>(g.kind), g.id, by};
        if (coop::session::send(0, &m, sizeof(m))) {
            LOG_INFO("[world] Our game gave %s %u (by %u): the others are told", word(g.kind), g.id, by);
        }
    }
}

// ---------------------------------------------------------------- what is to be ours
void keep(const Gift& g) {
    if (marks_of(g).empty()) {
        LOG_ERROR("[world] %s %u (%s) has no mark: not for us", word(g.kind), g.id, g.why);
    } else if (g_owed.add(g)) {
        LOG_INFO("[world] %s %u is to be ours: %s", word(g.kind), g.id, g.why);
    }
}
void on_message(uint64_t, uint8_t, const uint8_t* data, uint32_t size) {
    GiftMsg m;
    if (size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    if (m.kind > static_cast<uint8_t>(Kind::Mark)) return;
    LOG_INFO("[world] Another player's game gave %s %u (by %u)", word(static_cast<Kind>(m.kind)), m.id, m.by);
    keep({static_cast<Kind>(m.kind), m.id, "a gift for everybody"});
}
void ask_for(const Gift& g) {
    const std::lock_guard<std::mutex> hold(g_lock);
    g_asked.push_back(g);
}
void take_asked() {
    std::vector<Gift> asked;
    {
        const std::lock_guard<std::mutex> hold(g_lock);
        asked.swap(g_asked);
    }
    for (const Gift& g : asked) keep(g);
}

// The list is one character's.
void look_who() {
    if (!game::in_game()) return;
    const std::wstring who = game::own_character();
    if (who.empty() || who == g_character) return;
    if (g_owed.size() && !g_character.empty()) {
        LOG_INFO("[world] Another character: %zu gift(s) of the last one are forgotten", g_owed.size());
        g_owed.clear();
    }
    g_character = who;
}

void hand_out() {
    OurGame ours;
    for (;;) {
        const gifts::Owed::Step s = g_owed.step(ours);
        using Done = gifts::Owed::Done;
        const char* const what = word(s.gift.kind);
        if (s.done == Done::Nothing) return;
        if (s.done == Done::Failed) {
            LOG_ERROR("[world] %s %u was to be ours (%s), and its mark is still off: NOT given", what, s.gift.id, s.gift.why);
            return;
        }
        if (s.done == Done::Excluded) {
            LOG_INFO("[world] %s %u is not for us (%s): we have the other side's reward", what, s.gift.id, s.gift.why);
            continue;
        }
        LOG_INFO(s.done == Done::Given ? "[world] Got %s %u: %s" : "[world] We have had %s %u: nothing to give (%s)", what, s.gift.id,
                 s.gift.why);
        if (s.gift.kind == Kind::Lot) {
            for (void (*const fn)(uint32_t) : g_on_given) fn(s.gift.id);
        }
        if (s.done == Done::Given && g_role == Role::None) shut_other_sides();  // it was still on its way when the visit ended
        if (s.done == Done::Given) return;  // one a frame: the next one has its own box
    }
}

bool redirect(const addr::Site& site, const addr::Site& target, const void* fn) {
    if (addr::matches(site) && coop::redirect_call(site, target, fn)) return true;
    LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return false;
}

}  // namespace

void give(uint32_t lot, const char* why, Table table) { ask_for({table == Table::Map ? Kind::Lot : Kind::EnemyLot, lot, why}); }
void give_gesture(uint32_t gesture, const char* why) { ask_for({Kind::Gesture, gesture, why}); }
void tell(uint32_t lot, uint32_t by) { note(Kind::Lot, lot, by); }
void tell_gesture(uint32_t gesture, uint32_t by) { note(Kind::Gesture, gesture, by); }
void tell_mark(uint32_t mark, uint32_t by) { note(Kind::Mark, mark, by); }
std::vector<gifts::Shut> other_sides() { return gifts::to_shut(&flagstore::taken); }
void shut_other_sides() {
    for (const gifts::Shut& s : other_sides()) {
        if (g_only_say) {
            LOG_INFO("[world] %u would go %s in our own world: we have the other side's reward", s.flag, s.on ? "on" : "off");
            continue;
        }
        flagstore::mark_taken(s.flag, nullptr, s.on);
        LOG_INFO("[world] %u goes %s in our own world: we have the other side's reward", s.flag, s.on ? "on" : "off");
    }
}
void only_say(bool yes) { g_only_say = yes; }
bool waits() {
    const std::lock_guard<std::mutex> hold(g_lock);
    return g_owed.size() || !g_asked.empty();
}
bool has(uint32_t lot, Table table) { return have({table == Table::Map ? Kind::Lot : Kind::EnemyLot, lot}); }
std::vector<uint32_t> marks(uint32_t lot, Table table) { return marks_of(lot, table); }
bool draw(uint32_t lot, Table table) { return call_award(lot, table); }
bool can_take() {
    // Out of the session and still in the host's world: the way home has begun.
    if (g_role == Role::None && flagstore::visiting() > 0) return false;
    if (freeplay::nothing_comes_yet()) return false;
    return game::now() >= g_wait_until && game::standing() && !game::on_trip() && peek::health(peek::player(), 0) > 0 &&
           !coop::at<bool __fastcall()>(addr::kCutscenePlays)();
}
void on_given(void (*fn)(uint32_t lot)) { g_on_given.push_back(fn); }

bool withheld(uint32_t event, uint32_t lot) { return gifts::told(event) && not_for_us(lot); }
void by_script(uint32_t event, uint32_t lot) {
    if (gifts::told(event)) tell(lot, event);
}

void tick() {
    send_given();
    look_who();
    take_asked();
    hand_out();
}

bool install() {
    bool ok = redirect(addr::kTalkLotCall, addr::kAwardLot, reinterpret_cast<const void*>(&hk_talk_lot));
    ok = redirect(addr::kTalkGestureCall, addr::kAwardGesture, reinterpret_cast<const void*>(&hk_talk_gesture)) && ok;
    ok = redirect(addr::kScriptGestureCall, addr::kAwardGesture, reinterpret_cast<const void*>(&hk_script_gesture)) && ok;
    // (One alone does no harm: it hands on what the game says.)
    g_enemys_in = redirect(addr::kAwardRollCall, addr::kLotRoll, reinterpret_cast<const void*>(&hk_award_roll));
    g_enemys_in = redirect(addr::kAwardRowCall, addr::kLotRow, reinterpret_cast<const void*>(&hk_award_row)) && g_enemys_in;
    ok = g_enemys_in && ok;
    coop::session::Part part;
    part.name = "gifts for everybody";
    part.first = part.last = proto::kGifts;
    part.begin = [](Role role, uint32_t) {
        g_role = role == Role::Invader ? Role::None : role;
        look_who();  // before the first message
    };
    part.message = &on_message;
    part.end = [] {
        g_role = Role::None;
        const std::lock_guard<std::mutex> hold(g_lock);
        g_given.clear();
    };
    coop::session::add_part(part);
    freeplay::keep<g_owed>("gifts to come");
    freeplay::keep<g_asked, g_lock>("gifts asked for");
    freeplay::keep<g_given, g_lock>("gifts to tell of");
    LOG_INFO("[world] Gifts for everybody in the session: %s", ok ? "in" : "NOT ALL IN");
    return ok;
}

namespace {
bool kind_of(const std::string& name, Kind* kind) {
    static const char* const kNames[] = {"lot", "gesture", "mark", "enemy"};
    const auto at = std::find(std::begin(kNames), std::end(kNames), name);
    *kind = static_cast<Kind>(at - std::begin(kNames));
    return at != std::end(kNames);
}
}  // namespace

void command(const std::vector<std::string>& w) {
    const auto number = [&w](size_t i) { return i < w.size() ? static_cast<uint32_t>(std::strtoul(w[i].c_str(), nullptr, 10)) : 0; };
    const bool told = w.size() > 1 && w[1] == "told";
    const size_t at = told ? 2 : 1;
    if (w.size() == 1) {
        for (const Gift& g : g_owed.all()) LOG_INFO("[cmd] gift: %s %u is still to come: %s", word(g.kind), g.id, g.why);
        LOG_INFO("[cmd] gift: %zu to come", g_owed.size());
    } else if (w[1] == "wait" && w.size() == 3) {
        g_wait_until = game::now() + number(2);
        LOG_INFO("[cmd] gift: nothing is given for %u s", number(2));
    } else if (w[1] == "shut" && w.size() == 2) {
        shut_other_sides();
    } else if (Kind kind = Kind::Lot; w.size() == at + 2 && kind_of(w[at], &kind) && number(at + 1) && !(told && kind == Kind::EnemyLot)) {
        const Gift g{kind, number(at + 1), "the test command"};
        const std::vector<uint32_t> marks = marks_of(g);
        LOG_INFO("[cmd] gift: %s %u has %zu mark(s), the first %u, %s", word(g.kind), g.id, marks.size(), marks.empty() ? 0 : marks[0],
                 have(g) ? "all on" : "not all on");
        if (told) return keep(g);
        if (g.kind != Kind::Lot && marks.empty()) return;
        give_us(g);
        if (g.kind != Kind::EnemyLot) note(g.kind, g.id, 0);
    } else {
        LOG_INFO("[cmd] usage: gift [lot|enemy|gesture|mark N | told lot|gesture|mark N | wait SECONDS | shut]");
    }
}

}  // namespace coop::handout
