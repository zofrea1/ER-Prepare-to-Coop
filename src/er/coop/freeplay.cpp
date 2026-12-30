// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "freeplay.h"

#include "../addr.h"
#include "../vault.h"
#include "achievements.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "savefile.h"

#include "fpsu_buildcfg.h"  // FPSU_DIAGNOSTICS

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace coop::freeplay {
namespace {

// How Elden Ring keeps its save (2.7.2.0, read in the game's code):
//   - A save is asked for with two bytes of GameMan, +B72h (the character) and +B73h (the profile); kSaveNow sets both. The
//     in-game step (0xAFD060) begins it when the save machine, GameMan+B80h, is idle (0); it is 1 from there until the save's
//     thread is done, the second file ER0000.ptc.bak included (0xAFD2B0). It is written in place.
//   - Quit Game's "yes" sets the byte [[CSMenuMan]+8]+5Dh. The in-game step (0xAFBEB0) reads it, saves once more, and leaves
//     the world only when the machine is idle and nothing more is asked for. Then the title begins (kTitleBegins).
//   - After the title's button the profile is read from the file again, and the regulation, and then the character that is
//     chosen: every one of these loads goes through kLoadBegins.
// So with the vault armed up to the title's first step, all that free play wrote is in the scratch files, and all that the
// game loads next is the player's own.
constexpr uintptr_t kSaveMachine = 0xB80, kSaveAsked = 0xB72, kProfileAsked = 0xB73;
constexpr uintptr_t kTitleHolder = 0x8, kTitleAsked = 0x5D;

constexpr double kSaveWithin = 20;   // seconds for the save that is asked for when free play begins
constexpr int kCloseWithin = 10000;  // milliseconds: a load at the title waits this long for a vault that is still closing

bool g_installed = false, g_tried = false;
std::atomic<unsigned> g_title_entries{0};

enum class Step { None, Saving, Closing, Failed };
std::atomic<Step> g_step{Step::None};
double g_since = 0;
uint64_t g_written = 0;   // when the save was last written, before we asked
bool g_save_asked = false;
bool g_unwanted = false;  // given up while the vault closed
std::string g_why;
std::atomic<bool> g_title_since{false};  // the title has begun since the vault was armed (or began to close)

uintptr_t title_byte() {
    const uintptr_t menu = peek::global(addr::kCSMenuMan);
    const uintptr_t holder = menu ? peek::ptr_at(menu + kTitleHolder) : 0;
    return holder ? holder + kTitleAsked : 0;
}
bool save_machine_idle() {
    const uintptr_t man = peek::global(addr::kGameMan);
    return man && peek::value<int>(man + kSaveMachine, -1) == 0 && peek::value<uint8_t>(man + kSaveAsked, 1) == 0 &&
           peek::value<uint8_t>(man + kProfileAsked, 1) == 0;
}

void tell_notes() {
    for (const std::string& line : vault::notes()) LOG_INFO("[coop] Free play vault: %s", line.c_str());
}

// The title says "Quit Game was not used" when the save still has the mark that a character is in play. The save that free
// play began with has it, and Quit Game took it from the scratch file only: nothing was lost, so nothing is said, once.
std::atomic<bool> g_mark_is_ours{false};
constexpr uintptr_t kMark = 4;
constexpr int kStillMarked = 7;

void put_away(const char* why, bool title = true) {
    if (!vault::armed()) return;
    const vault::Report r = vault::put_away();
    g_mark_is_ours = title;
    tell_notes();
    LOG_INFO("[coop] Free play: the vault is put away (%s): %u call(s) of the game went to the scratch files%s, %d save "
             "file(s) checked, %d changed, %d not readable for the check", why, r.redirected,
             r.refused ? (", " + std::to_string(r.refused) + " refused").c_str() : "", r.files, r.changed, r.unread);
    if (r.changed) {
        LOG_ERROR("[coop] Free play: %d save file(s) changed while the vault was armed; %d put back from the copy made when "
                  "free play began (the changed file is beside it, .freeplay-changed)", r.changed, r.restored);
    }
}

DWORD WINAPI close_vault(void*) {
    vault::close();
    return 0;
}

using TitleStepFn = void (*)(uintptr_t step);
TitleStepFn g_title_step = nullptr;
void hk_title_begins(uintptr_t step) {
    ++g_title_entries;
    g_title_since = true;
    if (vault::armed() && save_machine_idle()) put_away("the title screen");
    g_title_step(step);
}

// Nothing of the player's is ever loaded from a scratch file: whatever kept the vault up to here, it goes first.
using LoadFn = uint64_t (*)(void* manager, int content, char flag);
LoadFn g_load = nullptr;
uint64_t hk_load_begins(void* manager, int content, char flag) {
    if (vault::phase() != vault::Phase::Open && (g_title_since || !game::in_game())) {
        for (int waited = 0; waited < kCloseWithin && vault::phase() == vault::Phase::Closing; waited += 5) Sleep(5);
        put_away("a load from the save file begins");
    }
    return g_load(manager, content, flag);
}

using QuitCheckFn = void* (*)(uintptr_t* context, void* result);
QuitCheckFn g_quit_check = nullptr;
void* hk_quit_check(uintptr_t* context, void* result) {
    uintptr_t check = 0;
    int mark = 0;
    const bool ours = g_mark_is_ours.exchange(false) && read_ptr(reinterpret_cast<uintptr_t>(context), &check) && check &&
                      read(check + kMark, &mark) && mark == kStillMarked;
    const int none = 0;
    if (ours) write(check + kMark, &none, sizeof(none));
    void* const out = g_quit_check(context, result);
    if (ours) {
        write(check + kMark, &mark, sizeof(mark));
        LOG_INFO("[coop] Free play: the title's word on Quit Game is left out (the save is as free play found it)");
    }
    return out;
}

// ---------------------------------------------------------------- what the game does with its save (diagnostics)
struct SaveCall {
    const char* call = nullptr;
    char name[48] = {};  // the file's name, without its folder
    DWORD access = 0, disposition = 0;
    unsigned before = 0, held = 0;  // times without the vault, and with it armed
};
constexpr int kSaveCalls = 32;
SaveCall g_calls[kSaveCalls];
SRWLOCK g_calls_lock = SRWLOCK_INIT;

void note_call(const char* call, LPCWSTR path, DWORD access, DWORD disposition) {
    if (!FPSU_DIAGNOSTICS || !vault::is_save(path)) return;
    const DWORD error = GetLastError();
    char name[48];
    _snprintf_s(name, _TRUNCATE, "%ls", vault::file_name(path));
    AcquireSRWLockExclusive(&g_calls_lock);
    for (SaveCall& c : g_calls) {
        if (c.call && (c.call != call || c.access != access || c.disposition != disposition || std::strcmp(c.name, name) != 0)) continue;
        if (!c.call) {
            c.call = call;
            c.access = access;
            c.disposition = disposition;
            strcpy_s(c.name, name);
        }
        ++(vault::armed() ? c.held : c.before);
        break;
    }
    ReleaseSRWLockExclusive(&g_calls_lock);
    SetLastError(error);
}
void log_save_calls() {
    AcquireSRWLockShared(&g_calls_lock);
    int n = 0;
    for (const SaveCall& c : g_calls) {
        if (!c.call) break;
        ++n;
        LOG_INFO("[coop] freeplay: %s %s, access %08lX, disposition / flags %lu: %u time(s) with the vault away, %u with it armed",
                 c.call, c.name, c.access, c.disposition, c.before, c.held);
    }
    ReleaseSRWLockShared(&g_calls_lock);
    LOG_INFO("[coop] freeplay: %d different call(s) on the save; the vault is %s", n,
             !available() ? "NOT available" : armed() ? "armed" : "away");
}

// ---------------------------------------------------------------- the hooks (any thread)
HANDLE WINAPI on_create(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags,
                        HANDLE model) {
    note_call("CreateFileW", name, access, disposition);
    return vault::hk_create(name, access, share, security, disposition, flags, model);
}
BOOL WINAPI on_move(LPCWSTR from, LPCWSTR to) {
    note_call("MoveFileW from", from, 0, 0);
    note_call("MoveFileW to", to, 0, 0);
    return vault::hk_move(from, to);
}
BOOL WINAPI on_move_ex(LPCWSTR from, LPCWSTR to, DWORD flags) {
    note_call("MoveFileExW from", from, 0, flags);
    note_call("MoveFileExW to", to, 0, flags);
    return vault::hk_move_ex(from, to, flags);
}
BOOL WINAPI on_delete(LPCWSTR name) {
    note_call("DeleteFileW", name, 0, 0);
    return vault::hk_delete(name);
}
BOOL WINAPI on_copy(LPCWSTR from, LPCWSTR to, BOOL keep) {
    note_call("CopyFileW from", from, 0, 0);
    note_call("CopyFileW to", to, 0, static_cast<DWORD>(keep));
    return vault::hk_copy(from, to, keep);
}
BOOL WINAPI on_set_attr(LPCWSTR name, DWORD attributes) {
    note_call("SetFileAttributesW", name, attributes, 0);
    return vault::hk_set_attr(name, attributes);
}

bool put_vault_in() {
    savefile::FileCalls calls;
    if (!savefile::behind_guard(&calls)) return false;
    vault::Calls& v = vault::state().calls;
    v.create = reinterpret_cast<vault::CreateFileFn>(calls.create_w);
    v.move = reinterpret_cast<vault::MoveFileFn>(calls.move_w);
    v.move_ex = reinterpret_cast<vault::MoveFileExFn>(calls.move_ex_w);
    v.del = reinterpret_cast<vault::DeleteFileFn>(calls.delete_w);
    v.copy = reinterpret_cast<vault::CopyFileFn>(calls.copy_w);
    v.set_attr = reinterpret_cast<vault::SetAttrFn>(calls.set_attr_w);
    v.get_attr = reinterpret_cast<vault::GetAttrFn>(calls.get_attr_w);
    v.get_attr_ex = reinterpret_cast<vault::GetAttrExFn>(calls.get_attr_ex_w);
    calls.create_w = reinterpret_cast<void*>(&on_create);
    calls.move_w = reinterpret_cast<void*>(&on_move);
    calls.move_ex_w = reinterpret_cast<void*>(&on_move_ex);
    calls.delete_w = reinterpret_cast<void*>(&on_delete);
    calls.copy_w = reinterpret_cast<void*>(&on_copy);
    calls.set_attr_w = reinterpret_cast<void*>(&on_set_attr);
    calls.get_attr_w = reinterpret_cast<void*>(&vault::hk_get_attr);
    calls.get_attr_ex_w = reinterpret_cast<void*>(&vault::hk_get_attr_ex);
    return savefile::put_behind(calls);  // (they pass straight through until the vault is armed)
}

void fail(const char* why) {
    LOG_ERROR("[coop] Free play: the vault is not armed (%s): no free play", why);
    g_step = Step::Failed;
}

}  // namespace

bool install() {
    if (g_tried) return g_installed;
    g_tried = true;
    const auto no = [](const char* what) {
        LOG_ERROR("[coop] Free play is not available: %s (%s)", what, last_error());
        return false;
    };
    g_title_step = reinterpret_cast<TitleStepFn>(addr::detour(addr::kTitleBegins, reinterpret_cast<void*>(&hk_title_begins)));
    if (!g_title_step) return no("the start of the title screen cannot be watched");
    if (!addr::kGameMan || !addr::kCSMenuMan || !addr::matches(addr::kSaveNow)) return no("the game's way to save is not the expected one");
    g_load = reinterpret_cast<LoadFn>(addr::detour(addr::kLoadBegins, reinterpret_cast<void*>(&hk_load_begins)));
    if (!g_load) return no("the game's loads from its save cannot be watched");
    if (!achievements::hold_in_free_play()) return no("the game's achievements could not be kept out of it");
    if (!put_vault_in()) return no("the save guard is not in, or the game does not import a file call it needs");
    g_quit_check = reinterpret_cast<QuitCheckFn>(addr::detour(addr::kQuitCheck, reinterpret_cast<void*>(&hk_quit_check)));
    if (!g_quit_check) LOG_ERROR("[coop] Free play: after it the title will say that Quit Game was not used (%s)", last_error());
    g_installed = true;
    LOG_INFO("[coop] Free play: the save vault is ready (behind the save guard)");
    return true;
}

bool available() { return g_installed; }
// (The worker is done a moment before tick has seen it. Until then nobody plays by it: it may have been given up meanwhile.)
bool armed() { return vault::armed() && g_step == Step::None; }

void arm(const char* why) {
    if (!available() || vault::armed() || g_step == Step::Saving || g_step == Step::Closing) return;
    g_why = why;
    g_step = Step::Saving;
    g_since = game::now();
    g_save_asked = g_unwanted = false;
    LOG_INFO("[coop] Free play begins (%s): the game saves, and then the save is put out of its reach", why);
}

Arming arming() {
    const Step step = g_step;
    return step == Step::Saving || step == Step::Closing ? Arming::Working
           : step == Step::Failed                        ? Arming::Failed
           : vault::armed()                              ? Arming::Armed
                                                         : Arming::None;
}

void give_up() {
    if (g_step == Step::Closing) g_unwanted = true;  // (the copies are let finish: tick)
    else g_step = Step::None;
}

void tick() {
    tell_notes();
    if (vault::armed() && g_title_since && save_machine_idle()) put_away("at the title screen");
    if (g_step == Step::Saving) {
        if (!game::in_game() || game::quit_asked()) return fail("no character stands in the world any more");
        if (game::now() - g_since > kSaveWithin) return fail(g_save_asked ? "the game did not write its save" : "the game kept saving");
        if (!save_machine_idle()) return;
        if (!g_save_asked) {
            // What was done up to now is the player's own, and goes to the save first.
            if (!vault::knows_save()) return fail("the game has not named its save yet");
            g_written = vault::last_written();
            g_save_asked = true;
            at<void(bool)>(addr::kSaveNow)(false);
            return;
        }
        if (vault::last_written() == g_written) return;
        // Idle, and in this very frame nothing of the game's can be on its way to the file.
        g_title_since = false;
        if (!vault::begin_closing()) return fail("the vault is not open");
        g_step = Step::Closing;
        if (const HANDLE worker = CreateThread(nullptr, 0, &close_vault, nullptr, 0, nullptr)) CloseHandle(worker);
        else vault::close();
        return;
    }
    if (g_step == Step::Closing && vault::phase() != vault::Phase::Closing) {
        tell_notes();
        if (g_unwanted || g_title_since) {
            g_step = Step::None;
            if (!vault::armed()) return;
            // The game's memory is the player's own as it was, so what the game saved in these few frames went to the wrong
            // file: it saves again.
            put_away("no free play after all", g_title_since);
            if (!g_title_since) at<void(bool)>(addr::kSaveNow)(false);
            return;
        }
        if (!vault::armed()) return fail("the save could not be copied");
        g_step = Step::None;
        lists().armed = true;
        LOG_INFO("[coop] Free play: the vault is armed (%s) after %.1f s: nothing reaches the save until the title screen",
                 g_why.c_str(), game::now() - g_since);
    }
}

bool request_title() {
    const uintptr_t asked = title_byte();
    const uint8_t yes = 1;
    if (!asked || !game::in_game() || game::loading()) return false;
    return write(asked, &yes, 1);
}
unsigned title_entries() { return g_title_entries; }

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "freeplay", 8) != 0 || (line[8] && line[8] != ' ')) return false;
    const char* what = line[8] ? line + 9 : "";
    if (std::strcmp(what, "calls") == 0) {
        log_save_calls();
        _snprintf_s(reply, size, _TRUNCATE, "in the log");
        return true;
    }
    if (std::strcmp(what, "arm") == 0) {
        arm("the remote control");  // (the vault alone: the session knows nothing of it, and what is owed stays in use)
    } else if (std::strcmp(what, "title") == 0) {
        _snprintf_s(reply, size, _TRUNCATE, "%s", request_title() ? "asked" : "not now");
        return true;
    } else if (*what) {
        _snprintf_s(reply, size, _TRUNCATE, "freeplay [calls|arm|title]");
        return true;
    }
    static const char* const kWords[] = {"away", "being armed", "armed", "not armed: it failed"};
    _snprintf_s(reply, size, _TRUNCATE, "vault %s, title seen %u time(s), lists %s, save machine %s", available() ? kWords[static_cast<int>(arming())] : "NOT available",
                title_entries(), lists_are_aside() ? "put by" : "in use", save_machine_idle() ? "idle" : "busy");
    return true;
}

}  // namespace coop::freeplay
