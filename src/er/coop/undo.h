// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include "../addr.h"
#include "fpsu_buildcfg.h"  // FPSU_DIAGNOSTICS
#include "log.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// Changes of the game's code that hold together or not at all: the bytes under each are kept before it is made, so all of
// them can be put back when a later one fails. A hook goes with its bytes (its own memory stays, unused). Only for code
// the game has not run yet: from coop_install_early.

namespace coop {

// The test of it (diagnostics builds, the hidden INI key TestFailPatch): the N-th change asked for is not made and counts as
// failed; 0 none.
struct UndoTest {
    static inline int fail_at = 0;
    static inline int asked = 0;
    static bool fails(const char* name) {
        if (!FPSU_DIAGNOSTICS || fail_at <= 0 || ++asked != fail_at) return false;
        LOG_INFO("[coop] TestFailPatch: change %d, %s, fails", asked, name);
        return true;
    }
};

class Undo {
public:
    // `n` bytes of the site from its `off`-th on. All of the site's bytes are checked first.
    bool change(const addr::Site& s, size_t off, const void* bytes, size_t n) {
        uint8_t now[kMost];
        if (!s.rva || !s.code || s.size > sizeof(now) || off + n > s.size || !note(s.rva, s.size, s.name)) return false;
        std::memcpy(now, s.code, s.size);
        std::memcpy(now + off, bytes, n);
        return coop::patch(s.rva, s.code, now, s.size);
    }
    // (A hook's jump takes 5 bytes, or 14, whatever the size of the site.)
    bool mid_hook(const addr::Site& s, MidFn fn) { return note(s.rva, kMost, s.name) && addr::mid_hook(s, fn); }
    bool detour(const addr::Site& s, void* hook) { return note(s.rva, kMost, s.name) && addr::detour(s, hook) != nullptr; }
    bool redirect_call(const addr::Site& call, const addr::Site& target, const void* hook, uintptr_t* old = nullptr) {
        return note(call.rva, 5, call.name) && coop::redirect_call(call.rva, target.rva, hook, old);
    }
    // The 8 bytes at `rva`, which hold `expect`.
    bool swap_value(uintptr_t rva, uintptr_t expect, uintptr_t value, const char* name) {
        return note(rva, sizeof(value), name) && coop::swap_pointer_abs(va(rva), expect, reinterpret_cast<const void*>(value));
    }
    // Everything as it was, the last change first. False when a place could not be written (logged).
    bool put_back() {
        bool ok = true;
        for (; !was_.empty(); was_.pop_back()) {
            const Was& w = was_.back();
            if (bytes_match(w.rva, w.bytes, w.n) || coop::patch(w.rva, nullptr, w.bytes, w.n)) continue;
            ok = false;
            LOG_ERROR("[coop] %06llX could not be put back (%s)", static_cast<unsigned long long>(w.rva), last_error());
        }
        return ok;
    }
    int count() const { return static_cast<int>(was_.size()); }
    const char* last() const { return last_; }  // the name of the last change asked for

private:
    static constexpr size_t kMost = 24;
    // The bytes there now, to be put back. False (nothing is changed then) when they cannot be read.
    bool note(uintptr_t rva, size_t n, const char* name) {
        Was w;
        last_ = name;
        if (!rva || n > sizeof(w.bytes) || UndoTest::fails(name) || !read(va(rva), w.bytes, n)) return false;
        w.rva = rva;
        w.n = n;
        was_.push_back(w);
        return true;
    }
    struct Was {
        uintptr_t rva = 0;
        size_t n = 0;
        uint8_t bytes[kMost] = {};
    };
    std::vector<Was> was_;
    const char* last_ = "";
};

}  // namespace coop
