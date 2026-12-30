// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/unreadstore.h: somebody watches a scene, or loads, or thinks at the box after a lost boss fight,
// and their game does not read; a friend runs and fights on elsewhere. The library stands here as its code has it (2042DF0,
// 2042C50): so many pieces of 256 bytes for one player, a row for each packet number, and the link closes when no piece is
// left. What must hold: the link stays, however long that is, and next to nothing lies in the library; all that is told once
// is read in the end, in its order and in its place among the markers, as from a library without a limit; what is dropped is
// of no use later, and older than some seconds; on a trip of a few seconds nothing is.
#include "../src/er/coop/unreadstore.h"
#include "../src/er/coop/worldorder.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <vector>

namespace unreadstore_test {

using coop::rests::Place;
using coop::rests::WorldOrder;
using coop::unread::grows_old;
using coop::unread::kQuick;
using coop::unread::late_after;
using coop::unread::only_now;
using coop::unread::skips;
using coop::unread::Store;

constexpr uint8_t kTheirs = 0, kOurs = 1, kMe = 2;  // whose the victim of a blow is, in its handle's first byte
constexpr uint32_t kMarker = 0x6E, kPieces = 2048;  // (as the game's log has it, 2026-12-24)
enum class At : uint8_t { Play, Load, Scene };  // what our game is at
// Read while the world stands still: 43. (37 and 5E may be read in a load too, but the world's tasks read them.)
constexpr bool read_at(uint32_t id, At at) { return at == At::Play || id == 0x43; }
// Thrown away as they come: by the game in a load, by unread.h in a scene.
constexpr bool drops_at(uint32_t id, At at) {
    if (at == At::Scene) return grows_old(id);
    return at == At::Load && (grows_old(id) || id == 0x02 || id == 0x03 || id == 0x12 || id == 0x13 || id == 0x14 || id == 0x70);
}

struct Read {
    uint32_t id, serial;
    uint32_t after, before;  // its place among the markers
    bool operator==(const Read& o) const { return id == o.id && serial == o.serial && after == o.after && before == o.before; }
};

// One friend's packets on our side.
struct Side {
    uintptr_t way;
    uint64_t from;
    uint32_t room;  // pieces: kPieces, or endless
    bool ours;      // with the store
    Store* store = nullptr;
    bool closed = false;
    uint32_t used = 0, dropped = 0, lost = 0;  // (without those of which a newer one is there)
    double now = 0;          // s
    uint32_t most = 0;       // pieces in the library, at the end of a frame
    uint32_t skipped = 0;    // when they were read; without the blows on ourselves
    size_t most_kept = 0;    // packets with us
    struct Packet {
        uintptr_t name;
        std::vector<uint8_t> bytes;
    };
    uintptr_t names = 0;
    std::map<uint32_t, std::deque<Packet>> rows;
    WorldOrder order;
    std::map<uint32_t, std::vector<Read>> read;  // for each number
    std::map<std::pair<uint32_t, uint32_t>, double> when;  // it was read: number, serial

    static uint8_t victim(uint32_t serial) { return serial % 8 == 1 ? kMe : serial % 4 == 0 ? kOurs : kTheirs; }
    static uint32_t effect(uint32_t serial) { return serial % 200 == 7 ? serial % 3 : 9; }
    static bool stacks(int effect) { return effect == 1; }
    static uint32_t pieces_of(size_t size) { return static_cast<uint32_t>((size + 0xFF) / 0x100); }

    void arrives(uint32_t id, uint32_t serial, uint32_t size, At at) {
        if (closed || drops_at(id, at)) return;
        const uint32_t n = pieces_of(size);
        if (used + n > room) {
            closed = true;
            return;
        }
        if (id == kMarker) order.marker(way, serial, false, [&](uint32_t k) { return store->count(way, k) + static_cast<uint32_t>(rows[k].size()); });
        std::vector<uint8_t> bytes(size, static_cast<uint8_t>(id));
        std::memcpy(bytes.data() + (id == 0x15 ? 8 : 0), &serial, 4);
        if (id == 0x0F) bytes[0x128] = victim(serial);
        if (id == 0x15) bytes[0] = kOurs;  // (it is sent to the owner alone)
        if (id == 0x26) bytes[4] = static_cast<uint8_t>(effect(serial)), bytes[5] = bytes[6] = bytes[7] = 0;
        if (id == 0x24) {  // on one of three characters
            std::memset(bytes.data() + 4, 0, 12);
            bytes[4] = static_cast<uint8_t>(serial / 7 % 3), bytes[12] = static_cast<uint8_t>(effect(serial));
        }
        if (id == 0x12) bytes[0x38] = static_cast<uint8_t>(serial % 7);
        rows[id].push_back({++names, std::move(bytes)});
        used += n;
    }
    std::vector<uint8_t> out(uint32_t id) {
        std::vector<uint8_t> bytes = std::move(rows[id].front().bytes);
        rows[id].pop_front();
        used -= pieces_of(bytes.size());
        return bytes;
    }
    // For Store::look, as unread.cpp's Waiting.
    uintptr_t first(uint32_t id) {
        const auto row = rows.find(id);
        return row == rows.end() || row->second.empty() ? 0 : row->second.front().name;
    }
    uint32_t pieces(uint32_t id) {
        uint32_t n = 0;
        for (const Packet& p : rows[id]) n += pieces_of(p.bytes.size());
        return n;
    }
    bool take(uint32_t id, std::vector<uint8_t>* bytes) {
        if (rows[id].empty()) return false;
        *bytes = out(id);
        return true;
    }

    uint64_t ms() const { return static_cast<uint64_t>(now * 1000); }
    // unread.cpp's take, and what stands around it in rests.cpp.
    bool one(uint32_t id) {
        static uint8_t buffer[0x6000];
        uint32_t size = 0;
        Place place;
        for (;;) {
            place = order.next(way, id);
            uint64_t age = 0;
            const bool kept = store->next(way, from, id, ms(), buffer, sizeof(buffer), &size, &age);
            if (!kept) {
                if (rows[id].empty()) return false;
                const std::vector<uint8_t> bytes = out(id);
                size = static_cast<uint32_t>(bytes.size());
                std::memcpy(buffer, bytes.data(), bytes.size());
            }
            order.read(way, id);
            if (!kept || !skips(id, buffer, size, age, [](const uint8_t* h) { return *h == kMe; }, [](const uint8_t* h) { return *h == kOurs; })) break;
            skipped += id == 0x0F && buffer[0x128] != kMe;
        }
        if (size < 4) return false;
        uint32_t serial = 0;
        std::memcpy(&serial, buffer + (id == 0x15 ? 8 : 0), 4);
        read[id].push_back({id, serial, place.after, place.before});
        when[{id, serial}] = now;
        return true;
    }
    void frame(At at) {
        if (closed) return;
        if (ours) {
            const Store::Looked done = store->look(way, from, at != At::Play, at == At::Load, room, ms(), *this);
            for (const uint8_t id : done.dropped) order.read(way, id);
            dropped += static_cast<uint32_t>(done.dropped.size() - std::count_if(done.dropped.begin(), done.dropped.end(), [](uint8_t id) {
                return id == 0x26 || id == 0x24 || late_after(id) == kQuick;
            }));
            lost += done.lost;
            most_kept = (std::max)(most_kept, store->size());
        }
        for (uint32_t id = 1; id < 0x80; ++id) {
            while (read_at(id, at) && one(id)) {}
        }
        most = (std::max)(most, used);
    }
};

struct Told {
    uint32_t id, size;
    double a_second;
};
// What a friend's game sent while they only ran (counted by packet number in a real session, 2026-12-24), and what a hard
// fight brings on top.
constexpr Told kRun[] = {
    {0x46, 0x120, 4.7}, {0x03, 0x120, 4.2}, {0x47, 0x25, 2.6}, {0x70, 0x40, 1.1}, {0x29, 0x0D, 1.1}, {0x18, 0x60, 1.0},
    {0x34, 0x10, 0.6},  {0x17, 0x70, 0.6},  {0x24, 0x10, 0.5}, {0x37, 0x900, 0.06},
};
constexpr Told kFight[] = {
    {0x0F, 0x140, 1.6}, {0x15, 0x10, 1.6}, {0x57, 0x10, 1.6}, {0x1C, 0x50, 1.6},                     // blows
    {0x3F, 0x60, 0.5},  {0x3E, 0x30, 0.5}, {0x41, 0x20, 0.2}, {0x18, 0x180, 4},                      // shots, and how they move
    {0x45, 0x10, 0.3},  {0x4B, 0x20, 0.2}, {0x4C, 0x64, 0.2}, {0x31, 0x18, 0.5}, {0x1A, 8, 0.1},     // told once
    {0x22, 0x1F00, 0.02}, {0x2C, 0x108, 0.2}, {0x25, 0x60, 0.2}, {0x7A, 4, 0.05},
    {0x43, 0x3000, 0.05}, {0x5E, 0x200, 0.05},                                                       // answers about blocks
    {0x70, 0x40, 1},    {0x12, 0x3C, 0.5}, {0x02, 0x20, 0.1},                                        // health, throws, who runs them
};

struct Scene {
    unsigned seed = 1;
    At what = At::Scene;
    double seconds = 0, then_loads = 0;  // with a load right behind it
    int rounds = 1;                      // with a few seconds of play in between
    double places = 12;                  // a second, of 1 and of 4
    double rate = 1;                     // of all else
    double fight = 1, markers = 0.02;    // a second
    double frames = 60;                  // our game's
    double effects = 0;                   // 26 a second: a friend where an effect is put on them in each frame
};
struct Result {
    int failed = 0;
    double closed_after = -1;  // with the library alone (and the places dropped as they come)
    uint32_t dropped = 0, most = 0;
    size_t kept = 0;
};

inline Result away(const Scene& s) {
    std::mt19937 rng(s.seed);
    std::uniform_real_distribution<double> chance(0, 1);
    Store nothing_alone, nothing_endless, ours;
    Side alone{0x1000, 7, kPieces, false, &nothing_alone}, endless{0x1000, 7, ~0u, false, &nothing_endless}, us{0x1000, 7, kPieces, true, &ours};
    Side other{0x2000, 8, kPieces, true, &ours};  // a second friend, who tells little
    Result r;
    uint32_t serial = 0, marker = 0, other_told = 0;
    double t = 0, begun = 0;
    std::vector<double> came(1, 0.0);  // when each serial came
    const double dt = 1 / s.frames;
    const auto tell = [&](const Told& p, double a_second, At at) {
        for (double left = a_second * dt; left > 0; left -= 1) {
            if (chance(rng) >= left) continue;
            ++serial;
            came.push_back(t);
            for (Side* one : {&alone, &endless, &us}) one->arrives(p.id, serial, p.size, at);
        }
    };
    for (int round = 0; round < s.rounds; ++round) {
        for (const int part : {0, 1, 2}) {
            const At at = part == 0 ? s.what : part == 1 ? At::Load : At::Play;
            if (part != 1) begun = t;
            for (const double end = t + (part == 0 ? s.seconds : part == 1 ? s.then_loads : 4); t < end; t += dt) {
                for (const Told& p : kRun) tell(p, p.a_second * s.rate, at);
                for (const Told& p : kFight) tell(p, p.a_second * s.rate * s.fight, at);
                tell({0x26, 0x08, 0}, 0.3 + s.effects, at);
                tell({0x01, 0x4C, 0}, s.places, at);
                tell({0x04, 0x11E, 0}, s.places, at);
                if (chance(rng) < s.markers * dt) {
                    ++marker;
                    for (Side* one : {&alone, &endless, &us}) one->arrives(kMarker, marker, 8, at);
                }
                if (chance(rng) < 0.5 * dt) other.arrives(0x45, ++other_told, 0x10, at);
                if (alone.closed && r.closed_after < 0) r.closed_after = t - begun;
                for (Side* one : {&alone, &endless, &us, &other}) one->now = t, one->frame(at);
            }
        }
    }
    const bool loads = s.what == At::Load || s.then_loads > 0;
    const auto expect = [&](bool ok, const char* text, uint32_t id) {
        if (!ok && ++r.failed <= 5) std::printf("  seed %u, %s %.0f s: %s (packet %02X)\n", s.seed, s.what == At::Load ? "a load of" : "a scene of", s.seconds, text, id);
    };
    expect(!us.closed, "the link was closed", 0);
    expect(!ours.size(), "something was never read", 0);
    expect(!us.lost, "there was no room with us", 0);
    expect(other.read[0x45].size() == other_told && !other.dropped, "the other friend's were touched", 0x45);
    for (uint32_t id = 1; id < 0x80; ++id) {
        const std::vector<Read>&all = endless.read[id], &got = us.read[id];
        // How old it was when a library without end gave it to the game. (We count from the frame in which we took it out.)
        const double slack = 3 * dt + 0.01;
        const auto age = [&](const Read& one) { return endless.when.at({one.id, one.serial}) - came[one.serial]; };
        // (What waited in a scene, a load behind it throws away whatever its age.)
        const bool any_age = s.what == At::Scene && s.then_loads > 0 && only_now(id, true);
        if (id == 0x0F || id == 0x12) {  // old throws, old blows on what others own, and blows on ourselves are missing: nothing else
            size_t k = 0;
            for (const Read& one : all) {
                const bool here = k < got.size() && got[k] == one;
                k += here;
                const double limit = id == 0x12 ? (one.serial % 7 <= 2 ? 1 : 1e9) : Side::victim(one.serial) == kMe ? 0 : Side::victim(one.serial) == kTheirs ? 5 : 1e9;
                expect(here || any_age || age(one) > (loads ? (std::min)(limit, 5.0) : limit), "a blow on what we own, a rider, or one of the last seconds is gone", id);
                expect(!here || age(one) <= limit + slack || (limit == 0 && age(one) <= slack), "an old one is still there", id);
            }
            expect(k == got.size(), "changed, and not only shorter", id);
            continue;
        }
        if (id == 0x26 || id == 0x24) {  // missing are those of which a newer one is there, and nothing else
            size_t k = 0;
            for (const Read& one : all) {
                const bool here = k < got.size() && got[k] == one;
                k += here;
                const uint32_t effect = Side::effect(one.serial), on = id == 0x24 ? one.serial / 7 % 3 : 0;
                expect(here || (!Side::stacks(static_cast<int>(effect)) && std::any_of(got.begin() + static_cast<ptrdiff_t>(k), got.end(), [&](const Read& later) {
                           return Side::effect(later.serial) == effect && (id != 0x24 || later.serial / 7 % 3 == on);
                       })), "an effect is gone that counts, or no newer one of its kind is there", id);
            }
            expect(k == got.size(), "changed, and not only shorter", id);
            continue;
        }
        if (!only_now(id, loads) && !grows_old(id)) {
            expect(got == all, "not the same as from an endless library", id);
            continue;
        }
        // Dropped ones are missing, but nothing comes twice, late or in another place.
        size_t k = 0;
        for (const Read& one : all) k += k < got.size() && got[k] == one;
        expect(k == got.size(), "changed, and not only shorter", id);
        // Nothing of the last seconds is missing, and nothing older is there.
        if (any_age) continue;
        k = 0;
        for (const Read& one : all) {
            while (k < got.size() && got[k].serial < one.serial) ++k;
            const bool here = k < got.size() && got[k].serial == one.serial;
            const double limit = late_after(id) / 1000.0;
            expect(here || age(one) > limit, "one of the last seconds is gone", id);
            expect(!here || age(one) <= limit + slack, "an old one is still there", id);
        }
    }
    r.dropped = us.dropped + us.skipped, r.kept = us.most_kept, r.most = us.most;
    return r;
}

inline int run() {
    int failed = 0;
    const auto expect = [&](bool ok, const char* what, double got) {
        if (!ok) ++failed, std::printf("  %s (%.1f)\n", what, got);
    };
    // Five minutes of a scene, or at the box, while a friend runs, or runs and fights, at 12 and at 60 updates a second. The
    // library alone closes the link, though the places are dropped as they come: seen in the game after 83 s of running.
    for (const At what : {At::Scene, At::Load}) {
        for (const double updates : {12.0, 60.0}) {
            for (const double fight : {0.0, 1.0}) {
                for (unsigned seed = 1; seed <= 6; ++seed) {
                    Scene s{seed, what, 300, seed % 2 ? 0.0 : 5.0};
                    s.places = updates, s.rate = updates > 12 ? 1.5 : 1, s.fight = fight;
                    s.frames = seed % 3 ? 60 : 20;
                    const Result r = away(s);
                    failed += r.failed;
                    expect(r.closed_after > 0 && r.closed_after < 290, "the library alone holds: the scene is no test", r.closed_after);
                    if (what == At::Scene && fight == 0 && updates < 13) {
                        expect(r.closed_after > 70 && r.closed_after < 100, "... and not as it was seen in the game", r.closed_after);
                    }
                    expect(r.most < kPieces / 10, "too much lay in the library", r.most);
                    expect(r.kept > 100, "hardly anything was kept in five minutes", static_cast<double>(r.kept));
                    if (seed == 1) {
                        std::printf("  (%s, %.0f updates a second, %s: the library alone closes after %.0f s; with ours at most %u of %u pieces "
                                    "used, %zu packets kept, %u dropped)\n", what == At::Load ? "box" : "scene", updates,
                                    fight > 0 ? "runs and fights" : "runs", r.closed_after, r.most, kPieces, r.kept, r.dropped);
                    }
                }
            }
        }
    }
    // In some places 60 effects a second come on top (seen in the game at Gatefront: the link closed after 22 s).
    for (unsigned seed = 1; seed <= 6; ++seed) {
        Scene s{seed, seed % 2 ? At::Scene : At::Load, 300};
        s.effects = 60, s.fight = seed > 3;
        const Result r = away(s);
        failed += r.failed;
        expect(r.closed_after > 10 && r.closed_after < 34, "in such a place the library alone does not close as it did in the game", r.closed_after);
        expect(r.kept < 10000, "each of the same effect was kept", static_cast<double>(r.kept));
        if (seed == 1) std::printf("  (60 effects a second: the library alone closes after %.0f s; with ours %zu packets kept, %u dropped)\n", r.closed_after, r.kept, r.dropped);
    }
    // Five friends in such a place for ten minutes: what is kept of their effects, and handed on at the end.
    {
        Store five;
        Side friends[5]{};
        for (uint32_t i = 0; i < 5; ++i) {
            Side& one = friends[i];
            one.way = 0x7000 + i * 0x100, one.from = 20 + i, one.room = kPieces, one.ours = true, one.store = &five;
        }
        for (uint32_t f = 1; f <= 600 * 60; ++f) {
            for (Side& one : friends) {
                one.now = f / 60.0;
                one.arrives(0x26, f, 8, At::Scene);
                one.frame(At::Scene);
            }
        }
        const size_t kept = five.size();
        size_t given = 0, each = 0;  // of the one effect that counts each time, one friend's
        for (uint32_t f = 1; f <= 600 * 60; ++f) each += Side::stacks(static_cast<int>(Side::effect(f)));
        for (Side& one : friends) {
            one.frame(At::Play);
            given += one.read[0x26].size();
            expect(!one.closed && !one.lost && !one.read[0x26].empty() && one.read[0x26].back().serial == 600 * 60, "the newest effect of a friend is not there", 0);
        }
        std::printf("  (five friends in such a place for ten minutes, 180000 effects: %zu kept, %zu given to the game at the end, %zu of them each count)\n", kept, given, 5 * each);
        expect(kept == 5 * (3 + each) && given <= kept + 5 && !five.size(), "each of the same effect was kept", static_cast<double>(kept));
    }
    // Ordinary trips of less than five seconds: nothing is dropped, and all is read as before, but for blows on ourselves, and
    // for shots, sparks and throws of more than a second ago.
    for (unsigned seed = 1; seed <= 200; ++seed) {
        Scene s{seed, seed % 2 ? At::Load : At::Scene, 1.5 + seed % 4, 0, 3};
        s.markers = 0.1;
        const Result r = away(s);
        failed += r.failed;
        expect(!r.dropped && r.closed_after < 0, "something was dropped on an ordinary trip", r.dropped);
    }
    // Anything: long and short, wild and calm, a scene with a load behind it.
    std::mt19937 rng(20261224);
    for (int i = 0; i < 100; ++i) {
        Scene s{static_cast<unsigned>(rng()), rng() % 2 ? At::Load : At::Scene, 5.0 + rng() % 120, rng() % 2 ? rng() % 20 + 0.0 : 0.0};
        s.rounds = 1 + static_cast<int>(rng() % 3);
        s.rate = 0.2 + (rng() % 30) / 10.0, s.fight = (rng() % 3) / 2.0, s.markers = (rng() % 5) / 20.0;
        s.frames = 10.0 + rng() % 110;
        failed += away(s).failed;
    }
    // Who has left takes theirs along, and somebody else on the same way gets none of it. And the bound.
    {
        Store u;
        Side s{0x1000, 7, kPieces, true, &u};
        for (uint32_t i = 1; i <= 200; ++i) s.arrives(0x31, i, 0x18, At::Scene);
        u.look(0x1000, 7, true, false, kPieces, 1000, s);
        expect(!u.size(), "what has only just come was taken out: the game may read it in this frame", static_cast<double>(u.size()));
        Store::Looked done = u.look(0x1000, 7, true, false, kPieces, 1000, s);
        expect(done.used == 200 && u.count(0x1000, 0x31) == 200 && !s.used, "something stays in the library", s.used);
        expect(u.has(0x31) && !u.has(0x47), "whose are there is not known", 0);
        uint8_t buffer[0x40];
        uint32_t size = 9;
        uint64_t age = 0;
        expect(!u.next(0x1000, 8, 0x31, 1000, buffer, sizeof(buffer), &size, &age), "somebody else's packet was given", 0);
        expect(u.next(0x1000, 7, 0x31, 6000, buffer, 4, &size, &age) && size == 0 && age == 5000, "a packet without room must be lost, as the library has it", size);
        expect(u.next(0x1000, 7, 0x31, 6001, buffer, sizeof(buffer), &size, &age) && age == 5001 && size == 0x18 && buffer[0] == 2, "... and the next one come", buffer[0]);
        u.only([](uintptr_t, uint64_t from) { return from == 8; });
        expect(!u.size(), "the packets of one who has left are still there", static_cast<double>(u.size()));
        // A scene, and a load behind it: the blows are in the health that the load brings, the deaths are not told again.
        Side f{0x3000, 9, kPieces, true, &u};
        for (uint32_t i = 1; i <= 90; ++i) f.arrives(0x0F, i, 0x140, At::Scene), f.arrives(0x45, i, 0x10, At::Scene);
        f.frame(At::Scene), f.frame(At::Scene);
        expect(u.count(0x3000, 0x0F) == 90 && u.count(0x3000, 0x45) == 90 && !f.dropped, "blows or deaths were dropped in a scene", f.dropped);
        f.frame(At::Load);
        expect(!u.count(0x3000, 0x0F) && u.count(0x3000, 0x45) == 90 && f.dropped == 90, "a load must drop the blows, and them alone", f.dropped);
        // Whose health is it? A blow of three minutes ago, on all that a friend can have hit, and on ourselves.
        const auto given = [&](uint32_t id, uint8_t victim, bool old) {
            Store one;
            Side k{0x5000, 11, kPieces, true, &one};
            k.arrives(id, 1, id == 0x0F ? 0x140 : 0x10, At::Scene);
            k.rows[id].front().bytes[id == 0x0F ? 0x128 : 0] = victim;
            k.frame(At::Scene), k.frame(At::Scene);
            k.now = old ? 180 : 3;
            k.frame(At::Play);
            return k.read[id].size() == 1;
        };
        expect(given(0x15, kOurs, true), "we own it, a friend runs and hits it (15): the blow must count", 0);
        expect(given(0x0F, kOurs, true), "we own it, a friend hits it and does not run it (F): the blow must count", 0);
        expect(!given(0x0F, kTheirs, true), "a friend owns it, whoever runs it: the owner tells the health, an old blow must not count twice", 0);
        expect(given(0x0F, kTheirs, false), "... but one of the last seconds is as the game has it", 0);
        expect(!given(0x0F, kMe, true) && !given(0x0F, kMe, false) && !given(0x15, kMe, true), "what happened in the scene hurts us after it", 0);
        // What an enemy of a friend shot, or how it threw somebody, 2 s and 0.5 s before the world goes on: only the later one.
        const auto two = [&](uint32_t id, uint8_t kind) {
            Store one;
            Side k{0x5100, 11, kPieces, true, &one};
            for (int f = 0; f <= 600; ++f) {
                k.now = f / 60.0;
                if (f == 480 || f == 570) {
                    k.arrives(id, f, id == 0x0F ? 0x140 : 0x3C, At::Scene);
                    if (id == 0x12) k.rows[id].back().bytes[0x38] = kind;
                    if (id == 0x0F) k.rows[id].back().bytes[0x128] = kind;
                }
                k.frame(f < 600 ? At::Scene : At::Play);
            }
            return std::pair<size_t, uint32_t>(k.read[id].size(), k.read[id].empty() ? 0 : k.read[id].back().serial);
        };
        for (const uint32_t id : {0x1Cu, 0x3Eu, 0x3Fu, 0x41u}) {
            expect(two(id, 0) == std::pair<size_t, uint32_t>(1, 570), "of two shots, 2 s and 0.5 s old, only the later one flies", id);
        }
        expect(two(0x12, 1) == std::pair<size_t, uint32_t>(1, 570), "of two throws, 2 s and 0.5 s old, only the later one is played", 0);
        expect(two(0x12, 4).first == 2, "who mounted 2 s ago must be seen on their horse", 0);
        expect(two(0x0F, kTheirs).first == 2 && two(0x0F, kOurs).first == 2, "a blow of 2 s ago is as the game has it", 0);
        // How long the handing on takes, all in one frame: our part alone, without what the game does with each.
        for (const uint32_t a_second : {25u, 100u, 300u}) {
            Store one;
            Side k{0x6000, 12, ~0u, true, &one};
            for (uint32_t i = 0; i < a_second * 120; ++i) k.arrives(i % 2 ? 0x46 : 0x03, i, 0x6C, At::Scene);
            k.frame(At::Scene), k.frame(At::Scene);
            const auto begun = std::chrono::steady_clock::now();
            k.now = 120;
            k.frame(At::Play);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
            std::printf("  (%u packets a second for two minutes: %u given back in one frame, %.1f ms)\n", a_second, a_second * 120, ms);
            expect(one.size() == 0, "not all was given back in one frame", static_cast<double>(one.size()));
        }
        // Of a player's whole states the newest is read, and it alone.
        {
            Store one;
            Side k{0x5100, 20, kPieces, true, &one};
            for (uint32_t i = 1; i <= 3; ++i) k.arrives(0x19, i, 0x120, At::Load), k.frame(At::Load), k.frame(At::Load);
            expect(one.count(0x5100, 0x19) == 1 && k.dropped == 2, "old whole states are kept", one.count(0x5100, 0x19));
            k.frame(At::Play);
            expect(k.read[0x19].size() == 1 && k.read[0x19][0].serial == 3, "not the newest whole state", static_cast<double>(k.read[0x19].size()));
        }
        // More than there is room for: the oldest of what there is most of goes, the rest stays.
        Side much{0x4000, 10, ~0u, true, &u};
        for (uint32_t i = 1; i <= Store::kMost + 500; ++i) much.arrives(0x46, i, 0x6C, At::Scene);
        for (uint32_t i = 1; i <= 100; ++i) much.arrives(0x45, i, 0x10, At::Scene);
        much.frame(At::Scene), much.frame(At::Scene);
        expect(much.lost == 600 && u.count(0x4000, 0x46) == Store::kMost - 100 && u.count(0x4000, 0x45) == 100, "the bound does not hold", much.lost);
    }
    return failed;
}

}  // namespace unreadstore_test
