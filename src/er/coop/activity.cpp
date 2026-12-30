// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "activity.h"

#include "../../shared/activityweb.h"
#include "../er_version.h"
#include "../addr.h"
#include "game.h"
#include "lang.h"
#include "log.h"
#include "mapscreen.h"
#include "peek.h"
#include "session.h"
#include "settingspage.h"
#include "steam.h"

#include <cstring>
#include <ctime>
#include <mutex>
#include <string>

namespace coop::activity {

namespace {

namespace web = activityweb;

constexpr wchar_t kNumbers[] = L"/ptc/er/data/latest.json";
constexpr wchar_t kReport[] = L"/ptc/er/report";
constexpr char kPage[] = "https://zors.dev/ptc/er/?view=game";
constexpr wchar_t kAddress[] = L"zors.dev/ptc/er";
constexpr ULONGLONG kEveryMs = 60 * 1000;  // while the settings are open (the page's own pace)

std::mutex g_lock;  // what follows: the worker writes it, the settings read it
web::Numbers g_numbers;
bool g_have = false, g_failed = false;
SYSTEMTIME g_read_at{};
std::string g_send;  // the report to send next
bool g_ask = false;

bool g_on = false, g_report = false;
HANDLE g_wake = nullptr;
ULONGLONG g_asked_at = 0, g_looked_at = 0;
web::Reporter g_reporter;  // the game thread's

void read_numbers(const wchar_t* agent) {
    std::string body, why;
    web::Numbers n;
    const bool ok = web::request(agent, L"GET", kNumbers, "", &body, &why) && (web::parse(body, &n) || (why = "an answer that is not the page's", false));
    bool news = false;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        news = ok ? !g_have : !g_failed;
        g_failed = !ok;
        if (ok) {
            g_have = true;
            g_numbers = n;
            GetLocalTime(&g_read_at);
        }
    }
    if (news && ok) {
        LOG_INFO("[coop] Activity (zors.dev/ptc/er): %d playing, %d in %d world(s): %d open (no password, saved), %d free play, %d with a password",
                 (std::max)(n.in_game, n.players), n.players, n.worlds, n.open.worlds, n.free.worlds, n.pass.worlds);
    } else if (news) {
        LOG_INFO("[coop] Activity (zors.dev/ptc/er): not read: %s", why.c_str());
    }
    settingspage_refresh();
}

void send_report(const wchar_t* agent, const std::string& words) {
    static bool said = false, failed = false;
    std::string why;
    const bool ok = web::request(agent, L"POST", kReport, words, nullptr, &why);
    if (ok && (!said || failed)) LOG_INFO("[coop] Activity: the activity page is told that this game runs, and of our world while it is open (no name, no Steam id)");
    if (!ok && !failed) LOG_INFO("[coop] Activity: the activity page is not told: %s; tried again each minute", why.c_str());
    said = said || ok;
    failed = !ok;
}

DWORD WINAPI worker(void*) {
    const std::string mod = PTC_ER_VERSION;
    const std::wstring agent = L"Prepare-to-Coop/" + std::wstring(mod.begin(), mod.end()) + L" (Elden Ring)";
    for (;;) {
        WaitForSingleObject(g_wake, INFINITE);
        std::string words;
        bool ask = false;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            words.swap(g_send);
            std::swap(ask, g_ask);
        }
        if (!words.empty()) send_report(agent.c_str(), words);
        if (ask) read_numbers(agent.c_str());
    }
}

void ask() {
    g_asked_at = GetTickCount64();
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_ask = true;
    }
    if (g_wake) SetEvent(g_wake);
}

struct Now {
    bool have = false, failed = false;
    web::Numbers n;
    SYSTEMTIME at{};
};
Now now() {
    std::lock_guard<std::mutex> lock(g_lock);
    return {g_have, g_failed, g_numbers, g_read_at};
}

const wchar_t* s(int n) { return n == 1 ? L"" : L"s"; }
void put(wchar_t* out, int size, const std::wstring& text) { wcsncpy_s(out, size, text.c_str(), _TRUNCATE); }
std::wstring wide(const std::string& a) { return std::wstring(a.begin(), a.end()); }

void waiting(wchar_t* out, int size, const Now& n) {
    put(out, size, !g_on ? tr(L"off (ShowActivity)") : n.failed ? tr(L"no answer from zors.dev") : tr(L"asking..."));
}
void group_value(wchar_t* out, int size, const Now& n, const web::Group& g) {
    if (!n.have) return waiting(out, size, n);
    if (g.worlds == 0) return put(out, size, tr(L"none right now"));
    wchar_t line[96];
    _snwprintf_s(line, _TRUNCATE, tr(L"%d world%s, %d player%s"), g.worlds, s(g.worlds), g.players, s(g.players));
    put(out, size, line);
}
void group_help(wchar_t* out, int size, std::wstring text, const Now& n, const web::Group& g) {
    if (n.have && !g.areas.empty()) text += tr(L" Players now: ") + wide(g.areas) + L".";
    put(out, size, text);
}

// Our world as the page is told of it. The area is the last grace's: the game's own list of the graces has them by area.
bool our_world(std::string* words) {
    if (!session::world_words(words)) return false;
    constexpr uintptr_t kJourney = 0x120;  // GameDataMan: how many journeys were ended before this one
    static uint32_t area = 0, journey = 0;
    if (peek::player()) {
        area = mapscreen::grace_area(game::last_grace());
        journey = peek::value<uint32_t>(peek::global(addr::kGameDataMan) + kJourney, 0);
    }
    if (area) *words += "map=" + std::to_string(area) + "\n";
    *words += "ng=" + std::to_string(journey) + "\n";
    return true;
}

}  // namespace

void start(bool on, bool report) {
    g_on = on;
    g_report = on && report;
    LOG_INFO("[coop] Activity: %s; the page %s",
             !on      ? "off (ShowActivity = false): nothing is asked of zors.dev and nothing is sent there"
             : report ? "the Co-op settings show who is playing (zors.dev/ptc/er), the page is told that this game runs, and while our world is open what our "
                        "lobby says: players, levels, area, version; no name, no Steam id"
                      : "the Co-op settings show who is playing (zors.dev/ptc/er); a test machine is not told to the page",
             web::place_of_page() == web::Place::Nowhere ? "is not offered in the Steam overlay (started from a non-Steam shortcut)"
             : web::place_of_page() == web::Place::Overlay ? "opens in the Steam overlay" : "opens in a window of Steam's (no overlay in this process)");
    if (!on) return;
    if (g_report) g_reporter.set_game(web::own_number(web::own_folder(), L"activity-er.txt", std::time(nullptr)));
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE t = g_wake ? CreateThread(nullptr, 0, &worker, nullptr, 0, nullptr) : nullptr;
    if (!t) {
        g_on = g_report = false;
        return;
    }
    CloseHandle(t);
    ask();
}

void tick() {
    if (!g_on) return;
    const ULONGLONG t = GetTickCount64();
    if (settingspage_is_open() && t - g_asked_at >= kEveryMs) ask();
    if (!g_report || t - g_looked_at < 1000) return;
    g_looked_at = t;
    std::string words;
    const bool open = our_world(&words);
    std::string send = g_reporter.due(t / 1000.0, open, words);
    if (send.empty()) return;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_send = std::move(send);
    }
    SetEvent(g_wake);
}

void row_now(wchar_t* out, int size) {
    const Now n = now();
    if (!n.have) return waiting(out, size, n);
    wchar_t line[96];
    _snwprintf_s(line, _TRUNCATE, tr(L"%d playing, %d world%s"), (std::max)(n.n.in_game, n.n.players), n.n.worlds, s(n.n.worlds));
    put(out, size, line);
}

void help_now(wchar_t* out, int size) {
    const Now n = now();
    if (!n.have) return;
    wchar_t line[400];
    _snwprintf_s(line, _TRUNCATE,
                 tr(L"Players in the worlds that are open now: %d, in %d world%s: %d open, %d free play, %d with a password. Invaders: %d. "
                    L"Boss fights: %d. Read at %02d:%02d."),
                 n.n.players, n.n.worlds, s(n.n.worlds), n.n.open.worlds, n.n.free.worlds, n.n.pass.worlds, n.n.invaders, n.n.bosses,
                 n.at.wHour, n.at.wMinute);
    put(out, size, line);
}

void row_open(wchar_t* out, int size) {
    const Now n = now();
    group_value(out, size, n, n.n.open);
}
void row_free(wchar_t* out, int size) {
    const Now n = now();
    group_value(out, size, n, n.n.free);
}
void help_open(wchar_t* out, int size) {
    const Now n = now();
    group_help(out, size, tr(L"Worlds with no password: anyone may join, and your progress is saved. Set \"Who can join\" to Open world, "
                             L"then create or join a session."), n, n.n.open);
}
void help_free(wchar_t* out, int size) {
    const Now n = now();
    group_help(out, size, tr(L"The one world with no password and fixed rules, with room for 64: anyone may join, and nothing you do there "
                             L"is saved. Set \"Who can join\" to Free play, then join a session."), n, n.n.free);
}

void row_page(wchar_t* out, int size) {
    switch (web::place_of_page()) {
        case web::Place::Overlay: return put(out, size, tr(L"A / Enter: open in the Steam overlay"));
        case web::Place::SteamWindow: return put(out, size, tr(L"A / Enter: open in Steam (leaves the game's window)"));
        default: break;
    }
    std::wstring line = tr(L"zors.dev/ptc in a browser");  // (Dark Souls's words: the address is ours)
    const std::wstring theirs = L"zors.dev/ptc";
    const size_t at = line.find(theirs);
    if (at != std::wstring::npos) line.replace(at, theirs.size(), kAddress);
    put(out, size, line);
}

void open_page() {
    const web::Place place = web::place_of_page();
    if (place == web::Place::Nowhere) return;
    // (Modal in the overlay: one page, not a new tab each time. Steam's own window does not open a closed modal page again.)
    const bool asked = steam::open_web(kPage, place == web::Place::Overlay);
    LOG_INFO("[coop] Activity: the page %s", !asked ? "not opened (no Steam friends interface)"
                                             : place == web::Place::Overlay ? "asked of the Steam overlay" : "asked of Steam: it opens in a window of its own");
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "activity", 8) != 0 || (line[8] && line[8] != ' ')) return false;
    const std::string what = line[8] ? line + 9 : "";
    std::string words;
    if (what == "ask") {
        ask();
        std::snprintf(reply, size, "activity: asked");
    } else if (what == "page") {
        open_page();
        std::snprintf(reply, size, "activity: the page is asked for");
    } else if (what == "words") {
        const bool open = our_world(&words);
        std::replace(words.begin(), words.end(), '\n', '|');
        std::snprintf(reply, size, "activity: %s%s", open ? "" : "no world of ours is open", words.c_str());
    } else {
        const Now n = now();
        std::snprintf(reply, size, "activity: %s, %d player(s) in %d world(s), our world is %s", !g_on ? "off" : n.have ? "read" : "not read",
                      n.n.players, n.n.worlds, g_report ? "told" : "not told");
    }
    return true;
}

}  // namespace coop::activity
