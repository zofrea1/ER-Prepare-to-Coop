// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "fulldump.h"

#include "core/testawards.h"  // PTC_TEST_NO_AWARDS
#include "fpsu_buildcfg.h"
#include "startlog.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cwchar>

namespace coop::fulldump {
namespace {

constexpr DWORD kWaitMs = 300000;  // for the writer: several GB, some of it slow to read (the graphics card's)

wchar_t g_folder[MAX_PATH] = {};
wchar_t g_writer[MAX_PATH] = {};  // PrepareToCoop-ER.exe
LPTOP_LEVEL_EXCEPTION_FILTER g_previous = nullptr;
std::atomic<bool> g_taken{false};

bool fatal_class(DWORD code) {
    return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_PRIV_INSTRUCTION ||
           code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_IN_PAGE_ERROR ||
           code == EXCEPTION_DATATYPE_MISALIGNMENT || code == EXCEPTION_ARRAY_BOUNDS_EXCEEDED;
}

LONG WINAPI unhandled(EXCEPTION_POINTERS* info) {
    if (info && info->ExceptionRecord && !g_taken.exchange(true)) {
        const auto at = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
        const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        startlog::error("FULL DUMP: an unhandled exception 0x%08lX at %llX (eldenring.exe+%llX if it is the game's), thread %lu: "
                        "the whole memory is written now", info->ExceptionRecord->ExceptionCode,
                        static_cast<unsigned long long>(at), static_cast<unsigned long long>(at - image), GetCurrentThreadId());
        wchar_t command[MAX_PATH * 2 + 100];
        swprintf_s(command, L"\"%ls\" --dump %lu %lu %llX \"%ls\"", g_writer, GetCurrentProcessId(), GetCurrentThreadId(),
                   static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(info)), g_folder);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        const ULONGLONG began = GetTickCount64();
        if (!CreateProcessW(g_writer, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            startlog::error("FULL DUMP: END: the writer did not start (error %lu)", GetLastError());
        } else {
            DWORD code = STILL_ACTIVE;
            if (WaitForSingleObject(pi.hProcess, kWaitMs) == WAIT_OBJECT_0) {
                GetExitCodeProcess(pi.hProcess, &code);
            } else {
                TerminateProcess(pi.hProcess, 1);
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            startlog::error("FULL DUMP: END: %s after %.1f s (the writer's answer: %lu)",
                            code == 0 ? "written" : code == STILL_ACTIVE ? "NOT written in time" : code == 3
                                ? "NOT written: too little free disk space" : "NOT written",
                            (GetTickCount64() - began) / 1000.0, code);
        }
    }
    return g_previous ? g_previous(info) : EXCEPTION_CONTINUE_SEARCH;
}

void put_in() {
    const auto was = SetUnhandledExceptionFilter(&unhandled);
    if (was != &unhandled) g_previous = was;
}

LONG CALLBACK first_notice(EXCEPTION_POINTERS* info) {
    if (info && info->ExceptionRecord && fatal_class(info->ExceptionRecord->ExceptionCode)) put_in();
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void install(const char* folder) {
    if (!(FPSU_DIAGNOSTICS || PTC_TEST_NO_AWARDS) || !folder[0]) return;
    MultiByteToWideChar(CP_UTF8, 0, folder, -1, g_folder, MAX_PATH);
    const DWORD kind = GetFileAttributesW(g_folder);
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<const wchar_t*>(&install), &self);
    // The launcher lies one folder above this DLL (launch.h). The stand-in's own cannot write a dump: there it is a diagnostics
    // build's, which the tester puts beside this DLL as dumpwriter.exe.
    GetModuleFileNameW(self, g_writer, MAX_PATH);
    for (int i = PTC_TEST_NO_AWARDS ? 1 : 0; i < 2; ++i) {
        if (wchar_t* slash = wcsrchr(g_writer, L'\\')) *slash = 0;
    }
    wcscat_s(g_writer, PTC_TEST_NO_AWARDS ? L"\\dumpwriter.exe" : L"\\PrepareToCoop-ER.exe");
    if (kind == INVALID_FILE_ATTRIBUTES || !(kind & FILE_ATTRIBUTE_DIRECTORY) ||
        GetFileAttributesW(g_writer) == INVALID_FILE_ATTRIBUTES) {
        startlog::error("FULL DUMP: off: the folder %ls or the launcher %ls is not there", g_folder, g_writer);
        return;
    }
    if (!AddVectoredExceptionHandler(1, &first_notice)) {
        startlog::error("FULL DUMP: off: Windows took no handler (error %lu)", GetLastError());
        return;
    }
    put_in();
    startlog::info("FULL DUMP: on (TestFullDump): a crash writes the whole memory to %ls", g_folder);
}

}  // namespace coop::fulldump
