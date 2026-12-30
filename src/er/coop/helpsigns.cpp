// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The story's helpers for a session's friends (helpsigns.h). Read in the game's code of 2.7.2.0: 6F3D70 shuts the signs of a
// guest, 700490 asks for each sign whether it is shown, 6FB260 which one the player stands at, 5B1BB0 has the player's yes,
// 6F8DB0 and 6FE9D0 write down who is called, and 6FF710 brings them ten seconds later and tells the others (packet 32). 6FC5A0
// ends a call, from OnEnableDraw (59D220) in the host's game; 6FE9D0 ends the older ones with the same text (6FEA40).
#include "helpsigns.h"

#include "../addr.h"
#include "../protocol.h"
#include "flagstore.h"
#include "game.h"
#include "ground.h"
#include "hook.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "team.h"
#include "text.h"

#include "lang.h"
#include "log.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace coop::helpsigns {
namespace {

namespace proto = coop::protocol;

enum Kind : uint8_t {
    kMay = 0,   // the host -> a friend: my game calls helpers for you
    kCall = 1,  // a friend -> the host: I have said yes at this sign
    kFar = 2,   // the host -> that friend: the helper is not loaded in my game
    kTaken = 3, // the host -> the friends: this helper is called: the sign is shut
    kFree = 4,  // ... and may be called again
};
#pragma pack(push, 1)
struct HelperMsg {
    proto::Header h;
    uint8_t kind;
    uint32_t entity, on, off;  // the helper; the flags for "is called" and "has gone"
    uint8_t by, bounds;        // the sign's own bytes at +2F and +32
    proto::Place at;
};
#pragma pack(pop)

// The game's sign, 250h bytes, and its record of which of the host's places are free (6F3440).
constexpr uintptr_t kPos = 0x14, kAngle = 0x20, kType = 0x2E, kBy = 0x2F, kBounds = 0x32, kEntity = 0x234, kOn = 0x238, kOff = 0x23C;
constexpr size_t kSignSize = 0x250;
constexpr uintptr_t kWhiteMayCome = 0x28, kStorys = 0x33;
constexpr uintptr_t kNetShut = 0x10;                         // of CSNetMan
constexpr uintptr_t kCalled = 0x60, kCalledEntity = 0x40;    // the list of who is called: next, previous, entry; +68h how many
constexpr uintptr_t kCalledText = 0x1C, kPartyOfGameMan = 0xD90;
constexpr uintptr_t kServerNumber = 0x0C;                    // of a player's data

struct Wish {
    uint64_t from = 0;
    HelperMsg m{};
    double since = 0;
};
std::vector<Wish> g_wishes;  // the host's
bool g_host_calls = false;   // a friend's
Taken g_called;              // the host's: which helpers are called. Kept while we are alone too: a friend may come later
Taken g_taken;               // a friend's: what the host has said of them
std::vector<Taken::One> g_stay;  // who is out in this reset

uintptr_t signs() { return peek::ptr_at(peek::ptr_at(peek::global(addr::kCSEventMan) + 0x60) + 0x48); }
int helpers(uintptr_t man) {
    return man ? coop::at<int __fastcall(uintptr_t, uint8_t, uint8_t)>(addr::kSignsOfKind)(man, kHelperSign, kHelper) : 0;
}
uintptr_t chr_of(uint32_t entity) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    return man ? coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kChrOfEntity)(man, &entity) : 0;
}
template <class Fn>
void each_called(uintptr_t man, Fn&& fn) {  // fn(call, entity): one of the story's characters who is on the way
    const uintptr_t head = peek::ptr_at(man + kCalled);
    uintptr_t node = head ? peek::ptr_at(head) : 0;
    for (int i = 0; node && node != head && i < 64; ++i, node = peek::ptr_at(node)) {
        const uintptr_t call = peek::ptr_at(node + 0x10);
        if (const uint32_t entity = peek::value<uint32_t>(call + kCalledEntity, 0)) fn(call, entity);
    }
}
bool is_called(uintptr_t man, uint32_t entity) {
    bool is = false;
    each_called(man, [&](uintptr_t, uint32_t who) { is = is || who == entity; });
    return is;
}
bool room_in_party() {  // as 6F8DB0 asks it
    const uintptr_t man = peek::global(addr::kGameMan), record = man ? peek::ptr_at(man + kPartyOfGameMan) : 0;
    return record && peek::value<int>(record + 0x1C, 0) < peek::value<int>(peek::global(addr::kCSSessionManager) + 0x170, 0);
}

// The host's own sign for that helper. Its script puts it there once the host has been near; the game keeps them in a tree
// ([+10h]: the head; a node: left, parent, right, +19h "is the head", +28h the sign).
uintptr_t sign_of(uintptr_t man, uint32_t entity) {
    const uintptr_t head = peek::ptr_at(man + 0x10);
    std::vector<uintptr_t> next{head ? peek::ptr_at(head + 8) : 0};
    for (int i = 0; !next.empty() && i < 256; ++i) {
        const uintptr_t node = next.back();
        next.pop_back();
        if (!node || node == head || peek::value<uint8_t>(node + 0x19, 1)) continue;
        const uintptr_t sign = peek::ptr_at(node + 0x28);
        if (sign && peek::value<uint32_t>(sign + kEntity, 0) == entity) return sign;
        next.push_back(peek::ptr_at(node));
        next.push_back(peek::ptr_at(node + 0x10));
    }
    return 0;
}

uint32_t entity_of(const uint8_t* type) { return peek::value<uint32_t>(reinterpret_cast<uintptr_t>(type) - kType + kEntity, 0); }

void as_the_others(const uint8_t* type) {  // a sign's type, in a session: plain_helper says why
    if (!rules::together() || !plain_helper(*type, entity_of(type))) return;
    LOG_INFO("[coop] Helpers: the sign of %u is a player's: from now on it is like the other helpers'", entity_of(type));
    *const_cast<uint8_t*>(type) = kHelperSign;
}

// The host's: a sign of our own that a friend's yes has used up, while the script puts one there only now that we are near.
bool used_up(const uint8_t* type) { return *type == kHelperSign && rules::together() && rules::state().host && g_called.has(entity_of(type)); }

void tell(uint64_t to, Kind kind, uint32_t entity, uint32_t on = 0, uint32_t off = 0) {  // to 0: everybody
    HelperMsg m{{proto::kMagic, proto::kHelpSign}, kind, entity, on, off};
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (!to || p.id == to) coop::session::send(p.id, &m, sizeof(m));
    }
}
void note_called(uint32_t entity, uint32_t on, uint32_t off) {
    if (g_called.add(entity, on, off, coop::game::now()) && rules::together()) tell(0, kTaken, entity, on, off);
}
void put_off(uint32_t flag, const char* why) {
    bool on = false;
    if (!flag || !flagstore::get(flag, &on) || !on) return;
    LOG_INFO("[coop] Helpers: %u, %s: %s", flag, why, flagstore::set_owners(flag, false) ? "off in our game too" : "ours stays");
}

// ---------------------------------------------------------------- a friend's game
bool opened(uintptr_t places, const uint8_t* type) {
    if (!rules::together_as_guest()) return false;
    Seen s;
    s.taken = g_taken.has(entity_of(type));
    s.friend_here = coop::game::sign_step() == coop::game::kNoSign && !coop::game::persons_world();
    s.host_calls = g_host_calls;
    s.storys = peek::value<uint8_t>(places + kStorys, 0) != 0;
    s.type = *type;
    s.white_may_come = peek::value<uint8_t>(places + kWhiteMayCome, 0) != 0;
    s.shut = peek::value<uint8_t>(peek::global(addr::kCSNetMan) + kNetShut, 1) != 0;
    if (!opens(s)) return false;
    s.helpers = helpers(signs());
    return opens(s);
}
bool __fastcall hk_may(uintptr_t places, const uint8_t* type) {
    as_the_others(type);
    if (coop::at<bool __fastcall(uintptr_t, const uint8_t*)>(addr::kSignKindMay)(places, type)) return !used_up(type);
    return opened(places, type);
}
bool __fastcall hk_may_why(uintptr_t places, const uint8_t* type, uint32_t* why) {
    if (coop::at<bool __fastcall(uintptr_t, const uint8_t*, uint32_t*)>(addr::kSignKindMayWhy)(places, type, why)) return !used_up(type);
    return opened(places, type);
}
void __fastcall hk_answered(uintptr_t man, uintptr_t sign) {
    const uint32_t entity = sign ? peek::value<uint32_t>(sign + kEntity, 0) : 0;
    if (!entity || !rules::together_as_guest()) {
        const uint32_t on = entity ? peek::value<uint32_t>(sign + kOn, 0) : 0, off = entity ? peek::value<uint32_t>(sign + kOff, 0) : 0;
        const uint8_t type = peek::value<uint8_t>(sign + kType, 0);
        const bool helper = entity && (type == kHelperSign || plain_helper(type, entity));
        coop::at<void __fastcall(uintptr_t, uintptr_t)>(addr::kSignCalls)(man, sign);
        if (helper && is_called(man, entity)) note_called(entity, on, off);
        return;
    }
    // The place in its block: ours, and how far the sign lies from us.
    coop::game::Place own;
    alignas(16) float here[4] = {};
    if (!coop::game::own_place(&own) || !ground::in_world(own, here)) return;
    HelperMsg m{{proto::kMagic, proto::kHelpSign}, kCall, entity, peek::value<uint32_t>(sign + kOn, 0), peek::value<uint32_t>(sign + kOff, 0),
                peek::value<uint8_t>(sign + kBy, 0), peek::value<uint8_t>(sign + kBounds, 0), {}};
    m.at.map = own.map;
    for (int i = 0; i < 3; ++i) m.at.pos[i] = own.pos[i] + peek::value<float>(sign + kPos + 4 * i, 0) - here[i];
    m.at.angle = peek::value<float>(sign + kAngle, 0);
    const bool sent = coop::session::send(coop::session::host_id(), &m, sizeof(m));
    LOG_INFO("[coop] Helpers: we call %u at a sign in %s: the host's game is asked%s", entity, coop::game::map_name(own.map).c_str(),
             sent ? "" : " (nobody to ask)");
}

// ---------------------------------------------------------------- the host's game
void call(uintptr_t man, const Wish& w) {
    const auto say = [&](const char* which) {
        const bool comes = is_called(man, w.m.entity);
        if (comes) note_called(w.m.entity, w.m.on, w.m.off);
        LOG_INFO("[coop] Helpers: %s has called %u (%s): %s", team::name(w.from).c_str(), w.m.entity, which,
                 comes ? "on the way" : "the game says no");
    };
    if (const uintptr_t ours = sign_of(man, w.m.entity)) {
        as_the_others(reinterpret_cast<const uint8_t*>(ours + kType));
        coop::at<void __fastcall(uintptr_t, uintptr_t)>(addr::kSignCalls)(man, ours);  // (the game takes this sign away when they come)
        return say("our own sign");
    }
    alignas(16) uint8_t sign[kSignSize] = {};
    alignas(16) float to[4] = {};
    coop::game::Place at;
    at.map = ground::tile_now(w.m.at.map);
    std::copy(std::begin(w.m.at.pos), std::end(w.m.at.pos), at.pos);
    if (!ground::in_world(at, to)) return;
    coop::at<uintptr_t __fastcall(void*)>(addr::kSignMake)(sign);
    const auto put = [&sign](uintptr_t to, const auto& value) { std::memcpy(sign + to, &value, sizeof(value)); };
    uint32_t number = 0;
    coop::at<uint32_t* __fastcall(uint32_t*)>(addr::kSignNumber)(&number);
    put(0, number);
    for (int i = 0; i < 3; ++i) put(kPos + 4 * i, to[i]);
    put(kAngle, w.m.at.angle);
    put(kType, kHelperSign);
    put(kBy, w.m.by);
    put(kBounds, w.m.bounds);
    put(kEntity, w.m.entity);
    put(kOn, w.m.on);
    put(kOff, w.m.off);
    coop::at<void __fastcall(uintptr_t, uintptr_t)>(addr::kSignCalls)(man, reinterpret_cast<uintptr_t>(sign));
    say("a sign we have not seen");
}
uint64_t __fastcall hk_add_call(uintptr_t man, uintptr_t sign) {
    if (rules::together()) {
        const uint32_t entity = peek::value<uint32_t>(sign + kEntity, 0);
        int others = 0;
        each_called(man, [&](uintptr_t call, uint32_t who) {
            const CallText text = text_of_call(who, entity);
            if (coop::write(call + kCalledText, &text, sizeof(text)) && who != entity) ++others;
        });
        if (others) LOG_INFO("[coop] Helpers: %u is called while %d of the story's characters are on the way: they still come", entity, others);
    }
    return coop::at<uint64_t __fastcall(uintptr_t, uintptr_t)>(addr::kAddCall)(man, sign);
}
void __fastcall hk_arrived(uintptr_t man, uint32_t player) {
    const uintptr_t data = coop::at<uintptr_t __fastcall(uint32_t)>(addr::kRecordOfNumber)(player);
    const uint32_t number = data ? peek::value<uint32_t>(data + kServerNumber, 0) : 0;
    if (arrival_ends_call(number)) return coop::at<void __fastcall(uintptr_t, uint32_t)>(addr::kEndCallOf)(man, player);
    if (const uint64_t on_the_way = peek::value<uint64_t>(man + kCalled + 8, 0)) {
        LOG_INFO("[coop] Helpers: player %u has arrived while %llu of the story's characters are on the way: they still come", player,
                 static_cast<unsigned long long>(on_the_way));
    }
}
void on_begin(coop::session::Role, uint32_t) {
    g_wishes.clear();
    g_host_calls = false;
    g_taken.clear();
    g_stay.clear();
}
void on_arrived(uint64_t id) {
    if (!rules::state().host) return;
    HelperMsg m{{proto::kMagic, proto::kHelpSign}, kMay};
    coop::session::send(id, &m, sizeof(m));
    for (const Taken::One& o : g_called.all()) {
        m.kind = kTaken;
        m.entity = o.entity, m.on = o.on, m.off = o.off;
        coop::session::send(id, &m, sizeof(m));
    }
}
void on_message(uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
    HelperMsg m;
    if (size != sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    if (rules::state().host) {
        const auto same = [&](const Wish& w) { return w.m.entity == m.entity; };
        if (m.kind != kCall || !sound(m.entity, m.on, m.off, m.at.pos, m.at.angle)) return;
        if (g_wishes.size() < 8 && std::none_of(g_wishes.begin(), g_wishes.end(), same)) g_wishes.push_back({from, m, coop::game::now()});
        return;
    }
    if (from != coop::session::host_id()) return;
    if (m.kind == kMay) g_host_calls = true, g_taken.clear();
    if (m.kind == kTaken) g_taken.add(m.entity, m.on, m.off, 0);
    if (m.kind == kFree) {
        g_taken.remove(m.entity);
        for (const uint32_t flag : {m.on, m.off}) put_off(flag, "off in the host's game");
    }
    if (m.kind == kFar) {
        std::wstring name, line = TR(L"{} is too far away from this sign");
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            if (p.id == from) name = p.char_name;
        }
        const size_t at = line.find(L"{}");
        text::show(tr_line(at == std::wstring::npos ? line : line.replace(at, 2, name)));
    }
}
void on_end() { on_begin(coop::session::Role::None, 0); }

}  // namespace

bool called(uint32_t entity) { return is_called(signs(), entity); }
bool loaded(uint32_t entity) { return chr_of(entity) != 0; }
bool clear_dead_sign(uint32_t entity) {
    const uintptr_t man = signs(), sign = man ? sign_of(man, entity) : 0;
    Sign s;
    s.stands = sign != 0;
    s.room = room_in_party();
    if (sign) each_called(man, [&](uintptr_t, uint32_t who) { (who == entity ? s.called : s.others) = true; });
    if (!dead_sign(s)) return false;
    coop::at<void __fastcall(uintptr_t, uint32_t)>(addr::kSignAway)(man, peek::value<uint32_t>(sign, 0));
    return true;
}

void world_put_back() {
    g_stay.clear();
    if (!rules::together()) return;
    for (const Taken::One& o : (rules::state().host ? g_called : g_taken).all()) {
        bool on = false, off = false;
        if (!flagstore::get(o.on, &on) || !flagstore::get(o.off, &off) || !on || off) continue;
        const uintptr_t chr = chr_of(o.entity);
        if (!chr || peek::health(chr, 0) > 0) g_stay.push_back(o);  // (not loaded here: the others see to it)
    }
}
void flags_cleared() {
    for (const Taken::One& o : g_stay) {
        LOG_INFO("[coop] Helpers: a rest while %u is out: %s", o.entity, flagstore::set_owners(o.on, true) ? "they stay" : "the flag did not go in");
    }
    g_stay.clear();
}

void world_starts_over() {  // (the signs stay shut until the host has loaded and says that they are free)
    for (const Taken::One& o : g_taken.all()) {
        for (const uint32_t flag : {o.on, o.off}) put_off(flag, "of the old world");
    }
}

void tick() {
    if (rules::state().active && !rules::state().host) {  // (in another's world: what was called in ours is over)
        g_wishes.clear();
        return g_called.clear();
    }
    if (g_wishes.empty() && g_called.all().empty()) return;
    const uintptr_t man = signs();
    const auto out = [man](const Taken::One& o) {
        bool on = false;
        return is_called(man, o.entity) || (flagstore::get(o.on, &on) && on);
    };
    g_called.tick(coop::game::now(), man && coop::game::standing() && !coop::game::on_trip(), out, [](const Taken::One& o) {
        LOG_INFO("[coop] Helpers: %u may be called again", o.entity);
        bool gone = false;
        if (rules::together()) tell(0, kFree, o.entity, o.on, flagstore::get(o.off, &gone) && !gone ? o.off : 0);
    });
    if (!rules::state().host) return g_wishes.clear();
    for (size_t i = 0; i < g_wishes.size();) {
        const Wish w = g_wishes[i];
        bool on = false;
        Asked a;
        a.standing = man && coop::game::standing() && !coop::game::on_trip();
        a.waited = coop::game::now() - w.since;
        if (a.standing) {
            a.out = is_called(man, w.m.entity) || (flagstore::get(w.m.on, &on) && on);
            a.loaded = chr_of(w.m.entity) != 0;
            a.helpers = helpers(man);
        }
        const Do what = next(a);
        if (what == Do::Wait) {
            ++i;
            continue;
        }
        g_wishes.erase(g_wishes.begin() + static_cast<std::ptrdiff_t>(i));
        if (what == Do::Call) call(man, w);
        if (what == Do::Forget) {
            LOG_INFO("[coop] Helpers: %s has called %u, who is here already, or two others are", team::name(w.from).c_str(), w.m.entity);
            if (a.out) note_called(w.m.entity, w.m.on, w.m.off);
            if (a.out) tell(w.from, kTaken, w.m.entity, w.m.on, w.m.off);
        }
        if (what == Do::Far) {
            LOG_INFO("[coop] Helpers: %s has called %u, who is not loaded here: we are too far away", team::name(w.from).c_str(), w.m.entity);
            HelperMsg m{{proto::kMagic, proto::kHelpSign}, kFar, w.m.entity};
            coop::session::send(w.from, &m, sizeof(m));
        }
    }
}

int install() {
    coop::session::Part part;
    part.name = "the helpers' signs";
    part.first = part.last = proto::kHelpSign;
    part.begin = &on_begin;
    part.arrived = &on_arrived;
    part.message = &on_message;
    part.end = &on_end;
    coop::session::add_part(part);
    int failed = 0;
    failed += !rules::redirect(addr::kSignShown, addr::kSignKindMay, reinterpret_cast<const void*>(&hk_may));
    failed += !rules::redirect(addr::kSignUsed, addr::kSignKindMayWhy, reinterpret_cast<const void*>(&hk_may_why));
    failed += !rules::redirect(addr::kSignAnswered, addr::kSignCalls, reinterpret_cast<const void*>(&hk_answered));
    failed += !rules::redirect(addr::kStoryCallAdded, addr::kAddCall, reinterpret_cast<const void*>(&hk_add_call));
    failed += !rules::redirect(addr::kArrivedEndsCall, addr::kEndCallOf, reinterpret_cast<const void*>(&hk_arrived));
    return failed;
}

}  // namespace coop::helpsigns
