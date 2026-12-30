// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "steamguard.h"

#include "fpsu_buildcfg.h"
#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace coop::steamguard {
namespace {

Gate g_gate;
void (*g_ask)() = nullptr;
HANDLE g_thread = nullptr;
std::atomic<bool> g_on{false}, g_stop{false};
std::atomic<int> g_held{0};  // frames that did not call, for the log

double now_ms() {
    static const double per_ms = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart) / 1000.0;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) / per_ms;
}

DWORD WINAPI asker(void*) {
    int pauses = 0;
    double longest = 0, said = now_ms();
    bool told = false;
    while (!g_stop) {
        const double from = now_ms();
        g_gate.asks(from);
        g_ask();
        const double to = now_ms();
        g_gate.answered(to);
        if (to - from >= Gate::kSlow) {
            ++pauses;
            longest = std::max(longest, to - from);
            if (!told) LOG_INFO("[coop] Steam: its client pauses (%.0f ms); the game asks it between the pauses from now on", to - from);
            told = true;
        }
        if (to - said >= 60000) {
            const int held = g_held.exchange(0);
            if (FPSU_DIAGNOSTICS && pauses) {
                LOG_INFO("[coop] Steam: %d pauses in the last minute (the longest %.0f ms); %d frames did not wait for it", pauses, longest, held);
            }
            pauses = 0;
            longest = 0;
            said = to;
        }
        const double rest = (g_gate.holds(to) ? Gate::kEvery : Gate::kIdle) - (now_ms() - from);
        Sleep(rest >= 1 ? static_cast<DWORD>(rest) : 1);
    }
    return 0;
}

}  // namespace

void start(void (*ask)()) {
    if (g_thread || !ask) return;
    if (const HMODULE nt = GetModuleHandleW(L"ntdll.dll"); nt && GetProcAddress(nt, "wine_get_version")) return;
    g_ask = ask;
    g_thread = CreateThread(nullptr, 0, asker, nullptr, 0, nullptr);
    if (!g_thread) {
        LOG_ERROR("[coop] Steam: its pauses are not looked for (%lu)", GetLastError());
        return;
    }
    SetThreadPriority(g_thread, THREAD_PRIORITY_ABOVE_NORMAL);
    g_on = true;
}

bool may_call() {
    if (!g_on || g_gate.may_call(now_ms())) return true;
    ++g_held;
    return false;
}

bool stop(unsigned long wait_ms) {
    g_stop = true;
    g_on = false;
    return !g_thread || WaitForSingleObject(g_thread, wait_ms) == WAIT_OBJECT_0;
}

}  // namespace coop::steamguard
