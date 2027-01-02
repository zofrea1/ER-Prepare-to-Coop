// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The Co-op page (src/er/coop/coopmenu.cpp) with the FPS Unlock's settings page, without the game: a session of our own
// making, keys pressed as the page reads them, the INI it writes, and pictures of what it shows.
//
//   coopmenu_test.exe FOLDER [nofriends]   FOLDER gets the BMPs and the INI. Exit code 0: all checks passed.
//   nofriends: the page with the friends list off (ShowFriends). Run both.
//   lang CODE: only pictures of the pages in that language, CODE-....bmp (the friends' own lines are the test's, in English).
#include "coop/activity.h"
#include "coop/coopmenu.h"
#include "coop/friends.h"
#include "coop/overlay.h"
#include "coop/refusals.h"
#include "coop/team.h"

#include "lang.h"
#include "log.h"
#include "settingspage.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// ---------------------------------------------------------------- the session's side, as the test sets it
namespace {
bool t_active = false, t_in = false, t_hosting = false, t_invader = false;
std::vector<coop::session::PeerInfo> t_peers;
uint64_t t_host = 0;
coop::session::Config t_cfg;
int t_reconfigured = 0;
std::vector<int> t_acts;
bool t_friends_only = false;
int t_spirits = -1;
int t_warps = -1;
int t_smooth = -1;
int t_vicinity = -1;
coop::worldwords::Question t_asks;
}  // namespace
namespace coop::session {
FriendWorld friend_world() { return {}; }
worldwords::Question question(bool) { return t_asks; }
bool active() { return t_active; }
bool in_session() { return t_in; }
bool hosting() { return t_hosting; }
bool invader() { return t_invader; }
const std::vector<PeerInfo>& peers() { return t_peers; }
uint64_t world_owner() { return t_host; }
void reconfigure(const Config& cfg) {
    t_cfg = cfg;
    ++t_reconfigured;
}
}  // namespace coop::session
namespace coop::overlay {
std::vector<std::wstring> t_notice, t_lines;
void set_notice(const std::vector<std::wstring>& lines) { t_notice = lines; }
void set_lines(const std::vector<std::wstring>& lines) { t_lines = lines; }
}  // namespace coop::overlay
namespace coop::friends {
// Two friends, as the list would show them (tests/er/friends_test.cpp has the list itself).
int t_chosen = -1;
void put(wchar_t* out, int size, const wchar_t* s) { wcsncpy_s(out, size, s, _TRUNCATE); }
void row_summary(wchar_t* out, int size) { put(out, size, L"2 playing"); }
void help_summary(wchar_t* out, int size) { put(out, size, L"Your Steam friends who are playing are listed below this line."); }
bool slot_shown(int slot) { return slot < 2; }
void slot_label(int slot, wchar_t* out, int size) { put(out, size, slot ? L"  Second friend" : L"  First friend"); }
void slot_value(int slot, wchar_t* out, int size) { put(out, size, slot ? L"needs their password" : L"A / Enter: join"); }
void slot_help(int, wchar_t* out, int size) { put(out, size, L"This friend's world is open."); }
void slot_action(int slot) { t_chosen = slot; }
}  // namespace coop::friends
namespace coop::activity {
// The activity page's numbers, made up (tests/activityweb_test.cpp has the reading of the real ones).
int t_pages = 0;
void row_now(wchar_t* out, int size) { friends::put(out, size, L"12 playing, 5 worlds"); }
void help_now(wchar_t* out, int size) { friends::put(out, size, L"12 playing with Prepare to Co-op in 5 worlds."); }
void row_open(wchar_t* out, int size) { friends::put(out, size, L"2 worlds, 5 players"); }
void help_open(wchar_t* out, int size) { friends::put(out, size, L"Worlds without a password."); }
void row_free(wchar_t* out, int size) { friends::put(out, size, L"1 world, 4 players"); }
void help_free(wchar_t* out, int size) { friends::put(out, size, L"The one world for everyone."); }
void row_page(wchar_t* out, int size) { friends::put(out, size, L"open"); }
void open_page() { ++t_pages; }
}  // namespace coop::activity
namespace coop::team {
// Nobody dies in this test: the team is empty, and nothing is asked of the game.
struct NoGame : teamlogic::Game {
    double now() override { return 0; }
    void send(teamlogic::Id, const teamlogic::Message&) override {}
    bool in_world() override { return false; }
    bool resetting() override { return false; }
    void reset_world() override {}
    bool mark(uint32_t) override { return false; }
    void death_goes_on(teamlogic::Release) override {}
    bool can_show(teamlogic::Id) override { return false; }
    void show(teamlogic::Id) override {}
    void nobody_to_show() override {}
    void reload_goes(teamlogic::Reload) override {}
    void fight_lost(const teamlogic::Fight&) override {}
    bool fight_runs(const teamlogic::Fight&) override { return false; }
    bool bosses_dead(const teamlogic::Fight&) override { return false; }
    void refused(teamlogic::Id) override {}
    void scene_goes_on() override {}
    void teammate_died(teamlogic::Id) override {}
    void fight_begun(teamlogic::Id, const teamlogic::Fight&) override {}
    void rested(teamlogic::Id, teamlogic::Why, uint32_t) override {}
    void log(const std::string&) override {}
    std::string name(teamlogic::Id) override { return ""; }
};
teamlogic::Team& logic() {
    static NoGame game;
    static teamlogic::Team team(game);
    return team;
}
}  // namespace coop::team
extern const LangBlob kCoopLang[];    // coop_lang_data.cpp
extern const LangBlob kCoopLangEr[];  // coop_lang_er.cpp

namespace {
int g_failed = 0, g_checks = 0;
void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) ++g_failed;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

std::map<int, bool> g_keys;
bool key(int vk) { return g_keys[vk]; }
void frame() {
    SettingsPageInput in;
    in.keyboard = true;
    in.key = &key;
    settingspage_frame(in);
}
void press(int vk) {
    g_keys[vk] = true;
    frame();
    g_keys[vk] = false;
    frame();
}
void type(const char* s) {
    for (; *s; ++s) press(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
}
void tick() {
    Sleep(260);  // (the page's copy is made four times a second)
    coop::coopmenu::tick();
}
void open_first() {
    if (settingspage_is_open()) settingspage_set_open(false);
    frame();
    settingspage_set_open(true);
    frame();
    press('Q');  // the page opens on the row it was left on; a change of the page (to itself) goes to the first
}

std::wstring g_dir;
void picture(const wchar_t* name) {
    const SettingsPageImage* p = settingspage_panel(1920, 1080);
    if (!p || !p->bits) return check(false, "a picture of the page");
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof(ih);
    ih.biWidth = p->w;
    ih.biHeight = -p->h;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + p->w * p->h * 4;
    if (FILE* f = _wfopen((g_dir + name).c_str(), L"wb")) {
        std::fwrite(&fh, sizeof(fh), 1, f);
        std::fwrite(&ih, sizeof(ih), 1, f);
        std::fwrite(p->bits, 4, static_cast<size_t>(p->w) * p->h, f);
        std::fclose(f);
    }
}
std::string ini(const char* name) {
    std::ifstream f(g_dir + L"test.ini");
    std::string line, found = "(no line)";
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        const auto trim = [](std::string& s) {
            while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) s.pop_back();
            while (!s.empty() && s.front() == ' ') s.erase(0, 1);
        };
        trim(k);
        trim(v);
        if (k == name) found = v;
    }
    return found;
}
coop::session::PeerInfo peer(uint64_t id, const char* name, const wchar_t* character, int level, int ping) {
    coop::session::PeerInfo p;
    p.id = id;
    p.name = name;
    p.char_name = character;
    p.soul_level = level;
    p.rtt_ms = ping;
    return p;
}
void down(int n) {
    for (int i = 0; i < n; ++i) press(VK_DOWN);
}
void act(coop::coopmenu::Action a) { t_acts.push_back(static_cast<int>(a)); }
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    const bool friends = argc < 3 || wcscmp(argv[2], L"nofriends") != 0;
    std::string code;
    if (argc == 4 && wcscmp(argv[2], L"lang") == 0) {
        for (const wchar_t* c = argv[3]; *c; ++c) code += static_cast<char>(*c);
        lang_register(kCoopLangEr);
        lang_register(kCoopLang);
        lang_set(code.c_str(), L"");
        lang_set_page(code.c_str(), L"");
    }
    g_dir = std::wstring(argv[1]) + L"/";
    const std::wstring file = g_dir + L"test.ini";
    {
        std::ofstream f(file, std::ios::binary);
        f << "PrepareToCoop = true\r\n# The password.\r\nPassword = \r\nMaxPlayers = 6\r\n";
    }
    static std::wstring kept = file;
    settingspage_init(kept.c_str(), VK_F1, nullptr);
    coop::coopmenu::Start s;
    s.session.max_players = 6;
    s.friends_secret = "secret";
    s.friends_offered = friends;
    s.act = &act;
    s.friends_only = [](bool on) { t_friends_only = on; };
    s.spirit_ashes = [](bool on) { t_spirits = on; };
    s.warp_effects = [](bool on) { t_warps = on; };
    s.smooth_players = [](bool on) { t_smooth = on; };
    s.vicinity_scaling = [](bool on) { t_vicinity = on; };
    coop::coopmenu::install(s);
    using coop::coopmenu::Action;

    if (!code.empty()) {
        const auto shot = [&code](const wchar_t* name) {
            picture((std::wstring(code.begin(), code.end()) + L"-" + name).c_str());
        };
        tick();
        open_first();
        down(3);
        shot(L"0-activity.bmp");
        down(4);
        shot(L"1-friends.bmp");
        down(3);
        shot(L"2-settings.bmp");
        down(4);
        shot(L"3-invaders.bmp");
        down(5);
        shot(L"3-rewards.bmp");
        down(3);
        shot(L"3-travel.bmp");
        down(2);
        shot(L"3-more.bmp");
        t_active = t_in = t_hosting = true;
        t_peers = {peer(11, "First friend", L"Vyke", 88, 31), peer(13, "Third", L"Melina", 125, 140)};
        t_peers[1].invader = true;
        tick();
        open_first();
        down(1);
        shot(L"4-host.bmp");
        return 0;
    }

    // Alone: Session, Create, Join, then the settings.
    tick();
    open_first();
    check(settingspage_is_open(), "the page opens");
    picture(L"1-alone.bmp");
    press(VK_DOWN);
    press(VK_RETURN);
    check(!settingspage_is_open(), "Create closes the page");
    check(t_acts.empty(), "nothing happens on the render thread");
    tick();
    check(t_acts == std::vector<int>{static_cast<int>(Action::kHost)}, "the tick opens our world, once");
    tick();
    check(t_acts.size() == 1, "and not again");
    t_acts.clear();
    // A world for everyone: the help says so, and it takes a second press.
    t_asks.what = coop::worldwords::Question::Open;
    t_asks.count = {true, 2, 5};
    tick();
    open_first();
    down(1);
    picture(L"1-asks.bmp");
    press(VK_RETURN);
    tick();
    check(settingspage_is_open() && t_acts.empty(), "an open world: the first press asks");
    picture(L"1-asked.bmp");
    press(VK_RETURN);
    tick();
    check(!settingspage_is_open() && t_acts == std::vector<int>{static_cast<int>(Action::kHost)}, "the second opens it");
    t_asks = {};
    t_acts.clear();
    open_first();
    down(2);
    press(VK_RETURN);
    tick();
    check(t_acts == std::vector<int>{static_cast<int>(Action::kJoin)}, "Join");
    t_acts.clear();

    if (!friends) {
        // The rows after Join: the four of the activity page, Who can join, Password, Players in a session.
        open_first();
        down(6);
        press(VK_RETURN);
        check(coop::activity::t_pages == 1, "the activity page opens");
        open_first();
        down(7);
        press(VK_RIGHT);
        check(t_cfg.password.empty() && !t_cfg.friends_only && !t_friends_only && ini("FriendsOnly") != "true",
              "no friends: Friends / Password cannot be chosen before a password is typed");
        press(VK_DOWN);
        picture(L"n1-password.bmp");
        press(VK_RETURN);
        type("erd tree2");
        t_friends_only = true;  // (as an INI with FriendsOnly = true)
        press(VK_RETURN);
        check(t_cfg.password == "erd tree2" && !t_cfg.friends_only && !t_cfg.friends_join && !t_friends_only,
              "no friends: a password typed, and nobody comes in without it");
        check(ini("Password") == "erd tree2" && ini("FriendsOnly") == "false", "no friends: the INI");
        // Away from the password and back (2026-12-26): FriendsJoin is on in the INI, and still no friend comes in without it.
        press(VK_UP);
        press(VK_RIGHT);
        check(t_cfg.password.empty() && !t_cfg.friends_join && ini("LastPassword") == "erd tree2", "no friends: the password is put by");
        for (int i = 0; i < 4 && t_cfg.password.empty(); ++i) press(VK_RIGHT);
        check(t_cfg.password == "erd tree2" && !t_cfg.friends_join && !t_cfg.friends_only && !t_cfg.free_play,
              "no friends: the password is back, and nobody comes in without it");
        press(VK_DOWN);
        press(VK_RETURN);
        for (int i = 0; i < 12; ++i) press(VK_BACK);
        t_friends_only = true;
        press(VK_RETURN);
        check(t_cfg.password.empty() && !t_cfg.friends_only && !t_friends_only && ini("Password").empty(),
              "no friends: the password taken away is the open world");
        press(VK_DOWN);
        press(VK_RIGHT);
        check(t_cfg.max_players == 5, "no friends: the next row is the number of players");
        check(ini("WhoCanJoin") == "(no line)" && ini("FreePlay") == "(no line)" && ini("FriendsJoin") == "(no line)",
              "no friends: no other key is written");
        picture(L"n2-settings.bmp");
        down(7);  // (Invaders, the five rows of the invasions, Spirit ashes)
        press(VK_RIGHT);
        check(t_spirits == 0 && ini("SpiritAshes") == "false", "no friends: spirit ashes comes after it and the invaders");
        picture(L"n3-spirits.bmp");
        std::printf("%d checks, %d failed\n", g_checks, g_failed);
        return g_failed ? 1 : 0;
    }

    // The friends' lines.
    open_first();
    down(8);  // (after the four rows of the activity page)
    picture(L"1-friends.bmp");
    press(VK_RETURN);
    check(coop::friends::t_chosen == 0, "a friend's line is chosen");

    // Who can join, the password.
    open_first();
    down(10);
    press(VK_RIGHT);  // Open world -> (round) Friends / Password, no password known
    check(t_friends_only && t_cfg.friends_only && t_cfg.friends_join && t_cfg.password == "secret",
          "Friends / Password without a password: the friends' world");
    check(ini("FriendsOnly") == "true" && ini("Password").empty(), "the secret does not reach the INI");
    press(VK_DOWN);
    press(VK_RETURN);
    type("erd tree2");
    picture(L"2-typing.bmp");
    press(VK_RETURN);
    check(t_cfg.password == "erd tree2" && !t_cfg.friends_only && !t_friends_only, "a password typed");
    check(ini("Password") == "erd tree2" && ini("FriendsOnly") == "false", "the password in the INI");
    press(VK_UP);
    press(VK_RIGHT);
    check(t_cfg.password.empty() && ini("Password").empty() && ini("LastPassword") == "erd tree2",
          "Open world puts the password by");
    press(VK_RIGHT);
    check(t_cfg.password == "erd tree2" && ini("Password") == "erd tree2", "and Friends / Password brings it back");
    check(ini("WhoCanJoin") == "(no line)" && ini("FreePlay") == "(no line)", "no keys of our own, no free play in the INI");
    check(!t_cfg.free_play, "free play is not offered");
    down(3);
    press(VK_RIGHT);
    check(t_cfg.max_players == 5 && ini("MaxPlayers") == "5", "five players");
    press(VK_LEFT);
    check(t_cfg.max_players == 6 && ini("MaxPlayers") == "6", "six players");
    // (no line in this INI: one from before the row)
    press(VK_DOWN);
    press(VK_RIGHT);
    check(!t_cfg.allow_invaders && ini("AllowInvaders") == "false", "no invaders");
    press(VK_RIGHT);
    check(t_cfg.allow_invaders && ini("AllowInvaders") == "true", "invaders");
    press(VK_DOWN);
    press(VK_RIGHT);
    check(!t_cfg.invasion_bonus && ini("InvasionDiscoveryBonus") == "false", "no invasion bonus: from on, which it is without a line");
    press(VK_RIGHT);
    check(t_cfg.invasion_bonus && ini("InvasionDiscoveryBonus") == "true", "and on");
    // The invasions' other rows. None has a line in this INI, so each begins with its default (the shipped INI's).
    const coop::session::Config fresh;
    press(VK_DOWN);
    press(VK_RIGHT);
    check(fresh.invasion_cooldown_s == 420 && t_cfg.invasion_cooldown_s == 480 && ini("InvasionCooldown") == "8", "eight minutes: from seven, which it is without a line");
    press(VK_LEFT);
    check(t_cfg.invasion_cooldown_s == 420 && ini("InvasionCooldown") == "7", "and seven");
    press(VK_DOWN);
    press(VK_RIGHT);
    check(fresh.invader_level_gap == 20 && t_cfg.invader_level_gap == 30 && ini("InvaderLevelGap") == "30", "thirty levels above: from twenty");
    press(VK_LEFT);
    press(VK_LEFT);
    check(t_cfg.invader_level_gap < 0 && ini("InvaderLevelGap") == "off", "no limit");
    press(VK_RIGHT);
    press(VK_DOWN);
    press(VK_RIGHT);
    check(fresh.extra_invaders == 1 && t_cfg.extra_invaders == 2 && ini("ExtraInvaders") == "2", "two more invaders than co-op players: from one");
    press(VK_LEFT);
    press(VK_LEFT);
    check(t_cfg.extra_invaders == 64 && ini("ExtraInvaders") == "64", "as many as fit");
    press(VK_RIGHT);
    press(VK_DOWN);
    picture(L"3-rewards.bmp");
    press(VK_RIGHT);
    check(!t_cfg.invasion_rewards && ini("InvasionRewards") == "false", "no rewards: from on");
    press(VK_RIGHT);
    check(t_cfg.invasion_rewards && ini("InvasionRewards") == "true", "and on");
    check(t_cfg.invasion_cooldown_s == 420 && t_cfg.invader_level_gap == 20 && t_cfg.extra_invaders == 1, "all four as they were");
    const int before = t_reconfigured;
    press(VK_DOWN);
    check(t_spirits == -1, "the row for spirit ashes says nothing before it is changed");
    press(VK_RIGHT);
    check(t_spirits == 0 && ini("SpiritAshes") == "false", "spirit ashes off: from on, which it is without a line");
    press(VK_RIGHT);
    check(t_spirits == 1 && ini("SpiritAshes") == "true", "and on");
    down(2);  // (Crimson Blossoms, Travel light)
    check(t_warps == -1, "the row for the travel light says nothing before it is changed");
    press(VK_RIGHT);
    check(t_warps == 0 && ini("WarpEffects") == "false", "the travel light off: from on, which it is without a line");
    press(VK_RIGHT);
    check(t_warps == 1 && ini("WarpEffects") == "true", "the travel light on");
    press(VK_DOWN);
    check(t_smooth == -1, "the row for the other players' movement says nothing before it is changed");
    press(VK_RIGHT);
    check(t_smooth == 0 && ini("SmoothPlayers") == "false", "as often as the game likes: from every frame, which it is without a line");
    press(VK_RIGHT);
    check(t_smooth == 1 && ini("SmoothPlayers") == "true", "and in every frame again");
    press(VK_DOWN);
    press(VK_DOWN);
    check(t_vicinity == -1, "the row for nearby players says nothing before it is changed");
    press(VK_RIGHT);
    check(t_vicinity == 0 && ini("VicinityScaling") == "false", "enemies scaled for the whole session: from nearby players");
    press(VK_RIGHT);
    check(t_vicinity == 1 && ini("VicinityScaling") == "true", "and for those near them");
    check(t_reconfigured == before, "the session is not set anew for these");
    press(VK_DOWN);
    check(t_cfg.net_rate == 60, "sixty updates a second before the row is changed");
    press(VK_RIGHT);
    check(t_cfg.net_rate == 30 && ini("NetworkTickRate") == "30", "thirty updates a second");
    press(VK_RIGHT);
    check(t_cfg.net_rate == 15 && ini("NetworkTickRate") == "15", "the game's own rate");
    press(VK_RIGHT);
    check(t_cfg.net_rate == 60 && ini("NetworkTickRate") == "60", "and sixty again");
    picture(L"3-settings.bmp");

    // A host with guests.
    t_active = t_in = t_hosting = true;
    t_peers = {peer(11, "First friend", L"Vyke", 88, 31), peer(12, "A friend with a very long name on Steam", L"", 0, -1),
               peer(13, "Third", L"Melina", 125, 140)};
    t_peers[1].loading = true;
    t_peers[2].invader = true;
    tick();
    open_first();
    picture(L"4-host.bmp");
    down(1);
    picture(L"5-host-player.bmp");
    press(VK_RETURN);
    tick();
    check(settingspage_is_open() && t_acts.empty(), "a player's row does nothing (E40)");
    down(3);
    press(VK_RETURN);
    tick();
    check(!settingspage_is_open() && t_acts == std::vector<int>{static_cast<int>(Action::kLeave)}, "Leave leaves at once");
    t_acts.clear();

    // A guest; a player who leaves; connecting; an invader.
    t_hosting = false;
    t_host = 11;
    t_peers.pop_back();
    tick();
    open_first();
    picture(L"7-guest.bmp");
    t_peers.clear();
    t_in = false;
    tick();
    open_first();
    picture(L"8-connecting.bmp");
    t_active = false;
    tick();

    // The invented players of `coopmenu test`.
    char reply[128] = "";
    check(coop::coopmenu::remote("coopmenu test 9", reply, sizeof(reply)) && !coop::coopmenu::remote("addrs", reply, 1),
          "the test command, and no other");
    tick();
    open_first();
    picture(L"9-test.bmp");
    coop::coopmenu::remote("coopmenu close", reply, sizeof(reply));
    check(!settingspage_is_open(), "the command closes the page");
    coop::coopmenu::remote("coopmenu open", reply, sizeof(reply));
    check(settingspage_is_open(), "and opens it");
    coop::coopmenu::remote("coopmenu notice First line|Second", reply, sizeof(reply));
    check(coop::overlay::t_notice == std::vector<std::wstring>{L"First line", L"Second"} && coop::overlay::t_lines.empty(),
          "a notice of two lines");
    coop::coopmenu::remote("coopmenu notice", reply, sizeof(reply));
    check(coop::overlay::t_notice.empty(), "and none");

    // Every reason has a line, and no {} is left in it.
    bool all = true;
    for (int i = 0; i <= static_cast<int>(coop::refusals::Why::kNotReady); ++i) {
        const std::wstring line = coop::refusals::line(static_cast<coop::refusals::Why>(i), L"Vyke");
        std::printf("      %ls\n", line.c_str());
        if (line.empty() || line.find(L"{}") != std::wstring::npos) all = false;
    }
    check(all, "the refusals");
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
