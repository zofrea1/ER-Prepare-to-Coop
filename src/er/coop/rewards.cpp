// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "rewards.h"

#include "../addr.h"
#include "flagstore.h"
#include "handout.h"
#include "hook.h"
#include "invaderside.h"
#include "log.h"
#include "pastdeeds.h"
#include "sessionpart.h"
#include "worldflags.h"

#include <algorithm>
#include <atomic>

namespace coop::rewards {
namespace {

using coop::session::Role;
using pastdeeds::Row;
using pastdeeds::When;

// A running event (the objects of CSEmkSystem): its id, and its own parameters as its maker gave them.
constexpr uintptr_t kEmkRunning = 0x120, kEventId = 0x30, kEventArgsSize = 0xB0, kEventArgs = 0xB8;
constexpr uint32_t kMaxArgs = 128;

std::atomic<bool> g_session{false};

struct Asked {
    const Row* row = nullptr;  // null: none of these scripts
    uint32_t event = 0;
    uint32_t flags[3] = {};
    size_t count = 0;
};
// The event's own parameters. Returns how many bytes of them were read.
uint32_t args_of(uintptr_t event, uint8_t (&args)[kMaxArgs]) {
    uint32_t size = 0;
    uintptr_t at = 0;
    if (!coop::read32(event + kEventArgsSize, &size) || !coop::read_ptr(event + kEventArgs, &at) || !at) return 0;
    size = std::min(size, kMaxArgs);
    return coop::read(at, args, size) ? size : 0;
}
Asked ask(uintptr_t event) {
    Asked a;
    if (!event || !coop::read32(event + kEventId, &a.event)) return a;
    a.row = pastdeeds::find(a.event);
    if (!a.row) return a;
    uint8_t args[kMaxArgs] = {};
    const uint32_t size = a.row->arg >= 0 ? args_of(event, args) : 0;
    a.count = pastdeeds::flags_of(*a.row, args, size, a.flags);
    return a;
}
uintptr_t running() {
    uintptr_t emk = 0, event = 0;
    return coop::read_ptr(coop::va(addr::kCSEmkSystem), &emk) && emk && coop::read_ptr(emk + kEmkRunning, &event) ? event : 0;
}

bool is_old(const Asked& a) {
    // A flag that could not be read is no flag to pay for in another's world.
    return a.count == 0 ? flagstore::visiting() > 0
                        : std::any_of(a.flags, a.flags + a.count, [](uint32_t f) { return worldflags::before_us(f); });
}
bool is_done(const Asked& a) {
    return std::any_of(a.flags, a.flags + a.count, [](uint32_t f) {
        bool on = false;
        return flagstore::get(f, &on) && on;
    });
}

// `what`: a lot, or an achievement.
bool pays(const Asked& a, const char* what, uint32_t id) {
    if (!g_session && flagstore::visiting() <= 0) return true;
    if (!a.row) return true;
    if (is_old(a)) {
        LOG_INFO("[world] Event %u: %s %u is for a deed of before we came (flag %u): not given, and nothing is marked", a.event,
                 what, id, a.flags[0]);
        return false;
    }
    if (a.row->when == When::Waits && !is_done(a)) {
        LOG_ERROR("[world] Event %u: %s %u is for flag %u, which is not on in this world: not given", a.event, what, id,
                  a.flags[0]);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- the hooks
void __fastcall hk_award_lot(uintptr_t man, uint32_t lot, uint32_t c, uint32_t d) {
    const Asked a = ask(running());
    if (invaderside::visits()) {
        LOG_INFO("[world] Event %u: lot %u is not an invader's: not given", a.event, lot);
        return;
    }
    if (!pays(a, "lot", lot)) return;
    using Fn = void(__fastcall*)(uintptr_t, uint32_t, uint32_t, uint32_t);
    if (!handout::withheld(a.event, lot)) coop::at<std::remove_pointer_t<Fn>>(addr::kAwardLot)(man, lot, c, d);
    if (g_session) handout::by_script(a.event, lot);
}

void __fastcall hk_unlock(uintptr_t trophy, const int* achievement) {
    if (invaderside::visits() || !pays(ask(running()), "achievement", static_cast<uint32_t>(*achievement))) return;
    using Fn = void(__fastcall*)(uintptr_t, const int*);
    coop::at<std::remove_pointer_t<Fn>>(addr::kUnlockTrophy)(trophy, achievement);
}

bool redirect(const addr::Site& site, const addr::Site& target, const void* fn) {
    if (addr::matches(site) && coop::redirect_call(site, target, fn)) return true;
    LOG_ERROR("[world] HOOK NOT IN: %s (%s)", site.name, coop::last_error());
    return false;
}

}  // namespace

bool old(uintptr_t event) {
    if (flagstore::visiting() <= 0) return false;
    const Asked a = ask(event);
    return a.row && a.row->when != When::Door && is_old(a);
}

bool no_rune(uintptr_t event) {
    uint32_t id = 0;
    if (flagstore::visiting() <= 0 || !coop::read32(event + kEventId, &id) || id != pastdeeds::kRuneTower) return false;
    uint8_t args[kMaxArgs] = {};
    const uint32_t size = args_of(event, args);
    pastdeeds::TowerMarks m{};
    bool has = false, restored = false;
    return !pastdeeds::tower_marks(args, size, &m) || !flagstore::get_home(m.rune, &has) || !has ||
           !flagstore::get_home(m.restored, &restored) || restored;
}

bool takes_no_release(uintptr_t event) {
    if (!g_session && flagstore::visiting() <= 0) return false;
    uint32_t id = 0;
    const Row* const row = coop::read32(event + kEventId, &id) ? pastdeeds::find(id) : nullptr;
    return row && row->when == When::Waits;
}

bool install() {
    if (!redirect(addr::kAwardLotCall, addr::kAwardLot, reinterpret_cast<const void*>(&hk_award_lot)) ||
        !redirect(addr::kUnlockTrophyCall, addr::kUnlockTrophy, reinterpret_cast<const void*>(&hk_unlock))) {
        return false;
    }
    coop::session::Part part;
    part.name = "the rewards for the world's deeds";
    part.begin = [](Role, uint32_t) { g_session = true; };
    part.end = [] { g_session = false; };
    coop::session::add_part(part);
    LOG_INFO("[world] Nobody is paid for what was done before they came: in");
    return true;
}

}  // namespace coop::rewards
