// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "deadbook.h"

#include "../addr.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "rests.h"
#include "rules.h"
#include "session.h"
#include "team.h"

#include <atomic>
#include <mutex>
#include <optional>

namespace coop::deadbook {
namespace {

using worldkeep::Now;
using State = worldkeep::Book;

// ChrNonActiveBlockManager.
constexpr uintptr_t kFirst = 0x08, kNext = 0x18, kEntryHead = 0x08, kEntryWords = 0x10, kEntries = 0x310, kMemoryOn = 0x318;
constexpr size_t kMostEntries = 32;
constexpr uintptr_t kStand = 0x100;                      // WorldBlockChr: its characters are there
constexpr uintptr_t kTakenSize = 0xCC8, kTakenList = 0xCD0;  // GameMan: what 5F4040 took along (false: of our own world)

Book g_book;
Arenas g_arenas;
std::mutex g_lock;  // both. (The game's steps and the packets need not be on one thread.)
std::atomic<State> g_state{State::Closed};
bool g_full_said = false;

bool open() { return g_state == State::Open && coop::rules::together(); }
std::string name(uint32_t block) { return coop::game::map_name(block); }

uintptr_t chars_of(uint32_t block) {  // the block's characters, 0 unless they stand here
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const uintptr_t set = man ? coop::at<uintptr_t __fastcall(uintptr_t, const uint32_t*)>(addr::kCharsOfBlock)(man, &block) : 0;
    return peek::value<uint8_t>(set ? set + kStand : 0, 0) ? set : 0;
}

// ---------------------------------------------------------------- the game's memory
struct Entry {
    uint32_t block, room;
    std::vector<uint32_t> words;
    uintptr_t at;  // the words
    int dead() const {
        return static_cast<int>(std::count_if(words.begin(), words.end(), [](uint32_t w) { return says(w) && w & kDead; }));
    }
};
bool memory_on(uintptr_t man) { return peek::value<uint8_t>(man ? man + kMemoryOn : 0, 0) != 0; }
std::vector<Entry> memory(uintptr_t man) {
    std::vector<Entry> all;
    const size_t n = memory_on(man) ? std::min(peek::value<size_t>(man + kEntries, 0), kMostEntries) : 0;
    for (size_t i = 0; i < n; ++i) {
        const uintptr_t at = man + kFirst + i * kNext, words = peek::ptr_at(at + kEntryWords);
        const Head h = peek::value(peek::ptr_at(at + kEntryHead), Head{});
        if (h.kind != kBlock || h.block == kNoBlock) continue;
        Entry e{h.block, h.counts >> 14 & 0x3FFF, std::vector<uint32_t>(std::min(h.counts & 0x3FFF, kMostRoom)), words};
        if (!e.words.empty() && !coop::read(words, e.words.data(), e.words.size() * 4)) continue;
        all.push_back(std::move(e));
    }
    return all;
}
std::optional<Entry> memory_of(uintptr_t man, uint32_t block) {
    for (Entry& e : memory(man)) {
        if (e.block == block) return std::move(e);
    }
    return {};
}

// It forgets whoever stands again, too.
void correct_memory(uintptr_t man, uint32_t block) {
    std::optional<Entry> e = memory_of(man, block);
    if (!e || e->words.empty()) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    if (g_book.correct(block, e->words.data(), e->words.size())) coop::write(e->at, e->words.data(), e->words.size() * 4);
}

// ---------------------------------------------------------------- in
// A block goes. (In a load the memory is off by now, and hk_keep_world has seen the block.)
void __fastcall hk_remember(uintptr_t man, const uint32_t* block) {
    coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kRememberDead)(man, block);
    if (!open()) return;
    if (const std::optional<Entry> e = memory_of(man, *block)) {
        const std::lock_guard<std::mutex> hold(g_lock);
        g_book.had(e->block, e->room, e->words.data(), e->words.size());
    }
}
// GameMan takes the world along over a load: the blocks that are loaded, and the memory. It lays them down at the load's end.
int correct_taken() {  // (under the lock) how many of them stand again
    const uintptr_t gm = peek::global(addr::kGameMan), list = peek::ptr_at(gm ? gm + kTakenList : 0);
    const uint32_t size = peek::value<uint32_t>(gm ? gm + kTakenSize : 0, 0);
    std::vector<uint8_t> data(list && size <= 0x400000 ? size : 0);
    if (data.empty() || !coop::read(list, data.data(), data.size())) return 0;
    const int up = g_book.correct_list(data.data(), data.size());
    if (up < 0) LOG_ERROR("[coop] The dead: what the game takes along cannot be read (%u bytes)", size);
    if (up > 0) coop::write(list, data.data(), data.size());
    return up;
}
void(__fastcall* g_keep_world)(bool) = nullptr;
void __fastcall hk_keep_world(bool other) {
    g_keep_world(other);
    if (other || !open() || coop::rests::resetting()) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    const int up = correct_taken();
    LOG_INFO("[coop] The dead: a load of ours begins with %d in %zu map(s) in our book%s", g_book.all(), g_book.blocks(),
             up > 0 ? "; the game would have laid down some who stand again" : "");
}

// ---------------------------------------------------------------- out
// What the book and the game's memory say about a block. `n`, `theirs`: how many each of them has.
std::vector<uint8_t> both(uintptr_t man, uint32_t block, int* n, int* theirs) {
    std::optional<Entry> e = memory_of(man, block);
    *theirs = e ? e->dead() : 0;
    const std::lock_guard<std::mutex> hold(g_lock);
    *n = g_book.dead(block);
    return g_book.block(block, e ? e->room : 0, e ? std::move(e->words) : std::vector<uint32_t>{});
}
// A block has been loaded here.
void __fastcall hk_lay(uintptr_t man, const uint32_t* block) {
    if (open()) {
        int n = 0, theirs = 0;
        const std::vector<uint8_t> dead = both(man, *block, &n, &theirs);
        const uintptr_t set = dead.empty() ? 0 : chars_of(*block);
        if (set) {
            coop::at<void __fastcall(uintptr_t, const void*, int64_t, bool, bool)>(addr::kLayDeadOf)(set, dead.data(), Book::length(dead), false, false);
        }
        correct_memory(man, *block);
        if (n || theirs) {
            LOG_INFO("[coop] The dead: %s is loaded here: %d lie dead by our book%s, %d by the game's memory%s", name(*block).c_str(), n,
                     dead.empty() || set ? "" : " (NOT LAID: no characters)", theirs, memory_on(man) ? "" : " (it is off)");
        }
    }
    coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kLayDead)(man, block);  // (who lies already is left alone)
}
// Whoever loads a block that nobody has asks the host (packets 35 and 43). In a load of ours the game's memory has nothing to say.
int64_t(__fastcall* g_write_dead)(void*, const uint32_t*, uint8_t*) = nullptr;
int64_t __fastcall hk_write_dead(void* self, const uint32_t* block, uint8_t* to) {
    if (!open() || !to || chars_of(*block)) return g_write_dead(self, block, to);
    const uintptr_t man = peek::global(addr::kChrNonActiveBlockManager);
    int n = 0, theirs = 0;
    const std::vector<uint8_t> list = Book::list(both(man, *block, &n, &theirs));
    if (n || theirs) {
        LOG_INFO("[coop] The dead: we tell of %s: %d dead by our book, %d by the game's memory%s", name(*block).c_str(), n, theirs,
                 memory_on(man) ? "" : " (it is off)");
    }
    const uint32_t size = static_cast<uint32_t>(list.size());
    std::memcpy(to, &size, sizeof(size));
    std::memcpy(to + sizeof(size), list.data(), list.size());
    return static_cast<int64_t>(sizeof(size) + list.size());
}

// ---------------------------------------------------------------- the end
void forget(const char* why) {
    const std::lock_guard<std::mutex> hold(g_lock);
    if (g_book.blocks()) LOG_INFO("[coop] The dead: our book is empty again: %s (it had %d in %zu map(s))", why, g_book.all(), g_book.blocks());
    g_book.clear();
    g_arenas.clear();
    g_full_said = false;
}
void stand_again(const Arenas::Arena& a, const char* why) {  // (under the lock)
    if (const int n = a.rise(&g_book)) {
        correct_taken();  // (a load of ours may be on its way)
        LOG_INFO("[coop] The dead: %s: %d who fell in it stand again when %s is loaded next", why, n, name(a.bosses[0].block).c_str());
    }
}
void see_the_fights(double now) {
    const teamlogic::Team& team = coop::team::logic();
    const std::lock_guard<std::mutex> hold(g_lock);
    const auto see = [now](const teamlogic::Status& s) {  // (who loads has the fight they have lost in their state still)
        using teamlogic::Phase;
        if (s.phase != Phase::Loading && !s.fight.sign) g_arenas.fought(s.fight, s.phase == Phase::Standing, now);
    };
    see(team.own());
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (const teamlogic::Status* const s = team.status(p.id)) see(*s);
    }
    while (const std::optional<Arenas::Arena> a = g_arenas.over(now)) {
        if (!a->won(g_book)) stand_again(*a, "everybody has left a boss fight that is not won");
    }
}
// Our world goes in a load. What has been taken along comes back at its end, and nothing else does.
void __fastcall hk_empty(uintptr_t man) {
    coop::at<void __fastcall(uintptr_t)>(addr::kEmptyDead)(man);
    const uintptr_t gm = peek::global(addr::kGameMan);
    if (!peek::value<uint32_t>(gm ? gm + kTakenSize : 0, 0)) forget("this load takes nothing along");
}

}  // namespace

Now world() {
    Now n;
    n.host = coop::rules::together() && coop::rules::state().host;
    n.own_world = coop::game::own_world() && !coop::game::persons_world();
    n.resetting = coop::rests::resetting();
    n.others = static_cast<int>(coop::session::peers().size());
    return n;
}

void tick() {
    const State now = worldkeep::book(world()), before = g_state.exchange(now);
    if (now == State::Open) see_the_fights(coop::game::now());
    if (now == before) return;
    if (now == State::Closed) return forget("nobody is with us any more");
    // (Who has fallen before that is the game's own to remember, as far as it does.)
    if (before == State::Closed) LOG_INFO("[coop] The dead: our book is open");
}
void fell(const Book::Death& d) {
    if (!open()) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    g_book.fell(d, coop::game::now());
    if (g_book.dropped() && !g_full_said) {
        g_full_said = true;
        LOG_ERROR("[coop] The dead: our book is full (%zu maps): those of the oldest go", g_book.blocks());
    }
}
void fight_lost(const teamlogic::Fight& f) {
    if (!open()) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    if (const std::optional<Arenas::Arena> a = g_arenas.lost(f)) stand_again(*a, "a boss fight is lost");
}
void world_put_back() {
    if (g_state != State::Aside) forget("the world is put back");
}

void report() {
    static const char* const kStates[] = {"closed", "laid aside", "open"};
    const std::vector<Entry> theirs = memory(peek::global(addr::kChrNonActiveBlockManager));
    const std::lock_guard<std::mutex> hold(g_lock);
    LOG_INFO("[cmd] dead: our book is %s: %d in %zu map(s); the game remembers %zu map(s)", kStates[static_cast<int>(g_state.load())], g_book.all(),
             g_book.blocks(), theirs.size());
    g_book.each([](uint32_t block, int n, int noted, int stand) {
        LOG_INFO("[cmd] dead: our book: %s %d, and %d by a script or a boss, %d stand again", name(block).c_str(), n, noted, stand);
    });
    for (const Entry& e : theirs) LOG_INFO("[cmd] dead: the game: %s %d", name(e.block).c_str(), e.dead());
}

int install() {
    using coop::rules::detour;
    using coop::rules::redirect;
    int failed = 0;
    failed += !redirect(addr::kRememberDeadCall, addr::kRememberDead, reinterpret_cast<const void*>(&hk_remember));
    failed += !redirect(addr::kLayDeadCall, addr::kLayDead, reinterpret_cast<const void*>(&hk_lay));
    failed += !redirect(addr::kEmptyDeadCall, addr::kEmptyDead, reinterpret_cast<const void*>(&hk_empty));
    failed += !detour(addr::kKeepWorld, reinterpret_cast<void*>(&hk_keep_world), reinterpret_cast<void**>(&g_keep_world));
    failed += !detour(addr::kWriteDead, reinterpret_cast<void*>(&hk_write_dead), reinterpret_cast<void**>(&g_write_dead));
    return failed;
}

}  // namespace coop::deadbook
