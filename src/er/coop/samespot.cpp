// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "samespot.h"

#include "fpsu_buildcfg.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "session.h"
#include "steam.h"

#include <atomic>
#include <cstring>

namespace coop::samespot {
namespace {

// The bodies move on the game's own threads. Who is a player of ours is written down once a frame, in the table that is not being
// read, and they take the newest.
constexpr int kMost = 64;
struct Row {
    uintptr_t chr = 0;
    uint64_t id = 0;
    bool lets = false;  // our player is not pushed by this friend now
};
struct Table {
    int count = 0;  // the first row is our own player
    Row rows[kMost];
};
Table g_tables[2];
std::atomic<int> g_table{0};
std::atomic<bool> g_on{true};
// The last contact of our player's that was changed, for the log. (More than one friend at once: one of them.)
std::atomic<uint64_t> g_parted{0};
std::atomic<float> g_way_x{0}, g_way_z{0};

struct Friend {
    uint64_t id = 0;
    Slide slide;
    double told_way = -1, told_slide = -1;  // when the log last heard of it
};
Friend g_friends[kMost];
double g_last = 0;  // the frame before
constexpr int kLines = 8;  // in the log, a session
int g_lines = 0;

uintptr_t body_of(uintptr_t chr) { return peek::ptr_at(peek::ptr_at(chr ? chr + 0x190 : 0) + 0x68); }
bool place(uintptr_t at, float out[3]) { return !peek::nowhere(at) && coop::read(at, out, 3 * sizeof(float)); }

// In the listener for the contacts of one body (C5ED50), at a contact with another character that the game does not let through.
// rsi: the listener, +18h whose body it is; rdi: the other character; r12: the body, +80h its place, +B0h its speed; r13+48h: what
// the contacts ask of it, 50h each: the way out (+0), and the speed that it is to have that way (+10h); r14: which of them.
void on_contact(Regs& r) {
    const Table& t = g_tables[g_table.load(std::memory_order_acquire)];
    if (t.count < 2 || !g_on.load(std::memory_order_relaxed)) return;
    const uintptr_t chr = peek::ptr_at(r.rsi + 0x18);
    const Row *me = nullptr, *other = nullptr;
    for (int i = 0; i < t.count; ++i) {
        if (t.rows[i].chr == chr) me = &t.rows[i];
        if (t.rows[i].chr == r.rdi) other = &t.rows[i];
    }
    if (!me || !other || me == other) return;
    float* const ask = reinterpret_cast<float*>(peek::ptr_at(r.r13 + 0x48) + r.r14 * 0x50);
    if (me == t.rows && other->lets) {
        std::memcpy(ask + 4, reinterpret_cast<const void*>(r.r12 + 0xB0), 4 * sizeof(float));  // as the game does it, C5F1A5
        return;
    }
    float a[3], b[3];
    if (!place(r.r12 + 0x80, a) || !place(peek::ptr_at(peek::ptr_at(body_of(r.rdi) + 0x98) + 0x88) + 0x80, b)) return;
    const Way w = way(me->id, other->id, a[0] - b[0], a[1] - b[1], a[2] - b[2]);
    const float speed = ask[0] * ask[4] + ask[1] * ask[5] + ask[2] * ask[6];
    if ((w.x == 0 && w.z == 0) || !(speed > 0) || !(std::fabs(ask[1]) < 0.5f)) return;  // (0.5: out of it upwards is no such case)
    ask[0] = w.x, ask[1] = 0, ask[2] = w.z;
    ask[4] = w.x * speed, ask[6] = w.z * speed;
    if (me != t.rows) return;
    g_way_x.store(w.x, std::memory_order_relaxed), g_way_z.store(w.z, std::memory_order_relaxed);
    g_parted.store(other->id, std::memory_order_release);
}

Friend* known(uint64_t id) {
    for (Friend& f : g_friends) {
        if (f.id == id) return &f;
    }
    for (Friend& f : g_friends) {
        bool here = false;
        for (const coop::session::PeerInfo& p : coop::session::peers()) here |= f.id && p.id == f.id;
        if (here) continue;
        f = {};
        f.id = id;
        return &f;
    }
    return nullptr;
}
// One line for each meeting, not one for each frame of it; and no more than some a session.
bool news(double* told, double now) {
    const bool first = *told < 0 || now - *told > 10;
    *told = now;
    return first && ++g_lines <= kLines;
}

// Who is there now, and which friend does not push our player.
void look(Table* t) {
    t->count = 0;
    const double now = coop::game::now(), frame = now - g_last;
    g_last = now;
    // (Not only once we are in the session's world and our load is over: they meet in the first frame in which both are there.)
    if (!coop::session::active()) g_lines = 0;
    if (!coop::session::active() || coop::session::invader()) return;
    const uintptr_t own = peek::player(), body = body_of(own);
    const uint64_t id = coop::steam::self();
    float at[3], step[3];  // step: what its motion has it go in this frame (467360)
    if (!id || !place(body + 0x70, at) || !place(body + 0x3A0, step)) return;
    const float walks = frame > 0 ? std::hypot(step[0], step[2]) / static_cast<float>(frame) : 0;
    t->rows[t->count++] = {own, id, false};
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (t->count == kMost) break;
        const uintptr_t chr = p.invader || !p.id ? 0 : coop::game::player_of(p.id);
        float theirs[3];
        if (!chr || chr == own || !place(body_of(chr) + 0x70, theirs)) continue;
        Friend* const f = known(p.id);
        const float flat = std::hypot(at[0] - theirs[0], at[2] - theirs[2]);
        const bool lets = f && g_on.load(std::memory_order_relaxed) && f->slide.frame(id, p.id, at[0], at[2], flat, at[1] - theirs[1], walks, now);
        if (lets && news(&f->told_slide, now)) {
            LOG_INFO("[coop] One point: %s and we slid along together, %.2f m apart; we stand now, and they go", coop::steam::tag(p.id).c_str(), flat);
        }
        t->rows[t->count++] = {chr, p.id, lets};
    }
    const uint64_t parted = g_parted.exchange(0, std::memory_order_acquire);
    Friend* const f = parted ? known(parted) : nullptr;
    if (f && news(&f->told_way, now)) {
        LOG_INFO("[coop] One point: %s stood where we stand, at %.2f, %.2f; we go %+.2f, %+.2f and they the other way", coop::steam::tag(parted).c_str(),
                 at[0], at[2], g_way_x.load(std::memory_order_relaxed), g_way_z.load(std::memory_order_relaxed));
    }
}

}  // namespace

bool install() {
    if (addr::mid_hook(addr::kBodyContact, &on_contact)) return true;
    LOG_ERROR("[coop] HOOK NOT IN: %s (%s); two players on one point slide along together, as in the game", addr::kBodyContact.name, coop::last_error());
    return false;
}

void tick() {
    const int next = 1 - g_table.load(std::memory_order_relaxed);
    look(&g_tables[next]);
    g_table.store(next, std::memory_order_release);
}

void set_on(bool on) {
    g_on = on;
    LOG_INFO("[cmd] samespot: two players on one point %s", on ? "part by their Steam ids" : "are pushed as in the game");
}

}  // namespace coop::samespot
