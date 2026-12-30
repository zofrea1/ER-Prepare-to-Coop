// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Steam friends (friends.h), after src/ds3/coop/friends.cpp: its lines and its rules. Different here: friends are found by
// their words alone, a world is entered by a knock instead of a lobby, and no friends of friends come in.
// tests/er/friends_test.cpp runs it with stand-ins for Steam and the session.
#include "friends.h"

#include "game.h"
#include "lang.h"
#include "log.h"
#include "mapscreen.h"
#include "refusals.h"
#include "session.h"
#include "settingspage.h"
#include "steam.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

namespace coop::friends {
namespace {

// ---------------------------------------------------------------- the words
// One key, so that a friend never reads half of a change:  FORMAT PROTOCOL VERSION WORLD [PLAYERS LIMIT GRACE]
// WORLD: none; open (a friend may come in); asks (its password is needed); guest (in another player's world: whose is not
// said); door (the same, and its host lets the friends of its guests in); free (in free play, where friendship opens nothing). The last three only with FriendsSeeWhere. A reader passes over
// what stands behind the words it knows.
constexpr const char* kKey = "ptcer";
constexpr int kFormat = 1;
constexpr const char* kVersionLetters = "0123456789.-abcdefghijklmnopqrstuvwxyz";

enum class World { None, Open, Asks, Guest, Door, Free };
struct Words {
    uint32_t protocol = 0;
    std::string mod;
    World world = World::None;
    int players = 0, limit = 0;  // 0: not said
    uint32_t grace = 0;
};

// A version as it stands in the words, whatever it was.
std::string clean(std::string mod) {
    mod.erase(std::remove_if(mod.begin(), mod.end(), [](char c) { return !std::strchr(kVersionLetters, c); }), mod.end());
    return mod.empty() ? "0" : mod.substr(0, 15);
}

// Another player's words: nothing in them is trusted to have the form we write.
bool read_words(const std::string& s, Words* out) {
    std::istringstream in(s.substr(0, 128));
    int format = 0;
    std::string world;
    Words w;
    if (!(in >> format >> w.protocol >> w.mod >> world) || format != kFormat) return false;
    if (w.mod.size() > 15 || w.mod.find_first_not_of(kVersionLetters) != std::string::npos) return false;
    if (world == "open") {
        w.world = World::Open;
    } else if (world == "asks") {
        w.world = World::Asks;
    } else if (world == "guest") {
        w.world = World::Guest;
    } else if (world == "door") {
        w.world = World::Door;
    } else if (world == "free") {
        w.world = World::Free;
    }
    int players = 0, limit = 0;
    uint32_t grace = 0;
    if (in >> players >> limit >> grace && players >= 1 && players <= limit && limit <= session::kMaxSessionPlayers) {
        w.players = players;
        w.limit = limit;
        w.grace = grace;
    }
    *out = w;
    return true;
}

// ---------------------------------------------------------------- times, in seconds
constexpr double kPublishEvery = 2.0;     // our words are looked over this often (sent only when they changed)
constexpr double kListEvery = 60.0;       // the friends list is read anew
constexpr double kKnownEvery = 3.0;       // friends who play are read again, and the lines made
constexpr int kScanPerTick = 2;           // friends looked at per frame in between (one or two calls each, no traffic)
constexpr double kInviteFor = 10 * 60.0;  // an invitation stands this long
constexpr double kNoticeGap = 15 * 60.0;  // a friend is announced no more often than this
constexpr double kReads = 2.0;            // so long after a load an invitation is said: before the other lines, and where it is seen
constexpr double kOpenFor = 90.0;         // our world, opened for a friend: given up after this

// ---------------------------------------------------------------- state
struct Friend {
    std::string name;
    Words words;
    bool fake = false;  // a test's stand-in
};
struct Invite {
    double at = 0;
    uint32_t protocol = 0;
    std::string mod;
    bool told = false;       // it has been on the screen
    bool seen_open = false;  // their words have said that their world is up: when they no longer do, it is over
};
enum class State {
    Invites,        // invited us: A joins
    Join,           // their world is open: A joins
    JoinThere,      // they are in another player's, who lets in the friends of everybody there: A joins it
    CanInvite,      // in no world, and we host one: A invites
    OpenInvite,     // in no world, and we could open ours: A opens it and invites
    Invited,        // ... and we have
    InvitesBusy,    // invited us, but we are in a session
    OpenBusy,       // their world is open, but we are in a session
    Full,           // (known with FriendsSeeWhere only)
    NeedsPassword,  // in a world that asks friends for its password
    Guest,          // in another player's world
    FreePlay,       // in free play
    Playing,        // in no world, and we cannot open ours now
    OtherVersion,   // their game and ours do not play together
};
struct Slot {
    uint64_t id = 0;
    std::wstring name, grace, mod;
    State state = State::Playing;
    int players = 0, limit = 0;
    bool operator==(const Slot& o) const {
        return id == o.id && name == o.name && grace == o.grace && mod == o.mod && state == o.state && players == o.players &&
               limit == o.limit;
    }
};

Settings g_set;
bool g_started = false;

// Game thread.
std::vector<uint64_t> g_list;  // the friends list
size_t g_cursor = 0;
bool g_scanned = false;        // it has been looked through once
double g_list_at = -1e9, g_known_at = -1e9, g_publish_at = -1e9;
std::map<uint64_t, Words> g_playing;    // friends whose game has left words
std::map<uint64_t, Friend> g_fakes;
std::map<uint64_t, Invite> g_invites;   // friends who invited us
std::map<uint64_t, double> g_invited;   // friends we invited to the world that is open now
uint64_t g_pending = 0;                 // the friend to invite once the world we opened for them is up ...
double g_pending_at = 0;                // ... and since when
std::map<uint64_t, double> g_told_open, g_told_idle;  // friends announced: with a world to join; as playing
std::set<uint64_t> g_logged;
std::string g_published;

// The render thread reads these, the game thread writes them.
std::mutex g_lock;
std::vector<Slot> g_slots;
int g_total = 0;  // friends playing (may be more than the lines)
// What was chosen on the page: the friend and what the line offered, not its number (the lines may have moved since).
struct Request {
    uint64_t id = 0;
    State state = State::Playing;
} g_request;
std::vector<std::function<void()>> g_deferred;  // a test command's work, for the game thread

using game::now;

std::wstring fmt(const wchar_t* pattern, const std::wstring& arg) {
    std::wstring s(pattern);
    const size_t at = s.find(L"{}");
    if (at != std::wstring::npos) s.replace(at, 2, arg);
    return s;
}
std::wstring count(const wchar_t* pattern, int a, int b = 0) {
    wchar_t t[96];
    _snwprintf_s(t, _TRUNCATE, pattern, a, b);
    return t;
}
void put(wchar_t* out, int size, const std::wstring& s) {
    if (size > 0) wcsncpy_s(out, size, s.c_str(), _TRUNCATE);
}
std::string tag(uint64_t id) { return g_fakes.count(id) ? "a stand-in" : steam::tag(id); }

// ---------------------------------------------------------------- our own words
void publish() {
    const session::FriendWorld w = session::friend_world();
    std::string s = std::to_string(kFormat) + " " + std::to_string(g_set.protocol) + " " + g_set.mod + " " +
                    (w.free ? "free" : w.hosting ? w.open ? "open" : "asks" : w.door ? "door" : w.guest ? "guest" : "none");
    if (g_set.see_where && w.hosting) {
        s += " " + std::to_string(w.players) + " " + std::to_string(w.limit) + " " + std::to_string(w.grace);
    }
    if (s == g_published) return;
    steam::set_presence(kKey, s.c_str());
    g_published = s;
}

// ---------------------------------------------------------------- the friends
// (Which app Steam says they play is not compared: words under our key come from our mod alone.)
void look_at(uint64_t id) {
    Words w;
    if (steam::friend_app(id) != 0 && read_words(steam::friend_presence(id, kKey), &w)) {
        g_playing[id] = w;
    } else {
        g_playing.erase(id);
    }
}

std::map<uint64_t, Friend> everyone() {
    std::map<uint64_t, Friend> all = g_fakes;
    for (const auto& p : g_playing) all[p.first] = {steam::persona(p.first), p.second, false};
    // A friend who has invited us plays, also when their words have not come yet.
    for (const auto& i : g_invites) {
        if (all.count(i.first)) continue;
        Friend& f = all[i.first];
        f.name = steam::persona(i.first);
        f.words.protocol = i.second.protocol;
        f.words.mod = i.second.mod;
    }
    // Who is in the world we are in needs no line.
    for (const session::PeerInfo& p : session::peers()) all.erase(p.id);
    return all;
}

State state_of(uint64_t id, const Friend& f, bool hosting) {
    const bool busy = session::active();
    if (f.words.protocol != g_set.protocol) return State::OtherVersion;
    if (g_invites.count(id)) return busy ? State::InvitesBusy : State::Invites;
    switch (f.words.world) {
        case World::Open:
            if (f.words.limit && f.words.players >= f.words.limit) return State::Full;
            return busy ? State::OpenBusy : State::Join;
        case World::Asks: return State::NeedsPassword;
        case World::Guest: return State::Guest;
        case World::Door: return busy ? State::OpenBusy : State::JoinThere;
        case World::Free: return State::FreePlay;
        default: break;
    }
    if (g_invited.count(id) || g_pending == id) return State::Invited;
    if (hosting) return State::CanInvite;
    // (With FreePlay on our own world would be the free play world, and nobody is invited to that.)
    return !session::begin_refusal() && !session::free_play_on() ? State::OpenInvite : State::Playing;
}

void rebuild(const std::map<uint64_t, Friend>& all) {
    const bool hosting = session::friend_world().hosting;
    std::vector<Slot> slots;
    for (const auto& kv : all) {
        const Friend& f = kv.second;
        Slot s;
        s.id = kv.first;
        s.name = text::widen(f.name);
        s.mod = text::widen(f.words.mod);
        s.state = state_of(kv.first, f, hosting);
        s.players = f.words.players;
        s.limit = f.words.limit;
        if (f.words.grace) s.grace = mapscreen::grace_name(f.words.grace);
        slots.push_back(std::move(s));
        if (g_logged.insert(kv.first).second) LOG_INFO("[coop] Friends: %s plays Prepare to Co-op %s", tag(kv.first).c_str(), f.words.mod.c_str());
    }
    for (auto it = g_logged.begin(); it != g_logged.end();) {
        if (all.count(*it) || g_playing.count(*it)) {
            ++it;
            continue;
        }
        LOG_INFO("[coop] Friends: %s is no longer seen playing", steam::tag(*it).c_str());
        it = g_logged.erase(it);
    }
    std::stable_sort(slots.begin(), slots.end(), [](const Slot& a, const Slot& b) {
        return a.state != b.state ? a.state < b.state : _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    const int total = static_cast<int>(slots.size());
    if (slots.size() > kSlots) slots.resize(kSlots);
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        changed = total != g_total || !(slots == g_slots);
        g_slots = std::move(slots);
        g_total = total;
    }
    if (changed && settingspage_is_open()) settingspage_refresh();
}

// ---------------------------------------------------------------- the lines on the screen
constexpr const wchar_t* kMsgHowToJoin = TR(L"To join: the Co-op settings (F1, or Y in the start menu), then their name");

// Once for each friend, and again only after a while: whose world could be joined now, and who could be invited.
void notices(const std::map<uint64_t, Friend>& all) {
    const bool hosting = session::friend_world().hosting;
    if (!hosting && session::begin_refusal()) return;
    const double t = now();
    std::vector<std::pair<uint64_t, State>> fresh;
    for (const auto& kv : all) {
        const State state = state_of(kv.first, kv.second, hosting);
        const bool join = state == State::Join;  // (an invitation has had its line)
        if (!join && state != State::CanInvite && state != State::OpenInvite) continue;
        std::map<uint64_t, double>& told = join ? g_told_open : g_told_idle;
        const auto it = told.find(kv.first);
        if (it != told.end() && t - it->second < kNoticeGap) continue;
        told[kv.first] = t;
        fresh.push_back({kv.first, state});
    }
    if (fresh.size() > 2) {
        return session::tell(fmt(TR(L"{} of your friends are playing: see the Co-op settings (F1, or Y in the start menu)"),
                                 std::to_wstring(fresh.size())));
    }
    for (const auto& f : fresh) {
        const std::wstring name = text::widen(all.at(f.first).name);
        if (f.second != State::Join) {
            session::tell(TR(L"Your friend {} is playing: invite them from the Co-op settings"), name, tag(f.first));
            continue;
        }
        session::tell(TR(L"Your friend {} opened a world"), name, tag(f.first));
        session::tell(kMsgHowToJoin);
    }
}

// On entering the game a friend is named whatever they do. Those notices() speaks of have their line from there. True: a friend
// is playing.
bool on_entering(const std::map<uint64_t, Friend>& all) {
    const double t = now();
    std::vector<uint64_t> rest;
    for (const auto& kv : all) {
        const State state = state_of(kv.first, kv.second, false);
        if (state == State::Join || state == State::Invites || state == State::CanInvite || state == State::OpenInvite) continue;
        const auto told = g_told_idle.find(kv.first);
        if (told != g_told_idle.end() && t - told->second < kNoticeGap) continue;
        g_told_idle[kv.first] = t;
        rest.push_back(kv.first);
    }
    if (rest.size() > 2) {
        session::tell(fmt(TR(L"{} of your friends are playing: see the Co-op settings (F1, or Y in the start menu)"),
                          std::to_wstring(all.size())));
        return true;
    }
    for (uint64_t id : rest) {
        session::tell(TR(L"Your friend {} is playing Prepare to Co-op"), text::widen(all.at(id).name), tag(id));
    }
    return !all.empty();
}

// ---------------------------------------------------------------- joining and inviting
bool join(uint64_t id, bool through) {
    if (g_fakes.count(id)) {
        LOG_INFO("[coop] Friends: (a test's stand-in: nothing is joined)");
        return true;
    }
    if (const char* why = session::begin_refusal()) {
        LOG_INFO("[coop] Friends: %s cannot be joined now: %s", tag(id).c_str(), why);
        session::tell(refusals::line(refusals::Why::kNotReady));
        return false;
    }
    // (A join that did not begin keeps the invitation for the next press.)
    if (!session::join_friend(id, through)) return false;
    g_invites.erase(id);
    return true;
}

void invite(uint64_t id) {
    if (g_fakes.count(id) || session::invite_friend(id)) g_invited[id] = now();
}

void on_request() {
    Request r;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        std::swap(r, g_request);
    }
    if (!r.id) return;
    const std::map<uint64_t, Friend> all = everyone();
    const auto f = all.find(r.id);
    // What the line offered must still hold.
    if (f == all.end() || state_of(r.id, f->second, session::friend_world().hosting) != r.state) {
        LOG_INFO("[coop] Friends: the line that was chosen offers something else by now: nothing is done");
        return rebuild(all);
    }
    switch (r.state) {
        case State::Invites:
        case State::Join:
            LOG_INFO("[coop] Friends: the player chose %s (%s)", tag(r.id).c_str(), r.state == State::Invites ? "their invitation" : "join");
            join(r.id, false);
            break;
        case State::JoinThere:
            LOG_INFO("[coop] Friends: the player chose %s (join the world they are in)", tag(r.id).c_str());
            join(r.id, true);
            break;
        case State::CanInvite:
            LOG_INFO("[coop] Friends: the player chose %s (invite)", tag(r.id).c_str());
            invite(r.id);
            break;
        case State::OpenInvite:
            LOG_INFO("[coop] Friends: the player chose %s (open our world and invite)", tag(r.id).c_str());
            g_pending = r.id;
            g_pending_at = now();
            session::host();
            break;
        default: break;
    }
    rebuild(everyone());
}

void pending() {
    if (!g_pending) return;
    if (session::friend_world().hosting) {
        invite(g_pending);
    } else if (session::active() && now() - g_pending_at < kOpenFor) {
        return;
    } else {
        LOG_INFO("[coop] Friends: our world did not open; %s is not invited", tag(g_pending).c_str());
    }
    g_pending = 0;
}

// An invitation is the one line that somebody waits for an answer to, and it may come at the title or in a load. It is said once
// our character has stood in a world for a moment, first of all lines there, for as long as the invitation holds.
void tell_invites() {
    static double since = 0;
    if (!game::standing() || game::scene_plays()) {
        since = 0;
        return;
    }
    if (!since) since = now();
    if (now() - since < kReads) return;
    for (auto& i : g_invites) {
        if (i.second.told || i.second.protocol != g_set.protocol) continue;
        i.second.told = true;
        session::tell(session::kMsgInvitesYou, text::widen(steam::persona(i.first)), tag(i.first));
        session::tell(kMsgHowToJoin);
    }
}

// A friend's game has sent an invitation (the session has made sure that it is a friend's).
void on_invited(uint64_t from, uint32_t protocol, const std::string& mod) {
    if (!g_set.on || !g_started) return;
    for (const session::PeerInfo& p : session::peers()) {
        if (p.id == from) return;  // we are with them already
    }
    Invite& i = g_invites[from];
    const bool told = i.told;
    i = Invite{};
    i.told = told;
    i.at = now();
    i.protocol = protocol;
    i.mod = clean(mod);
    LOG_INFO("[coop] Friends: %s invites us (Prepare to Co-op %s, protocol %u)", tag(from).c_str(), i.mod.c_str(), protocol);
    rebuild(everyone());
    tell_invites();
    if (!i.told && protocol == g_set.protocol) LOG_INFO("[coop] Friends: said once our character stands in a world");
}

// What has gone out of date.
void forget() {
    const double t = now();
    for (auto it = g_invites.begin(); it != g_invites.end();) {
        const auto w = g_playing.find(it->first);
        const bool up = w != g_playing.end() && (w->second.world == World::Open || w->second.world == World::Asks);
        it->second.seen_open = it->second.seen_open || up;
        const bool fake = g_fakes.count(it->first) != 0;
        const bool over = !fake && ((it->second.seen_open && !up) || !steam::is_friend(it->first));
        it = over || t - it->second.at > kInviteFor ? g_invites.erase(it) : std::next(it);
    }
    if (!g_pending && !session::hosting()) g_invited.clear();  // the next world has its own
    for (auto it = g_invited.begin(); it != g_invited.end();) {
        it = t - it->second > kInviteFor ? g_invited.erase(it) : std::next(it);
    }
}

}  // namespace

// ---------------------------------------------------------------- the co-op's side
void start(const Settings& s) {
    g_set = s;
    g_set.mod = clean(s.mod);  // (a test's version may hold anything)
    LOG_INFO("[coop] Steam friends: %s", !s.on ? "off (ShowFriends): nothing is left for friends, read or listed"
             : s.see_where ? "friends who play are listed on the Co-op page; ours see that we play, whether our world is open, "
                             "how many are in it and our last grace"
                           : "friends who play are listed on the Co-op page; ours see that we play and whether our world is open");
}

void tick() {
    if (!g_set.on) return;
    if (!g_started) {
        if (!steam::ready() || !steam::self()) return;
        g_started = true;
        session::on_invited(&on_invited);
    }
    const double t = now();
    if (t - g_publish_at >= kPublishEvery) {
        g_publish_at = t;
        publish();
    }
    if (t - g_list_at >= kListEvery) {
        g_list_at = t;
        g_list = steam::friends();
        const std::set<uint64_t> still(g_list.begin(), g_list.end());
        for (auto it = g_playing.begin(); it != g_playing.end();) it = still.count(it->first) ? std::next(it) : g_playing.erase(it);
        if (g_list.empty()) g_scanned = true;
    }
    for (int i = 0; i < kScanPerTick && !g_list.empty(); ++i) {
        if (g_cursor >= g_list.size()) {
            g_cursor = 0;
            if (!g_scanned) LOG_INFO("[coop] Friends: %zu looked at, %zu play Prepare to Co-op", g_list.size(), g_playing.size());
            g_scanned = true;
        }
        look_at(g_list[g_cursor++]);
    }
    std::vector<std::function<void()>> deferred;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        deferred.swap(g_deferred);
    }
    for (const auto& fn : deferred) fn();
    on_request();
    pending();
    tell_invites();
    if (t - g_known_at < kKnownEvery && deferred.empty()) return;
    g_known_at = t;
    std::vector<uint64_t> known;
    for (const auto& p : g_playing) known.push_back(p.first);
    for (uint64_t id : known) look_at(id);
    forget();
    const std::map<uint64_t, Friend> all = everyone();
    rebuild(all);
    if (g_scanned) notices(all);
}

bool join_invited() {
    if (!g_set.on || !g_started) return false;
    const std::pair<const uint64_t, Invite>* latest = nullptr;
    for (const auto& i : g_invites) {
        if (g_fakes.count(i.first) || i.second.protocol != g_set.protocol) continue;
        if (!latest || i.second.at > latest->second.at) latest = &i;
    }
    if (!latest) return false;
    LOG_INFO("[coop] Friends: the join takes %s's invitation", tag(latest->first).c_str());
    join(latest->first, false);
    return true;
}

void join_best() {
    if (join_invited()) return;
    if (g_set.on && g_started) {
        for (const auto& f : everyone()) {
            if (f.second.fake || state_of(f.first, f.second, false) != State::Join) continue;
            join(f.first, false);
            return;
        }
    }
    LOG_INFO("[coop] Friends: no friend's world is open to us (%zu play)", g_playing.size());
    session::tell(TR(L"No friend's world is open to you right now"));
    session::tell_elsewhere();
}

bool looked() { return !g_set.on || (g_started && g_scanned); }
bool entry_notice() { return g_set.on && g_started && on_entering(everyone()); }

void tell_open_worlds() {
    if (!g_set.on || !g_started) return;
    const std::map<uint64_t, Friend> all = everyone();
    std::vector<uint64_t> open;
    for (const auto& kv : all) {
        const State state = state_of(kv.first, kv.second, false);
        if (state == State::Join || state == State::Invites) open.push_back(kv.first);
    }
    if (open.empty()) return;
    if (open.size() == 1) {
        session::tell(TR(L"Your friend {} has a world open to you"), text::widen(all.at(open[0]).name), tag(open[0]));
    } else {
        session::tell(fmt(TR(L"{} of your friends have worlds open to you"), std::to_wstring(open.size())));
    }
    session::tell(kMsgHowToJoin);
}

// ---------------------------------------------------------------- the Co-op page's lines (render thread)
namespace {
bool slot_at(int slot, Slot* out) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (slot < 0 || slot >= static_cast<int>(g_slots.size())) return false;
    *out = g_slots[slot];
    return true;
}
bool can_choose(State s) {
    return s == State::Invites || s == State::Join || s == State::JoinThere || s == State::CanInvite || s == State::OpenInvite;
}
}  // namespace

void row_summary(wchar_t* out, int size) {
    std::lock_guard<std::mutex> lock(g_lock);
    put(out, size, g_total ? count(tr(L"%d playing"), g_total) : std::wstring(tr(L"none playing right now")));
}

void help_summary(wchar_t* out, int size) {
    // (three lines of the page in every language, both parts together)
    std::wstring s = tr(L"Steam friends who are playing with this mod now are listed below. Choose one whose world is open to join "
                        L"without the password, or one who is in no world to invite them. ");
    s += g_set.see_where ? tr(L"They see that you play, whether your world is open, how many are in it and your last site of grace.")
                         : tr(L"They see that you play and whether your world is open, nothing more.");
    put(out, size, s);
}

bool slot_shown(int slot) {
    std::lock_guard<std::mutex> lock(g_lock);
    return slot >= 0 && slot < static_cast<int>(g_slots.size());
}

void slot_label(int slot, wchar_t* out, int size) {
    Slot s;
    put(out, size, slot_at(slot, &s) ? L"  " + s.name : std::wstring());
}

void slot_value(int slot, wchar_t* out, int size) {
    Slot s;
    if (!slot_at(slot, &s)) return put(out, size, L"");
    // (their last site of grace is in the help: with it the row was too long for its place in most languages)
    const std::wstring where = s.limit ? count(tr(L"%d of %d players"), s.players, s.limit) + L". " : std::wstring();
    switch (s.state) {
        case State::Invites: put(out, size, tr(L"invites you. A / Enter: join")); break;
        case State::Join: put(out, size, where + tr(L"A / Enter: join")); break;
        case State::JoinThere: put(out, size, tr(L"with others. A / Enter: join them")); break;
        case State::CanInvite: put(out, size, tr(L"A / Enter: invite to your world")); break;
        case State::OpenInvite: put(out, size, tr(L"A / Enter: open your world and invite")); break;
        case State::Invited: put(out, size, tr(L"invited")); break;
        case State::InvitesBusy: put(out, size, tr(L"invites you")); break;
        case State::OpenBusy: put(out, size, where + tr(L"their world is open")); break;
        case State::Full: put(out, size, where + tr(L"their world is full")); break;
        case State::NeedsPassword: put(out, size, where + tr(L"needs their password")); break;
        case State::Guest: put(out, size, tr(L"in another player's world")); break;
        case State::FreePlay: put(out, size, tr(L"in free play")); break;
        case State::OtherVersion: put(out, size, tr(L"on another version of the mod")); break;
        default: put(out, size, tr(L"playing, in no world")); break;
    }
}

void slot_help(int slot, wchar_t* out, int size) {
    Slot s;
    if (!slot_at(slot, &s)) return put(out, size, L"");
    std::wstring h;
    switch (s.state) {
        case State::Invites:
            h = tr(L"This friend invited you to their world. A or Enter joins it now, in your own body. No password is needed.");
            break;
        case State::Join:
            h = tr(L"This friend's world is open. A or Enter joins it now, in your own body. No password is needed.");
            break;
        case State::JoinThere:
            h = tr(L"This friend is in the world of another player, who lets in the friends of everyone there. A or Enter joins that "
                   L"world now, in your own body. No password is needed.");
            break;
        case State::CanInvite:
            h = tr(L"A or Enter invites this friend to your world. Their game tells them at once, and they join from their own "
                   L"Co-op settings without the password.");
            break;
        case State::OpenInvite:
            h = tr(L"A or Enter opens your world and invites this friend to it. Their game tells them at once, and they join from "
                   L"their own Co-op settings without the password.");
            break;
        case State::Invited:
            h = tr(L"You invited this friend. They join from their own Co-op settings; the invitation stands while your world is "
                   L"open.");
            break;
        case State::InvitesBusy:
        case State::OpenBusy: h = tr(L"To join this friend, leave the session you are in first."); break;
        case State::Full: h = tr(L"This friend's world holds no more players at the moment."); break;
        case State::NeedsPassword:
            h = tr(L"This friend's world lets in players with its password only. Ask them for it, or ask them to invite you or to "
                   L"turn on \"Friends join without the password\".");
            break;
        case State::Guest:
            h = tr(L"This friend is in the world of another player. Only the friends of that world's host come in without its "
                   L"password.");
            break;
        case State::FreePlay:
            h = tr(L"This friend is in the free play world, where nothing is saved. To go there too, set \"Who can join\" to Free play "
                   L"and use the Pilgrim's Lantern.");
            break;
        case State::OtherVersion:
            h = fmt(tr(L"This friend has Prepare to Co-op {}, which does not play together with yours. Both games need the same "
                       L"version."), s.mod);
            break;
        default: h = tr(L"This friend is playing in their own world."); break;
    }
    if (!s.grace.empty()) h += L" " + std::wstring(tr(L"Last grace: ")) + s.grace;
    put(out, size, h);
}

void slot_action(int slot) {
    Slot s;
    if (!slot_at(slot, &s) || !can_choose(s.state)) return;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_request.id = s.id;
        g_request.state = s.state;
    }
    if (s.state == State::Invites || s.state == State::Join || s.state == State::JoinThere) settingspage_set_open(false);  // watched in the game, not here
}

// ---------------------------------------------------------------- diagnostics
bool remote(const char* line, char* reply, size_t size) {
    char cmd[16] = "", a[16] = "", b[64] = "", c[16] = "";
    const int n = std::sscanf(line, "%15s %15s %63s %15s", cmd, a, b, c);
    if (n < 1 || std::strcmp(cmd, "friends") != 0) return false;
    const auto later = [](std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(g_lock);
        g_deferred.push_back(std::move(fn));
    };
    if (!g_set.on) {
        std::snprintf(reply, size, "friends: off (ShowFriends)");
    } else if (n == 4 && std::strcmp(a, "fake") == 0) {
        const std::string name = b, kind = c;
        later([name, kind] {
            static uint64_t next = 0;
            const uint64_t id = ++next;
            Friend f;
            f.name = name;
            f.fake = true;
            f.words.protocol = kind == "old" ? 0 : g_set.protocol;
            f.words.mod = kind == "old" ? "0.0.1" : g_set.mod;
            f.words.world = kind == "open" || kind == "full" || kind == "invite" ? World::Open
                            : kind == "asks"                                     ? World::Asks
                            : kind == "guest"                                    ? World::Guest
                            : kind == "door"                                     ? World::Door
                                                                                 : World::None;
            if (kind == "full") f.words.players = f.words.limit = session::kMaxSessionPlayers;
            g_fakes[id] = f;
            if (kind == "invite") {
                Invite& i = g_invites[id];
                i.at = now();
                i.protocol = g_set.protocol;
                i.mod = g_set.mod;
            }
        });
        std::snprintf(reply, size, "friends: a stand-in, %s", c);
    } else if (n == 2 && std::strcmp(a, "clear") == 0) {
        later([] {
            for (const auto& f : g_fakes) {
                g_invites.erase(f.first);
                g_invited.erase(f.first);
                g_logged.erase(f.first);
            }
            g_fakes.clear();
        });
        std::snprintf(reply, size, "friends: the stand-ins are gone");
    } else if (n == 3 && std::strcmp(a, "choose") == 0) {
        slot_action(std::atoi(b));
        std::snprintf(reply, size, "friends: line %d chosen", std::atoi(b));
    } else {
        later([] {
            LOG_INFO("[coop] Friends: our words \"%s\"; %zu on the list, %zu play, %zu invitation(s) to us, %zu of ours",
                     g_published.c_str(), g_list.size(), g_playing.size(), g_invites.size(), g_invited.size());
            const bool hosting = session::friend_world().hosting;
            for (const auto& f : everyone()) {
                LOG_INFO("[coop] Friends: %s: Prepare to Co-op %s (protocol %u), world %d, state %d, %d of %d players, grace %u",
                         tag(f.first).c_str(), f.second.words.mod.c_str(), f.second.words.protocol,
                         static_cast<int>(f.second.words.world), static_cast<int>(state_of(f.first, f.second, hosting)),
                         f.second.words.players, f.second.words.limit, f.second.words.grace);
            }
        });
        std::snprintf(reply, size, "friends: in the log");
    }
    return true;
}

}  // namespace coop::friends
