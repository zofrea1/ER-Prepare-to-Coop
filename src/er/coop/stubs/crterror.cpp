// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// STUB (Elden Ring): crterror.h's functions, doing nothing, until src/er/coop/crterror.cpp is ported. build_er.bat
// compiles this file only while src/er/coop/crterror.cpp does not exist; the porting agent adds that file and deletes
// this one. Generated from the header (tools/make_er_stubs.py); install functions report success and log once.
#include "../crterror.h"

#include "log.h"

#include <atomic>

namespace {
void stub_note() {
    static std::atomic<int> said{0};
    if (said.exchange(1) == 0) LOG_INFO("[coop] crterror: not ported to Elden Ring yet (stub)");
}
}  // namespace


namespace coop::crterror {

void install() { stub_note(); }
}  // namespace coop::crterror
