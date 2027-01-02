// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The Co-op page (coopmenu.h). The rows below "Who can join" are Dark Souls III's (src/ds3/coop/coop.cpp) with their keys
// and meanings. A row stands here only when Elden Ring's co-op does what it says.
#include "coopmenu.h"

#include "activity.h"
#include "friends.h"
#include "overlay.h"
#include "team.h"

#include "../inivalue.h"
#include "../settings.h"

#include "lang.h"
#include "log.h"
#include "settingspage.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

namespace coop::coopmenu {

namespace {

constexpr int kRows = session::kMaxSessionPlayers - 1;  // the others a session of ours can hold (MaxPlayers 2 to 64)

// ---------------------------------------------------------------- what the page shows (g_lock)
enum class State { kAlone, kConnecting, kHosting, kGuest, kInvading };
struct Player {
    std::wstring name;       // on Steam
    std::wstring character;  // may be empty: not told yet
    int level = 0, ping = -1, deaths = 0;
    bool invader = false, dead = false, loading = false;
    bool operator==(const Player& o) const {
        return name == o.name && character == o.character && level == o.level && ping == o.ping && deaths == o.deaths &&
               invader == o.invader && dead == o.dead && loading == o.loading;
    }
};
struct View {
    State state = State::kAlone;
    std::wstring host;  // a guest's: whose world it is; may be empty
    int limit = 0;      // a host's: the most players
    std::vector<Player> players;
    bool operator==(const View& o) const {
        return state == o.state && host == o.host && limit == o.limit && players == o.players;
    }
};
std::mutex g_lock;
View g_view;

std::atomic<int> g_request{-1};  // an Action, for tick()
std::atomic<int> g_test{0};      // `coopmenu test N`
void (*g_act)(Action) = nullptr;

View view_now() {
    std::lock_guard<std::mutex> lock(g_lock);
    return g_view;
}

void put(wchar_t* out, int size, const std::wstring& s) {
    if (size > 0) wcsncpy_s(out, size, s.c_str(), _TRUNCATE);
}

std::wstring fill(const wchar_t* pattern, const std::wstring& arg) {
    std::wstring s(pattern);
    const size_t at = s.find(L"{}");
    if (at != std::wstring::npos) s.replace(at, 2, arg);
    return s;
}

std::wstring count(const wchar_t* pattern, int a, int b = 0) {
    wchar_t text[128];
    _snwprintf_s(text, _TRUNCATE, pattern, a, b);
    return text;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    std::wstring out(s.size(), L'\0');
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0],
                                      static_cast<int>(out.size()));
    out.resize(n > 0 ? n : 0);
    return out;
}

// ---------------------------------------------------------------- the session's rows (render thread)
void session_value(wchar_t* out, int size) {
    const View v = view_now();
    const int n = static_cast<int>(v.players.size()) + 1;
    switch (v.state) {
        case State::kConnecting: put(out, size, tr(L"connecting...")); break;
        case State::kHosting: put(out, size, count(tr(L"your world is open: %d of %d players"), n, v.limit)); break;
        case State::kGuest:
            put(out, size, (v.host.empty() ? std::wstring(tr(L"in another player's world")) : fill(tr(L"in {}'s world"), v.host)) +
                               L", " + count(tr(L"%d players"), n));
            break;
        case State::kInvading: put(out, size, tr(L"invading another world")); break;
        default: put(out, size, tr(L"none: you are alone in your world")); break;
    }
}

bool alone() { return view_now().state == State::kAlone; }
bool not_alone() { return !alone(); }

constexpr const wchar_t* kHostHelp = TR(L"Opens your world. Whoever may join (the rows below) can then come in at any time, wherever you "
                                        L"are. No item is needed.");
void press_value(wchar_t* out, int size) { put(out, size, tr(L"A / Enter")); }

// A world for everyone is not opened with one press, here no more than with the Hearth Bell: the row's help says what it is and
// how many there are, and the first press asks for a second one.
std::mutex g_asks_lock;
worldwords::Question g_asks;  // session::question, each frame
std::atomic<ULONGLONG> g_asked_at{0};
constexpr ULONGLONG kAskedFor = 10000;
worldwords::Question asks_now() {
    std::lock_guard<std::mutex> lock(g_asks_lock);
    return g_asks;
}
bool asked_host() {
    const ULONGLONG at = g_asked_at;
    return at && GetTickCount64() - at < kAskedFor && asks_now().what != worldwords::Question::None;
}
void host_value(wchar_t* out, int size) {
    put(out, size, asked_host() ? tr(L"anyone may join: press again to open it") : tr(L"A / Enter"));
}
void host_help(wchar_t* out, int size) {
    std::wstring s = worldwords::words(asks_now());
    std::replace(s.begin(), s.end(), L'\n', L' ');
    put(out, size, s.empty() ? std::wstring(tr(kHostHelp)) : s);
}

// What comes of these is watched in the game, not on the page.
void press_host() {
    if (asks_now().what != worldwords::Question::None && !asked_host()) {
        g_asked_at = GetTickCount64();
        return;
    }
    g_asked_at = 0;
    g_request = static_cast<int>(Action::kHost);
    settingspage_set_open(false);
}
void press_join() {
    g_request = static_cast<int>(Action::kJoin);
    settingspage_set_open(false);
}
void press_leave() {
    g_request = static_cast<int>(Action::kLeave);
    settingspage_set_open(false);
}

template <int N>
bool player_shown() {
    std::lock_guard<std::mutex> lock(g_lock);
    return N < static_cast<int>(g_view.players.size());
}
bool player_at(int n, Player* out) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (n >= static_cast<int>(g_view.players.size())) return false;
    *out = g_view.players[n];
    return true;
}
template <int N>
void player_label(wchar_t* out, int size) {
    Player p;
    put(out, size, player_at(N, &p) ? L"  " + p.name : std::wstring());
}
template <int N>
void player_value(wchar_t* out, int size) {
    Player p;
    if (!player_at(N, &p)) return put(out, size, std::wstring());
    std::wstring s;
    const auto add = [&s](const std::wstring& part) { s += (s.empty() ? L"" : L", ") + part; };
    if (p.invader) add(tr(L"invader"));
    if (p.level > 0) add(count(tr(L"Lv: %d"), p.level));
    if (p.loading) {
        add(tr(L"loading"));
    } else if (p.dead) {
        add(tr(L"fallen"));
    }
    if (p.ping >= 0) add(count(tr(L"%d ms"), p.ping));
    put(out, size, s);
}
template <int N>
void player_help(wchar_t* out, int size) {
    Player p;
    if (!player_at(N, &p)) return put(out, size, std::wstring());
    std::wstring s = p.character.empty() ? std::wstring() : fill(tr(L"Plays the character {}. "), p.character);
    s += count(tr(L"Deaths: %d."), p.deaths);
    put(out, size, s);
}

SettingsMenuRow live_row(const wchar_t* label, const wchar_t* help, void (*live)(wchar_t*, int), void (*action)(),
                         bool (*shown)()) {
    SettingsMenuRow r{};
    r.label = label;
    r.help = help;
    r.live = live;
    r.action = action;
    r.shown = shown;
    return r;
}
template <int N>
SettingsMenuRow player_row() {
    SettingsMenuRow r = live_row(L"", L"", &player_value<N>, nullptr, &player_shown<N>);
    r.live_label = &player_label<N>;
    r.live_help = &player_help<N>;
    return r;
}
template <int... N>
void add_player_rows(std::vector<SettingsMenuRow>& rows, std::integer_sequence<int, N...>) {
    (rows.push_back(player_row<N>()), ...);
}

void add_activity_rows(std::vector<SettingsMenuRow>& rows) {
    SettingsMenuRow r = live_row(TR(L"Playing now"), TR(L"Who is playing with Prepare to Co-op now, from the activity page (zors.dev/ptc/er). "
                                                        L"Counts only: no names."), &activity::row_now, nullptr, nullptr);
    r.live_help = &activity::help_now;
    rows.push_back(r);
    r = live_row(TR(L"Open worlds (progress saved)"), L"", &activity::row_open, nullptr, nullptr);
    r.live_help = &activity::help_open;
    rows.push_back(r);
    r = live_row(TR(L"Free play (progress not saved)"), L"", &activity::row_free, nullptr, nullptr);
    r.live_help = &activity::help_free;
    rows.push_back(r);
    rows.push_back(live_row(TR(L"Activity page"), TR(L"The whole picture, in a browser over the game: the worlds, their areas and levels, "
                                                     L"and invasions. It is zors.dev/ptc/er."), &activity::row_page, &activity::open_page, nullptr));
}

template <int N>
SettingsMenuRow friend_row() {
    SettingsMenuRow r = live_row(L"", L"", &friends::value<N>, &friends::action<N>, &friends::shown<N>);
    r.live_label = &friends::label<N>;
    r.live_help = &friends::help<N>;
    return r;
}
template <int... N>
void add_friend_rows(std::vector<SettingsMenuRow>& rows, std::integer_sequence<int, N...>) {
    SettingsMenuRow r = live_row(TR(L"Steam friends"), L"", &friends::row_summary, nullptr, nullptr);
    r.live_help = &friends::help_summary;
    rows.push_back(r);
    (rows.push_back(friend_row<N>()), ...);
}

// ---------------------------------------------------------------- the settings (render thread)
// The page shows what the INI says of a row and hands it on comment and all: read as the INI is (inivalue.h).
session::Config g_cfg;
std::string g_typed;   // the password in use, or put by while "Who can join" says something else
std::string g_secret;
bool g_friends_only = false;
bool g_friends_join = true;
bool g_friends_offered = false;
bool g_free_offered = false;
void (*g_tell_friends_only)(bool) = nullptr;
void (*g_tell_spirit_ashes)(bool) = nullptr;
void (*g_tell_warp_effects)(bool) = nullptr;
void (*g_tell_smooth_players)(bool) = nullptr;
void (*g_tell_death_debuffs)(bool) = nullptr;
void (*g_tell_vicinity)(bool) = nullptr;
void (*g_tell_overhead)(int) = nullptr;

bool on(const char* v) { return inivalue::yes_no("", settings_value(v), true, nullptr); }
void apply() { session::reconfigure(g_cfg); }

void set_friends_only(bool now) {
    g_friends_only = now;
    if (g_tell_friends_only) g_tell_friends_only(now);
    settingspage_set("FriendsOnly", now ? "true" : "false");
    g_cfg.friends_only = now;
    // With the friends list off nobody comes in by friendship, whatever FriendsJoin says (coop.cpp starts the same way).
    g_cfg.friends_join = g_friends_offered && (now || g_friends_join);
}
// "Friends / Password": the player's Steam friends and invited players come in, and with a password typed so does anyone
// who has it. FreePlay goes to the INI only when free play is offered.
const char* who_now() {
    return g_friends_only || !g_cfg.password.empty() ? "password"
           : g_cfg.free_play && g_free_offered       ? "freeplay"
                                                     : "open";
}
void ini_free_play(bool now) {
    if (g_free_offered) settingspage_set("FreePlay", now ? "true" : "false");
}
// The world with no password that friends alone enter.
void friends_world() {
    set_friends_only(true);
    g_cfg.password = g_secret;
    g_cfg.free_play = false;
    ini_free_play(false);
}
void who_can_join(const char* v) {
    if (std::strcmp(v, "password") == 0) {
        if (!g_friends_offered && g_cfg.password.empty() && g_typed.empty()) {
            // The friends list is off: without a password nobody could come in. It is typed first, in the row below.
            settingspage_set("WhoCanJoin", who_now());
            return;
        }
        if (!g_friends_only && g_cfg.password.empty()) {
            if (g_typed.empty()) {
                friends_world();
            } else {
                g_cfg.password = g_typed;
                settingspage_set("Password", g_typed.c_str());
            }
        }
        LOG_INFO("[coop] Settings page: who can join: friends / password: %s%s",
                 g_friends_offered ? "our Steam friends and the players we invite" : "the friends list is off",
                 g_friends_only ? " (no password)" : ", and players with the password");  // (invited: friends, too)
    } else {
        // The password in use is put by (a friends-only world's secret is not one).
        if (!g_friends_only && !g_cfg.password.empty()) {
            g_typed = g_cfg.password;
            settingspage_set("LastPassword", g_typed.c_str());
            settingspage_set("Password", "");
        }
        g_cfg.password.clear();
        set_friends_only(false);
        g_cfg.free_play = std::strcmp(v, "freeplay") == 0;
        ini_free_play(g_cfg.free_play);
        LOG_INFO("[coop] Settings page: who can join: %s", g_cfg.free_play ? "free play" : "the open world");
    }
    apply();
}
void password(const char* typed) {
    char v[64];
    inivalue::text("", settings_value(typed, true), v, sizeof(v), nullptr);  // as the next start reads it from the INI
    if (!g_friends_offered) {
        // Those who have the password can join, or with none anyone: in the open world or free play, as the row above says.
        set_friends_only(false);
        g_cfg.friends_join = false;
        g_cfg.password = g_typed = v;
        if (!v[0]) settingspage_set("LastPassword", "");
        settingspage_set("WhoCanJoin", who_now());
        LOG_INFO("[coop] Settings page: who can join: %s", v[0] ? "players with the password" : "anyone");
        return apply();
    }
    if (!v[0]) {
        // Nothing typed. In the open world or free play nothing changes; in "Friends / Password" the password is taken
        // away for good (not put by), and the world is the friends' alone.
        if (g_friends_only || g_cfg.password.empty()) return;
        g_typed.clear();
        settingspage_set("LastPassword", "");
        friends_world();
        LOG_INFO("[coop] Settings page: the password taken away: friends / password with no password");
    } else {
        set_friends_only(false);
        g_cfg.password = v;
        g_typed = v;
    }
    settingspage_set("WhoCanJoin", who_now());
    apply();
}
void friends_join(const char* v) {
    g_friends_join = on(v);
    g_cfg.friends_join = g_friends_only || g_friends_join;
    apply();
}
void max_players(const char* v) {
    g_cfg.max_players =
        inivalue::whole("", settings_value(v), inivalue::kPlayers, players::kMaxPlayers, nullptr);
    apply();
}

void allow_invaders(const char* v) {
    g_cfg.allow_invaders = on(v);
    apply();
}
void invasion_bonus(const char* v) {
    g_cfg.invasion_bonus = on(v);
    apply();
}
void invasion_cooldown(const char* v) {
    g_cfg.invasion_cooldown_s = inivalue::cooldown_s("", settings_value(v), session::Config().invasion_cooldown_s, nullptr);
    apply();
}
void invader_level_gap(const char* v) {
    g_cfg.invader_level_gap = inivalue::level_gap("", settings_value(v), nullptr);
    apply();
}
void extra_invaders(const char* v) {
    g_cfg.extra_invaders =
        inivalue::whole("", settings_value(v), inivalue::kExtraInvaders, session::Config().extra_invaders, nullptr);
    apply();
}
void invasion_rewards(const char* v) {
    g_cfg.invasion_rewards = on(v);
    apply();
}
void spirit_ashes(const char* v) {
    if (g_tell_spirit_ashes) g_tell_spirit_ashes(on(v));
}
void smooth_players(const char* v) {
    if (g_tell_smooth_players) g_tell_smooth_players(on(v));
}
void warp_effects(const char* v) {
    if (g_tell_warp_effects) g_tell_warp_effects(on(v));
}
void death_debuffs(const char* v) {
    if (g_tell_death_debuffs) g_tell_death_debuffs(on(v));
}
void vicinity_scaling(const char* v) {
    if (g_tell_vicinity) g_tell_vicinity(on(v));
}

void net_rate(const char* v) {
    g_cfg.net_rate = inivalue::whole("", settings_value(v), inivalue::kTickRate, inivalue::kTickRate.high, nullptr);
    apply();
}

void overhead_display(const char* v) {
    if (g_tell_overhead) g_tell_overhead(inivalue::whole("", settings_value(v), inivalue::kOverhead, inivalue::kOverhead.high, nullptr));
}

// Free play last: while it is not offered the row has the first two.
const SettingsMenuChoice kWho[] = {{"password", L"Friends / Password (progress saved)"},
                                   {"open", L"Open world (progress saved)"},
                                   {"freeplay", L"Free play (progress not saved)"}};
const SettingsMenuChoice kOnOff[] = {{"true", L"On"}, {"false", L"Off"}};
const SettingsMenuChoice kPlayers[] = {{"64", L"64"}, {"48", L"48"}, {"32", L"32"}, {"24", L"24"}, {"16", L"16"}, {"12", L"12"}, {"8", L"8"},
                                       {"6", L"6 (the game's)"}, {"5", L"5"}, {"4", L"4"}, {"3", L"3"}, {"2", L"2"}};
const SettingsMenuChoice kOverhead[] = {{"4", L"Name, level and ping"}, {"5", L"Name, level, ping, lerp"},
                                        {"2", L"Name and level"}, {"1", L"Name and ping"},
                                        {"3", L"Name and deaths"}, {"0", L"Name only"}};
const SettingsMenuChoice kRate[] = {{"60", L"60 a second"}, {"30", L"30 a second"}, {"15", L"15 a second (the game's)"}};
// The default first in each of these: the page shows the first of a row that has no line in the INI.
const SettingsMenuChoice kCooldown[] = {{"7", L"7 minutes"}, {"8", L"8 minutes"}, {"9", L"9 minutes"}, {"10", L"10 minutes"},
                                        {"0", L"Off"}, {"1", L"1 minute"}, {"2", L"2 minutes"}, {"3", L"3 minutes"},
                                        {"4", L"4 minutes"}, {"5", L"5 minutes"}, {"6", L"6 minutes"}};
const SettingsMenuChoice kLevelGap[] = {{"20", L"10% + 20 levels"}, {"30", L"10% + 30 levels"}, {"40", L"10% + 40 levels"},
                                        {"60", L"10% + 60 levels"}, {"100", L"10% + 100 levels"}, {"off", L"No limit"}};
const SettingsMenuChoice kExtraInvaders[] = {{"1", L"Co-op players + 1"}, {"2", L"Co-op players + 2"}, {"3", L"Co-op players + 3"},
                                             {"4", L"Co-op players + 4"}, {"8", L"Co-op players + 8"}, {"64", L"As many as fit"}};
constexpr const wchar_t* kNext = TR(L"Applies at once, or when your current session ends");
// "Who can join" where free play is offered.
constexpr const wchar_t* kWhoFree =
    TR(L"Friends / Password: your Steam friends, players you invite and, with a password set (the row below), anyone who has it. "
       L"Open world: anyone. Both save as usual. Free play: one world for all, room for 64, nothing is saved.");
constexpr const wchar_t* kNextFree = TR(L"Applies at once; in free play, when you are back at the title screen");
// The password's help while no friend can come in without it: the friends list is off.
constexpr const wchar_t* kPasswordAlone =
    TR(L"Optional. Players with the same password find each other. Without one, anyone can join: in an open world or in "
       L"free play, as the row above says. Press A or Enter, type it, then Enter. Avoid #.");

const SettingsMenuRow kSettings[] = {
    {"WhoCanJoin", L"Who can join",
     L"Friends / Password: your Steam friends, players you invite and, with a password set (the "
     L"row below), anyone who has it. Open world: anyone. Both save as usual.",
     kWho, _countof(kWho), who_can_join, false, kNext, nullptr, nullptr, nullptr, nullptr, true},
    {"Password", L"Password", L"Optional. Players with the same password find each other, Steam friends or not. Leave it "
     L"empty for a world of your Steam friends alone. Press A or Enter, type it, then Enter. Avoid #.", nullptr, 0,
     password, true, kNext},
    {"FriendsJoin", L"Friends join without the password", L"As host: your Steam friends, and the Steam friends of the "
     L"players in your world, join from the Steam friends lines of their Co-op settings, without the password. Off: friends need "
     L"the password too. Players you invite come in either way.", kOnOff, _countof(kOnOff), friends_join, false,
     TR(L"As host; applies at once, or when your current session ends")},
    {"MaxPlayers", L"Players in a session", L"How many players your world holds as host: you, your guests and invaders "
     L"together.", kPlayers, _countof(kPlayers), max_players, false,
     kNextFree},
    {"AllowInvaders", L"Invaders", L"As host: others may invade your world. This alone decides: neither a password nor a "
     L"world for your friends alone keeps them out. Off: nobody invades you."
     L" Free play is always open to invaders.", kOnOff, _countof(kOnOff), allow_invaders, false,
     TR(L"As host; applies at once, or when your current session ends")},
    {"InvasionDiscoveryBonus", L"Invasion bonus", L"While your world is open to invaders, you and your co-op players have +50 "
     L"item discovery.", kOnOff, _countof(kOnOff), invasion_bonus, false,
     TR(L"As host; applies at once, or when your current session ends")},
    {"InvasionCooldown", L"Invasion cooldown", L"After an invasion of your world, no other invader can come in for "
     L"this long.", kCooldown, _countof(kCooldown), invasion_cooldown, false,
     TR(L"As host; applies at once, or when your current session ends")},
    {"InvaderLevelGap", L"Invaders' level", L"How far above your world's strongest co-op player an invader's level may be.",
     kLevelGap, _countof(kLevelGap), invader_level_gap, false,
     TR(L"As host; applies at once, or when your current session ends")},
    {"ExtraInvaders", L"Invaders at once", L"How many invaders your world takes at the same time: as many as its "
     L"co-op players (you and your guests), plus this many.", kExtraInvaders, _countof(kExtraInvaders), extra_invaders, false,
     TR(L"As host; applies at once, or when your current session ends")},
    {"InvasionRewards", L"Invasion rewards", L"For an invader who wins, a Rune Arc for each co-op player defeated. For you and "
     L"your co-op players, a Rune Arc for each invader who falls. Each player's own setting.", kOnOff, _countof(kOnOff),
     invasion_rewards, false, kNext},
    {"SpiritAshes", L"Spirit ashes", L"As host: you and each of your guests can summon spirit ashes at a rebirth monument. "
     L"Off: nobody can in your world. As a guest, the host's setting holds.", kOnOff, _countof(kOnOff), spirit_ashes, false,
     TR(L"As host; applies at once. A spirit that is there stays")},
    {"DeathDebuffs", L"Crimson Blossoms", L"Each of your deaths in a session lowers your maximum HP by a tenth, five times at "
     L"most, until someone rests at a site of grace.", kOnOff, _countof(kOnOff), death_debuffs, false,
     TR(L"For you only; applies at once")},
    {"WarpEffects", L"Travel light", L"Where another player appears after a travel, you see the golden light of a summoning and "
     L"hear its sound, and a short one where they left. Off: neither. Your own travels never have it.", kOnOff, _countof(kOnOff),
     warp_effects, false, TR(L"Applies at once, on your screen only")},
    {"SmoothPlayers", L"Smooth movement of other players", L"On: the other players are animated in every frame. Off: when your game is slow, or a "
     L"crowd is near, they are animated less often and seem to slide, as in the game itself. That saves a little performance.",
     kOnOff, _countof(kOnOff), smooth_players, false, TR(L"Applies at once, on your screen only")},
    {"OverheadPlayerDisplay", L"Names of other players", L"What stands beside another player's name, over their head and in "
     L"the list at the left. Lerp: how far behind its newest update your game draws their character.", kOverhead,
     _countof(kOverhead), overhead_display, false, TR(L"Applies at once")},
    {"VicinityScaling", L"Enemies scaled by nearby players", L"Each enemy is scaled for the co-op players near it "
     L"rather than for the whole session.", kOnOff, _countof(kOnOff), vicinity_scaling, false,
     TR(L"As host; applies at once, or when your current session ends")},
    {"NetworkTickRate", L"Network updates", L"How often your session's games send where their players are. Lower it "
     L"if someone's upload is slow.", kRate, _countof(kRate), net_rate, false,
     TR(L"As host; applies at once, or when your current session ends")},
};

std::vector<SettingsMenuRow> rows() {
    std::vector<SettingsMenuRow> all;
    all.push_back(live_row(TR(L"Session"), TR(L"Whether you play together with others now, and in whose world."),
                           &session_value, nullptr, nullptr));
    add_player_rows(all, std::make_integer_sequence<int, kRows>());
    SettingsMenuRow host = live_row(TR(L"Create a co-operative session"), kHostHelp, &host_value, &press_host, &alone);
    host.live_help = &host_help;
    all.push_back(host);
    all.push_back(live_row(TR(L"Join a co-operative session"),
                           TR(L"Looks for a world you may enter and takes you there, in your own body. All that you gain there "
                              L"is yours."), &press_value, &press_join, &alone));
    all.push_back(live_row(TR(L"Leave or disband a co-operative session"),
                           TR(L"A guest returns to their own world. A host closes theirs, and everybody in it returns home."),
                           &press_value, &press_leave, &not_alone));
    add_activity_rows(all);
    if (g_friends_offered) add_friend_rows(all, std::make_integer_sequence<int, friends::kSlots>());
    for (SettingsMenuRow r : kSettings) {
        if (!g_friends_offered) {
            if (std::strcmp(r.key, "FriendsJoin") == 0) continue;
            if (std::strcmp(r.key, "Password") == 0) r.help = kPasswordAlone;
        }
        if (r.key && std::strcmp(r.key, "WhoCanJoin") == 0) {
            if (g_free_offered) {
                r.help = kWhoFree;
                r.when = kNextFree;
            } else {
                r.choice_count = _countof(kWho) - 1;
            }
        }
        all.push_back(r);
    }
    return all;
}

// ---------------------------------------------------------------- the game thread
View build() {
    View v;
    const int test = g_test.load();
    if (test > 0) {
        v.state = State::kHosting;
        v.limit = std::max(players::kGamePlayers, std::min(test + 1, session::kMaxSessionPlayers));
        for (int i = 0; i < std::min(test, kRows); ++i) {
            Player p;
            p.name = L"Test player " + std::to_wstring(i + 1);
            p.character = L"Tarnished " + std::to_wstring(i + 1);
            p.level = 20 + 35 * i;
            p.ping = i == 1 ? -1 : 24 + 13 * i;
            p.deaths = i;
            p.loading = i == 1;
            p.dead = i == 2;
            p.invader = i == 3;
            v.players.push_back(p);
        }
        return v;
    }
    if (!session::active()) return v;
    if (session::hosting()) {
        v.state = State::kHosting;
        v.limit = session::friend_world().limit;  // of the session we are in: a change on the page waits for its end
    } else if (!session::in_session()) {
        v.state = State::kConnecting;
        return v;
    } else {
        v.state = session::invader() ? State::kInvading : State::kGuest;
    }
    for (const session::PeerInfo& p : session::peers()) {
        if (v.state == State::kGuest && p.id == session::world_owner()) v.host = wide(p.name);
        Player one;
        one.name = wide(p.name);
        one.character = p.char_name;
        one.level = p.soul_level;
        one.ping = p.rtt_ms >= 0 ? p.rtt_ms : p.ping_ms;
        one.invader = p.invader;
        one.loading = p.loading;
        if (const teamlogic::Status* s = team::logic().status(p.id)) {
            one.deaths = static_cast<int>(s->falls);
            one.dead = teamlogic::down(s->phase);
        }
        if (static_cast<int>(v.players.size()) < kRows) v.players.push_back(one);
    }
    return v;
}

}  // namespace

void install(const Start& start) {
    g_cfg = start.session;
    g_typed = start.typed_password;
    g_secret = start.friends_secret;
    g_friends_join = start.friends_join;
    g_friends_only = start.session.friends_only;
    g_friends_offered = start.friends_offered;
    g_free_offered = start.free_offered;
    g_act = start.act;
    g_tell_friends_only = start.friends_only;
    g_tell_spirit_ashes = start.spirit_ashes;
    g_tell_warp_effects = start.warp_effects;
    g_tell_smooth_players = start.smooth_players;
    g_tell_death_debuffs = start.death_debuffs;
    g_tell_vicinity = start.vicinity_scaling;
    g_tell_overhead = start.overhead_display;
    static const std::vector<SettingsMenuRow> all = rows();  // (the page copies them; kept for the run anyway)
    settingspage_add_page_first(TR(L"Co-op"), all.data(), static_cast<int>(all.size()));
    settingspage_set("WhoCanJoin", who_now());
    settingspage_set_hint_words(TR(L"Y: Co-op activity and settings"));
    settingspage_set_title(TR(L"Prepare to Co-op Settings"));
}

void tick() {
    const int asked = g_request.exchange(-1);
    if (asked >= 0 && g_act) {
        LOG_INFO("[coop] Settings page: %s", asked == static_cast<int>(Action::kHost)   ? "open our world"
                                             : asked == static_cast<int>(Action::kJoin) ? "join a world"
                                                                                        : "leave the session");
        g_act(static_cast<Action>(asked));
    }
    {
        const worldwords::Question asks = session::question(false);
        std::lock_guard<std::mutex> lock(g_asks_lock);
        g_asks = asks;
    }
    static ULONGLONG last = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - last < 250) return;
    last = now;
    View v = build();
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (!(v == g_view)) {
            g_view = std::move(v);
            changed = true;
        }
    }
    if (changed && settingspage_is_open()) settingspage_refresh();
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "coopmenu ", 9) != 0) return false;
    const char* what = line + 9;
    if (std::strncmp(what, "test ", 5) == 0) {
        g_test = std::atoi(what + 5);
        std::snprintf(reply, size, "coopmenu: %d invented players", g_test.load());
    } else if (std::strcmp(what, "open") == 0 || std::strcmp(what, "close") == 0) {
        settingspage_set_open(what[0] == 'o');
        std::snprintf(reply, size, "coopmenu: the page is %s", settingspage_is_open() ? "open" : "closed");
    } else if (std::strncmp(what, "notice", 6) == 0 || std::strncmp(what, "lines", 5) == 0) {
        const bool notice = what[0] == 'n';
        std::string rest = what + (notice ? 6 : 5);
        rest.erase(0, rest.find_first_not_of(' '));
        std::vector<std::wstring> lines;
        while (!rest.empty()) {
            const size_t bar = rest.find('|');
            lines.push_back(wide(rest.substr(0, bar)));
            rest.erase(0, bar == std::string::npos ? rest.size() : bar + 1);
        }
        (notice ? overlay::set_notice : overlay::set_lines)(lines);
        std::snprintf(reply, size, "coopmenu: %s, %zu lines", notice ? "the notice" : "the panel", lines.size());
    } else {
        std::snprintf(reply, size, "coopmenu: test N | open | close | notice TEXT | lines TEXT");
    }
    return true;
}

}  // namespace coop::coopmenu
