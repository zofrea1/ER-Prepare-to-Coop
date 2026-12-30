// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// STUB (Elden Ring): floors.h's functions, doing nothing, until src/er/coop/floors.cpp is ported. build_er.bat
// compiles this file only while src/er/coop/floors.cpp does not exist; the porting agent adds that file and deletes
// this one. Generated from the header (tools/make_er_stubs.py); install functions report success and log once.
#include "../floors.h"

#include "log.h"

#include <atomic>

namespace {
void stub_note() {
    static std::atomic<int> said{0};
    if (said.exchange(1) == 0) LOG_INFO("[coop] floors: not ported to Elden Ring yet (stub)");
}
}  // namespace


namespace coop::floors {

bool install() { stub_note(); return true; }
bool usable(uintptr_t floor) { return {}; }
bool remote(const char* line, char* reply, size_t size) { return {}; }
void tick() {}
}  // namespace coop::floors
