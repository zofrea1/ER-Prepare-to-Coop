// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The offline test of src/er/coop/hookwatch.cpp: hooks of every kind on functions of this program, watched. Each is noted when it
// has run and not before, what goes through it arrives as it was, and the report names them as addresses.txt does.
#ifndef PTC_WATCH_HOOKS
#define PTC_WATCH_HOOKS
#endif
#include "../../src/er/coop/hookwatch.h"

#include "../../src/er/addr.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

std::string g_log;
void log_write(const char*, const char* fmt, ...) {
    char line[4000];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_log += line, g_log += "\n";
}

// Stands in for the address table: two names, for two places in g_code.
namespace addr {
Site g_sites[2] = {{0, nullptr, 0, false, "kFirstCall"}, {0, nullptr, 0, false, "kTable"}};
const Site* below(uintptr_t rva) {
    const Site* best = nullptr;
    for (const Site& s : g_sites) {
        if (s.rva && s.rva <= rva && (!best || s.rva > best->rva)) best = &s;
    }
    return best;
}
}  // namespace addr

namespace {
int g_failed = 0;
void check(bool ok, const char* what) {
    if (!ok) ++g_failed;
    std::printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
}

// Eight arguments, whole numbers and fractions, on registers and stack.
using Many = double (*)(int, double, void*, float, long long, double, int, const char*);
double many(int a, double b, void* c, float d, long long e, double f, int g, const char* h) {
    return a + b * 2 + reinterpret_cast<uintptr_t>(c) * 3.0 + d * 4 + e * 5.0 + f * 6 + g * 7.0 + h[0] * 8.0;
}

// Two callers of one function, in machine code inside this program (the names go by its image): sub rsp,28h ; call inner ;
// add rsp,28h ; ret. inner: lea eax,[rcx+1] ; nop x5 ; ret.
#pragma section(".hooked", read, execute)
__declspec(allocate(".hooked")) uint8_t g_code[0x1000] = {0xCC};
void* g_table[8] = {};
constexpr int kCaller1 = 0x00, kCaller2 = 0x40, kInner = 0x80, kChanged = 0x800;
const uint8_t kInnerCode[] = {0x8D, 0x41, 0x01, 0x0F, 0x1F, 0x44, 0x00, 0x00, 0xC3};
void caller(int at) {
    const uint8_t code[] = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0, 0, 0, 0, 0x48, 0x83, 0xC4, 0x28, 0xC3};
    std::memcpy(g_code + at, code, sizeof(code));
    const int32_t rel = kInner - (at + 9);
    std::memcpy(g_code + at + 5, &rel, 4);
}
uintptr_t rva(int at) { return reinterpret_cast<uintptr_t>(g_code + at) - coop::image(); }
int call(int at, int x) { return reinterpret_cast<int (*)(int)>(g_code + at)(x); }
int ten_more(int x) { return x + 10; }
int (*g_was)(int) = nullptr;
int hundred_more(int x) { return g_was(x) + 100; }
void thousand(coop::Regs& r) { r.rcx += 1000; }
int one(int x) { return x; }
int two(int x) { return 2 * x; }
DWORD(WINAPI* g_tick)() = nullptr;
DWORD WINAPI no_time() { return 7; }
bool logged(const char* what) { return g_log.find(what) != std::string::npos; }
void report(bool all, char* first, size_t size) {
    g_log.clear();
    coop::hookwatch::report(all, first, size);
}
}  // namespace

int main() {
    using namespace coop;
    char line[200];
    {
        const auto f = reinterpret_cast<Many>(hookwatch::through(reinterpret_cast<const void*>(&many), 1000));
        check(reinterpret_cast<void*>(f) != reinterpret_cast<void*>(&many) && !hookwatch::ran(1000), "not noted before it runs");
        int x = 0;
        const double want = many(1, 2.5, &x, 3.5f, 1ll << 40, 4.25, -7, "x");
        check(f(1, 2.5, &x, 3.5f, 1ll << 40, 4.25, -7, "x") == want && f(1, 2.5, &x, 3.5f, 1ll << 40, 4.25, -7, "x") == want,
              "eight arguments arrive, the first time and the next");
        check(hookwatch::ran(1000) && !hookwatch::ran(999) && !hookwatch::ran(1001), "noted, and no other");
        check(hookwatch::through(reinterpret_cast<const void*>(&many), 1024) == reinterpret_cast<const void*>(&many),
              "no room: the function itself");
    }
    DWORD was = 0;
    VirtualProtect(g_code, sizeof(g_code), PAGE_EXECUTE_READWRITE, &was);
    caller(kCaller1);
    caller(kCaller2);
    std::memcpy(g_code + kInner, kInnerCode, sizeof(kInnerCode));
    addr::g_sites[0].rva = rva(kCaller1 + 4);
    addr::g_sites[1].rva = reinterpret_cast<uintptr_t>(g_table) - image();
    check(call(kCaller1, 1) == 2 && call(kCaller2, 1) == 2, "the two callers as they are");
    uintptr_t old = 0;
    const bool both = redirect_call(rva(kCaller1 + 4), rva(kInner), reinterpret_cast<const void*>(&ten_more), &old) &&
                      redirect_call(rva(kCaller2 + 4), rva(kInner), reinterpret_cast<const void*>(&ten_more));
    check(both && old == reinterpret_cast<uintptr_t>(g_code + kInner), "both calls redirected");
    check(!redirect_call(rva(kCaller1 + 4), rva(kInner), reinterpret_cast<const void*>(&ten_more)), "not twice");
    check(call(kCaller1, 1) == 11, "one of them runs");
    report(false, line, sizeof(line));
    check(std::strstr(line, "1 of 2 hooks") && logged("first time since the last coophooks (1): kFirstCall\n") &&
              logged("have NOT run (1): kFirstCall+40\n"),
          "it has its name, and the other is the one listed (a twin that never runs)");
    std::printf("        %s\n", g_log.c_str());
    report(false, line, sizeof(line));
    check(!logged("first time") && logged("NOT run (1)"), "asked again: no news");
    call(kCaller2, 1);
    g_was = reinterpret_cast<int (*)(int)>(detour(rva(kInner), kInnerCode, 8, reinterpret_cast<void*>(&hundred_more)));
    check(g_was && call(kInner, 1) == 102, "a detour, and through it the function");
    report(true, line, sizeof(line));
    check(std::strstr(line, "3 of 3 hooks") && !logged("NOT run") && logged("have run (3)") && logged("since the last coophooks (2)"),
          "all have run");
    caller(kCaller2);
    std::memcpy(g_code + 0xC0, kInnerCode, sizeof(kInnerCode));
    check(mid_hook(rva(0xC0), kInnerCode, 8, &thousand) && call(0xC0, 1) == 1002, "a mid-hook, with the registers it changes");
    {  // a table's pointer: ours, seen running, and the game's again
        const auto game = reinterpret_cast<uintptr_t>(&one);
        g_table[2] = reinterpret_cast<void*>(game);
        const uintptr_t slot = addr::g_sites[1].rva + 16;
        const auto now = [](int x) { return reinterpret_cast<int (*)(int)>(g_table[2])(x); };
        check(!swap_pointer(slot, game - image() + 1, reinterpret_cast<const void*>(&two)) && now(3) == 3, "a table that holds another function is left alone");
        check(swap_pointer(slot, game - image(), reinterpret_cast<const void*>(&two), &old) && old == game, "a table's pointer is ours");
        report(false, line, sizeof(line));
        check(logged("have NOT run (1): kTable+10\n"), "not run yet, by the table's name");
        check(now(3) == 6, "called");
        report(false, line, sizeof(line));
        check(logged("first time since the last coophooks (1): kTable+10\n"), "and noted");
        check(!swap_pointer(slot, game - image(), reinterpret_cast<const void*>(&two)), "not twice");
        check(swap_pointer(slot, reinterpret_cast<uintptr_t>(&two) - image(), reinterpret_cast<const void*>(&ten_more)) && now(3) == 13,
              "ours in the place of ours");
        // (The game's function lies in this program as ours do, so it is taken for one of ours; what matters is that it runs.)
        check(swap_pointer(slot, reinterpret_cast<uintptr_t>(&ten_more) - image(), reinterpret_cast<const void*>(&one)) && now(3) == 3,
              "the game's again");
    }
    {  // another module's function
        void* mine[1] = {reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetTickCount"))};
        const auto real = reinterpret_cast<uintptr_t>(mine[0]);
        const auto slot = reinterpret_cast<uintptr_t>(&mine[0]);
        check(swap_pointer_abs(slot, real, reinterpret_cast<const void*>(&no_time), &old) && old == real, "an import is ours");
        report(false, line, sizeof(line));
        check(logged("!GetTickCount\n") || logged("!GetTickCount,"), "by its library's and its own name");
        std::printf("        %s\n", g_log.c_str());
        check(reinterpret_cast<DWORD(WINAPI*)()>(mine[0])() == 7, "called");
        check(swap_pointer_abs(slot, reinterpret_cast<uintptr_t>(&no_time), reinterpret_cast<const void*>(real)) &&
                  reinterpret_cast<uintptr_t>(mine[0]) == real,
              "taken out: the library's own again, not the way to it");
        report(true, line, sizeof(line));
        check(!logged("GetTickCount"), "and no longer in the list");
    }
    {  // the code itself changed
        g_code[kChanged] = 0x75;
        const uint8_t was = 0x75, now = 0xEB;
        check(patch(rva(kChanged), &was, &now, 1) && g_code[kChanged] == 0xEB && patch(rva(kChanged), nullptr, &now, 1), "a change of the code, and put back");
        check(!patch(rva(kChanged), &was, &now, 1), "not over other bytes");
        report(false, line, sizeof(line));
        check(logged("changes of the code itself, nothing here can tell whether the game comes there (1): "), "once, apart from the hooks");
        check(std::strstr(line, "5 of 5 hooks") && !logged("NOT run"), "and not counted among them");
        std::printf("        %s\n", g_log.c_str());
        check(!detour(rva(kChanged), kInnerCode, 8, reinterpret_cast<void*>(&hundred_more)) &&
                  !detour_abs(reinterpret_cast<uintptr_t>(g_code + kChanged), kInnerCode, 8, reinterpret_cast<void*>(&hundred_more)) &&
                  !mid_hook(rva(kChanged), kInnerCode, 8, &thousand),
              "hooks that did not go in: other code stands there");
        report(true, line, sizeof(line));
        check(std::strstr(line, "5 of 5 hooks") && !logged("NOT run"), "they are not in the list");
    }
    {
        std::vector<std::thread> all;
        volatile long bad = 0;
        for (int t = 0; t < 4; ++t) {
            all.emplace_back([&] {
                for (int i = 0; i < 2000000; ++i) {
                    if (call(kCaller1, i) != i + 10) InterlockedIncrement(&bad);
                }
            });
        }
        const ULONGLONG from = GetTickCount64();
        for (auto& t : all) t.join();
        std::printf("        8 million calls from 4 threads: %llu ms\n", GetTickCount64() - from);
        check(bad == 0, "from four threads at once");
    }
    std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
