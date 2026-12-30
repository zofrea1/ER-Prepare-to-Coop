// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "updates.h"

#include "../er_version.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "lang.h"
#include "log.h"
#include "overlay.h"
#include "updatelogic.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <string>
#include <vector>

namespace coop::updates {
namespace {

// GitHub's REST API: the newest releases of this edition's own repository. (The Dark Souls 1 editions ask theirs for
// .../releases/latest; why this one reads the list: updatelogic.h.)
constexpr wchar_t kHost[] = L"api.github.com";
constexpr wchar_t kPath[] = L"/repos/zofrea1/ER-Prepare-to-Coop/releases?per_page=20";
constexpr wchar_t kReleasesPage[] = L"github.com/zofrea1/ER-Prepare-to-Coop/releases";
// The notice names NexusMods first, then GitHub, as the other editions' does. (Empty: GitHub alone.)
constexpr wchar_t kNexusPage[] = L"nexusmods.com/eldenring/mods/12146";
constexpr char kPrefix[] = "Prepare-to-Coop-v", kSuffix[] = "-ER.zip";  // this edition's file, around the version
constexpr DWORD kTimeoutMs = 5000;
constexpr size_t kMost = 1024 * 1024;  // (a release takes 5 to 35 KB, most of it notes; one that is cut off does not count)

enum class State : int { Off, Asked, Answered, Failed };
std::atomic<State> g_state{State::Off};
std::string g_ours = PTC_ER_VERSION;  // these three are written before g_state
std::string g_why;
Answer g_answer;
bool g_loaded = false, g_shown = false, g_held = false, g_reported = false;  // the game's thread

std::wstring wide(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

struct Handle {
    HINTERNET h;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    operator HINTERNET() const { return h; }
};

// The answer, or why there is none.
bool fetch(std::string* body, std::string* why) {
    const Handle session{WinHttpOpen((L"Prepare-to-Coop/" + wide(PTC_ER_VERSION) + L" (Elden Ring)").c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (session) WinHttpSetTimeouts(session, kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
    const Handle connect{session ? WinHttpConnect(session, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr};
    const Handle request{connect ? WinHttpOpenRequest(connect, L"GET", kPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                      WINHTTP_FLAG_SECURE)
                                 : nullptr};
    if (!request || !WinHttpSendRequest(request, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) {
        *why = "no answer (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        *why = "HTTP " + std::to_string(status);
        return false;
    }
    DWORD more = 0, read = 0;
    while (body->size() < kMost && WinHttpQueryDataAvailable(request, &more) && more) {
        std::string chunk(more, '\0');
        if (!WinHttpReadData(request, chunk.data(), more, &read) || !read) break;
        body->append(chunk.data(), read);
    }
    if (body->empty()) *why = "an empty answer";
    return !body->empty();
}

DWORD WINAPI ask(void*) {
    std::string body;
    bool ok = fetch(&body, &g_why);
    if (ok) {
        g_answer = read_answer(body, g_ours, kPrefix, kSuffix);
        ok = g_answer.releases > 0;
        if (!ok) g_why = "the answer is no list of releases";
    }
    g_state = ok ? State::Answered : State::Failed;
    return 0;
}

}  // namespace

void start(const std::string& version) {
    if (g_state != State::Off) return;
    if (!version.empty()) g_ours = version;
    if (FPSU_DIAGNOSTICS) {
        LOG_INFO("[coop] Update check: nobody is asked (a test build); this is %s", g_ours.c_str());
        return;
    }
    g_state = State::Asked;
    if (const HANDLE t = CreateThread(nullptr, 0, &ask, nullptr, 0, nullptr)) {
        CloseHandle(t);
    } else {
        g_state = State::Off;
        LOG_ERROR("[coop] Update check: could not start (%lu)", GetLastError());
    }
}

void tick() {
    const State state = g_state;
    if (state == State::Off) return;
    // Later on nothing tells a load from the title, so the notice is for the time before the first character alone.
    if (game::in_game()) g_loaded = true;
    if (state == State::Asked) return;
    if (!g_reported) {
        g_reported = true;
        if (state == State::Failed) {
            LOG_INFO("[coop] Update check: %s", g_why.c_str());
        } else if (g_answer.version.empty()) {
            LOG_INFO("[coop] Update check: none of the %d newest releases has a file for Elden Ring; this is %s", g_answer.releases,
                     g_ours.c_str());
        } else {
            LOG_INFO("[coop] Update check: the newest release for Elden Ring is %s, this is %s%s", g_answer.version.c_str(),
                     g_ours.c_str(), g_answer.newer ? ": a newer one is out" : "");
        }
    }
    if (state == State::Failed || !g_answer.newer || g_loaded) {
        if (g_shown) overlay::set_notice({});
        g_shown = false;
        g_state = State::Off;
        return;
    }
    if (g_shown || g_held) return;
    const LangPage own_text;  // the overlay draws these with a Windows font: the INI's Language (lang.h)
    const bool nexus = kNexusPage[0] != 0;
    std::vector<std::wstring> lines{tr(L"Prepare to Co-op ") + wide(g_answer.version) + tr(L" is available"),
                                    tr(L"You have ") + wide(g_ours) + (nexus ? tr(L". Download the new version from NexusMods or GitHub:")
                                                                             : tr(L". Download the new version from GitHub:"))};
    if (nexus) lines.push_back(kNexusPage);
    lines.push_back(kReleasesPage);
    overlay::set_notice(lines);
    g_shown = true;
}

void hold(bool held) { g_held = held; }

}  // namespace coop::updates
