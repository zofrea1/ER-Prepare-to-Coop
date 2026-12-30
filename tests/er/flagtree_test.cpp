// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of a look into our own world from inside a visit (src/er/coop/flagstore.cpp: hk_own_get, hk_own_set), which the
// game does by changing the tree that every other thread looks its flags up in.
// - One thread: ours answers and writes what the game's does, for every kind of block and every state, and the tree is not touched.
// - Several: while one asks and writes, others look flags up as the game's scripts do, all the time. The game's way has to
//   make them crash or answer wrongly here (else this test sees nothing), and ours never.
// Built by build_flag_test.bat.
#include "../../src/er/coop/flagstore.cpp"

#include "fakeflags.h"

#include <chrono>
#include <random>
#include <thread>

namespace {
using namespace coop;
using namespace fake;

int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    if (++g_failed <= 30) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

std::vector<std::tuple<uint32_t, bool, flagstore::Place, bool>> g_changes;
void on_changed(const flagstore::Changed& c) { g_changes.push_back({c.flag, c.on, c.place, c.to_everyone}); }

constexpr uint32_t kPact = 1035420150;  // the flag of the crash: m60_35_42, asked for in every frame, on six threads
constexpr uint32_t kFar = 90001000;     // a block of our own world with a buffer of its own, none in the pool
constexpr uint32_t kFarIndex = 0x394B + 7;
constexpr uint32_t kStranger = 1055550;  // no such block
std::vector<uint32_t> g_blocks;
std::vector<std::unique_ptr<uint8_t[]>> g_far;

// 0 at home, 1 and 3 a visit, 2 the world of one of the game's people, which has a store of its own.
void stand(int in) {
    tree().clear();
    visited().clear();
    fight_store().clear();
    far_store().clear();
    g_buffers.clear();
    g_far.clear();
    g_own_index.clear();
    g_blocks.clear();
    std::fill(g_pool.begin(), g_pool.end(), uint8_t{0});
    for (uint32_t b = 0; b < 100; ++b) g_blocks.push_back(b);
    for (uint32_t area = 10; area < 45; ++area) {
        for (uint32_t c = 0; c < 10; ++c) g_blocks.push_back(area * 1000 + c);
    }
    for (uint32_t x = 30; x < 50; ++x) {
        for (uint32_t y = 30; y < 58; ++y) {
            for (const uint32_t c : {0u, 1u, 2u, 3u, 5u, 7u, 9u}) g_blocks.push_back(1000000 + x * 1000 + y * 10 + c);
        }
    }
    for (const uint32_t b : g_blocks) tree()[b] = {1, pool_index(b)};
    g_own_index[kFar / 1000] = kFarIndex;
    g_far.push_back(std::make_unique<uint8_t[]>(125));
    far_store()[kFarIndex] = at(g_far.back().get());
    tree()[kFar / 1000] = {2, far_store()[kFarIndex]};
    g_blocks.push_back(kFar / 1000);
    state() = in;
    role() = in ? 6 : 3;
    on() = 1;
    if (in) {
        for (const uint32_t b : g_blocks) {
            if ((b < 6 || b > 8) && (b < 60 || b > 89)) visit(b);  // (6000 to 8999 and 60000 to 89999 stay the player's own: 5D1AF0)
        }
    }
    if (in == 2) {
        fight_store().swap(visited());
    }
    *reinterpret_cast<uint64_t*>(g_man + 0xD0) = 5;
    g_changes.clear();
    g_packets.clear();
    g_queue.clear();
    g_tree_changes = 0;
}

struct Picture {
    std::vector<uint8_t> all;  // our own world, then every buffer
    std::vector<std::pair<uint32_t, std::pair<uint32_t, uintptr_t>>> tree;
    uint64_t waiting;
    std::vector<std::pair<uint32_t, bool>> queue;
    decltype(g_changes) changes;
    bool operator==(const Picture& o) const {
        return all == o.all && tree == o.tree && waiting == o.waiting && queue == o.queue && changes == o.changes;
    }
};
Picture picture() {
    Picture p{g_pool, {}, *reinterpret_cast<uint64_t*>(g_man + 0xD0), g_queue, g_changes};
    for (const auto* store : {&g_far, &g_buffers}) {
        for (const auto& b : *store) p.all.insert(p.all.end(), b.get(), b.get() + 125);
    }
    for (const auto& [block, slot] : fake::tree()) p.tree.push_back({block, {slot.type, slot.at}});
    return p;
}
void put_back(const Picture& p) {
    std::copy_n(p.all.begin(), g_pool.size(), g_pool.begin());
    size_t from = g_pool.size();
    for (const auto* store : {&g_far, &g_buffers}) {
        for (const auto& b : *store) std::copy_n(p.all.begin() + from, 125, b.get()), from += 125;
    }
    *reinterpret_cast<uint64_t*>(g_man + 0xD0) = p.waiting;
    g_queue = p.queue;
    g_changes = p.changes;
}

bool ours_get(uint32_t flag) { return call(&game_get_own, g_man_ptr, &flag); }  // as the game calls it: through the hook
bool games_get(uint32_t flag) { return game_get_own(g_man_ptr, &flag); }
void ours_set(uint32_t flag, bool on) { call(&game_set_own, g_man_ptr, &flag, on, nullptr); }
void games_set(uint32_t flag, bool on) { game_set_own(g_man_ptr, &flag, on, nullptr); }

void the_same_as_the_game() {
    std::mt19937 dice(28122026);
    int asked = 0;
    for (const int in : {0, 1, 3}) {
        stand(in);
        for (int i = 0; i < 1600; ++i) {
            const uint32_t block = i % 50 == 0 ? kStranger : i % 25 == 1 ? 7 : i % 25 == 2 ? kFar / 1000 : g_blocks[dice() % g_blocks.size()];
            const uint32_t flag = i % 400 == 3 ? 0 : block * 1000 + dice() % 60;
            const bool on = dice() % 2 != 0;
            const Picture before = picture();
            if (dice() % 3 == 0) {  // something in the flags in use, so that the two worlds differ
                game_calls_set(flag, on);
                continue;
            }
            games_set(flag, on);
            const bool theirs = games_get(flag);
            const Picture after = picture();
            put_back(before);
            CHECK(picture() == before);
            g_tree_changes = 0;
            ours_set(flag, on);
            CHECK(ours_get(flag) == theirs && flagstore::taken(flag) == theirs);
            CHECK(picture() == after && g_tree_changes == 0);
            if (g_failed == 1) std::printf("   flag %u, on %d, state %d\n", flag, on, in);
            ++asked;
        }
        // Nobody hears of what goes home; a mark is told as the game tells it.
        const uint64_t waiting = *reinterpret_cast<uint64_t*>(g_man + 0xD0);
        const char* why = "";
        if (in) CHECK(flagstore::write_home(kPact, true, &why) && *reinterpret_cast<uint64_t*>(g_man + 0xD0) == waiting && g_tree_changes == 0);
        flagstore::mark_taken(1035427010, nullptr);
        CHECK(*reinterpret_cast<uint64_t*>(g_man + 0xD0) == waiting + 1 && flagstore::taken(1035427010) && g_tree_changes == 0);
    }
    std::printf("flagtree: %d flags set and read by the game's way and by ours\n", asked);
}

// The world of one of the game's people. The game's own way loses its block: the way back leads into the store of the visited
// world, which is another one, or nowhere, and then the block stays our own world's until that fight is over.
void a_persons_world() {
    constexpr uint32_t kSword = 510420, kStory = 11009500;
    for (const bool ours : {false, true}) {
        stand(2);
        const uint32_t block = kStory / 1000;
        const Slot there = tree()[block];
        CHECK(there.type == 2);
        CHECK(!(ours ? ours_get(kStory) : games_get(kStory)));
        const Slot now = tree()[block];
        CHECK((now.type == there.type && now.at == there.at) == ours);
    }
    stand(2);
    g_blocks.push_back(510);
    pool_index(510);
    visit(510);
    fight_store()[510] = visited()[510];
    visited().clear();
    flagstore::mark_taken(kSword, nullptr);
    bool here = false;
    CHECK(flagstore::taken(kSword) && flagstore::get(kSword, &here) && here && tree()[510].type == 2 && g_tree_changes == 0);
}

// ---------------------------------------------------------------- several threads
struct Counted {
    std::atomic<uint64_t> looked{0}, gone{0}, none{0}, wrong{0}, asked{0};
    bool clean() const { return !gone && !none && !wrong; }
};
// A script's question: is it on in the flags in use? 1, 0; -1 no such block, -2 a node that is gone.
int script_asks(uint32_t flag) {
    flagstore::Where w;
    if (!flagstore::look(g_man_ptr, flag / 1000, &w)) return -2;
    if (!w.bytes) return -1;
    __try {
        return (reinterpret_cast<const uint8_t*>(w.bytes)[flagtable::byte_of(flag)] & flagtable::bit_of(flag)) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}
// In the visited world every asked flag is on, in our own none. Two scripts ask all the time; `changer` does its work beside them.
template <typename Fn>
void beside_scripts(Counted* c, std::chrono::milliseconds how_long, bool until_wrong, Fn&& changer) {
    std::atomic<bool> stop{false};
    std::vector<uint32_t> flags;
    std::vector<uint32_t> sorted = g_blocks;
    std::sort(sorted.begin(), sorted.end());
    const auto pact = std::lower_bound(sorted.begin(), sorted.end(), kPact / 1000);
    for (int i = -4; i <= 4; ++i) flags.push_back(pact[i] * 1000 + kPact % 1000);
    for (const uint32_t f : flags) bytes_of(f / 1000)[flagtable::byte_of(f)] |= flagtable::bit_of(f);
    const auto script = [&] {
        uint64_t n = 0;
        while (!stop) {
            for (int i = 0; i < 64; ++i, ++n) {
                switch (script_asks(n % 2 ? kPact : flags[n / 2 % flags.size()])) {
                    case 1: break;
                    case 0: ++c->wrong; break;
                    case -1: ++c->none; break;
                    default: ++c->gone;
                }
            }
            c->looked += 64;
        }
    };
    std::thread a(script), b(script);
    const auto until = std::chrono::steady_clock::now() + how_long;
    while (std::chrono::steady_clock::now() < until && !(until_wrong && c->gone && c->wrong)) {
        for (int i = 0; i < 50; ++i) changer();
        c->asked += 50;
    }
    stop = true;
    a.join();
    b.join();
}
void say(const char* what, const Counted& c) {
    std::printf("flagtree: %-34s %9llu look-ups beside %8llu: a node that is gone %llu, no such block %llu, another world's answer %llu\n", what,
                static_cast<unsigned long long>(c.looked), static_cast<unsigned long long>(c.asked), static_cast<unsigned long long>(c.gone),
                static_cast<unsigned long long>(c.none), static_cast<unsigned long long>(c.wrong));
}
void several_threads() {
    using std::chrono::milliseconds;
    const uint32_t pact = kPact;
    // The game's way: what the crash of 28 December 2026 was, and what goes wrong without a crash.
    stand(1);
    Counted old_get, old_set, get, set, stress;
    beside_scripts(&old_get, milliseconds(60000), true, [&] { game_get_own(g_man_ptr, &pact); });
    say("the game's question", old_get);
    CHECK(old_get.wrong && old_get.gone);
    stand(1);
    bool on = false;
    beside_scripts(&old_set, milliseconds(60000), true, [&] { game_set_own(g_man_ptr, &pact, on = !on, nullptr); });
    say("the game's mark", old_set);
    CHECK(old_set.wrong && old_set.gone);
    // Ours, from the changer's thread and as the game calls it.
    stand(1);
    beside_scripts(&get, milliseconds(3000), false, [&] {
        CHECK(!flagstore::taken(kPact) && !ours_get(kPact));
        bool home = true;
        CHECK(flagstore::get_home(kPact, &home) && !home);
    });
    say("our question", get);
    CHECK(get.clean() && get.looked > 1000000 && g_tree_changes == 0);
    stand(1);
    beside_scripts(&set, milliseconds(3000), false, [&] {
        const char* why = "";
        on = !on;
        CHECK(flagstore::write_home(kPact, on, &why) && flagstore::taken(kPact) == on);
        ours_set(kPact + 1, on);
        CHECK(flagstore::set_in_save(kPact + 2, on) && ours_get(kPact + 1) == on);
        flagstore::mark_taken(1035427010, nullptr, on);
        CHECK(flagstore::set_grace(76209, on, &why));
    });
    say("our marks", set);
    CHECK(set.clean() && set.looked > 1000000 && g_tree_changes == 0 && !flagstore::alarm());
}

// The diagnostics' command, which proves the same in the game.
void the_command() {
    const char* why = "";
    stand(0);
    int blocks = 0;
    CHECK(flagstore::homes_not_as_the_tree(&blocks) == 0 && blocks == static_cast<int>(g_blocks.size()));
    tree()[30].at += 1;
    CHECK(flagstore::homes_not_as_the_tree(&blocks) == 1);
    CHECK(!flagstore::stress(2, kPact, &why) && std::strstr(why, "at home"));
    stand(1);
    CHECK(flagstore::homes_not_as_the_tree(&blocks) == -1);
    CHECK(!flagstore::stress(2, kStranger * 1000, &why) && !flagstore::stress(2, 7600, &why));
    for (const int way : {1, 2}) {
        CHECK(flagstore::stress(way, kPact, &why));
        const auto wrong = [] { return flagstore::g_stress.faults + flagstore::g_stress.none + flagstore::g_stress.elsewhere; };
        const auto enough = [&] { return flagstore::g_stress.asked > 3000 && flagstore::g_stress.looked > 100000 && (way == 2 || wrong()); };
        for (int i = 0; i < 3000 && !enough(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));  // (a busy PC: up to a minute)
        CHECK(enough() && (wrong() != 0) == (way == 1));
        CHECK(flagstore::stress(0, 0, &why) && !flagstore::g_stress.threads);
    }
    CHECK(flagstore::stress(2, kPact, &why));
    state() = 0;  // the visit is over: they stop by themselves
    for (int i = 0; i < 500 && flagstore::g_stress.threads; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(!flagstore::g_stress.threads);
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    set_up();
    for (const char* missing : {"kOwnWorldGetFlag", "kOwnWorldSetFlag"}) {
        g_no_hook = missing;
        CHECK(!flagstore::install(&on_changed, [](uint32_t, bool, uint8_t) { return false; }, [](uint32_t, bool) { return false; }));
        CHECK(g_last_error_line.find(std::string("HOOK NOT IN: ") + missing) != std::string::npos);
        flagstore::g_set = nullptr;
    }
    g_no_hook = "";
    CHECK(flagstore::install(&on_changed, [](uint32_t, bool, uint8_t) { return false; }, [](uint32_t, bool) { return false; }));
    the_same_as_the_game();
    a_persons_world();
    the_command();
    several_threads();
    std::printf(g_failed ? "%d check(s) FAILED\n" : "flagtree: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
