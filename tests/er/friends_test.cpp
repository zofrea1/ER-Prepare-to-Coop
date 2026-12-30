// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the Steam friends list (src/er/coop/friends.cpp) with stand-ins for Steam, the session and the page:
// what it leaves for friends and when it leaves nothing, what it makes of their words, and what a chosen line does. Who is
// let in is the session's: tests/er/session_test.cpp (friends, strangers, invited, friendsonly).
#include "../../src/er/coop/friends.h"
#include "../../src/er/coop/game.h"
#include "../../src/er/coop/mapscreen.h"
#include "../../src/er/coop/session.h"
#include "../../src/er/coop/steam.h"
#include "../../src/er/coop/text.h"

#include "lang.h"
#include "log.h"
#include "settingspage.h"

#include <cstdarg>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace {
double t_now = 1000;
bool t_stands = true, t_scene = false;
// Steam
struct Account {
    std::string name, words;
    uint32_t app = 1245620;
    bool is_friend = true;
};
std::map<uint64_t, Account> t_accounts;
int t_steam_calls = 0;
std::vector<std::pair<std::string, std::string>> t_presence;  // every call, in order
// the session
coop::session::FriendWorld t_world;
bool t_active = false, t_join_ok = true;
bool t_free_on = false;
const char* t_refusal = nullptr;
std::vector<coop::session::PeerInfo> t_peers;
std::vector<uint64_t> t_joined, t_joined_there, t_invited;
int t_hosted = 0;
std::vector<std::wstring> t_told;
int t_elsewhere = 0;  // the session was asked to say what else is open
void (*t_on_invited)(uint64_t, uint32_t, const std::string&) = nullptr;
bool t_page_open = true;
std::vector<std::string> t_log;

int g_failed = 0, g_checks = 0;
void check(bool ok, const char* what) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    std::printf("FAILED  %s\n", what);
}
}  // namespace

void log_write(const char*, const char* fmt, ...) {
    char line[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    t_log.push_back(line);
}
const wchar_t* tr(const wchar_t* english) { return english; }
bool settingspage_is_open() { return t_page_open; }
void settingspage_set_open(bool open) { t_page_open = open; }
void settingspage_refresh() {}

namespace coop::game {
double now() { return t_now; }
bool standing() { return t_stands; }
bool scene_plays() { return t_scene; }
}
namespace coop::text {
std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }
}
namespace coop::mapscreen {
std::wstring grace_name(uint32_t grace) { return grace == 76101 ? L"The First Step" : L""; }
}
namespace coop::steam {
bool ready() { return true; }
uint64_t self() { return 1; }
std::string tag(uint64_t id) { return "#" + std::to_string(id % 100); }
std::string persona(uint64_t id) {
    ++t_steam_calls;
    return t_accounts.count(id) ? t_accounts[id].name : std::string();
}
bool is_friend(uint64_t id) {
    ++t_steam_calls;
    return t_accounts.count(id) && t_accounts[id].is_friend;
}
std::vector<uint64_t> friends() {
    ++t_steam_calls;
    std::vector<uint64_t> out;
    for (const auto& a : t_accounts) {
        if (a.second.is_friend) out.push_back(a.first);
    }
    return out;
}
uint32_t friend_app(uint64_t id) {
    ++t_steam_calls;
    return t_accounts.count(id) ? t_accounts[id].app : 0;
}
void set_presence(const char* key, const char* value) {
    ++t_steam_calls;
    t_presence.push_back({key, value});
}
std::string friend_presence(uint64_t id, const char* key) {
    ++t_steam_calls;
    return std::string(key) == "ptcer" && t_accounts.count(id) ? t_accounts[id].words : std::string();
}
}  // namespace coop::steam
namespace coop::session {
bool active() { return t_active; }
bool free_play_on() { return t_free_on || t_world.free; }
bool hosting() { return t_world.hosting; }
const std::vector<PeerInfo>& peers() { return t_peers; }
FriendWorld friend_world() { return t_world; }
const char* begin_refusal() { return t_active ? "a session is on already" : t_refusal; }
bool join_friend(uint64_t id, bool through) {
    (through ? t_joined_there : t_joined).push_back(id);
    return t_join_ok;
}
bool invite_friend(uint64_t id) {
    t_invited.push_back(id);
    return true;
}
const wchar_t* const kMsgInvitesYou = L"{} invites you to their world";
void on_invited(void (*fn)(uint64_t, uint32_t, const std::string&)) { t_on_invited = fn; }
void host() {
    ++t_hosted;
    t_active = true;
}
std::string plain(const std::wstring& w) {
    std::string out;
    for (const wchar_t c : w) out += static_cast<char>(c);
    return out;
}
// As session.cpp's: the name on the screen, what stands for it in the log.
void tell(const std::wstring& english, const std::wstring& name, const std::string& logged) {
    std::wstring line = english;
    std::string in_log = plain(english);
    const size_t at = line.find(L"{}");
    if (at != std::wstring::npos) {
        line.replace(at, 2, name);
        in_log.replace(at, 2, logged.empty() ? plain(name) : logged);
    }
    t_told.push_back(line);
    t_log.push_back("(on the screen) " + in_log);
}
void tell_elsewhere() { ++t_elsewhere; }
}  // namespace coop::session

namespace {
using namespace coop;

void run(double seconds) {
    for (const double end = t_now + seconds; t_now < end; t_now += 0.1) friends::tick();
}
std::wstring line(int slot) {
    if (!friends::slot_shown(slot)) return L"-";
    wchar_t a[128], b[256];
    friends::slot_label(slot, a, 128);
    friends::slot_value(slot, b, 256);
    return std::wstring(a) + L": " + b;
}
std::wstring help(int slot) {
    wchar_t b[512];
    friends::slot_help(slot, b, 512);
    return b;
}
std::wstring summary() {
    wchar_t b[128];
    friends::row_summary(b, 128);
    return b;
}
int told(const wchar_t* part) {
    int n = 0;
    for (const auto& s : t_told) n += s.find(part) != std::wstring::npos;
    return n;
}
std::string published() { return t_presence.empty() ? "" : t_presence.back().second; }

void off() {
    t_accounts[70] = {"Anna", "1 1 0.1.0 open"};
    friends::Settings s;
    s.mod = "0.1.0";
    s.protocol = 1;
    friends::start(s);
    t_world.hosting = t_world.open = true;
    run(200);
    char reply[128] = "";
    friends::remote("friends fake Bob open", reply, sizeof(reply));
    friends::remote("friends", reply, sizeof(reply));
    run(5);
    check(!friends::join_invited(), "off: no invitation");
    check(t_steam_calls == 0 && t_presence.empty(), "off: Steam is asked nothing and told nothing");
    check(!t_on_invited, "off: nobody's invitation is heard");
    check(!friends::slot_shown(0) && t_told.empty(), "off: nobody is listed or announced");
    t_world = {};
    t_accounts.clear();
}

void words() {
    friends::Settings s;
    s.on = true;
    s.mod = "0.1 0\n";  // (a test's version: what would break the words is left out)
    s.protocol = 1;
    friends::start(s);
    run(5);
    check(published() == "1 1 0.10 none", "in no world");
    t_world.hosting = t_world.open = true;
    t_world.players = 2;
    t_world.limit = 6;
    t_world.grace = 76101;
    run(3);
    check(published() == "1 1 0.10 open", "a world: no place, no number of players");
    t_world.open = false;
    run(3);
    check(published() == "1 1 0.10 asks", "a world that asks for its password");
    t_world.hosting = false;
    t_world.guest = true;
    run(3);
    check(published() == "1 1 0.10 guest", "a guest: not whose world");
    t_world.door = true;
    run(3);
    check(published() == "1 1 0.10 door", "a guest whose host lets their friends in: not whose world either");
    t_world.door = false;
    run(3);
    const size_t before = t_presence.size();
    run(60);
    check(t_presence.size() == before, "nothing is sent without a change");
    s.see_where = true;
    s.mod = "0.1.0";
    friends::start(s);
    run(3);
    check(published() == "1 1 0.1.0 guest", "FriendsSeeWhere: a guest says no more");
    t_world.guest = false;
    t_world.hosting = t_world.open = true;
    run(3);
    check(published() == "1 1 0.1.0 open 2 6 76101", "FriendsSeeWhere: the host's grace and players");
    for (const auto& p : t_presence) check(p.first == "ptcer", "one key, and none that Steam shows or acts on");
    t_world = {};
    s.see_where = false;
    friends::start(s);
    run(3);
}

void list() {
    t_accounts[70] = {"Anna", "1 1 0.1.0 open 3 6 76101 something new"};
    t_accounts[71] = {"Bert", "1 1 0.1.0 none"};
    t_accounts[72] = {"Carl", "1 1 0.1.0 asks"};
    t_accounts[73] = {"Dora", "1 2 0.2.0 open"};
    t_accounts[74] = {"Emil", "1 1 0.1.0 guest"};
    t_accounts[75] = {"Fritz", "1 1 0.1.0 open 6 6 0"};
    t_accounts[76] = {"Other game", "1 1 0.1.0 open", 0};
    t_accounts[77] = {"No mod", ""};
    t_accounts[78] = {"Rubbish", "1 x"};
    t_accounts[79] = {"Newer form", "2 1 0.1.0 open"};
    t_accounts[80] = {"Stranger", "1 1 0.1.0 open", 1245620, false};
    run(70);
    check(summary() == L"6 playing", "six play");
    check(line(0) == L"  Anna: 3 of 6 players. A / Enter: join", "a world to join");
    check(help(0) == L"This friend's world is open. A or Enter joins it now, in your own body. No password is needed. "
                     L"Last grace: The First Step", "and its help, with their last site of grace");
    check(line(1) == L"  Bert: A / Enter: open your world and invite", "a friend in no world");
    check(line(2) == L"  Fritz: 6 of 6 players. their world is full", "full");
    check(line(3) == L"  Carl: needs their password", "a password");
    check(line(4) == L"  Emil: in another player's world", "a guest");
    check(line(5) == L"  Dora: on another version of the mod", "another version");
    check(help(5).find(L"0.2.0") != std::wstring::npos, "... which");
    // Announced: Anna's world and Bert, once.
    check(told(L"Your friend Anna opened a world") == 1 && told(L"Your friend Bert is playing") == 1, "announced once");
    check(told(L"Carl") + told(L"Dora") + told(L"Emil") + told(L"Fritz") + told(L"Stranger") == 0, "and nobody we cannot join or invite");
    t_accounts[81] = {"Gerd", "1 1 0.1.0 none"};
    run(70);
    check(summary() == L"7 playing" && !friends::slot_shown(6), "more friends than lines");
    t_accounts.erase(81);
    run(70);
    // Lines without an action do nothing.
    for (int i = 2; i < 6; ++i) friends::slot_action(i);
    run(1);
    check(t_joined.empty() && t_invited.empty() && !t_hosted, "a line that offers nothing does nothing");
    // A friend with others, whose host lets their friends in.
    t_accounts[74].words = "1 1 0.1.0 door";
    run(70);
    int emil = 0;
    while (emil < 6 && line(emil).find(L"Emil") == std::wstring::npos) ++emil;
    check(line(emil) == L"  Emil: with others. A / Enter: join them", "a friend with others can be joined");
    check(help(emil).find(L"No password is needed") != std::wstring::npos, "and the help says how");
    t_page_open = true;
    friends::slot_action(emil);
    check(!t_page_open, "that join closes the page too");
    run(1);
    check(t_joined.empty() && t_joined_there == std::vector<uint64_t>{74}, "it asks the friend, not a host");
    t_accounts[74].words = "1 1 0.1.0 guest";
    run(70);
    t_page_open = true;
    // A join.
    friends::slot_action(0);
    check(!t_page_open, "a join closes the page");
    run(1);
    check(t_joined == std::vector<uint64_t>{70}, "a chosen friend is joined, once");
    t_page_open = true;
    // The world closes between the drawing of the line and the press.
    friends::slot_action(0);
    t_accounts[70].words = "1 1 0.1.0 none";
    t_joined.clear();
    // (the press is read at the next frame, their words up to three seconds later: the knock then goes unanswered)
    run(5);
    check(line(0).find(L"Anna: A / Enter: open your world and invite") != std::wstring::npos, "the line follows");
    t_joined.clear();
    // Busy: in a session of ours as a guest.
    t_active = true;
    t_world.guest = true;
    t_accounts[70].words = "1 1 0.1.0 open";
    run(5);
    check(line(0) == L"  Anna: their world is open", "in a session: no join offered");
    friends::slot_action(0);
    run(1);
    check(t_joined.empty(), "... and none made");
    session::PeerInfo p;
    p.id = 70;
    t_peers = {p};
    run(5);
    check(line(0).find(L"Anna") == std::wstring::npos && summary() == L"5 playing", "who is with us has no line");
    t_peers.clear();
    t_active = false;
    t_world = {};
    run(5);
    // Nobody can be joined at the title.
    t_refusal = "no character stands in a world";
    run(5);
    const size_t lines = t_told.size();
    friends::slot_action(0);
    run(1);
    check(t_joined.empty() && t_told.size() == lines + 1, "not now: the player reads it");
    t_refusal = nullptr;
    friends::join_best();
    check(t_joined == std::vector<uint64_t>{70}, "the join button on friends alone takes the open world");
    t_joined.clear();
    t_accounts[70].words = "1 1 0.1.0 asks";
    run(5);
    t_told.clear();
    friends::join_best();
    check(t_joined.empty() && told(L"No friend's world is open to you right now") == 1, "and says when there is none");
    check(t_elsewhere == 1, "... and what else is open");
}

// What the session asks of the list on entering the game, and after a join that found no world (session::FriendLines).
void lines_for_the_session() {
    t_active = false;
    t_world = {};
    t_accounts.clear();
    run(70);
    t_told.clear();
    check(friends::looked() && !friends::entry_notice() && t_told.empty(), "nobody plays: the open worlds have the word");
    friends::tell_open_worlds();
    check(t_told.empty(), "and nobody's world is open");
    // A friend in a state that has no line of its own.
    t_accounts[90] = {"Nora", "1 1 0.1.0 asks"};
    run(70);
    check(told(L"Nora") == 0, "a world that asks for its password is not announced");
    check(friends::entry_notice() && told(L"Your friend Nora is playing Prepare to Co-op") == 1, "on entering the game she is named");
    check(friends::entry_notice() && told(L"Nora") == 1, "but not again a moment later");
    friends::tell_open_worlds();
    check(told(L"has a world open to you") == 0, "her world is not open to us");
    // One with an open world has had the line of notices().
    t_accounts[91] = {"Olaf", "1 1 0.1.0 open"};
    run(70);
    check(told(L"Your friend Olaf opened a world") == 1, "an open world is announced");
    t_told.clear();
    check(friends::entry_notice() && t_told.empty(), "and needs no second line");
    friends::tell_open_worlds();
    check(told(L"Your friend Olaf has a world open to you") == 1 && told(L"To join: the Co-op settings") == 1 && t_told.size() == 2, "after a join that found none: his, and the way there");
    t_accounts[92] = {"Pia", "1 1 0.1.0 open"};
    run(70);
    t_told.clear();
    friends::tell_open_worlds();
    check(told(L"2 of your friends have worlds open to you") == 1 && t_told.size() == 2, "two of them in one line");
    // Many at once.
    for (uint64_t i = 93; i < 97; ++i) t_accounts[i] = {"F" + std::to_string(i), "1 1 0.1.0 guest"};
    run(70);
    t_told.clear();
    check(friends::entry_notice() && told(L"7 of your friends are playing") == 1 && t_told.size() == 1, "many: one line for all");
    t_accounts.clear();
    run(70);
    t_told.clear();
}

void invitations() {
    t_told.clear();
    t_joined.clear();
    // A host invites.
    t_active = true;
    t_world.hosting = true;
    run(5);
    check(line(0) == L"  Bert: A / Enter: invite to your world", "a host can invite");
    t_page_open = true;
    friends::slot_action(0);
    check(t_page_open, "the page stays");
    run(5);
    check(t_invited == std::vector<uint64_t>{71} && line(0) == L"  Bert: invited", "invited once");
    t_active = false;
    t_world = {};
    run(5);
    check(line(0) == L"  Bert: A / Enter: open your world and invite", "the world is closed: the invitation with it");
    // Opened for a friend.
    t_invited.clear();
    friends::slot_action(0);
    run(5);
    check(t_hosted == 1 && t_invited.empty(), "the world opens first");
    t_world.hosting = true;
    run(1);
    check(t_invited == std::vector<uint64_t>{71}, "then the friend is invited");
    t_active = false;
    t_world = {};
    run(5);
    t_invited.clear();
    friends::slot_action(0);
    run(2);
    t_active = false;  // it did not open
    run(5);
    check(t_invited.empty() && line(0) == L"  Bert: A / Enter: open your world and invite", "no world, no invitation");
    // A friend invites us.
    t_told.clear();
    t_on_invited(72, 1, "0.1.0");
    t_on_invited(72, 1, "0.1.0");
    check(told(L"Carl invites you to their world") == 1, "said once");
    run(5);
    check(line(0) == L"  Carl: invites you. A / Enter: join", "first in the list, although their world asks for its password");
    t_join_ok = false;
    check(friends::join_invited(), "the join button takes it");
    t_join_ok = true;
    run(5);
    check(line(0) == L"  Carl: invites you. A / Enter: join", "a join that did not begin keeps it");
    t_joined.clear();
    friends::slot_action(0);
    run(5);
    check(t_joined == std::vector<uint64_t>{72} && line(0).find(L"Carl") == std::wstring::npos, "a join takes it up");
    t_on_invited(72, 1, "0.1.0");
    run(5);
    t_accounts[72].words = "1 1 0.1.0 none";
    run(5);
    check(!friends::join_invited(), "their world is closed: the invitation is over");
    t_on_invited(72, 1, "0.1.0");
    t_accounts[72].is_friend = false;
    run(70);
    check(!friends::join_invited(), "no friend any more: over");
    for (int i = 0; i < 6; ++i) check(line(i).find(L"Carl") == std::wstring::npos, "and no line");
    // Invited at the title: the line waits for the character, through the load, however long that takes.
    t_accounts[72].is_friend = true;
    t_accounts[72].words = "1 1 0.1.0 open 1 6 0";
    run(20);
    t_told.clear();
    t_stands = false;
    t_on_invited(72, 1, "0.1.0");
    run(200);
    check(t_told.empty(), "nothing is said where nobody reads it");
    t_stands = t_scene = true;
    run(5);
    check(told(L"Carl invites you to their world") == 0, "nor in a scene");
    t_scene = false;
    run(1);
    check(told(L"Carl invites you to their world") == 0, "nor in the first moment");
    run(3);
    check(told(L"Carl invites you to their world") == 1 && !t_told.empty() && t_told[0] == L"Carl invites you to their world",
          "said once the character stands, before every other line");
    run(30);
    check(told(L"Carl invites you to their world") == 1, "and once");
    // One that is over by then is not said any more.
    t_stands = false;
    t_joined.clear();
    check(friends::join_invited(), "the join button takes that one too");
    run(5);
    t_on_invited(72, 1, "0.1.0");
    run(5);
    t_accounts[72].words = "1 1 0.1.0 none";
    run(15);
    t_told.clear();
    t_stands = true;
    run(10);
    check(told(L"Carl invites you to their world") == 0, "their world is closed by then: nothing is said");
    t_accounts[72].is_friend = false;
    run(70);
    t_told.clear();
    t_on_invited(71, 9, "9.9\n%s");
    bool cleaned = false;
    for (const std::string& l : t_log) cleaned = cleaned || l.find("Co-op 9.9s, protocol 9") != std::string::npos;
    check(cleaned, "an invitation's version is cleaned for the log");
    run(1);
    check(t_told.empty() && !friends::join_invited(), "an invitation from another protocol is not offered");
}

// Free play: friendship opens nothing in it, and nobody is told that it does.
void free_play() {
    t_accounts.clear();
    t_told.clear();
    t_joined.clear();
    t_invited.clear();
    t_hosted = 0;
    t_active = false;
    t_world = {};
    t_accounts[90] = {"Free", "1 1 0.1.0 free"};
    t_accounts[91] = {"Idle", "1 1 0.1.0 none"};
    t_accounts[92] = {"Open", "1 1 0.1.0 open"};
    t_free_on = true;  // FreePlay on, and we are at home
    run(70);
    const auto of = [](const wchar_t* name) {
        for (int i = 0; i < friends::kSlots; ++i) {
            if (line(i).find(name) != std::wstring::npos) return i;
        }
        return -1;
    };
    check(of(L"Free") >= 0 && line(of(L"Free")) == L"  Free: in free play", "a friend in free play");
    check(help(of(L"Free")).find(L"where nothing is saved") != std::wstring::npos, "... and how to go there");
    check(line(of(L"Open")) == L"  Open: A / Enter: join", "a friend's ordinary world can be joined with FreePlay on");
    check(line(of(L"Idle")) == L"  Idle: playing, in no world", "our own world would be free play's: nobody is invited to that");
    check(told(L"Free") + told(L"Idle") == 0, "nothing is offered that cannot be done");
    friends::slot_action(of(L"Free"));
    friends::slot_action(of(L"Idle"));
    run(1);
    check(t_joined.empty() && t_invited.empty() && !t_hosted, "and nothing done");
    t_active = t_world.free = true;
    run(5);
    check(published().rfind("1 1 0.1.0 free", 0) == 0 && published().size() == 14, "our own words: in free play, no more");
    check(line(of(L"Open")) == L"  Open: their world is open", "in free play no friend's world is entered");
    t_active = t_free_on = false;
    t_world = {};
    run(5);
    check(line(of(L"Idle")) == L"  Idle: A / Enter: open your world and invite", "without it they can be invited");
}

void rubbish() {
    std::mt19937 r(3);
    static const char* const kParts[] = {"1", "2", "-1", "99999999999999", "0.1.0", "open", "asks", "guest", "none", "6", "7", "0",
                                         "%s%n", "\xff\xfe", "", "x"};
    for (int i = 0; i < 20000; ++i) {
        std::string s = r() % 2 ? "1 1 0.1.0 open" : "";
        for (unsigned k = r() % 9; k; --k) s += std::string(r() % 5 ? " " : "") + kParts[r() % 16];
        if (r() % 50 == 0) s += std::string(300, 'a');
        if (r() % 2) {
            s = "1 1 0.1.0 open";
            for (int k = 0; k < 3; ++k) s += " " + std::to_string(static_cast<int>(r() % (r() % 2 ? 11 : 90)) - 2);
        }
        t_accounts[71].words = s;
        t_now += 3.1;
        friends::tick();
        for (int k = 0; k < friends::kSlots; ++k) {
            const std::wstring l = line(k);
            if (l.find(L"Bert") == std::wstring::npos || l.find(L" players") == std::wstring::npos) continue;
            const size_t of = l.find(L" of ");
            const int limit = of == std::wstring::npos ? 1 : static_cast<int>(std::wcstol(l.c_str() + of + 4, nullptr, 10));
            check(limit >= 1 && limit <= session::kMaxSessionPlayers, "players of a session");
        }
    }
    check(true, "no crash");
}
}  // namespace

int main() {
    off();
    words();
    list();
    invitations();
    free_play();
    lines_for_the_session();
    rubbish();
    for (const std::string& l : t_log) {
        for (const char* name : {"Anna", "Bert", "Carl", "Dora", "Emil", "Fritz", "Nora", "Olaf", "Pia"}) {
            if (l.find(name) != std::string::npos) check(false, "a Steam name in the log");
        }
    }
    std::printf("friends: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
