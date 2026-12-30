// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// STUB (Elden Ring): aimsync.h's functions, doing nothing, until src/er/coop/aimsync.cpp is ported. build_er.bat
// compiles this file only while src/er/coop/aimsync.cpp does not exist; the porting agent adds that file and deletes
// this one. Generated from the header (tools/make_er_stubs.py); install functions report success and log once.
#include "../aimsync.h"

#include "log.h"

#include <atomic>

namespace {
void stub_note() {
    static std::atomic<int> said{0};
    if (said.exchange(1) == 0) LOG_INFO("[coop] aimsync: not ported to Elden Ring yet (stub)");
}
}  // namespace


namespace coop::aimsync {

bool install() { stub_note(); return true; }
void tick(bool active, void (*send)(const Aim& aim)) {}
void on_aim(uint64_t from, const Aim& aim) {}
}  // namespace coop::aimsync
