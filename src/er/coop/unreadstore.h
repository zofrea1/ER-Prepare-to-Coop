// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the others tell while our game does not read it. Without the game, so that the offline test
// (tests/er_unreadstore_test.h) runs this very code; unread.cpp has the game's side.
//
// What comes in lies in the library until the game reads it, in one store for each player; when that is full, the library
// closes the link (2042DF0). In play the game empties it in every frame. It does not while the world stands still (unread.h),
// nor at session state 7: in a load, and at the box after a lost boss fight, which stays as long as somebody chooses.
//
// In such a time nothing may stay there. Whatever has lain unread for a whole frame is taken out:
//  - Where somebody is (packets 1 and 4) is dropped, the next one says it anew.
//  - All else is kept, and the game gets it in the same order, before what lies in the library, when it reads again: as if the
//    library's store were larger. What is a state (what an enemy does, whom it goes for, who is left out, its health: 46, 47,
//    3, 70) the game writes over the one before, one after the other: nothing of it is played back.
//  - What is of no use when it is read late (only_now) is dropped when it is older than kLate. Sparks and shots earlier, after
//    kQuick: they would all fly in the first frame, and our own game works out whom they hit, us too. On a trip of a few
//    seconds nothing else is missing.
//  - An effect that a friend puts on themselves (26) or on an enemy (24) is kept once, the newest: in some places their
//    game puts the same one on anew in every frame, 60 times a second (seen in the game at Gatefront, 2026-12-24). The game
//    itself only begins its time anew then (4FDF40), but for the few that stand beside themselves (SpEffectParam spCategory
//    10, 5013C0): of those each one counts, and each is kept.
//  - Three kinds are looked at when the game has read them (skips, asked by rests.cpp). A throw or critical hit older than
//    kQuick is not played any more. A blow older than kLate is not given to the game if somebody else owns the victim (its
//    block, whoever runs it): the owner has taken it off long ago, and tells the health again and again (70). What we own
//    nobody else tells: there every blow counts. And no blow that was kept hurts our own player: they stood still, or have
//    died and are somebody new.
// What the game reads in each frame, whatever it is at, goes by untouched.

#include "unread.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

namespace coop::unread {

constexpr uint64_t kQuick = 1000, kLate = 5000;  // ms

// Of no use when it is read late. `loads`: our game loads: when it reads again, all characters have been made anew.
constexpr bool only_now(uint32_t id, bool loads) {
    switch (id) {
        // What a blow looks and sounds like (50F9DF, 4404D0).
        case 0x1C:
        // A shot (3A9970), what it has hit (3E) and its new target (41, both 3A7D60).
        case 0x3E: case 0x3F: case 0x41:
            return true;
        // A blow (50F761), its numbers (50F5DA) and its effect on the stance (50F94E): the game takes them off what is there
        // now. After a load the enemies' health and stance of now come with the block's answer (43), a player's all the time
        // (1): the blow is in there already and would count twice. After a scene it is the same enemy as before.
        case 0x0F: case 0x15: case 0x57:
        // What an enemy does, and whom it goes for (4E0870, 4E1F30). After a load the characters are new, and how they are
        // comes with the block's answer (37, 5E).
        case 0x46: case 0x47:
        // Who runs an enemy (2), who is left out (3), the enemies' health (70), two in one animation (12), and 13 and 14: in a
        // load the game itself throws them away as they come (CB13E0). After a scene they would be missing for good.
        case 0x02: case 0x03: case 0x12: case 0x13: case 0x14: case 0x70:
            return loads;
        // All else is told once or when it changes: a friend's animations (18: a list of changes, C1BFD0), deaths (45), objects
        // (4B, 4C), flags and events of the scripts (1A, 1B, 22, 31, E), items on the ground (2C), effects on a character (24,
        // 25, 26), players' data (D, 19, 1F), bids for enemies (16, 17), and whatever nobody has read yet.
        default: return false;
    }
}
// Later than this, for one of only_now's: what flies or flashes, and all else.
constexpr uint64_t late_after(uint32_t id) { return id == 0x1C || id == 0x3E || id == 0x3F || id == 0x41 ? kQuick : kLate; }

// The effect of a packet 26 {the time, the effect} (CA2080) or 24 {the character, the time, the effect} (CA0CA0); -1: none.
inline int effect_of(uint32_t id, const std::vector<uint8_t>& bytes) {
    int effect = -1;
    if (id == 0x26 && bytes.size() == 8) std::memcpy(&effect, bytes.data() + 4, 4);
    if (id == 0x24 && bytes.size() == 16) std::memcpy(&effect, bytes.data() + 12, 4);
    return effect;
}
// A player's whole state: the game reads one, the oldest, when it makes their figure (4EA260), and no other before the next
// time. An old one would put them at an old place, or let them die of an old health (3D6E89).
constexpr uint32_t kWholeState = 0x19;
// The same effect on the same character, or a whole state: the older one is of no use beside the newer.
inline bool told_anew(uint32_t id, const std::vector<uint8_t>& older, const std::vector<uint8_t>& newer) {
    return effect_of(id, older) == effect_of(id, newer) && (id != 0x24 || std::memcmp(older.data(), newer.data(), 8) == 0);
}

// A packet that was kept, and is not given to the game any more. `age`: ms that it was kept. me(handle): this is
// our own player; ours(handle): our game decides their health and death (509950: the owner of the block, not who runs them).
template <class Me, class Ours>
bool skips(uint32_t id, const uint8_t* data, uint32_t size, uint64_t age, Me me, Ours ours) {
    // Throws and critical hits: kinds 0 to 2 (4EF2FD). The others are riders, and who has mounted must be seen on their horse.
    if (id == 0x12) return age > kQuick && size > 0x38 && data[0x38] <= 2;
    // A blow by somebody who does not run the victim comes to all (F); by who runs it, to the owner alone (15; 445650).
    if (id == 0x0F && size >= 0x130) return me(data + 0x128) || (age > kLate && !ours(data + 0x128));
    if (id == 0x15 && size >= 8) return me(data);
    return false;
}

class Store {
public:
    static constexpr uint32_t kNumbers = 0x7C;  // the game's packet numbers are below this, the library's own above
    static constexpr uint32_t kPiece = 0x100;   // bytes, as the library counts
    static constexpr uint32_t kMost = 60000;    // pieces for one player. 25 a second when they only run: ten minutes, four times

    struct Looked {
        uint32_t used = 0;             // pieces that lay in the library
        uint32_t lost = 0;             // of the dropped ones: there was no room for them (kMost)
        std::vector<uint8_t> dropped;  // their numbers. For WorldOrder, whose lock may not be taken under ours
    };
    // Once a frame, for one player. Under the library's lock on their rows. `stands`: the game does not read everything now.
    // `loads`: only_now's. `room`: pieces in the library's store. `now`: ms.
    // rows.first(id): something that names the oldest unread packet of this number, 0: there is none. rows.pieces(id): how many
    // pieces they fill. rows.take(id, &bytes): takes the oldest out; false: it could not.
    // rows.stacks(effect): each one that is given counts.
    template <class Rows>
    Looked look(uintptr_t way, uint64_t from, bool stands, bool loads, uint32_t room, uint64_t now, Rows&& rows) {
        std::lock_guard<std::mutex> lock(mutex_);
        Player& p = player(way, from);
        Looked done;
        for (uint32_t id = 1; id < kNumbers; ++id) {
            const uintptr_t first = rows.first(id);
            if (first) done.used += rows.pieces(id);
            p.lies[id] = first && first == p.seen[id];
            p.seen[id] = first;
        }
        // (In play too, should ever a third of it lie there: the game does not read then, whatever the reason.)
        if (stands || done.used > room / 3) {
            for (uint32_t id = 1; id < kNumbers; ++id) {
                std::vector<uint8_t> bytes;
                while (p.lies[id] && rows.first(id) && rows.take(id, &bytes)) {
                    if (grows_old(id)) {
                        done.dropped.push_back(static_cast<uint8_t>(id));
                        continue;
                    }
                    if (const int effect = effect_of(id, bytes); id == kWholeState || (effect >= 0 && !rows.stacks(effect))) forget(p, id, bytes, &done);
                    put(p, id, now, std::move(bytes));
                    bytes.clear();
                }
                if (p.lies[id]) p.seen[id] = rows.first(id);
            }
        }
        // A load that begins behind a scene brings anew what waits from the scene.
        const bool fresh = loads && !p.loads;
        p.loads = loads;
        for (uint32_t id = 1; id < kNumbers; ++id) {
            for (Row& row = p.rows[id]; !row.packets.empty();) {
                if (!only_now(id, loads) || (!fresh && now - row.packets.front().at <= late_after(id))) break;
                drop(p, id, row.packets.size() - 1, &done);
            }
        }
        while (p.pieces > kMost) {  // the oldest of what there is most of
            uint32_t most = 0;
            for (uint32_t id = 1; id < kNumbers; ++id) {
                if (p.rows[id].pieces > p.rows[most].pieces) most = id;
            }
            drop(p, most, p.rows[most].packets.size() - 1, &done);
            ++done.lost;
        }
        return done;
    }
    // Pieces kept for one player.
    uint32_t pieces(uintptr_t way) const {
        std::lock_guard<std::mutex> lock(mutex_);
        const Player* p = find(way);
        return p ? p->pieces : 0;
    }
    // How many of this number are here. They stand before all that lies in the library.
    uint32_t count(uintptr_t way, uint32_t id) const {
        if (!size() || id >= kNumbers) return 0;
        std::lock_guard<std::mutex> lock(mutex_);
        const Player* p = find(way);
        return p ? static_cast<uint32_t>(p->rows[id].packets.size()) : 0;
    }
    bool has(uint32_t id) const {  // from anybody
        if (!size() || id >= kNumbers) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return std::any_of(players_.begin(), players_.end(), [id](const auto& p) { return !p->rows[id].packets.empty(); });
    }
    // The game reads one. True: it was here, and `size` is what the library would have said (0: no room, and it is lost).
    // `age`: ms that it has been here.
    bool next(uintptr_t way, uint64_t from, uint32_t id, uint64_t now, void* buffer, uint32_t room, uint32_t* size, uint64_t* age) {
        if (!this->size() || id >= kNumbers) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        Player* p = find(way);
        if (!p || p->from != from || p->rows[id].packets.empty()) return false;
        *age = now - p->rows[id].packets.front().at;
        const std::vector<uint8_t> bytes = out(*p, id);
        const bool fits = buffer && bytes.size() <= room;
        if (fits) std::memcpy(buffer, bytes.data(), bytes.size());
        *size = fits ? static_cast<uint32_t>(bytes.size()) : 0;
        return true;
    }
    // Whoever has left takes theirs along, as the library's go. used(way, from): this player is still there, on this way.
    template <class Used>
    void only(Used used) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (size_t i = 0; i < players_.size();) {
            if (used(players_[i]->way, players_[i]->from)) {
                ++i;
                continue;
            }
            clear(*players_[i]);
            players_.erase(players_.begin() + static_cast<ptrdiff_t>(i));
        }
    }
    size_t size() const { return size_.load(std::memory_order_relaxed); }  // packets, of all players

private:
    struct Packet {
        uint64_t at;  // ms, when it was taken out: a frame after it came
        std::vector<uint8_t> bytes;
    };
    struct Row {
        std::deque<Packet> packets;
        uint32_t pieces = 0;
    };
    struct Player {
        uintptr_t way = 0;
        uint64_t from = 0;
        bool loads = false;
        uint32_t pieces = 0;
        Row rows[kNumbers];
        uintptr_t seen[kNumbers] = {};  // the oldest unread one in the library, a frame ago
        bool lies[kNumbers] = {};       // it is still that one: nobody reads them now
    };
    static uint32_t pieces_of(const std::vector<uint8_t>& bytes) { return (static_cast<uint32_t>(bytes.size()) + kPiece - 1) / kPiece; }
    Player* find(uintptr_t way) const {
        for (const auto& p : players_) {
            if (p->way == way) return p.get();
        }
        return nullptr;
    }
    Player& player(uintptr_t way, uint64_t from) {
        Player* p = find(way);
        if (p && p->from == from) return *p;
        if (!p) {
            players_.push_back(std::make_unique<Player>());
            p = players_.back().get();
        } else {
            clear(*p);
            *p = {};
        }
        p->way = way;
        p->from = from;
        return *p;
    }
    void put(Player& p, uint32_t id, uint64_t now, std::vector<uint8_t>&& bytes) {
        const uint32_t n = pieces_of(bytes);
        p.rows[id].packets.push_back({now, std::move(bytes)});
        p.rows[id].pieces += n;
        p.pieces += n;
        size_.fetch_add(1, std::memory_order_relaxed);
    }
    std::vector<uint8_t> out(Player& p, uint32_t id) {
        std::vector<uint8_t> bytes = std::move(p.rows[id].packets.front().bytes);
        const uint32_t n = pieces_of(bytes);
        p.rows[id].packets.pop_front();
        p.rows[id].pieces -= n;
        p.pieces -= n;
        size_.fetch_sub(1, std::memory_order_relaxed);
        return bytes;
    }
    void forget(Player& p, uint32_t id, const std::vector<uint8_t>& newer, Looked* done) {  // what is told anew: one at most
        Row& row = p.rows[id];
        const auto same = std::find_if(row.packets.begin(), row.packets.end(), [&](const Packet& k) { return told_anew(id, k.bytes, newer); });
        if (same == row.packets.end()) return;
        const uint32_t n = pieces_of(same->bytes);
        row.packets.erase(same);
        row.pieces -= n;
        p.pieces -= n;
        size_.fetch_sub(1, std::memory_order_relaxed);
        done->dropped.push_back(static_cast<uint8_t>(id));
    }
    void drop(Player& p, uint32_t id, size_t until, Looked* done) {  // the oldest, until so many are left
        while (p.rows[id].packets.size() > until) {
            out(p, id);
            done->dropped.push_back(static_cast<uint8_t>(id));
        }
    }
    void clear(Player& p) {
        for (Row& r : p.rows) {
            size_.fetch_sub(r.packets.size(), std::memory_order_relaxed);
            r = {};
        }
        p.pieces = 0;
    }
    mutable std::mutex mutex_;  // under the library's lock or WorldOrder's, and nothing under it
    std::vector<std::unique_ptr<Player>> players_;
    std::atomic<size_t> size_{0};
};

}  // namespace coop::unread
