// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "gracetouch.h"

#include "../addr.h"
#include "gracelit.h"
#include "hook.h"
#include "rules.h"
#include "takehome.h"

#include <cstdint>

namespace coop::gracetouch {

// The grace's row in BonfireWarpParam: {int id, row*}; +4 of the row is its mark on the map.
uint32_t mark_on_map(uint32_t entity) {
    struct {
        int id = -1;
        const uint32_t* row = nullptr;
    } handle;
    coop::at<void* __fastcall(void*, const uint32_t*)>(addr::kGraceByEntity)(&handle, &entity);
    const uint32_t flag = handle.row ? handle.row[1] : 0;
    return flag == 0xFFFFFFFF ? 0 : flag;
}

bool kindle(uint32_t entity) {
    if (!entity || coop::at<int __fastcall(const uint32_t*)>(addr::kGraceLevel)(&entity) > 0) return false;
    coop::at<void __fastcall(const uint32_t*, bool)>(addr::kGraceTouched)(&entity, false);
    return true;
}

namespace {

constexpr uint32_t kMark = 1000;  // the last grace is kept as its entity and this (5C65C0)

void __fastcall hk_last_grace(const uint32_t* mark) {
    const uint32_t entity = *mark > kMark ? *mark - kMark : 0;
    coop::at<void __fastcall(const uint32_t*)>(addr::kSetLastGrace)(mark);
    if (!entity || !coop::rules::together_as_guest() || !coop::takehome::on()) return;
    if (const uint32_t flag = mark_on_map(entity)) coop::takehome::grace(flag);
}

// Our player has just touched this grace. A guest lights here what the host has not lit, and may have its mark from their own world
// for long: no mark comes on then, and the others were told nothing (2026-12-29). One that burned already was not lit by this.
void __fastcall hk_touched(const uint32_t* entity, bool other) {
    const uint32_t grace = *entity;
    const bool dark = coop::at<int __fastcall(const uint32_t*)>(addr::kGraceLevel)(&grace) <= 0;
    coop::at<void __fastcall(const uint32_t*, bool)>(addr::kGraceTouched)(entity, other);
    if (!dark || !coop::rules::together()) return;
    if (const uint32_t flag = mark_on_map(grace)) coop::gracelit::lit(flag);
}

}  // namespace

bool install() {
    return coop::rules::redirect(addr::kTalkSetsLastGrace, addr::kSetLastGrace, reinterpret_cast<const void*>(&hk_last_grace)) &&
           coop::rules::redirect(addr::kGraceTouchCall, addr::kGraceTouched, reinterpret_cast<const void*>(&hk_touched));
}

}  // namespace coop::gracetouch
