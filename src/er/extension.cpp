// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Prepare to Co-op Edition for Elden Ring behind the FPS Unlock's extension interface (fps-unlock/src/dsr/extension.h,
// unchanged): the host (dllmain.cpp) calls these at fixed points of its start-up. The twin of src/ds3/extension.cpp.
//
// Order (Arxan rules it, as on Remastered and Dark Souls III):
//   DllMain (attach), in the process the launcher holds before its first instruction (launch.h): the INI is read; then the
//     two guards, first of all and whatever the INI says: the FromSoftware server cut-off's first layer (cutoff.h) and the
//     save guard (savefile.h). When either does not go in, the launcher ends the process: the game never runs without them.
//     (Dark Souls III's DLL is loaded by the game itself; there the game ran on, with a box.) Then the executable is looked
//     at. Only when all of it is right and the INI is clear and says PrepareToCoop = true, dearxan is started. When not, the
//     co-op stays off for the run, no code of the game is changed, and the log and a message box say why (refusal.h): doubt
//     means offline.
//   dearxan's callback (the game's entry point): the login blocked in the game's code first (cut-off layer 2), then
//     the ownership gate (coop/ownership.h).
//   The game's SteamAPI_Init (its main thread, early in WinMain): Steam says whether the account owns the game. No:
//     the game is closed by this DLL. Yes: a first start asks whether to bring characters along (coop/firststart.h), then the
//     co-op's early hooks (coop_install_early), then the host's own early
//     work (`early`). Nothing of the co-op but the cut-off and the save guard is in the game before that. The host's
//     start-up thread waits for it (wait_patching).
//   The start-up thread (start): the log lines kept until now, then the co-op's hooks (coop_install). When those fail,
//     the co-op is off for the run, with the box.
#include "extension.h"

#include "addr.h"
#include "config.h"
#include "fpsu_buildcfg.h"
#include "framerate.h"
#include "remote.h"
#include "coop/achievements.h"
#include "coop/activity.h"
#include "coop/arxan.h"
#include "coop/coop.h"
#include "coop/coopmenu.h"
#include "coop/crowd.h"
#include "coop/deathtext.h"
#include "coop/mapscreen.h"
#include "coop/waypoints.h"
#include "coop/cutoff.h"
#include "core/entrypoint.h"
#include "gamelang_er.h"
#include "coop/exitdlc.h"
#include "coop/firststart.h"
#include "coop/freeplay.h"
#include "coop/fulldump.h"
#include "coop/imagedump.h"
#include "coop/logupload.h"
#include "coop/netrate.h"
#include "coop/overlay.h"
#include "coop/ownership.h"
#include "coop/rulescmd.h"
#include "coop/savefile.h"
#include "coop/secondcopy.h"
#include "coop/sessioncmd.h"
#include "coop/friends.h"
#include "coop/items.h"
#include "coop/severer.h"
#include "coop/text.h"
#include "coop/sendrate.h"
#include "coop/spirits.h"
#include "coop/startlog.h"
#include "coop/steam.h"
#include "log.h"
#include "refusal.h"
#include "shell.h"
#include "er_version.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

CoopConfig g_config;
bool g_loaded = false;
bool g_coop_mode = false;          // attach started dearxan (PrepareToCoop on, the guards in, the game known)
std::string g_not_guarded;         // why the game must not run at all: a guard is not in (the launcher ends it)
int g_test_stage = 0;              // TestStage (diagnostics builds): 1, 2 or 3 stops the start-up there
volatile bool g_coop_on = false;   // the co-op may run: Arxan neutered, the cut-off complete, the game owned, then
                                   // coop_install done
bool g_cutoff_complete = false;    // dearxan's callback: Arxan neutered and both layers of the cut-off in
std::string g_refusal;             // why the co-op is off although the player did not turn it off (for the message box)
std::string g_fix;                 // ... and what the player does to play co-op ("": nothing to say)
wchar_t g_dll_path[MAX_PATH] = L"";
HANDLE g_patch_ok = nullptr;       // set once dearxan's callback has finished (the host's start-up thread waits)
void (*g_early)() = nullptr;

void load(HMODULE dll) {
    if (g_loaded) return;
    g_loaded = true;
    GetModuleFileNameW(dll, g_dll_path, MAX_PATH);
    g_config = coop_config_load(g_dll_path);
}

// TestRefusal = `what` (config.h; diagnostics builds): this refusal is staged for the run.
bool staged(const char* what) { return FPSU_DIAGNOSTICS && std::strcmp(g_config.test_refusal, what) == 0; }

// Diagnostics (RemoteControl): the shell's own commands. (Those of the co-op's modules come with them: on Dark Souls III
// spectate.cpp registers `kneeltest`, `coophost`, `npcs` ... behind these.)
bool remote_command(const char* line, char* reply, size_t size) {
    if (framerate::command(line, reply, static_cast<unsigned>(size))) return true;
    if (coop::sessioncmd::remote(line, reply, size)) return true;
    if (coop::rulescmd::remote(line, reply, size)) return true;
    if (coop::coopmenu::remote(line, reply, size)) return true;
    if (coop::mapscreen::remote(line, reply, size)) return true;
    if (coop::waypoints::remote(line, reply, size)) return true;
    if (coop::text::remote(line, reply, size)) return true;
    if (coop::deathtext::remote(line, reply, size)) return true;
    if (coop::severer::remote(line, reply, size)) return true;
    if (coop::friends::remote(line, reply, size)) return true;
    if (coop::activity::remote(line, reply, size)) return true;
    if (coop::items::remote(line, reply, size)) return true;
    if (coop::spirits::remote(line, reply, size)) return true;
    if (coop::freeplay::remote(line, reply, size)) return true;
    if (coop::sendrate::remote(line, reply, size)) return true;
    if (coop::crowd::remote(line, reply, size)) return true;
    if (coop::netrate::remote(line, reply, size)) return true;
    // `cutoff` writes the cut-off's counts (cutoff.h, report) to the log.
    if (std::strcmp(line, "cutoff") == 0) {
        coop::cutoff::report();
        std::snprintf(reply, size,
                      "cutoff: %s, %d lookups refused, %d WinHTTP connections refused, %d game sockets refused, %d logins "
                      "blocked, %d leaks",
                      coop::cutoff::armed() ? "armed" : "NOT ARMED", coop::cutoff::lookups_blocked(),
                      coop::cutoff::http_blocked(), coop::cutoff::sockets_blocked(), coop::cutoff::logins_blocked(),
                      coop::cutoff::leaks());
        return true;
    }
    // `savefile`: what the save guard has done (savefile.h).
    if (std::strcmp(line, "savefile") == 0) {
        std::snprintf(reply, size, "%s; %d file calls sent to the co-op's save, %d passed", coop::savefile::report().c_str(),
                      coop::savefile::redirected(), coop::savefile::passed());
        return true;
    }
    // `addrs`: the address table in use, and the sites whose code is not the game's own now (hooked or patched).
    if (std::strcmp(line, "addrs") == 0) {
        std::snprintf(reply, size, "addrs: version %s; changed code at: %s", addr::version(), addr::changed_list().c_str());
        return true;
    }
    // `dumpimage PATH` writes the running game's image to PATH (coop/imagedump.h).
    if (std::strncmp(line, "dumpimage ", 10) == 0) {
        const std::string narrow = line + 10;
        const std::wstring path(narrow.begin(), narrow.end());
        std::snprintf(reply, size, "dumpimage: %s", coop::imagedump::write(path.c_str()).c_str());
        return true;
    }
    return false;
}

// The co-op stays off for this run: `why` (no full stop) and `fix` (or nothing) go into the box (refusal_box). Both guards
// are in: there is no run without them.
void refuse(const std::string& why, const std::string& fix = "") {
    g_refusal = why;
    g_fix = fix;
    coop::startlog::error("[coop] Prepare to Co-op is OFF: %s. The game stays cut off from FromSoftware's servers and on the "
                          "co-op's save for this run", why.c_str());
}

// Steam has said the account owns the game (ownership.h: the game's main thread right after its SteamAPI_Init, in
// WinMain; or the start-up thread when the gate could not go in). From here the co-op may be in the game.
void owned() {
    coop::secondcopy::passed();
    // TestNoAchievements: before the game goes on from its SteamAPI_Init, in a run without the co-op too.
    coop::achievements::test_swallow_steam("right after the game's SteamAPI_Init, before the game goes on");
    if (!g_cutoff_complete) return;  // refused before, or TestStage 2: the game is owned and runs without the co-op
    if (!FPSU_DIAGNOSTICS || g_config.test_exit_dlc) coop::exitdlc::install([](bool here) {
        if (here) coop::steam::shut_down();
        coop::logupload::game_ends();
    });
    if (g_test_stage == 3) {
        coop::startlog::info("[coop] TestStage = 3: both layers of the FromSoftware server cut-off with their watch, the save "
                             "guard, dearxan and the ownership check are in, and nothing of the co-op's: no hook, no tick");
        return;
    }
    // No co-op save on this account yet: the player's own saves are offered (a box; the game waits).
    coop::firststart::ask(g_dll_path, coop::savefile::extension(), g_config.remote_control, g_config.test_import);
    g_coop_on = true;
    if (FPSU_DIAGNOSTICS && g_config.test_language >= 0) gamelang_test(g_config.test_language);  // before WinMain's choice
    coop_install_early(g_config);
    // The host changes nothing in the game unless the co-op is on (dllmain.cpp).
    if (g_early) g_early();
}

// dearxan's callback: the game's entry point, before its C runtime and WinMain.
void on_neutered(const coop::arxan::Status& s) {
    coop::startlog::info("[coop] Arxan: %s", coop::arxan::describe(s).c_str());
    if (!s.success) {
        refuse("dearxan could not neuter Arxan (" + coop::arxan::describe(s) + ")");
    } else if (!s.detected) {
        const std::string other = core::entrypoint::found();
        refuse(other.empty() ? "dearxan found no Arxan in this executable: it is not the Steam build the co-op is made for"
                             : other + ", and the co-op cannot start behind it");
    } else if (!s.at_entry_point || staged("entry")) {
        // dearxan calls back at the game's entry point, holding it, when it is started before it (from DllMain, as
        // here); else on a thread of its own while the game may already run. The login block and the co-op's early
        // hooks must go in before the game's WinMain (RC review, platform suggestion 2), so none of them go in.
        // TestRefusal = entry (diagnostics builds) takes this path for the in-game test.
        refuse(std::string("dearxan's callback did not come at the game's entry point") +
               (s.at_entry_point ? " (TestRefusal = entry)" : "") + ", so the game may already be running");
    }
    if (g_refusal.empty() && FPSU_DIAGNOSTICS && g_config.dump_image[0]) {
        // DumpImage: the game's image as dearxan leaves it, before any hook of ours and any code of the game.
        const std::wstring path(g_config.dump_image, g_config.dump_image + std::strlen(g_config.dump_image));
        coop::startlog::info("[coop] DumpImage: %s", coop::imagedump::write(path.c_str()).c_str());
    }
    if (!g_refusal.empty()) {
        // Refused above.
    } else if (g_test_stage == 2) {
        coop::startlog::info("[coop] TestStage = 2: Arxan is neutered and nothing else is done: no login block, no hook of "
                             "the co-op's. Layer 1 of the FromSoftware server cut-off stays armed");
    } else if (!coop::cutoff::install_after_neuter(FPSU_DIAGNOSTICS && g_config.test_login_attempt,
                                                    FPSU_DIAGNOSTICS && g_config.test_put_back)) {
        refuse(std::string("the second part of the FromSoftware server cut-off is not complete: ") + coop::cutoff::why());
    } else {
        g_cutoff_complete = true;
    }
    // The ownership gate, in every run dearxan has touched: also in one that refused the co-op above, or stops here
    // (TestStage 2). owned() above does the rest.
    const bool fake = staged("notowned");
    if (!coop::ownership::install_gate(static_cast<uint32_t>(g_config.app_id), fake, &owned)) {
        coop::startlog::error("[coop] Ownership: no gate (%s): Steam is asked from the start-up thread instead",
                              coop::ownership::why());
    }
    SetEvent(g_patch_ok);
}

bool attach(HMODULE dll, void (*early)()) {
    load(dll);
    g_early = early;
    g_test_stage = FPSU_DIAGNOSTICS ? g_config.test_stage : 0;
    // The achievement swallow (achievements.h) of a test's build: first of all, so that it holds in a run that stops at any
    // step below.
    if (PTC_TEST_NO_AWARDS || (FPSU_DIAGNOSTICS && g_config.test_no_achievements)) {
        coop::achievements::test_swallow_start();
    }
    if (FPSU_DIAGNOSTICS) coop::savefile::test_graphics_config(g_config.test_graphics_config);
    if (FPSU_DIAGNOSTICS || PTC_TEST_NO_AWARDS) coop::fulldump::install(g_config.test_full_dump);
    if (FPSU_DIAGNOSTICS && g_config.test_keep_off_cpus) {
        DWORD_PTR mine = 0, all = 0;
        GetProcessAffinityMask(GetCurrentProcess(), &mine, &all);
        const DWORD_PTR want = mine & ~static_cast<DWORD_PTR>(g_config.test_keep_off_cpus);
        const bool ok = want && SetProcessAffinityMask(GetCurrentProcess(), want);
        coop::startlog::info("[coop] TestKeepOffCpus: the game runs on the logical processors %llX of %llX%s",
                             static_cast<unsigned long long>(ok ? want : mine), static_cast<unsigned long long>(all),
                             ok ? "" : ": NOT changed");
    }
    // The two guards, whatever is wrong with the INI or the executable: the launcher lets the game run only with both.
    // (TestRefusal = noguard, diagnostics builds: as if the second had not gone in.)
    if (!coop::cutoff::install_network(g_config.socket_guard)) {
        g_not_guarded = std::string("the cut-off from FromSoftware's servers could not be put in place: ") +
                        coop::cutoff::why();
    } else if (!coop::savefile::install_guard(g_config.save_extension)) {
        g_not_guarded = std::string("the co-op's save file could not be kept apart from your normal one: ") +
                        coop::savefile::why();
    } else if (staged("noguard")) {
        g_not_guarded = "TestRefusal = noguard (a diagnostics build's test of a guard that does not go in)";
    }
    if (!g_not_guarded.empty()) {
        coop::startlog::error("[coop] The game is NOT STARTED: %s", g_not_guarded.c_str());
        return false;
    }
    coop::secondcopy::install();  // after the guards: a second copy of the game has them too until it ends
    // The app id in the environment and the executable. Read only: Arxan is still on.
    const bool known = coop::cutoff::check_game(static_cast<uint32_t>(g_config.app_id), staged("version"));
    for (const std::string& line : g_config.ini_notes) coop::startlog::info("[coop] INI: %s", line.c_str());
    if (!g_config.enabled) {
        // PrepareToCoop = false: the launcher's game without the co-op. It is cut off and on the co-op's save all the same.
        refuse("ER-Prepare-to-Coop.ini says PrepareToCoop = false", "write PrepareToCoop = true in ER-Prepare-to-Coop.ini, "
               "save it and start the co-op again");
        return false;
    }
    if (!known) {
        refuse(coop::cutoff::why(), coop::cutoff::other_exe() ? "Elden Ring has to be one of these versions from Steam: " +
                                                                    std::string(addr::supported_versions())
                                                              : "");
        return false;
    }
    if (!g_config.ini_problem.empty()) {
        refuse(g_config.ini_problem, g_config.ini_fix);
        return false;
    }
    if (g_test_stage == 1) {
        coop::startlog::info("[coop] TestStage = 1: layer 1 of the FromSoftware server cut-off and the save guard alone. "
                             "dearxan is not started and nothing of the game's code is changed; Arxan is on");
        return false;
    }
    g_patch_ok = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_patch_ok) {
        refuse("Windows gave no event for the start-up order");
        return false;
    }
    g_coop_mode = true;
    coop::startlog::info("[coop] Arxan: starting dearxan 0.5.8 (it calls back at the game's entry point)");
    coop::arxan::neuter(&on_neutered);
    return true;
}

bool wait_patching() {
    // The host has opened the log before it calls this, so DllMain's lines (the cut-off armed, the save
    // guard) are written now, before dearxan's analysis ends, and what follows goes to the log at once. A test that
    // sees no "LAYER 1 ARMED" line within seconds of the start closes the game.
    coop::startlog::flush();
    if (!g_coop_mode) return false;
    // The callback comes at the game's entry point, right after this DLL's DllMain; a minute is far more than it takes.
    if (WaitForSingleObject(g_patch_ok, 60000) != WAIT_OBJECT_0) {
        refuse("dearxan's callback has not come after a minute");
        coop::ownership::wait(120000);
        return false;
    }
    // The ownership check: the gate answers within the game's first second (its SteamAPI_Init). It returns owned, or
    // the game has been closed; two minutes without any answer close it too.
    coop::ownership::wait(120000);
    // The host changes the game (its settings page, the swap chain's Present) only with the co-op on.
    return g_coop_on;
}

DWORD WINAPI refusal_box(void*) {
    refusal::Box box;
    box.why = g_refusal;
    box.fix = g_fix;
    box.save_ext = coop::savefile::extension();
    const std::string text = refusal::text(box);
    std::string line = text;
    std::replace(line.begin(), line.end(), '\n', ' ');
    LOG_INFO("[coop] The message box says: %s", line.c_str());
    // The reason can hold a line of the player's INI (UTF-8).
    std::wstring wide(text.size() + 1, L'\0');
    wide.resize(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &wide[0],
                                                        static_cast<int>(wide.size()))));
    // MB_TOPMOST: the game's window comes up over a box from this thread and keeps the foreground.
    MessageBoxW(nullptr, wide.c_str(), L"Prepare to Co-op", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    return 0;
}

void start(HMODULE dll) {
    // The INI as DllMain read it: the guards went in by it, and a second reading could find the file locked.
    coop::startlog::flush();
    CoopConfig run = g_config;
    run.enabled = g_coop_on;
    // The co-op's own install can still fail after its early hooks went in (the game's Steam imports, or the rules',
    // world's or summons' hooks; RC review, platform #4): the shell is then off as for any other refusal, so the box,
    // the launch step, the overlay, the title and the FPS Unlock's StartOffline are decided after it. The early Steam
    // hooks pass the game's calls straight on (steam::activate is never called).
    const std::string late = coop_install(run);
    if (!late.empty()) {
        g_coop_on = false;
        refuse(late);
    }
    if (!g_coop_on && !g_refusal.empty()) {
        // The box on a thread of its own: the start-up goes on.
        if (HANDLE t = CreateThread(nullptr, 0, refusal_box, nullptr, 0, nullptr)) CloseHandle(t);
    }
    if (FPSU_DIAGNOSTICS && g_config.test_layer1) coop::cutoff::self_test();
    if (FPSU_DIAGNOSTICS && g_config.test_close_game[0]) coop::cutoff::test_close(g_config.test_close_game);
    coop::cutoff::report();
    if (!g_coop_on) LOG_INFO("[coop] %s", coop::savefile::report().c_str());
    // The shell's commands also in a run without the co-op, so that a test can ask what the guards did.
    if (FPSU_DIAGNOSTICS) remote_set_extension(&remote_command);
    // (A second copy of the game has a log of its own, and ends itself at once.)
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(dll, path, MAX_PATH);
    coop::logupload::install(path, g_config.upload_logs && !coop::secondcopy::other_running(), g_config.upload_logs_to,
                             g_config.upload_logs_name, coop::exitdlc::installed());
}

bool wants_present() { return g_config.enabled; }

// The player panel, the notices and the prompts (coop/overlay.cpp), on the render thread before the settings page's frame.
void swap_chain_created(IDXGISwapChain* swap_chain) {
    if (g_coop_on) coop::overlay::attach(swap_chain);
}
void present(IDXGISwapChain* swap_chain) {
    if (g_coop_on) coop::overlay::present(swap_chain);
}

// The co-op hooks the game's Steam imports itself only while it is on (coop_install_early). After a late install
// failure its import hooks stay in the slots but pass every call straight to Steam (steam.h, activate), so it does not
// handle them: false, as for any refusal.
bool hooks_steam_imports() { return g_coop_on; }

bool arxan_neutered() { return coop::arxan::neutered(); }

// The co-op plays online through its own sessions, with FromSoftware's servers cut off.
bool runs_networking() { return g_coop_on; }

// D33: the input a co-op view hides from the game (coop_set_input_mask).
std::atomic<const DsrInputMask* (*)()> g_input_mask{nullptr};
const DsrInputMask* input_mask() {
    const auto fn = g_input_mask.load(std::memory_order_acquire);
    return fn && g_coop_on ? fn() : nullptr;
}

const DsrExtension kExtension = {"Prepare to Co-op v" PTC_ER_VERSION " (Elden Ring)",
                                 &attach,
                                 &wait_patching,
                                 &start,
                                 &wants_present,
                                 &swap_chain_created,
                                 &present,
                                 &hooks_steam_imports,
                                 &arxan_neutered,
                                 &runs_networking,
                                 &input_mask};

}  // namespace

const DsrExtension* dsr_extension() { return &kExtension; }

// (shell.h)
const char* extension_not_guarded() { return g_not_guarded.c_str(); }

void coop_set_input_mask(const DsrInputMask* (*fn)()) { g_input_mask.store(fn, std::memory_order_release); }
