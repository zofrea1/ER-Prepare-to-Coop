// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: the co-op's start and its tick, the twin of src/ds3/coop/coop.cpp. The order of the calls is Dark Souls III's;
// nearly every module behind them is still a stub (the build lists them), so what this file really does today is the
// order, the tick (the game's SteamAPI_RunCallbacks) and the Steam check.
//
// The co-op items' rules and uses are in itemuse.h and items.cpp, the Co-op page's rows in coopmenu.cpp. NOT PORTED: the
// Crimson Blossoms and Bloody Mary.
#include "coop.h"
#include "gracelit.h"
#include "lang.h"

#include "achievements.h"

#if __has_include("ptc_build.h")
#include "ptc_build.h"  // build_er.bat: the commit this build is made from
#endif
#ifndef PTC_COMMIT
#define PTC_COMMIT "unknown"
#endif

#include "activity.h"
#include "aimsync.h"
#include "aiwatch.h"
#include "arrivals.h"
#include "blossoms.h"
#include "camerafx.h"
#include "coopmenu.h"
#include "guesttalks.h"
#include "mapscreen.h"
#include "crowd.h"
#include "crterror.h"
#include "cutoff.h"
#include "deathtext.h"
#include "drawroom.h"
#include "drops.h"
#include "endings.h"
#include "farenemies.h"
#include "flagstore.h"
#include "floors.h"
#include "freeplay.h"
#include "friends.h"
#include "game.h"
#include "gracetouch.h"
#include "ground.h"
#include "gurranq.h"
#include "handout.h"
#include "homegraces.h"
#include "hook.h"
#include "items.h"
#include "killpay.h"
#include "leavings.h"
#include "jolly.h"
#include "knell.h"
#include "log.h"
#include "look.h"
#include "lostkeys.h"
#include "menuquit.h"
#include "motion.h"
#include "mounts.h"
#include "nameplate.h"
#include "netrate.h"
#include "othermods.h"
#include "overlay.h"
#include "ownworld.h"
#include "passtime.h"
#include "peek.h"
#include "people.h"
#include "players.h"
#include "rewards.h"
#include "rules.h"
#include "savefile.h"
#include "scaling.h"
#include "sendrate.h"
#include "session.h"
#include "sessioncmd.h"
#include "signfight.h"
#include "signs.h"
#include "spectate.h"
#include "spirits.h"
#include "startlog.h"
#include "steam.h"
#include "summons.h"
#include "taken.h"
#include "talk.h"
#include "team.h"
#include "testcmd.h"
#include "text.h"
#include "updates.h"
#include "visible.h"
#include "waits.h"
#include "waypoints.h"
#include "world.h"
#include "worldflags.h"
#include "../../shared/levelcap.h"
#include "../er_version.h"
#include "../gamelang_er.h"
#include "../protocol.h"
#include "../title.h"

#include "fpsu_buildcfg.h"  // FPSU_DIAGNOSTICS: the hidden test key TestRefusal
#include "framerate.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <random>

extern const LangBlob kCoopLang[];    // coop_lang_data.cpp
extern const LangBlob kCoopLangEr[];  // coop_lang_er.cpp

namespace {

CoopConfig g_cfg;
bool g_enabled = false;
bool g_installed = false;
bool g_items = false;
bool g_steam_hooked = false;
bool g_draw_room = false;
bool g_free_offered = false;  // free play's vault is in (freeplay::install)

// 2.9.0: a Steam emulator (support reports: "Steam ready: app 211420, user ... (gse orca)" with 480 asked). Its
// steam_api.dll answers the game's Steam calls itself and cannot connect to Steam, where Prepare
// to Co-op's lobbies and P2P are, so no other player is ever found, while the co-op looked as it always does. Once
// Steam is ready (steam_check), the official client is looked for: Steam's steamclient64.dll, loaded from the Steam
// folder the registry names (HKCU\Software\Valve\Steam SteamPath; with no SteamPath, the path steam_api loads it from,
// ActiveProcess SteamClientDll64). Proton (the Deck) counts as official: its prefix has the Steam folder, those keys
// and steamclient there. No such module: the player is told once (the overlay's notice, the update check's kind) and
// the log says so. The official client answering as another app than the one asked for is only logged. Nothing is
// turned off: the co-op runs and tries as always, in any environment (PTDE's older versions included). The log line has
// the evidence. Diagnostics: RemoteControl `fakeemu 1|0` makes the check see no official client (coop_fake_emu).
#pragma comment(lib, "advapi32.lib")  // RegGetValueW
constexpr const wchar_t* kClientDll = L"steamclient64.dll";
constexpr const wchar_t* kClientValue = L"SteamClientDll64";  // a registry value's name: not text
std::atomic<int> g_fake_emu{-1};  // fakeemu: -1 not used, 1 no official client, 0 the check as it is
int g_emu_checked = -2;           // the g_fake_emu the last check ran with (-2: none ran)
bool g_emu_told = false;          // the notice was shown (once a run)
bool g_emu_notice = false;        // it is on screen
bool g_emu_notice_in_game = false;
ULONGLONG g_emu_notice_at = 0;
std::string g_save_report;
std::string g_ext_name;  // the co-op save file's extension

// ---------------------------------------------------------------- the co-op save file
// savefile.cpp keeps the co-op's save apart (the save guard, armed in DllMain by the shell, before the game runs); here
// the game's own name of the file follows, the twin of Dark Souls III's hook.
void patch_save_extension() {
    if (coop::savefile::own_file() && !coop::savefile::install_name()) {
        coop::startlog::error("[coop] Save file: %s; the save guard alone keeps the co-op's file apart",
                              coop::savefile::why());
    }
    g_save_report = coop::savefile::report();
    if (coop::savefile::own_file()) g_ext_name = coop::savefile::extension();
}

// "Who can join" is Friends only (the settings page): joining takes us to a friend's world.
std::atomic<bool> g_friends_only{false};
// The INI asks for a world for friends alone, and no friend can come in: ShowFriends is off. The key counts as off, but
// with no password that would be a world for anyone, which the player did not ask for: none is opened or joined until the
// page says something else.
std::atomic<bool> g_friends_missing{false};

// ---------------------------------------------------------------- per frame
bool game_has_focus() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

void own_scaling() {
    coop::scaling::configure({{g_cfg.enemy_health, g_cfg.enemy_damage, g_cfg.enemy_posture},
                              {g_cfg.boss_health, g_cfg.boss_damage, g_cfg.boss_posture}},
                             g_cfg.vicinity_scaling, g_cfg.test_scaling_players);
}
// The fixed rules of a free play world that are not the session's: the defaults of the enemies' strength, and spirit ashes.
bool g_free_rules = false;
void free_rules(bool on) {
    g_free_rules = on;
    coop::spirits::free_rules(on);
    if (!on) return own_scaling();
    const CoopConfig d;
    coop::scaling::configure({{d.enemy_health, d.enemy_damage, d.enemy_posture}, {d.boss_health, d.boss_damage, d.boss_posture}},
                             d.vicinity_scaling, g_cfg.test_scaling_players);
}

// VicinityScaling from the settings page (render thread), taken over here. In a free play world the fixed rules stay, and
// free_rules(false) brings the player's own back.
std::atomic<bool> g_page_vicinity{true};
void vicinity_tick() {
    const bool now = g_page_vicinity;
    if (now == g_cfg.vicinity_scaling) return;
    g_cfg.vicinity_scaling = now;
    LOG_INFO("[coop] Settings page: enemies scaled by nearby players: %s%s", now ? "on" : "off",
             g_free_rules ? ", once free play ends" : "");
    if (!g_free_rules) own_scaling();
}

// No world is opened or joined now, or free play answers, and the player is told.
bool entry_refused() {
    if (!g_friends_missing || coop::session::free_in()) return coop::session::free_entry();
    LOG_INFO("[coop] FriendsOnly = true with no Password, and ShowFriends is off: no world is opened or joined");
    coop::session::tell(TR(L"A world for your Steam friends alone needs the friends list, which is off (ShowFriends).\n"
                           L"Choose a password in the Co-op settings"));
    return true;
}

// What the hotkeys and the Co-op page (coopmenu.cpp) ask of the session, on the game thread.
void session_action(coop::coopmenu::Action what) {
    switch (what) {
        case coop::coopmenu::Action::kHost:
            if (!entry_refused()) coop::session::host();
            break;
        case coop::coopmenu::Action::kJoin:
            if (entry_refused()) break;
            if (coop::friends::join_invited()) break;
            if (g_friends_only) {
                coop::friends::join_best();
            } else {
                coop::session::join();
            }
            break;
        case coop::coopmenu::Action::kLeave: coop::session::leave(); break;
        case coop::coopmenu::Action::kInvade: coop::session::invade(); break;
    }
}

void hotkeys() {
    static bool down[4] = {};
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const int keys[4] = {VK_F1, VK_F2, VK_F3, VK_F4};
    static const char* const kNames[4] = {"host", "join", "leave", "invade"};
    for (int i = 0; i < 4; ++i) {
        const bool pressed = ctrl && (GetAsyncKeyState(keys[i]) & 0x8000) != 0;
        if (pressed && !down[i]) {
            const bool focus = game_has_focus();
            LOG_INFO("[coop] Ctrl+F%d (%s)%s", i + 1, kNames[i], focus ? "" : " ignored: the game window is not in front");
            if (focus) {
                switch (i) {
                    case 0: session_action(coop::coopmenu::Action::kHost); break;
                    case 1: session_action(coop::coopmenu::Action::kJoin); break;
                    case 2: session_action(coop::coopmenu::Action::kLeave); break;
                    case 3: session_action(coop::coopmenu::Action::kInvade); break;
                }
            }
        }
        down[i] = pressed;
    }
}

// A grace in the room of a boss who lives in the host's world, while we visit it.
bool grace_shut(uint32_t flag) {
    return coop::session::in_session() && coop::flagstore::visiting() == 1 &&
           coop::homegraces::shut(flag, [](uint32_t f, bool* on) { return coop::flagstore::get(f, on); });
}

// The map's part in a session (mapscreen.h): the teammates' last graces, and the travel that can be followed now.
void feed_map() {
    std::vector<coop::mapscreen::Mate> mates;
    const bool session = coop::session::in_session() && !coop::session::invader();
    if (session) {
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            if (p.invader || !p.arrived || !p.last_grace) continue;
            mates.push_back({p.char_name.empty() ? coop::text::widen(p.name) : p.char_name, p.last_grace});
        }
    }
    coop::session::TravelOffer offer;
    const bool follow = session && coop::session::travel_offer(&offer);
    coop::mapscreen::feed(session, coop::session::no_travel(), mates, follow ? offer.grace : 0);
}

// Right after the game's SteamAPI_RunCallbacks, on the game thread.
void tick_body() {
    if (coop::aiwatch::kOn) coop::aiwatch::check("before our frame's work");
    coop::sessioncmd::tick();
    coop::freeplay::tick();
    coop::session::tick();
    if (coop::aiwatch::kOn) coop::aiwatch::check("after our session's work");
    coop::players::tick();
    coop::crowd::tick();
    framerate::tick(coop::session::active());
    coop::worldflags::tick();  // after the session: what its messages changed is out in this frame
    coop::ownworld::tick();
    coop::endings::tick();
    coop::rules::tick();
    if (coop::aiwatch::kOn) coop::aiwatch::check("after our rules' work");
    coop::people::tick();
    coop::jolly::tick();
    coop::blossoms::tick();
    coop::camerafx::tick();
    coop::nameplate::tick();
    vicinity_tick();
    coop::spirits::tick();
    coop::text::set_spirits_allowed(coop::spirits::allowed_with_us());
    coop::world::tick();
    coop::talk::tick();
    coop::drops::tick();
    coop::killpay::tick();
    coop::handout::tick();
    coop::waits::tick();
    coop::lostkeys::tick();
    coop::gurranq::tick();
    coop::deathtext::tick();
    coop::spectate::tick();
    coop::farenemies::tick();
    coop::floors::tick();
    coop::gracelit::tick();
    coop::waypoints::tick();
    coop::passtime::tick();
    if (g_items) coop::knell::tick();
    if (g_items) coop::signs::tick(coop::knell::view_is_open());
    const int net_rate = coop::session::net_rate();
    coop::sendrate::tick(net_rate);
    coop::netrate::tick(net_rate);
    std::vector<uintptr_t> friends, others;  // (others: everybody, invaders too, and the horses)
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        const uintptr_t chr = p.arrived ? coop::game::player_of(p.id) : 0;
        if (!chr) continue;
        if (!p.invader) friends.push_back(chr);
        others.push_back(chr);
        if (const uintptr_t horse = coop::mounts::horse_of(chr)) others.push_back(horse);
    }
    coop::netrate::every_frame(others);
    coop::netrate::watch_saving(friends);
    coop::session::show_block_tick();
    coop::achievements::tick(true);
    coop::updates::tick();
    coop::othermods::tick();
    coop::activity::tick();
    coop::friends::tick();
    coop::coopmenu::tick();
    feed_map();
    if (g_items) coop::items::tick();
    coop::text::tick();  // after everything that may have said something
    if (g_cfg.hotkeys) hotkeys();
    if (coop::aiwatch::kOn) coop::aiwatch::check("after our frame's work");
    static ULONGLONG last_beat = 0;
    if (GetTickCount64() - last_beat > 60000) {
        last_beat = GetTickCount64();
        LOG_INFO("[coop] Tick running (session %s)", coop::session::active() ? "active" : "idle");
    }
}

// ---------------------------------------------------------------- the Steam check (above)
// A path as compared: full, long form, '\' separators, lower case, no separator at the end.
std::wstring steam_check_path(std::wstring p) {
    if (p.empty()) return p;
    for (wchar_t& c : p) c = c == L'/' ? L'\\' : c;
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetFullPathNameW(p.c_str(), MAX_PATH * 2, buf, nullptr);
    if (n > 0 && n < MAX_PATH * 2) p = buf;
    n = GetLongPathNameW(p.c_str(), buf, MAX_PATH * 2);
    if (n > 0 && n < MAX_PATH * 2) p = buf;
    for (wchar_t& c : p) c = static_cast<wchar_t>(std::towlower(c));
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}

std::wstring steam_check_reg(const wchar_t* key, const wchar_t* value) {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return L"";
    return buf;
}

std::string steam_check_text(const std::wstring& w) {
    if (w.empty()) return "none";
    char out[MAX_PATH * 3] = {};
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out, sizeof(out), nullptr, nullptr);
    return out;
}

// Each tick: once Steam is ready (and again after `fakeemu`), the check and its log line; the notice's time.
void steam_check() {
    if (g_emu_notice) {
        const bool gone = g_emu_notice_in_game ? GetTickCount64() - g_emu_notice_at > 20000 : coop::game::in_game();
        if (gone) {
            coop::overlay::set_notice({});
            g_emu_notice = false;
            coop::updates::hold(false);
        }
    }
    const int fake = g_fake_emu.load();
    if (fake == g_emu_checked || !coop::steam::ready()) return;
    g_emu_checked = fake;
    wchar_t module[MAX_PATH * 2] = {};
    if (HMODULE client = GetModuleHandleW(kClientDll)) GetModuleFileNameW(client, module, MAX_PATH * 2);
    const std::wstring steam_path = steam_check_reg(L"Software\\Valve\\Steam", L"SteamPath");
    const std::wstring active = steam_check_reg(L"Software\\Valve\\Steam\\ActiveProcess", kClientValue);
    const std::wstring m = steam_check_path(module), folder = steam_check_path(steam_path);
    const bool in_folder = !m.empty() && !folder.empty() && m.compare(0, folder.size() + 1, folder + L"\\") == 0;
    const bool official = fake != 1 && (in_folder || (folder.empty() && !m.empty() && m == steam_check_path(active)));
    const uint32_t asked = static_cast<uint32_t>(g_cfg.app_id), seen = coop::steam::app_id();
    const bool same_app = asked == 0 || seen == 0 || seen == asked;
    LOG_INFO("[coop] Steam check: steamclient %s, SteamPath %s, ActiveProcess %s, app %u (asked %u)%s: %s",
             steam_check_text(module).c_str(), steam_check_text(steam_path).c_str(), steam_check_text(active).c_str(),
             seen, asked, fake == 1 ? " (RemoteControl fakeemu 1)" : "",
             !official  ? "no official Steam client, a Steam emulator: the player is told (nothing is turned off)"
             : same_app ? "the official Steam client"
                        : "the official Steam client, as another app than the one asked for (only logged)");
    if (official || g_emu_told) return;
    g_emu_told = true;
    const LangPage own_text;  // the overlay draws these with a Windows font: the INI's Language (lang.h)
    coop::overlay::set_notice({TR(L"Steam emulator detected"),
                               tr(L"This game's steam_api64.dll is a Steam emulator, not the Steam client."),
                               tr(L"Prepare to Co-op plays online through Steam itself,"),
                               tr(L"which an emulator cannot connect to, so other players cannot be reached."),
                               tr(L"Use the game's own steam_api64.dll to play online.")});
    g_emu_notice = true;
    coop::updates::hold(true);  // the update notice does not replace this one (it comes after)
    g_emu_notice_in_game = coop::game::in_game();
    g_emu_notice_at = GetTickCount64();
}

// A fault in the tick: one line with the way to it, from the fault outwards, for the first five. (The log's own line about a
// fault in the game's code names no caller, and a manager asked for before the game has made it ends in the game's own
// panic: once in all starts until 2026-12-24, in the very first tick, and nothing said whose question it was.)
int note_tick_fault(const EXCEPTION_POINTERS* info) {
    static int reported = 0;
    if (reported++ >= 5) return EXCEPTION_EXECUTE_HANDLER;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&note_tick_fault), &self);
    void* frames[32];
    const int n = CaptureStackBackTrace(0, 32, frames, nullptr);
    char way[400] = "";
    size_t used = 0;
    for (int i = 0; i < n && used + 32 < sizeof(way); ++i) {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<LPCWSTR>(frames[i]), &module)) {
            continue;
        }
        const bool game = reinterpret_cast<uintptr_t>(module) == coop::image();
        if (!game && module != self) continue;
        used += std::snprintf(way + used, sizeof(way) - used, " %s+%zX", game ? "game" : "ours",
                              reinterpret_cast<size_t>(frames[i]) - reinterpret_cast<size_t>(module));
    }
    LOG_ERROR("[coop] Exception %08lX in the co-op tick; the way there, the last call first:%s", info->ExceptionRecord->ExceptionCode, way);
    return EXCEPTION_EXECUTE_HANDLER;
}

void tick() {
    if (!g_installed) return;
    coop::testcmd::tick();  // guarded on its own: a command's fault is not the co-op's
    __try {
        coop::cutoff::sign_in_tick();
        gamelang_tick();
        steam_check();
        tick_body();
    } __except (note_tick_fault(GetExceptionInformation())) {
    }
}

// "Friends only": a world that only the player's Steam friends and the players it invites can enter, with no password to
// agree on. In the INI: no Password and FriendsOnly = true. To the session it is a password's world whose password nobody
// knows (made anew each time the game starts): no search finds it and no knock proves it, so only the host's friends list
// and its invitations let anyone in.
std::string g_friends_secret;
const std::string& friends_secret() {
    if (g_friends_secret.empty()) {
        static const char kHex[] = "0123456789abcdef";
        g_friends_secret = "friends-only/";
        for (int i = 0; i < 8; ++i) {
            const unsigned int r = std::random_device{}();
            for (int n = 0; n < 8; ++n) g_friends_secret += kHex[(r >> (n * 4)) & 0xF];
        }
    }
    return g_friends_secret;
}
}  // namespace

void coop_install_early(const CoopConfig& config) {
    g_cfg = config;
    g_enabled = g_cfg.enabled;
    if (!g_enabled) return;
    title_install_early();  // the title's logo (title.cpp), before the game reads its menu textures
    patch_save_extension();
    coop::crterror::install();
    // Before the game makes its managers, and whatever FreePlay and MaxPlayers say: always room for 64, as in the other editions.
    // The room is fixed for the run, and with it made the settings page raises MaxPlayers and turns free play on in the running game.
    coop::players::install_early(coop::players::kMaxPlayers, g_cfg.test_fail_patch);
    g_draw_room = coop::drawroom::install_early(g_cfg.test_draw_room, g_cfg.test_draw_targets);
    coop::testcmd::install();  // diagnostics builds: before the game makes its session
    coop::mapscreen::install();  // before the game makes its menus
    coop::mapscreen::set_shut(&grace_shut);
    g_steam_hooked = coop::steam::install_early(static_cast<uint32_t>(g_cfg.app_id), &tick, coop::session::game_tag(), false);
}

// Remastered: why a late failure leaves the co-op off, for the shell's refusal box (RC review, platform #4). What
// coop_install_early put in stays for the run: the cut-off (the shell's), the save file's name and the game's room for
// more players; the game's Steam calls pass straight to Steam (steam::activate is never called).
namespace {
std::string late_failure(const std::string& what) {
    g_enabled = false;
    return what;  // (the shell adds what holds for the run: the cut-off, the save file; extension.cpp, refusal_box)
}
}  // namespace

std::string coop_install(const CoopConfig& config) {
    if (!config.enabled) {
        LOG_INFO("[coop] Prepare to Co-op: off");
        return {};
    }
    LOG_INFO("[coop] Prepare to Co-op: build %s", PTC_COMMIT);
    // Dark Souls III: the game's own app (D10.3; SteamAppId is not set in its INI), as Steam reports it.
    LOG_INFO("[coop] Prepare to Co-op: on (Steam app %u, password %s, invaders %s, max %d players)",
             g_cfg.app_id ? static_cast<uint32_t>(g_cfg.app_id) : coop::steam::app_id(),
             g_cfg.password[0] ? "set" : "EMPTY", g_cfg.allow_invaders ? "allowed" : "off",
             std::min(std::max(2, g_cfg.max_players), coop::players::room()));
    coop::players::log_status();
    if (g_draw_room) LOG_INFO("[coop] More players: %s", coop::drawroom::describe().c_str());
    else LOG_ERROR("[coop] More players: the game's code for its draws is not the one we know; %s", coop::drawroom::describe().c_str());
    g_save_report = coop::savefile::report();
    LOG_INFO("[coop] %s", g_save_report.c_str());
    if (!g_steam_hooked) {
        LOG_ERROR("[coop] Could not hook the game's Steam calls; Prepare to Co-op is unavailable.");
        return late_failure("the game's Steam calls could not be hooked (the log says which)");
    }
    if (FPSU_DIAGNOSTICS && std::strcmp(g_cfg.test_refusal, "late") == 0) {
        LOG_ERROR("[coop] TestRefusal = late: the co-op's install stops here, as when a hook cannot be installed");
        return late_failure("TestRefusal = late (a diagnostics build's test of an install that fails after the early "
                            "hooks)");
    }
    if (!coop::game::install()) return late_failure(coop::game::why());
    if (!coop::steam::install_filter()) return late_failure("the filter in front of the game's session library did not go in");
    coop::farenemies::check();  // reads the game's own bytes: before the hooks (rules.cpp patches one of them)
    const int failed = coop::rules::install();
    const bool texts = coop::text::install();
    const bool world = coop::world::install();
    const bool flags = coop::worldflags::install() && coop::ownworld::install() && coop::taken::install() && coop::gracetouch::install() &&
                       coop::rewards::install() && coop::waits::install() && coop::endings::install() && coop::guesttalks::install();
    coop::ownworld::set_absent([] { return coop::teamlogic::down(coop::team::logic().own().phase); });
    coop::ownworld::set_fallen([](uint64_t id) {
        const coop::teamlogic::Status* const s = coop::team::logic().status(id);
        return s && coop::teamlogic::down(s->phase);
    });
    coop::waits::set_free([] {
        return coop::handout::can_take() && !coop::text::menu_open() && !coop::game::in_combat() &&
               !coop::ground::mounted(coop::peek::player());
    });
    coop::session::set_grace_name(&coop::mapscreen::grace_name);
    coop::session::set_last_place(+[] { return std::max(coop::game::last_place(), coop::spirits::last_place()); });
    coop::session::set_in_fight(+[] { return coop::worldflags::in_a_fight() || coop::signfight::along(); });
    // NPC phantoms named by another game's handle (packets 48 and 49): without these a guest's game crashes on a
    // host's summon whose map it has not loaded.
    const bool summons = coop::summons::install();
    // Before the items and the rest handler that hands them out: with those in, a session could still start.
    if (failed || !world || !flags || !summons) {
        const int n = failed + (world ? 0 : 1) + (flags ? 0 : 1) + (summons ? 0 : 1);
        LOG_ERROR("[coop] %d co-op hook(s) could not be installed; Prepare to Co-op is off to keep the game safe.", n);
        return late_failure(std::to_string(n) + " of the co-op's hooks could not be installed (the log names them): the "
                            "game's code there is not what the co-op expects, as with another build of the game or "
                            "another mod that changes it");
    }
    if (!coop::steam::install_close(&coop::session::game_closing)) {
        LOG_ERROR("[coop] The game's way out was not hooked: a close with a session up may end in a crash report");
    }
    coop::look::install();  // co-op guests look like themselves, and over a head stands the name alone
    coop::nameplate::set_mode(g_cfg.overhead_display);
    coop::nameplate::install();  // ... with their level, ping and lerp beside it
    coop::people::install();  // the merchants and the story's people are for a guest what they are for the host
    if (!coop::session::install_invader_bars()) LOG_ERROR("[coop] Invaders still see no health bars");
    if (!coop::session::install_save_world()) {
        LOG_ERROR("[coop] A save in the host's world still takes the host's bonfire as our own last one");
    }
    // System > Quit Game, which the game greys in any session, open to a host who is alone in it (menuquit.h).
    coop::menuquit::install();
    // Spirit ashes for the host and each guest (spirits.h).
    if (g_cfg.test_no_home_writes) coop::worldflags::no_home_writes(true);
    coop::spirits::configure(g_cfg.spirit_ashes, !FPSU_DIAGNOSTICS || g_cfg.test_spirits_seen);
    coop::spirits::install();
    coop::arrivals::configure(g_cfg.warp_effects);
    coop::jolly::set_enabled(g_cfg.jolly_cooperation);
    coop::blossoms::set_pays(g_cfg.death_debuffs);
    // Free play's vault goes in with FreePlay off too (it does nothing until free play arms it), so that the settings page can
    // turn free play on at once. Without it there is no free play: the page does not offer it.
    const bool vault = coop::freeplay::install() && coop::freeplay::available();
    g_free_offered = vault;
    coop::session::set_free_rules(&free_rules);
    coop::session::set_friend_lines({&coop::friends::looked, &coop::friends::entry_notice, &coop::friends::tell_open_worlds});
    if (g_cfg.free_play) {
        LOG_INFO("[coop] Free play (FreePlay): %s", !vault ? "NOT AVAILABLE here (the save file cannot be protected)"
                 : g_cfg.password[0] ? "on; a Password is set, so the bells host and join by it (free play needs none)"
                 : "on; no Password is set, so the Hearth Bell and the Pilgrim's Lantern look for the free play "
                   "world, and nothing done there is saved");
    } else {
        LOG_INFO("[coop] Free play (FreePlay): off%s", vault ? "; the settings page turns it on at once"
                 : "; NOT AVAILABLE here (the save file cannot be protected)");
    }
    coop::spectate::install();
    coop::visible::install();
    coop::floors::install();
    coop::deathtext::install();
    coop::handout::install();
    coop::leavings::install();
    coop::drops::install();
    coop::killpay::install();
    coop::talk::install();
    if (!coop::motion::install()) LOG_ERROR("[coop] Other players' gait and bonfire animations are not synced");
    g_items = coop::items::install(&session_action);
    coop::gracelit::install();
    coop::waypoints::install();
    coop::passtime::install();
    if (g_items) coop::knell::install();
    if (g_items) coop::signs::install();
    const bool net_ready = coop::netrate::install();
    if (!net_ready) LOG_INFO("[coop] Network updates: the receiving side is not in: the game's own rate in every session of ours");
    coop::session::set_net_ready(net_ready);
    coop::netrate::set_smoothing(g_cfg.net_smoothing_ms);
    coop::netrate::set_dynamic(g_cfg.dynamic_smoothing);
    coop::netrate::set_smooth_players(g_cfg.smooth_players);
    coop::sendrate::install();
    if (!coop::aimsync::install()) LOG_ERROR("[coop] Aimed bullets: the bullet start is not the expected game code");
    own_scaling();
    coop::session::Config cfg;
    cfg.password = g_cfg.password;
    const bool friends = g_cfg.show_friends;
    const bool friends_alone = !g_cfg.password[0] && g_cfg.friends_only;
    const bool friends_only = friends_alone && friends;
    g_friends_missing = friends_alone && !friends;
    if (!friends) {
        LOG_INFO("[coop] The friends list is off, so friends need the password: FriendsJoin%s off%s", g_cfg.friends_only
                 ? " and FriendsOnly count as" : " counts as",
                 g_friends_missing ? "; with no Password no world is opened until the player chooses who can join" : "");
    }
    if (friends_only) cfg.password = friends_secret();
    cfg.allow_invaders = g_cfg.allow_invaders;
    cfg.friends_join = (g_cfg.friends_join && friends) || friends_only;
    cfg.friends_only = friends_only;
    cfg.friends_list = friends;
    cfg.invasion_rewards = g_cfg.invasion_rewards;
    cfg.invasion_bonus = g_cfg.invasion_bonus;
    cfg.invasion_cooldown_s = g_cfg.invasion_cooldown_s;
    cfg.invader_level_gap = g_cfg.invader_level_gap;
    cfg.extra_invaders = g_cfg.extra_invaders;
    // (an INI with FriendsOnly and FreePlay both: friends only, and the key is put right)
    cfg.free_play = g_cfg.free_play && !friends_alone;
    cfg.max_players = g_cfg.max_players;
    cfg.room = coop::players::room();
    cfg.net_rate = g_cfg.net_rate;
    cfg.test_protocol = g_cfg.test_protocol;
    cfg.test_version = g_cfg.test_version;
    cfg.free_realm = g_cfg.free_realm;
    cfg.test_machine = g_cfg.remote_control;
    if (g_cfg.free_realm[0]) LOG_INFO("[coop] FreePlayRealm is set: our free play worlds and invasions are those of a test's own");
    coop::session::configure(cfg);
    if (friends_only) {
        LOG_INFO("[coop] Who can join: friends / password with no password (FriendsOnly): our worlds are for our Steam friends "
                 "alone, and the join goes to a friend's world. Invaders: %s (AllowInvaders)", cfg.allow_invaders ? "yes" : "no");
    }
    // The co-op mod's translations: Elden Ring's own (lang/er/<code>.txt) before those it shares with the other editions
    // (lang/<code>.txt). What is registered first wins: where the games' own words differ, this game's.
    lang_register(kCoopLangEr);
    lang_register(kCoopLang);
    g_friends_only = friends_only;
    coop::coopmenu::Start page;
    page.session = cfg;
    page.typed_password = g_cfg.password[0] ? g_cfg.password : g_cfg.last_password;
    page.friends_secret = friends_secret();
    page.friends_join = g_cfg.friends_join;
    page.friends_offered = friends;
    page.free_offered = g_free_offered;
    page.act = &session_action;
    page.spirit_ashes = &coop::spirits::allow;
    page.warp_effects = &coop::arrivals::configure;
    page.smooth_players = &coop::netrate::set_smooth_players;
    page.death_debuffs = &coop::blossoms::set_pays;
    g_page_vicinity = g_cfg.vicinity_scaling;
    page.vicinity_scaling = [](bool on) { g_page_vicinity = on; };
    page.overhead_display = &coop::nameplate::set_mode;
    page.friends_only = [](bool on) {
        g_friends_only = on;
        g_friends_missing = false;
    };
    coop::coopmenu::install(page);
    coop::friends::Settings fs;
    fs.on = g_cfg.show_friends;
    fs.see_where = g_cfg.friends_see_where;
    fs.mod = cfg.test_version.empty() ? PTC_ER_VERSION : cfg.test_version;
    fs.protocol = cfg.test_protocol ? static_cast<uint32_t>(cfg.test_protocol) : coop::protocol::kProtocol;
    coop::friends::start(fs);
    // (A test's worlds are not for the public page: neither a machine driven by RemoteControl nor one with a realm of its own.)
    coop::activity::start(g_cfg.show_activity, g_cfg.test_activity || (!g_cfg.remote_control && !g_cfg.free_realm[0]));
    LOG_INFO("[coop] Invasion rewards: %s",
             g_cfg.invasion_rewards ? "a Rune Arc for each co-op player an invader defeats, and one for each of the "
                                      "host's party for each invader who falls"
                                    : "off");
    LOG_INFO("[coop] Item discovery bonus while this world is open to invaders: %s (InvasionDiscoveryBonus)",
             g_cfg.invasion_bonus ? "+50 for the host and its co-op players" : "off");
    if (g_cfg.invasion_cooldown_s > 0) {
        LOG_INFO("[coop] Invasion cooldown: no other invader for %d:%02d after an invasion of this world "
                 "(InvasionCooldown)", g_cfg.invasion_cooldown_s / 60, g_cfg.invasion_cooldown_s % 60);
    } else {
        LOG_INFO("[coop] Invasion cooldown: off (InvasionCooldown)");
    }
    if (g_cfg.invader_level_gap < 0) {
        LOG_INFO("[coop] Invaders' soul level: no limit (InvaderLevelGap off)");
    } else {
        LOG_INFO("[coop] Invaders' soul level: at most 10%% + %d above this world's strongest co-op player "
                 "(InvaderLevelGap)", g_cfg.invader_level_gap);
    }
    if (g_cfg.allow_invaders) {
        const int extra = std::max(1, std::min(coop::session::kMaxSessionPlayers, g_cfg.extra_invaders));
        LOG_INFO("[coop] Invaders at once: as many as this world's co-op players (the host and the guests) plus %d "
                 "(ExtraInvaders%s)", extra, extra != g_cfg.extra_invaders ? ", raised to the least" : "");
    }
    g_installed = true;
    coop::steam::activate();  // the game's Steam calls through the co-op from here (passed straight on until now)
    if (g_cfg.check_updates) {
        coop::updates::start(g_cfg.test_version);
    } else {
        LOG_INFO("[coop] Update check: off (CheckForUpdates)");
    }
    LOG_INFO("[coop] Ready. Co-op items %s. %sKeys: Ctrl+F1 host, Ctrl+F2 join, Ctrl+F3 leave, Ctrl+F4 invade%s.",
             !g_items ? "UNAVAILABLE" : coop::items::given() ? "given at a site of grace" : "in, but NOT given",
             texts ? "" : "(On-screen texts unavailable.) ", g_cfg.hotkeys ? "" : " (off)");
    return {};
}

bool coop_enabled() { return g_enabled; }
void coop_fake_emu(bool on) { g_fake_emu = on ? 1 : 0; }
