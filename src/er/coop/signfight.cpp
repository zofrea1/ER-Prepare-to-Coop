// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The fights that begin at a sign (signfight.h), read in the game's code of 2.7.2.0 (er-port/gaps.md 13).
#include "signfight.h"

#include "../addr.h"
#include "../protocol.h"
#include "flagstore.h"
#include "game.h"
#include "hook.h"
#include "invasion.h"
#include "items.h"
#include "knell.h"
#include "partylist.h"
#include "peek.h"
#include "rests.h"
#include "rules.h"
#include "session.h"
#include "sessionpart.h"
#include "signway.h"
#include "summoned.h"
#include "team.h"
#include "text.h"
#include "worldflags.h"

#include "lang.h"
#include "log.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>

namespace coop::signfight {
namespace {

namespace proto = coop::protocol;

// Leda's people, and the player's own marks: in the fight, with one helper, with two or more.
constexpr uint32_t kLedasFight = signway::kLedasFight, kInFight = 7630, kOneHelper = 7631, kTwoHelpers = 7632, kWon = 4929;

#pragma pack(push, 1)
struct Request {  // the game's, 30h bytes
    uint8_t party, none[3];
    uint32_t entity, flag, goods, ceremony;
    int32_t region, guest_region[2];  // where we stand there; where two guests do
    uint8_t kind, more;
    uint16_t none2;
    uint32_t text, map, last;
};
struct SignMsg {
    proto::Header h;
    uint8_t kind, yes;
    uint32_t block;  // where the sender stands
    float pos[3];
    Request ask;     // Begins, Wish; Decided and NotNow, its flag only
    uint32_t fights;  // WhoFights: signway's bits; Comes and NotNow with a no: signway::Stays
};
#pragma pack(pop)
static_assert(sizeof(Request) == 0x30 && sizeof(SignMsg) == 5 + 2 + 4 + 12 + 0x30 + 4, "SignMsg on the wire");
enum Kind : uint8_t {
    kBegins,  // host -> guest: the fight begins, come if you can
    kComes,   // guest -> host: yes or no
    kAsFar,   // guest -> host: our load has come to the common wait
    kThere,   // everyone -> everyone: we are in a person's world, or not any more
    kWho,       // guest -> host: who fights?
    kWhoFights,  // host -> guest: these
    kDecided,    // host -> everyone: the fight (ask.flag) is won or lost
    kWish,       // guest -> host: I have said yes at this sign, begin it for us; yes: its flag is on in my game
    kNotNow      // host -> that guest: no
};

signway::Party g_party;
signway::LeftBehind g_left_behind;
uint32_t g_fight = 0;              // the last one that we have gone into
std::map<uint64_t, bool> g_there;  // the others
struct {
    uint32_t fight = 0;  // the sign that we have said yes at, and when
    double at = 0;
} g_wish;                          // a guest's
struct {
    bool on = false;
    uint64_t from = 0;
    SignMsg m{};
    double since = 0;
} g_wished;                        // the host's: a friend has, and we have not begun it yet
struct Missed {
    double since = 0;  // they are in there and we are not, 0: not so
    bool told = false;
};
std::map<uint64_t, Missed> g_missed;
bool g_counts = false;             // the host: from the sign to the end of the load
bool g_told = false;               // what we have said last of ourselves
bool g_along = false, g_was_in = false, g_said_as_far = false;  // a guest: we have said yes; we have come in
bool g_marked = false;                                          // ... and kInFight is on by us
double g_along_at = 0, g_asked_at = 0;
signway::Outcome g_outcome;
signway::Visit g_visit;
bool g_ours = false;                  // the last fight began in a session of ours, and we are not back from it
bool g_had_mark = false, g_won = false;
std::atomic<signway::Stand> g_stand{signway::Stand::None};
bool g_fire_said = false;  // the line on the screen
void(__fastcall* g_take_along)(uintptr_t, const Request*) = nullptr;

void tell(uint64_t to, Kind kind, bool yes, const Request* ask = nullptr, uint32_t fights = 0) {
    SignMsg m{{proto::kMagic, proto::kSignFight}, kind, yes, 0, {}, {}, fights};
    coop::game::Place at;
    if (coop::game::own_place(&at)) m.block = at.map, std::memcpy(m.pos, at.pos, sizeof(m.pos));
    if (ask) m.ask = *ask;
    coop::session::send(to, &m, sizeof(m));
}
uintptr_t party_record() {
    const uintptr_t man = peek::global(addr::kGameMan);
    return man ? peek::ptr_at(man + 0xD90) : 0;
}

// ---------------------------------------------------------------- how it stands
// The mark of the victory: the player's own, and in Leda's fight one of that empty world.
bool mark_is_on() {
    bool on = false;
    if (g_fight == kLedasFight) return flagstore::persons() && flagstore::get(kWon, &on) && on;
    const signway::Place* const p = signway::place_of(g_fight);
    return p && p->mark && flagstore::taken(p->mark);
}
void fight_begins(uint32_t fight) {
    g_fight = fight;
    g_outcome.begins(g_had_mark = mark_is_on());
    g_visit.begins(coop::game::now());
    g_ours = true;
    g_won = false;
    g_fire_said = false;
}
// A friend may have stood far from the sign, or anywhere in its dungeon, and a way back leads to where one stood. The host's
// scripts put the victor beside it: 2003[77], these two places in GameMan for one who visits another player's world.
void come_back_beside_the_sign() {
    const uint32_t region = signway::way_back(g_fight), map = signway::map_of_region(region);
    const uintptr_t man = peek::global(addr::kGameMan);
    if (!region || !man || peek::value<uint8_t>(man + 0xBCA, 0) != 2) return;
    coop::write(man + 0xB2C, &map, sizeof(map));
    coop::write(man + 0xB54, &region, sizeof(region));
    LOG_INFO("[coop] Sign: our way back leads beside the sign, %u in %s", region, coop::game::map_name(map).c_str());
}
void no_second_sword() {
    if (!signway::sword_was_had(g_fight, flagstore::taken(signway::kLedaIsWon), flagstore::taken(signway::kSwordIsHad))) return;
    flagstore::mark_taken(signway::kSwordIsHad, nullptr);
    LOG_INFO("[coop] Sign: we have won this fight before: its sword is ours already");
}
void visit_tick(bool there, bool loads) {
    // (on the way in the game may count us as there before the load has begun)
    if (g_visit.tick(there, loads || coop::game::sign_begins(), coop::game::now()) && rules::together_as_guest()) {
        come_back_beside_the_sign();
        no_second_sword();
    }
    if (there && !loads && !g_won && !g_had_mark && mark_is_on()) {
        g_won = true;
        LOG_INFO("[coop] Sign: the fight %u is won here", g_fight);
    }
    const bool fallen = rules::together() && peek::health(peek::player(), 1) <= 0;
    const uint32_t foe_fell = there && !loads ? signway::says_foe_fell(g_fight, rules::state().host, g_won, fallen) : 0;
    bool said = true;
    if (foe_fell && flagstore::get(foe_fell, &said) && !said) {
        said = flagstore::say_foe_fell(foe_fell);
        LOG_INFO("[coop] Sign: the fight %u is won and nobody's game has said that the foe fell, %u: %s", g_fight, foe_fell,
                 said ? "we do, the last words wait for it" : "REFUSED");
    }
    if (!there && !loads && !g_visit.in()) g_ours = g_won = false;
    worldflags::friend_in_there(there && rules::together() && rules::state().host && team::logic().sign_company());
}
// Those whose deaths give the mark have no health left, all of them, by the scripts' own count. (Leda's people have no such
// row: their mark comes in that moment.)
bool foes_are_down() {
    const signway::Place* const p = signway::place_of(g_fight);
    if (!p || !p->foes[0]) return false;
    constexpr int kAtLeast = 4, kAtMost = 5;
    const auto count = coop::at<int __fastcall(const uint32_t*, int, int)>(addr::kCountHp);
    for (const uint32_t foe : p->foes) {
        if (!foe) continue;
        const int all = count(&foe, kAtLeast, 0);
        if (all <= 0 || count(&foe, kAtMost, 0) != all) return false;
    }
    return true;
}
void outcome_tick(bool there, bool loads) {
    using signway::Stand;
    const Stand now = g_outcome.tick(there, loads, there && mark_is_on(), coop::game::way_home_begun(), there && !loads && foes_are_down()),
                before = g_stand.exchange(now);
    if (now == Stand::Decided && before != now) {
        LOG_INFO("[coop] Sign: the fight %u is decided: the friends' weapons hurt nobody any more", g_fight);
        Request fight{};
        fight.flag = g_fight;
        if (rules::state().host) tell(0, kDecided, true, &fight);
    }
    if (now != Stand::Open || g_fire_said) return;
    if (std::none_of(g_there.begin(), g_there.end(), [](const auto& other) { return other.second; })) return;
    g_fire_said = true;
    text::show(tr(L"Friendly fire is on in this fight"), 2);
}

// ---------------------------------------------------------------- can our player go now
bool talks() {
    const uintptr_t man = peek::global(addr::kCSWorldTalkMan);
    return man && peek::value<uint32_t>(man + 0x92D0, 0xFFFFFFFF) != 0xFFFFFFFF;
}
float metres_to(const SignMsg& m, const coop::game::Place& at) {
    return invasion::metres({m.block, {m.pos[0], m.pos[1], m.pos[2]}}, {at.map, {at.pos[0], at.pos[1], at.pos[2]}});
}
signway::Moment moment_beside(const SignMsg& m) {  // ... and whether we are beside who has sent this
    coop::game::Place at;
    signway::Moment now;
    now.standing = coop::game::standing() && !coop::game::on_trip() && coop::game::own_place(&at);
    now.alive = peek::health(peek::player(), 0) > 0;
    now.beside = signway::beside(m.block, at.map, metres_to(m, at));
    now.seated = rests::seated() || rests::resetting();
    now.menu = knell::menu_is_open();
    now.talk = talks();
    now.scene = coop::game::scene_plays();
    now.fights = knell::fighting() || team::logic().own().fight.on();
    return now;
}

// ---------------------------------------------------------------- the way in
// The game asks for a fight as for one who goes alone, except for Leda's people. While a session is open that is refused.
// Asked for as the party's it is let in, and then everybody in it is given the party's side. So each of ours gets the side of
// the place, before the load begins: the types of a player are made from it.
void take_side(uint8_t kind) {
    const signway::As as = signway::as_who(static_cast<signway::Side>(kind));
    const uintptr_t man = peek::global(addr::kGameMan), record = party_record();
    if (!as.join || !record) return;
    for (const uintptr_t at : {record + partylist::field(0x188), man + 0xD84}) coop::write(at, &as.join, sizeof(as.join));
    // (the last two: how the host, and how the guests, stand in each other's games)
    for (const uintptr_t at : {man + 0xD88, record + partylist::field(0x19C), record + partylist::field(0x19D)}) coop::write(at, &as.number, sizeof(as.number));
}
bool ask_for_fight(uintptr_t record, Request* ask, int* map) {
    return coop::at<bool __fastcall(uintptr_t, Request*, int*)>(addr::kAskForFight)(record, ask, map);
}
std::wstring with_name(const wchar_t* line, uint64_t id) {  // the line with that player's name in the place of its {}
    std::wstring name, text = line;
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.id == id) name = p.char_name;
    }
    const size_t at = text.find(L"{}");
    return tr_line(at == std::wstring::npos ? text : text.replace(at, 2, name));
}
void give_back(uint32_t fight) {
    if (!signway::gives_back(fight, items::count(signway::kBloodyFinger))) return;
    LOG_INFO("[coop] Sign: the fight has not begun, the finger that the sign took is given back: %s",
             items::give({{signway::kFesteringFinger, 1}}) ? "yes" : "NO, the bag has no room");
}
// A friend at a sign. The game would say "Unable to be summoned". Yes, and the request's first byte is 0: nobody hears of it.
bool ask_the_host(const Request& ask) {
    const double now = coop::game::now();
    if (g_wish.fight == ask.flag && now - g_wish.at < signway::kAnswerWait) return true;
    if (summoned::invaders() > 0) {
        text::show(tr(L"Not while an invader is in your world"));
        give_back(ask.flag);
        return true;
    }
    bool on = false;
    if (!flagstore::get(ask.flag, &on)) on = false;
    g_wish.fight = ask.flag;
    g_wish.at = now;
    LOG_INFO("[coop] Sign: we say yes to the fight %u: the host's game is asked to begin it", ask.flag);
    tell(coop::session::host_id(), kWish, on, &ask);
    return true;
}
void not_now(uint32_t fight, uint32_t why) {
    using signway::Stays;
    if (!fight || fight != g_wish.fight) return;
    g_wish.fight = 0;
    LOG_INFO("[coop] Sign: the host's game does not begin the fight %u (%u)", fight, why);
    give_back(fight);
    text::show(why == static_cast<uint32_t>(Stays::Far)    ? with_name(TR(L"{} is too far away from this sign"), coop::session::host_id())
               : why == static_cast<uint32_t>(Stays::Busy) ? std::wstring(tr(L"The host is busy, try again in a moment"))
                                                           : with_name(TR(L"The game does not let {} come along"), coop::session::host_id()), 2);
}
// The host's game, for the party. False: the request is as it was.
bool ask_for_party(uintptr_t record, Request* ask, int* map) {
    ask->party = 1;
    const bool yes = ask_for_fight(record, ask, map);
    LOG_INFO("[coop] Sign: the fight %u (side %d): %s", ask->flag, ask->kind, yes ? "we go in" : "the game says no");
    if (!yes) return ask->party = 0, false;  // (the caller's word to the player goes by it)
    g_party.begins(coop::game::now());  // (nobody is asked along to Ensha)
    fight_begins(ask->flag);
    take_side(ask->kind);
    return true;
}
// A player at a sign, and the host on the way to Ensha.
bool __fastcall hk_ask_for_fight(uintptr_t record, Request* ask, int* map) {
    if (rules::at_hosts() && !ask->party && signway::for_friends(ask->flag)) return ask_the_host(*ask);
    if (!rules::together() || !rules::state().host || ask->party) return ask_for_fight(record, ask, map);
    if (ask_for_party(record, ask, map)) return true;
    if (summoned::invaders() > 0) text::show(tr(L"Not while an invader is in your world"));
    give_back(ask->flag);
    return false;
}
// The one whose world it is, where they are the foe, pays the player at their end (9FE5D0). But the game counts the fight as lost
// in the first moment in which its own player is dead and that one still stands, for one player alone. In ours whoever has
// fallen wins with the others: until the team's end of it our fall is none here.
bool __fastcall hk_lost_by_fall(uintptr_t data) {
    if (!coop::at<bool __fastcall(uintptr_t)>(addr::kHasFallen)(data)) return false;
    const signway::Place* const p = signway::place_of(g_fight);
    if (!p || p->side == signway::Side::Help || !rules::together() || !team::logic().sign_fall_waits()) return true;
    static uint32_t said = 0;
    const uint32_t fall = team::logic().own().falls;
    if (said != fall) LOG_INFO("[coop] Sign: we have fallen, and the fight %u is not lost by it: its end pays us too", g_fight);
    said = fall;
    return false;
}
// Asked at every travel to the Hold, in a session and without one (signway.h, leads_to_ensha).
bool __fastcall hk_ensha_waits(uintptr_t man, const uint32_t* flag, const void* name) {
    const bool on = coop::at<bool __fastcall(uintptr_t, const uint32_t*, const void*)>(addr::kIsEventFlag)(man, flag, name);
    if (!on || *flag != signway::kEnshaComes) return on;
    bool fell = false;
    const bool guest = rules::together_as_guest();
    if (!flagstore::get(signway::kEnshaFell, &fell)) fell = false;
    if (signway::leads_to_ensha(on, fell, guest)) return true;
    LOG_INFO("[coop] Sign: Ensha waits in the Hold by the flag %u, and we go to the ordinary one: %s", *flag,
             guest ? "that is the host's way" : "we have that victory already");
    return false;
}
// (In the game's end of such a fight, which the scripts ask for after a victory alone.)
int __fastcall hk_ends_as(uintptr_t proxy) {
    if (rules::together() && coop::game::persons_world()) g_won = true;
    return signway::ends_as(coop::at<int __fastcall(uintptr_t)>(addr::kOwnJoinType)(proxy), rules::together(), rules::state().guest);
}

// ---------------------------------------------------------------- the host
void __fastcall hk_take_along(uintptr_t self, const Request* ask) {
    if (!rules::together() || !rules::state().host) return g_take_along(self, ask);
    g_party.begins(coop::game::now());
    fight_begins(ask->flag);
    g_counts = g_fight == kLedasFight;
    int n = 0;
    for (const coop::session::Member& m : coop::session::members()) {
        if (m.role != coop::session::Role::Guest) continue;
        Request r = *ask;
        const int32_t region = ask->guest_region[n++ % 2];
        if (region) r.region = region;
        g_party.ask(m.id);
        tell(m.id, kBegins, true, &r);
    }
    LOG_INFO("[coop] Sign: the fight %u begins, %d friends are asked along", ask->flag, n);
}
void try_wish() {
    using What = signway::Reply::What;
    const SignMsg& m = g_wished.m;
    const signway::Place* const p = signway::place_of(m.ask.flag);
    signway::Called c;
    c.known = p && p->mark && signway::for_friends(m.ask.flag) && static_cast<uint8_t>(p->side) == m.ask.kind;
    c.won = p && p->mark && flagstore::taken(p->mark);
    c.invader = summoned::invaders() > 0;
    c.apart = coop::game::persons_world() || coop::game::sign_begins();
    c.moment = moment_beside(m);
    c.waited = coop::game::now() - g_wished.since;
    signway::Reply reply = signway::reply_to(c);
    if (reply.what == What::Waits) return;
    g_wished.on = false;
    if (reply.what == What::Begins) {
        if (m.yes) flagstore::set_owners(m.ask.flag, true);  // (as the sign's script does in the game of who answers)
        Request r = m.ask;
        r.party = 0;
        int map = 0;
        LOG_INFO("[coop] Sign: %s has said yes to the fight %u: we begin it", team::name(g_wished.from).c_str(), r.flag);
        if (ask_for_party(party_record(), &r, &map)) {
            r.map = static_cast<uint32_t>(map);  // (as the game's own call has it, 5F2D1F)
            text::show(with_name(TR(L"{} goes into a fight, and you with them"), g_wished.from), 2);
            return hk_take_along(0, &r);
        }
        reply.why = signway::Stays::Game;
    }
    const char* const why = !c.known ? "it is not known here" : c.won ? "we have won it before" : c.invader ? "an invader is here"
                            : c.apart ? "we are in one" : signway::hindrance(c.moment);
    LOG_INFO("[coop] Sign: %s has said yes to the fight %u, and we do not begin it: %s", team::name(g_wished.from).c_str(), m.ask.flag,
             why ? why : "the game says no");
    Request fight{};
    fight.flag = m.ask.flag;
    tell(g_wished.from, kNotNow, false, &fight, static_cast<uint32_t>(reply.why));
}
void on_wish(uint64_t from, const SignMsg& m) {
    if (g_wished.on) {  // (two at once: the first one's fight takes the second along, or a no lets them try again)
        Request fight{};
        fight.flag = m.ask.flag;
        return tell(from, kNotNow, false, &fight, static_cast<uint32_t>(signway::Stays::Busy));
    }
    g_wished.on = true;
    g_wished.from = from;
    g_wished.m = m;
    g_wished.since = coop::game::now();
}
// The scripts have counted the session's members. What counts is who comes.
void count_helpers() {
    const int n = g_party.helpers();
    if (flagstore::taken(kOneHelper) == (n == 1) && flagstore::taken(kTwoHelpers) == (n == 2)) return;
    flagstore::mark_taken(kOneHelper, nullptr, n == 1);
    flagstore::mark_taken(kTwoHelpers, nullptr, n == 2);
    LOG_INFO("[coop] Sign: the fight counts %d helpers", n);
}

// A friend asks who fights. While our own scripts have not said it there is no answer: they ask again.
void say_who_fights(uint64_t to) {
    bool on = false;
    if (!coop::game::persons_world() || !flagstore::get(signway::kSaidWhoFights, &on) || !on) return;
    uint32_t bits = 0;
    for (int i = 0; i < signway::kWhoFightsCount; ++i) {
        if (flagstore::get(signway::who_fights(i), &on) && on) bits |= 1u << i;
    }
    tell(to, kWhoFights, true, nullptr, bits);
}

// ---------------------------------------------------------------- a guest
void go_along(bool on) {
    if (!on && g_marked) flagstore::mark_taken(kInFight, nullptr, false);
    g_along = on;
    g_along_at = coop::game::now();
    g_marked = g_was_in = g_said_as_far = false;
}
// The mark is on in the host's game alone while they fight, as in the game: with it on, a guest's scripts count the
// opponents by the guest's own marks 7640 to 7647, find none, and tell everybody that the fight is won (events 20010739
// and 20010775). The end's script (20012146) asks for it three seconds after the win, for the reward: from the win on it
// is on here too.
void mark_the_win() {
    bool won = false;
    if (g_marked || g_fight != kLedasFight || !flagstore::persons() || !flagstore::get(kWon, &won) || !won) return;
    g_marked = true;
    flagstore::mark_taken(kInFight, nullptr, true);
    LOG_INFO("[coop] Sign: the fight is won: its reward is ours too");
}
void ask_who_fights() {
    bool said = false;
    if (g_fight != kLedasFight || !flagstore::persons() || !flagstore::get(signway::kSaidWhoFights, &said) || said) return;
    const double now = coop::game::now();
    if (now - g_asked_at < signway::kAskWhoFights) return;
    g_asked_at = now;
    tell(coop::session::host_id(), kWho, true);
}
void hear_who_fights(uint32_t bits) {
    if (!g_along || !flagstore::persons()) return;
    flagstore::Received in(flagstore::Received::As::Fight);
    int n = 0;
    const auto put = [&](uint32_t flag) {
        bool on = false;
        if (!flagstore::get(flag, &on) || on) return;
        if (in.write(flag, true)) return void(++n);
        LOG_ERROR("[coop] Sign: %u, from the host's fight, is not written: %s", flag, in.why());
    };
    for (int i = 0; i < signway::kWhoFightsCount; ++i) {
        if ((bits >> i & 1) != 0 && signway::who_fights(i) != signway::kSaidWhoFights) put(signway::who_fights(i));
    }
    put(signway::kSaidWhoFights);
    if (n) LOG_INFO("[coop] Sign: the host's game says who fights (%06X): %d of it was new to us", bits, n);
}
struct {
    bool on = false;
    uint64_t host = 0;
    SignMsg m{};
    signway::Tries tries;
} g_invited;  // the host's fight that we are asked along to, until we have answered

void answer(const char* why, signway::Stays kind) {  // why: null, we come
    using signway::Stays;
    const uint64_t host = g_invited.host;
    g_invited.on = false;
    LOG_INFO("[coop] Sign: the host's fight %u begins: %s%s", g_invited.m.ask.flag, why ? "we stay: " : "we go with them", why ? why : "");
    tell(host, kComes, !why, nullptr, why ? static_cast<uint32_t>(kind) : 0);
    if (!why) return text::show(with_name(TR(L"{} goes into a fight, and you with them"), host), 2);
    text::show(with_name(kind == Stays::Far    ? TR(L"{} goes into a fight, but you are too far away to come along")
                         : kind == Stays::Game ? TR(L"{} goes into a fight, but the game does not let you come along")
                                               : TR(L"{} goes into a fight, but you are busy and stay behind"),
                         host), 2);
}
void stays_outside(uint64_t id, uint32_t kind) {  // the host reads it too
    using signway::Stays;
    if (kind != static_cast<uint32_t>(Stays::Far) && kind != static_cast<uint32_t>(Stays::Busy) && kind != static_cast<uint32_t>(Stays::Game)) return;
    text::show(with_name(kind == static_cast<uint32_t>(Stays::Far)    ? TR(L"{} is too far away to come along")
                         : kind == static_cast<uint32_t>(Stays::Game) ? TR(L"The game does not let {} come along")
                                                                      : TR(L"{} is busy and stays behind"),
                         id), 2);
}
void try_along() {
    const SignMsg& m = g_invited.m;
    const signway::Moment now = moment_beside(m);
    const char* why = signway::hindrance(now);
    signway::Stays kind = signway::stays_for(now);
    if (!why && !signway::for_friends(m.ask.flag)) return answer("this fight is not known here", signway::Stays::Game);
    if (!why) {
        Request r = m.ask;
        r.party = 1;
        r.guest_region[0] = r.guest_region[1] = 0;
        go_along(true);
        fight_begins(r.flag);
        if (ask_for_fight(party_record(), &r, nullptr)) {
            if (g_fight != kLedasFight) take_side(r.kind);  // (hers has no such kind)
        } else {
            go_along(false);
            g_visit.stays();
            why = summoned::invaders() > 0 ? "the game says no: it counts an invader here" : "the game says no";
            kind = signway::Stays::Game;
        }
    }
    if (!why || g_invited.tries.give_up(kind, coop::game::now())) answer(why, kind);
}
void come_along(uint64_t host, const SignMsg& m) {
    g_invited.on = true;
    g_invited.host = host;
    g_invited.m = m;
    g_invited.tries.begins(coop::game::now());
    try_along();
}
// The last step of the game's own way back into the host's world, as it takes it five seconds after the host's fall.
void go_back() {
    uint8_t data[0x48] = {};
    data[0x45] = 1;
    const uint8_t* at = data;
    const uintptr_t man = peek::global(addr::kScriptMan), proxy = man ? peek::ptr_at(man + 8) : 0;
    if (!proxy) return;
    LOG_INFO("[coop] Sign: the host is out of the fight, and we are still in it: we go back to their world");
    coop::at<void __fastcall(const uint8_t**, uintptr_t)>(addr::kBackFromFight)(&at, proxy);
}
void guest_tick(bool there, bool loads) {
    if (g_invited.on && g_invited.tries.due(coop::game::now())) try_along();
    const auto host = g_there.find(coop::session::host_id());
    const bool host_there = host != g_there.end() && host->second;
    if (g_left_behind.tick(there && !loads && !coop::game::way_home_begun(), host_there, coop::game::now())) go_back();
    if (!g_along) return;
    g_was_in = g_was_in || there;
    if (there && !loads) ask_who_fights(), mark_the_win();
    if (there || loads || (!g_was_in && coop::game::now() - g_along_at < signway::kAloneFor)) return;
    LOG_INFO("[coop] Sign: %s", g_was_in ? "we are back in the host's world" : "the way into the fight did not begin");
    if (!g_was_in) tell(coop::session::host_id(), kComes, false);
    go_along(false);
}

// ---------------------------------------------------------------- the load's common wait
signway::Way way() {
    return coop::game::sign_begins() ? signway::Way::In : signway::Way::Back;
}
bool goes_on(bool game, bool awaited) {
    if (!signway::goes_on(game, rules::together(), way(), awaited)) return false;
    if (!game) {
        LOG_INFO("[coop] Sign: the load %s a person's world waits for nobody who stays outside",
                 way() == signway::Way::In ? "into" : "out of");
    }
    return true;
}
bool __fastcall types_said(uintptr_t list) {
    return goes_on(coop::at<bool __fastcall(uintptr_t)>(addr::kTypesSaid)(list), g_party.awaited(coop::game::now()));
}
// A guest on the way in is there because the host's game took it along: that one answers.
bool __fastcall types_go(uintptr_t seconds, uintptr_t time) {
    if (rules::together_as_guest() && way() == signway::Way::In && !g_said_as_far) {
        g_said_as_far = true;
        tell(coop::session::host_id(), kAsFar, true);
    }
    return goes_on(coop::at<bool __fastcall(uintptr_t, uintptr_t)>(addr::kTypesGo)(seconds, time), true);
}
// Event 4063, "I leave", from one who has fallen there: in a session of ours nobody leaves.
bool __fastcall tell_fallen(uintptr_t proxy, uint32_t event, uint32_t a, uint32_t b) {
    if (rules::together()) return true;
    return coop::at<bool __fastcall(uintptr_t, uint32_t, uint32_t, uint32_t)>(addr::kScriptTell)(proxy, event, a, b);
}

// ---------------------------------------------------------------- the part of the session
void on_begin(coop::session::Role, uint32_t) {
    g_party = {};
    g_there.clear();
    g_missed.clear();
    g_counts = g_told = g_invited.on = g_wished.on = false;
    g_wish.fight = 0;
    g_outcome.begins(false);
}
void on_joined(uint64_t id) {
    if (g_told) tell(id, kThere, true);
}
void on_left(uint64_t id) {
    g_party.left(id);
    g_there.erase(id);
    g_missed.erase(id);
}
void on_message(uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
    SignMsg m;
    if (size != sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    const bool host = from == coop::session::host_id();
    switch (m.kind) {
        case kBegins:
            if (host && rules::together_as_guest()) g_wish.fight = 0, come_along(from, m);
            break;
        case kComes:
            LOG_INFO("[coop] Sign: %s %s", team::name(from).c_str(), m.yes ? "comes along" : "stays outside");
            g_party.answered(from, m.yes != 0);
            if (!m.yes && rules::state().host) stays_outside(from, m.fights);
            break;
        case kAsFar: g_party.as_far(from); break;
        case kWho:
            if (rules::state().host) say_who_fights(from);
            break;
        case kWhoFights:
            if (host) hear_who_fights(m.fights);
            break;
        case kDecided:
            if (host && g_along && m.ask.flag == g_fight) g_outcome.decided();
            break;
        case kWish:
            if (rules::state().host) on_wish(from, m);
            break;
        case kNotNow:
            if (host) not_now(m.ask.flag, m.fights);
            break;
        case kThere:
            g_there[from] = m.yes != 0;
            LOG_INFO("[coop] Sign: %s is %s", team::name(from).c_str(), m.yes ? "in a person's world" : "back in the host's world");
            break;
        default: break;
    }
}

// Somebody is in a fight of their own (Ensha's in the Roundtable Hold), and nobody here can see them: we read why, and when they
// are back. Not at once: a friend who goes along comes in a little later than the first.
void missed_tick(bool there, bool loads) {
    constexpr double kStays = 4.0;
    const double now = coop::game::now();
    for (const auto& [id, theirs] : g_there) {
        Missed& m = g_missed[id];
        if (there || g_along) {
            m = {};
        } else if (loads) {
            if (m.since) m.since = now;
        } else if (!theirs) {
            if (std::exchange(m, Missed{}).told) coop::session::fights_elsewhere(id, false);
        } else if (!m.since) {
            m.since = now;
        } else if (!m.told && now - m.since >= kStays) {
            m.told = true;
            coop::session::fights_elsewhere(id, true);
        }
    }
}

}  // namespace

bool along() { return g_along; }
uint32_t fight() { return g_visit.in() ? g_fight : 0; }
bool won() { return g_won && g_visit.in(); }
bool keeps_runes() { return g_ours && coop::game::persons_world(); }
signway::Stand stand() { return g_stand; }

bool apart(uint64_t id) {
    // An invader is told nothing of these fights and is in none (sessionpart.h): there the session's word stands for it.
    if (coop::session::invader()) {
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            if (p.id == id) return p.elsewhere;
        }
        return false;
    }
    const auto it = g_there.find(id);
    return rules::together() && (it != g_there.end() && it->second) != coop::game::persons_world();
}

void tick() {
    const bool there = coop::game::persons_world(), loads = coop::game::loading() || coop::game::on_trip();
    visit_tick(there, loads);
    if (!rules::together()) {
        // (the session ended while we were in there)
        if (g_along && !loads && !there) go_along(false);
        g_stand = signway::Stand::None;
        return;
    }
    if (there != g_told) tell(0, kThere, g_told = there);
    missed_tick(there, loads);
    outcome_tick(there, loads);
    if (rules::state().guest) return guest_tick(there, loads);
    if (g_wished.on) try_wish();
    if (!g_counts) return;
    count_helpers();
    if (there && !loads) g_counts = false;
}

int install() {
    coop::session::Part part;
    part.name = "the fights of the signs";
    part.first = part.last = proto::kSignFight;
    part.begin = &on_begin;
    part.joined = &on_joined;
    part.message = &on_message;
    part.left = &on_left;
    coop::session::add_part(part);
    int failed = 0;
    failed += !rules::redirect(addr::kSignAsks, addr::kAskForFight, reinterpret_cast<const void*>(&hk_ask_for_fight));
    failed += !rules::redirect(addr::kHoldAsks, addr::kAskForFight, reinterpret_cast<const void*>(&hk_ask_for_fight));
    failed += !rules::redirect(addr::kEnshaWaits, addr::kIsEventFlag, reinterpret_cast<const void*>(&hk_ensha_waits));
    failed += !rules::redirect(addr::kFightEndsAs, addr::kOwnJoinType, reinterpret_cast<const void*>(&hk_ends_as));
    failed += !rules::redirect(addr::kAskTypesSaid, addr::kTypesSaid, reinterpret_cast<const void*>(&types_said));
    failed += !rules::redirect(addr::kAskTypesGo, addr::kTypesGo, reinterpret_cast<const void*>(&types_go));
    failed += !rules::redirect(addr::kAskLostByFall, addr::kHasFallen, reinterpret_cast<const void*>(&hk_lost_by_fall));
    failed += !rules::redirect(addr::kTellFallenHelper, addr::kScriptTell, reinterpret_cast<const void*>(&tell_fallen));
    failed += !rules::detour(addr::kTakeHelpersAlong, reinterpret_cast<void*>(&hk_take_along), reinterpret_cast<void**>(&g_take_along));
    return failed;
}

}  // namespace coop::signfight
