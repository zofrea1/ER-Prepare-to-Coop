// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "firststart.h"

#include "fpsu_buildcfg.h"
#include "lang.h"
#include "savecopy.h"
#include "settings.h"
#include "startlog.h"
#include "../../shared/importbox.h"
#include "../../shared/saveimport.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>

#include <atomic>
#include <cstring>
#include <string>

extern const LangBlob kCoopLang[];    // coop_lang_data.cpp
extern const LangBlob kCoopLangEr[];  // coop_lang_er.cpp

namespace coop::firststart {
namespace {

using importbox::Answer;
using saveimport::Save;

SRWLOCK g_asking = SRWLOCK_INIT;  // held while the question stands
std::atomic<bool> g_opened{false};  // the game has made its first call on the save

const char* word(Save s) { return s == Save::whole ? "there" : s == Save::none ? "none" : "not usable"; }

// %APPDATA%\EldenRing\<the account's number>. False: Steam or Windows gave no answer.
bool save_folder(std::wstring* folder) {
    using UserFn = void*(__cdecl*)();
    using IdFn = uint64_t(__cdecl*)(void*);
    const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    const auto user_fn = api ? reinterpret_cast<UserFn>(GetProcAddress(api, "SteamAPI_SteamUser_v021")) : nullptr;
    const auto id_fn = api ? reinterpret_cast<IdFn>(GetProcAddress(api, "SteamAPI_ISteamUser_GetSteamID")) : nullptr;
    void* user = user_fn && id_fn ? user_fn() : nullptr;
    const uint64_t id = user ? id_fn(user) : 0;
    wchar_t data[MAX_PATH] = L"", number[24];
    if (!id || FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, data))) return false;
    swprintf_s(number, L"%llu", static_cast<unsigned long long>(id));
    *folder = std::wstring(data) + L"\\EldenRing\\" + number;
    return true;
}

// The box's language: the INI's Language, else the one Steam has for the game. (The game chooses its own later; gamelang.cpp follows it.)
void choose_language(const wchar_t* dll_path) {
    lang_register(kCoopLangEr);
    lang_register(kCoopLang);
    std::string name;
    settings_read_keys(dll_path, [&name](const std::string& key, const std::string& value) {
        if (key == "language") name = value;
    });
    const char* code = lang_from_name(name.c_str());
    if (!code) {
        using AppsFn = void*(__cdecl*)();
        using LanguageFn = const char*(__cdecl*)(void*);
        const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
        const auto apps_fn = api ? reinterpret_cast<AppsFn>(GetProcAddress(api, "SteamAPI_SteamApps_v008")) : nullptr;
        const auto language_fn = api ? reinterpret_cast<LanguageFn>(GetProcAddress(api, "SteamAPI_ISteamApps_GetCurrentGameLanguage")) : nullptr;
        void* apps = apps_fn && language_fn ? apps_fn() : nullptr;
        code = apps ? lang_from_name(language_fn(apps)) : nullptr;
    }
    std::wstring dir = dll_path;
    dir.resize(dir.find_last_of(L'\\') + 1);
    lang_set(code ? code : "en", dir.c_str());
}

void ask_now(const wchar_t* dll_path, const char* save_extension, bool remote_control, const char* test_answer) {
    saveimport::Place place;
    if (!save_folder(&place.folder)) {
        startlog::error("[coop] First start: the save's folder is not known (Steam or Windows gave no answer): nothing is asked");
        return;
    }
    place.name = L"ER0000";
    place.own.assign(save_extension, save_extension + std::strlen(save_extension));
    const std::string file = std::string("ER0000.") + save_extension;
    const saveimport::Found found = saveimport::look(place, &savecopy::whole);
    if (found.own) return;  // every start but the first
    startlog::info("[coop] First start: there is no %s yet. The normal save: %s%s%s; Seamless Co-op's: %s%s%s", file.c_str(),
                   word(found.normal), found.normal_why.empty() ? "" : ", ", found.normal_why.c_str(), word(found.seamless),
                   found.seamless_why.empty() ? "" : ", ", found.seamless_why.c_str());
    if (!found.ask()) return;
    importbox::Question q;
    q.normal = found.normal;
    q.seamless = found.seamless;
    q.file.assign(file.begin(), file.end());
    const bool scripted = FPSU_DIAGNOSTICS && (*test_answer || remote_control) && std::strcmp(test_answer, "box") != 0;
    if (!scripted) choose_language(dll_path);
    for (;;) {
        Answer a;
        if (scripted) {
            a = std::strcmp(test_answer, "normal") == 0 ? Answer::normal : std::strcmp(test_answer, "seamless") == 0 ? Answer::seamless : Answer::fresh;
            startlog::info("[coop] First start: no box in this test run (RemoteControl; TestImport = box shows it)");
        } else {
            startlog::info("[coop] First start: the box asks whether to bring characters along");
            a = importbox::ask(q);
        }
        if (a == Answer::no_box) startlog::error("[coop] First start: the box could not be shown (error %lu)", GetLastError());
        if (a != Answer::normal && a != Answer::seamless) {
            startlog::info("[coop] First start: a fresh start, nothing is copied");
            return;
        }
        std::string why;
        const bool normal = a == Answer::normal;
        if (saveimport::copy(place, normal ? saveimport::Kind::normal : saveimport::Kind::seamless, &savecopy::whole, &why)) {
            startlog::info("[coop] First start: %s is a copy of %s, checked", file.c_str(), normal ? "the normal save" : "Seamless Co-op's save");
            return;
        }
        startlog::error("[coop] First start: %s was NOT made: %s. The save that was to be copied is as it was", file.c_str(), why.c_str());
        if (scripted) return;
        q.failed = true;
    }
}

}  // namespace

void ask(const wchar_t* dll_path, const char* save_extension, bool remote_control, const char* test_answer) {
    AcquireSRWLockExclusive(&g_asking);
    if (g_opened.load()) {
        startlog::error("[coop] First start: the game has opened its save already: nothing is asked");
    } else {
        try {
            ask_now(dll_path, save_extension, remote_control, test_answer);
        } catch (...) {  // (no memory for a copy of the file) never into the game
            startlog::error("[coop] First start: not enough memory: nothing is copied");
        }
    }
    ReleaseSRWLockExclusive(&g_asking);
}

void before_the_save() {
    g_opened = true;
    AcquireSRWLockShared(&g_asking);
    ReleaseSRWLockShared(&g_asking);
}

}  // namespace coop::firststart
