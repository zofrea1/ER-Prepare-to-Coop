// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The activity page of Elden Ring and of Dark Souls III (zors.dev/ptc/er, zors.dev/ptc/ds3), what both editions share.
//
// Dark Souls's page counts the worlds by a Steam lobby search. Steam shows the lobbies of these two games only to accounts
// that own them, and the page's has none, so here each host's game says itself what its world's lobby says to everybody:
// how many players and as what, their levels, the area, whether it takes invaders and has a password (never which), the
// version. No name, no Steam id. One small POST a minute while the world is open, one after a change (ten seconds apart at
// least), and a "bye" at its end. The world is a random number, new for each world.
// And every game says once a minute that it runs, in a world or not, for the page's "players in game" and "players seen": one
// line with another random number and nothing else. The mod makes it up on this PC and keeps it for 30 days (own_number), so
// that who starts the game three times a day is one player. ShowActivity = false: nothing is sent at all.
//
// The numbers come back as the page's own file, data/latest.json (written by ptc-stats, pi/PtcCensus).

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace coop::activityweb {

// ---------------------------------------------------------------- the page's numbers
struct Group {
    int worlds = 0, players = 0;
    std::string areas;  // "Limgrave 3, Caelid 2": the players by area, most first
};
struct Numbers {
    int worlds = 0, players = 0, invaders = 0, bosses = 0;
    int in_game = 0;  // everybody who plays with the mod now, in a world or not (0: the page does not say)
    Group open, free, pass;  // no password and saved; free play; a password
};

// The value after "key": in s[from, to), or npos. Only the page's own flat fields are asked for, by their first place.
inline size_t value_at(const std::string& s, const char* key, size_t from, size_t to) {
    const std::string k = std::string("\"") + key + "\":";
    const size_t at = s.find(k, from);
    return at == std::string::npos || at >= to ? std::string::npos : at + k.size();
}
inline int int_of(const std::string& s, const char* key, size_t from, size_t to) {
    const size_t at = value_at(s, key, from, to);
    return at == std::string::npos || at >= s.size() || s[at] < '0' || s[at] > '9' ? 0 : std::atoi(s.c_str() + at);
}
inline bool bool_of(const std::string& s, const char* key, size_t from, size_t to) {
    const size_t at = value_at(s, key, from, to);
    return at != std::string::npos && s.compare(at, 4, "true") == 0;
}
inline std::string text_of(const std::string& s, const char* key, size_t from, size_t to) {
    size_t at = value_at(s, key, from, to);
    if (at == std::string::npos || at >= s.size() || s[at] != '"') return "";
    std::string out;
    for (++at; at < to && s[at] != '"' && out.size() < 48; ++at) {
        unsigned c = static_cast<unsigned char>(s[at]);
        if (c == '\\' && at + 1 < to) {
            c = static_cast<unsigned char>(s[++at]);
            if (c == 'u' && at + 4 < to) {  // \u0027, an apostrophe
                c = static_cast<unsigned>(std::strtoul(s.substr(at + 1, 4).c_str(), nullptr, 16));
                at += 4;
            }
        }
        if (c >= 0x20 && c < 0x7F) out.push_back(static_cast<char>(c));
    }
    return out;
}
inline std::string by_players(const std::map<std::string, int>& areas) {
    std::vector<std::pair<std::string, int>> list(areas.begin(), areas.end());
    std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string out;
    for (size_t i = 0; i < list.size() && i < 6; ++i) {
        out += (out.empty() ? "" : ", ") + list[i].first + " " + std::to_string(list[i].second);
    }
    return list.size() > 6 ? out + ", ..." : out;
}

inline bool parse(const std::string& s, Numbers* n) {
    const std::string list_key = "\"world_list\":[";
    const size_t list = s.find(list_key);
    const size_t head_end = list == std::string::npos ? s.size() : list;
    if (value_at(s, "worlds", 0, head_end) == std::string::npos) return false;
    *n = Numbers{};
    n->worlds = int_of(s, "worlds", 0, head_end);
    n->players = int_of(s, "players_in_worlds", 0, head_end);
    n->invaders = int_of(s, "invaders", 0, head_end);
    n->bosses = int_of(s, "boss_fights", 0, head_end);
    n->in_game = int_of(s, "players_in_game", 0, head_end);
    if (list == std::string::npos) return true;
    std::map<std::string, int> areas[3];
    Group* const groups[3] = {&n->open, &n->free, &n->pass};
    int depth = 0;
    bool in_text = false;
    size_t start = 0;
    for (size_t i = list + list_key.size(); i < s.size(); ++i) {
        const char c = s[i];
        if (in_text) {
            if (c == '\\') ++i;
            else if (c == '"') in_text = false;
        } else if (c == '"') {
            in_text = true;
        } else if (c == '{') {
            if (depth++ == 0) start = i;
        } else if (c == '}') {
            if (--depth) continue;
            const int which = bool_of(s, "free_play", start, i) ? 1 : bool_of(s, "password", start, i) ? 2 : 0;
            const int players = int_of(s, "players", start, i);
            const std::string area = text_of(s, "area", start, i);
            ++groups[which]->worlds;
            groups[which]->players += players;
            if (!area.empty()) areas[which][area] += players;
        } else if (c == ']' && depth == 0) {
            break;
        }
    }
    for (int i = 0; i < 3; ++i) groups[i]->areas = by_players(areas[i]);
    return true;
}

// ---------------------------------------------------------------- this PC's number
inline uint64_t random_number() {
    std::random_device random;
    uint64_t n = 0;
    while (!n) n = static_cast<uint64_t>(random()) << 32 | random();
    return n;
}
// %LOCALAPPDATA%\Prepare to Co-op (not the settings file: friends hand that one on). Empty: there is none.
inline std::wstring own_folder() {
    wchar_t base[MAX_PATH] = L"";
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(base) + L"\\Prepare to Co-op" : L"";
}
// The number in `file` ("NUMBER MADE", made in seconds since 1970), a new one when there is none, it is 30 days old or cannot
// be read. Not to be written: the new one holds for this run.
constexpr int64_t kNumberFor = 30 * 24 * 3600;
inline uint64_t own_number(const std::wstring& folder, const std::wstring& file, int64_t now) {
    const std::wstring path = folder + L"\\" + file;
    unsigned long long n = 0;
    long long made = 0;
    FILE* f = nullptr;
    if (!folder.empty() && !_wfopen_s(&f, path.c_str(), L"r") && f) {
        const bool read = fscanf_s(f, "%16llx %lld", &n, &made) == 2;
        fclose(f);
        if (read && n && made <= now && now - made < kNumberFor) return n;
    }
    n = random_number();
    if (folder.empty()) return n;
    CreateDirectoryW(folder.c_str(), nullptr);
    f = nullptr;
    if (!_wfopen_s(&f, path.c_str(), L"w") && f) {
        std::fprintf(f, "%016llx %lld\n", n, static_cast<long long>(now));
        fclose(f);
    }
    return n;
}

// ---------------------------------------------------------------- our world's report
// When something is to be sent, and what: our world while it is open, and always that this game runs. `words`: the "key=value"
// lines of our world as it is now.
class Reporter {
public:
    static constexpr double kEvery = 60, kChange = 10;  // (the page forgets a world after 150 seconds without a word)

    void set_game(uint64_t number) { game_ = number; }  // own_number; without it a number for this run

    // Empty: nothing to send now.
    std::string due(double now, bool open, const std::string& words) {
        if (!open) {
            if (!id_) {
                if (said_ && now - at_ < kEvery) return "";
                said_ = true;
                at_ = now;
                return number("game", &game_);
            }
            const std::string bye = head() + "bye=1\n";
            id_ = 0;
            at_ = now;
            return bye;
        }
        if (id_ && now - at_ < (words == last_ ? kEvery : kChange)) return "";
        said_ = true;
        at_ = now;
        last_ = words;
        return head() + words;
    }

private:
    std::string number(const char* key, uint64_t* n) {
        if (!*n) *n = random_number();
        char b[32];
        std::snprintf(b, sizeof(b), "%s=%016llx\n", key, static_cast<unsigned long long>(*n));
        return b;
    }
    std::string head() { return number("id", &id_) + number("game", &game_); }
    uint64_t id_ = 0;    // 0: no world of ours is told
    uint64_t game_ = 0;  // this PC's number
    bool said_ = false;  // something was sent, at `at_`
    double at_ = 0;
    std::string last_;
};

// ---------------------------------------------------------------- zors.dev
constexpr wchar_t kHost[] = L"zors.dev";
constexpr DWORD kTimeoutMs = 6000;
constexpr size_t kMostBody = 512 * 1024;

// One request (on a thread of its own: it waits). False: `why`. `answer`: null when it does not matter.
inline bool request(const wchar_t* agent, const wchar_t* method, const wchar_t* path, const std::string& body, std::string* answer,
                    std::string* why) {
    HINTERNET session = WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session) WinHttpSetTimeouts(session, kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
    HINTERNET connect = session ? WinHttpConnect(session, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET ask = connect ? WinHttpOpenRequest(connect, method, path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                 WINHTTP_FLAG_SECURE)
                            : nullptr;
    const DWORD size = static_cast<DWORD>(body.size());
    bool ok = false;
    if (!ask) {
        *why = "no connection (" + std::to_string(GetLastError()) + ")";
    } else if (!WinHttpSendRequest(ask, WINHTTP_NO_ADDITIONAL_HEADERS, 0, size ? const_cast<char*>(body.data()) : WINHTTP_NO_REQUEST_DATA,
                                   size, size, 0) ||
               !WinHttpReceiveResponse(ask, nullptr)) {
        *why = "no answer (" + std::to_string(GetLastError()) + ")";
    } else {
        DWORD status = 0, bytes = sizeof(status);
        WinHttpQueryHeaders(ask, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes,
                            WINHTTP_NO_HEADER_INDEX);
        ok = status == 200 || status == 204;
        if (!ok) *why = "HTTP " + std::to_string(status);
        DWORD more = 0;
        while (ok && answer && answer->size() < kMostBody && WinHttpQueryDataAvailable(ask, &more) && more) {
            std::string chunk(more, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(ask, &chunk[0], more, &read) || !read) break;
            answer->append(chunk.data(), read);
        }
    }
    if (ask) WinHttpCloseHandle(ask);
    if (connect) WinHttpCloseHandle(connect);
    if (session) WinHttpCloseHandle(session);
    return ok;
}

// ---------------------------------------------------------------- the Steam overlay
// Where the page opens. A game started from a non-Steam shortcut (the low half of the game id 0x02000000) has an overlay
// without a browser. Without an overlay in the process (the game started past Steam) Steam opens it in a window of its own.
enum class Place { Overlay, SteamWindow, Nowhere };
inline Place place_of_page() {
    wchar_t given[32] = L"";
    GetEnvironmentVariableW(L"SteamGameId", given, 32);
    const unsigned long long game = wcstoull(given, nullptr, 10);
    if ((game >> 32) && (game & 0xFF000000ull) == 0x02000000ull) return Place::Nowhere;
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const bool proton = ntdll && GetProcAddress(ntdll, "wine_get_version");  // (its overlay is Linux's: no DLL here)
    return proton || GetModuleHandleW(L"GameOverlayRenderer64.dll") ? Place::Overlay : Place::SteamWindow;
}

}  // namespace coop::activityweb
