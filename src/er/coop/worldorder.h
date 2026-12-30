// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: of which world does a packet speak, the one before a rest or the one after it (rests.cpp)? Without the game, so
// that the offline test (tests/er_blocks_test.h) runs this very code.
//
// Every game does a rest for itself, and never two at the same moment: one of them loads for twenty seconds, or is in a fight
// at a sign, while another one has rested and kills. A game that has put its world back sends a marker with the number of that
// reset, in one row with its other packets. But the game that gets them sorts them into one queue for each packet number, and
// there it can no longer be seen which stood before the marker and which behind it.
//
// So it is noted when the marker arrives, also in a load: how many packets of each number lie unread before it (WorldOrder).
// Then each packet can be told apart when it is read:
//  - It is of an older world than ours: dropped.
//  - It is of the world to come, which our own game has still to make: what is told once and never again (a death, a broken
//    object) would be wiped by our reset, and the enemy that a friend has killed would stand again, for us alone. So it is
//    kept (Kept) and given to our game when the reset is done. So is what is told of the shared world while we are in the world
//    of a fight at a sign: our game has put its dead away for that time.
//  - Nobody knows yet of which world it is, for somebody has only just come: kept too, until their first word is here.
// Kept by us, and not left unread: the library has one store for all that waits from one player, and closes the connection when
// that is used up (2042DF0; unreadstore.h).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace coop::rests {

// The packets about the world, by their numbers in the game.
constexpr uint8_t kDeadEnemies = 0x45, kEnemyHealth = 0x70, kHitObject = 0x4B, kObjects = 0x4C;
constexpr uint8_t kBlockAnswer = 0x43, kEnemyPlaces = 0x37, kEnemyEffects = 0x5E;
constexpr uint8_t kFlagsUntilRest = 0x22;  // a block's owner -> the host
constexpr uint8_t kOneFlag = 0x1A;         // a script has set it, for everybody. Of the world are those that a rest clears
constexpr uint8_t kHit = 0x0F, kHitNumbers = 0x15, kHitEffect = 0x57;  // for enemies and players: the target decides
constexpr uint8_t kOrdered[] = {kDeadEnemies, kEnemyHealth, kHitObject, kObjects,    kBlockAnswer, kEnemyPlaces,
                                kEnemyEffects, kFlagsUntilRest, kHit,   kHitNumbers, kHitEffect,   kOneFlag};
constexpr bool of_an_answer(uint32_t id) { return id == kBlockAnswer || id == kEnemyPlaces || id == kEnemyEffects; }
// Told when it happens, to everybody, and not again.
constexpr bool told_once(uint32_t id) {
    return id == kDeadEnemies || id == kHitObject || id == kObjects || id == kFlagsUntilRest || id == kOneFlag;
}

// What the game tells all the time about the enemies it runs, and the shots of everybody: where they go (4), what they do (46, 47),
// who would run them (2), what is left out (3), all of it for a newcomer (16, 17, 3A), and the shots (3B, 3E to 41). Read by the
// game from everybody, whatever world they are in. (The players' own packets are others: 1, 18, 19.)
constexpr bool of_the_moment(uint32_t id) {
    switch (id) {
        case 0x02: case 0x03: case 0x04: case 0x16: case 0x17: case 0x3A: case 0x3B: case 0x3E: case 0x3F: case 0x40: case 0x41:
        case 0x46: case 0x47: return true;
        default: return false;
    }
}

// Where a packet stands among its sender's markers: the last one that it comes after, and the first one that it comes before.
struct Place {
    uint32_t after = 0, before = 0;  // 0: none
    bool outside = false;            // it was told before its sender came to us, into the world of a fight at a sign
};

class WorldOrder {
public:
    // A marker has come into the queues `way` (one player's; on whatever thread). waiting(id): how many packets of that number
    // lie unread in them. `flags`: it stands for the flags alone. Theirs begin anew in the middle of a reset, and the scripts
    // set new ones in the same frame: some frames before the marker that says "done", which then says nothing of them.
    template <class Waiting>
    void marker(uintptr_t way, uint32_t number, bool flags, Waiting waiting) {
        std::lock_guard<std::mutex> lock(mutex_);
        Way& w = ways_[way];
        if (!flags) w.last = (std::max)(w.last, number);
        for (size_t k = 0; k < std::size(kOrdered); ++k) {
            const bool of_flags = kOrdered[k] == kOneFlag;
            if (of_flags ? number <= w.flags : flags) continue;
            if (of_flags) w.flags = number;
            w.queues[k].markers.push_back({waiting(kOrdered[k]), number});
        }
    }
    // This player stands beside us in the world of a fight at a sign now: whatever of theirs lies unread here was told outside.
    template <class Waiting>
    void come(uintptr_t way, Waiting waiting) {
        std::lock_guard<std::mutex> lock(mutex_);
        Way& w = ways_[way];
        for (size_t k = 0; k < std::size(kOrdered); ++k) w.queues[k].outside = waiting(kOrdered[k]);
    }
    // The next unread packet of this number.
    Place next(uintptr_t way, uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        Queue* q = queue(way, id);
        if (!q) return {};
        while (!q->markers.empty() && !q->markers.front().waiting) {
            q->after = (std::max)(q->after, q->markers.front().number);
            q->markers.erase(q->markers.begin());
        }
        return {q->after, q->markers.empty() ? 0 : q->markers.front().number, q->outside != 0};
    }
    void read(uintptr_t way, uint32_t id) {  // ... has been taken out
        std::lock_guard<std::mutex> lock(mutex_);
        if (Queue* q = queue(way, id)) {
            for (Marker& m : q->markers) m.waiting -= m.waiting != 0;
            q->outside -= q->outside != 0;
        }
    }
    uint32_t last(uintptr_t way) {  // the last marker that has come, whatever is still unread before it
        std::lock_guard<std::mutex> lock(mutex_);
        const auto w = ways_.find(way);
        return w == ways_.end() ? 0 : w->second.last;
    }
    template <class Used>
    void only(Used used) {  // forget the queues of those who have left
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto w = ways_.begin(); w != ways_.end();) w = used(w->first) ? std::next(w) : ways_.erase(w);
    }

private:
    struct Marker {
        uint32_t waiting, number;
    };
    struct Queue {
        std::vector<Marker> markers;
        uint32_t after = 0, outside = 0;
    };
    struct Way {
        Queue queues[std::size(kOrdered)];
        uint32_t last = 0, flags = 0;  // the last marker; the last that has counted for the flags
    };
    Queue* queue(uintptr_t way, uint32_t id) {
        const auto w = ways_.find(way);
        const auto k = std::find(std::begin(kOrdered), std::end(kOrdered), id);
        return w == ways_.end() || k == std::end(kOrdered) ? nullptr : &w->second.queues[k - std::begin(kOrdered)];
    }
    std::mutex mutex_;
    std::map<uintptr_t, Way> ways_;
};

enum class Take : uint8_t {
    Now,
    Old,    // of a world that is over here
    Later,  // of a world that is still to come here, or nobody knows yet of which
};

// Which reset every player's game has done, and who is out of the shared world: what decides about a packet of theirs. The team
// fills it in (teamlogic.cpp), each tick.
struct Worlds {
    struct One {
        uint64_t id = 0;
        bool known = false;     // their first word has come
        uint32_t first = 0;     // ... and said that this reset is done there
        uint32_t said = 0;      // ... and their last one said this
        bool no_marker = false; // the marker that belongs to it is long overdue: their word is enough
        bool apart = false;     // they do not stand in the fight at a sign that we are in (yet), or are in one, and we are not
        bool silent = false;    // it is long that we are together, and the first word is still missing: no use to wait
        bool loads = false;     // they load, by their last word, or none has come
        bool elsewhere = false; // one of us is in the world of a fight at a sign right now, and the other one is not
    };
    bool active = false;
    bool uncounted = false;        // we have come, and the host's first word with the count of the resets is still under way
    bool loading = false;
    uint32_t begun = 0, done = 0;  // our own last reset
    bool away = false;             // we are in the world of a fight at a sign
    std::vector<One> others;

    static uint32_t world_of(const One& p, Place place) {
        const uint32_t world = (std::max)(p.first, place.after);
        return place.before ? (std::min)(world, place.before - 1) : world;
    }
    const One* find(uint64_t id) const {
        const auto p = std::find_if(others.begin(), others.end(), [&](const One& o) { return o.id == id; });
        return p == others.end() ? nullptr : &*p;
    }
    // We load, and so do they: neither of us puts the world back before that is over.
    bool both_load(uint64_t id) const {
        const One* p = find(id);
        return active && loading && p && p->loads;
    }
    Take judge(uint64_t from, uint32_t id, Place place) const {
        const One* p = find(from);
        if (!active || !p) return Take::Now;
        if (uncounted || !p->known) {
            // (The answers about our blocks can come before the first word: nobody would tell us their dead again.)
            if (told_once(id) || id == kBlockAnswer) return p->silent ? Take::Now : Take::Later;
            return uncounted && loading && of_an_answer(id) ? Take::Now : Take::Old;
        }
        const uint32_t world = world_of(*p, place);
        if (world < begun) return place.before || p->said < begun || !p->no_marker ? Take::Old : Take::Now;
        return world > done && told_once(id) ? Take::Later : Take::Now;
    }
    // What is told in the shared world while we are in the one of a fight at a sign: out there our game has put its dead away,
    // and it takes them back as they were. Also what a friend has told right before they followed us, and we read in there.
    // (Not a flag: the scripts in there run and tell theirs before their game says that it stands in there.)
    bool outside(uint64_t from, uint32_t id, Place place) const {
        const One* p = find(from);
        return active && away && p && (p->apart || place.outside) && told_once(id) && id != kOneFlag;
    }
    // What one tells about their enemies and things who is in another world than we are: nothing of it is here, though it may have
    // the same name. Dropped, but for what `outside` keeps for our way back. Not a flag, see there; and the answer about a
    // block (43) is only given to somebody who has asked its owner, who is in the asker's world (blockworlds.h).
    bool other_world(uint64_t from, uint32_t id) const {
        const One* p = find(from);
        return active && p && p->elsewhere && id != kOneFlag && id != kBlockAnswer && !(away && told_once(id));
    }
    // They have just come to us in there (WorldOrder::come). `before`: how it was until now.
    bool comes(uint64_t id, const Worlds& before) const {
        const One *p = find(id), *was = before.find(id);
        return active && away && p && was && was->apart && !p->apart;
    }
};

// The packets that wait for our own reset, or for our way back from a sign, in their order.
class Kept {
public:
    // The game asks for the next packet `id` of this player: its size, 0 when there is none for it now.
    // read(buffer, &place): the next one out of the game's own queue. about(buffer, size): it is about the shared world.
    // old(size): one of an older world is dropped, or changed: its new size, 0 for none.
    // `guard` is for this and for `worlds`. It is never held while one of the three runs: they go into the game's code, and
    // whatever lock that takes, somebody may hold it and wait for ours.
    template <class Mutex, class Read, class About, class Old>
    int next(Mutex& guard, const Worlds& worlds, uint64_t from, uint32_t id, void* buffer, int room, Read read, About about, Old old) {
        for (;;) {
            int size = 0;
            Take take = Take::Later;
            {
                std::lock_guard<Mutex> lock(guard);
                take = ready(worlds, from, id, buffer, room, &size);
            }
            if (take == Take::Later) break;
            if (take == Take::Old && size > 0) size = old(size);
            if (size > 0) return size;
        }
        for (;;) {
            Place place;
            int size = read(buffer, &place);
            if (size <= 0 || !about(buffer, size)) return size;
            Take take = Take::Later;
            {
                std::lock_guard<Mutex> lock(guard);
                if (worlds.other_world(from, id)) continue;
                take = worlds.judge(from, id, place);
                const bool outside = worlds.outside(from, id, place);
                // (one of theirs waits still: so do all that come after it. But what waits for our way back from a sign does
                // not hold back what they tell beside us in there: that is of another world)
                if (take == Take::Now && (outside || waits(from, id, worlds.away))) take = Take::Later;
                if (take == Take::Later) {
                    const uint8_t* bytes = static_cast<const uint8_t*>(buffer);
                    packets_.push_back({from, id, place, outside, {bytes, bytes + size}});
                }
            }
            if (take == Take::Later) continue;
            if (take == Take::Old) size = old(size);
            if (size > 0) return size;
        }
    }
    // Somebody has left. Whoever they have killed is dead all the same: what they told is given to the game with the next
    // packets of anybody's. `was`: what we knew of them.
    void left(uint64_t from, const Worlds::One* was) {
        packets_.erase(std::remove_if(packets_.begin(), packets_.end(), [&](const Packet& p) {
            return p.from == from && !(was && was->known && told_once(p.id));
        }), packets_.end());
        for (Packet& p : packets_) {
            if (p.from != from) continue;
            p.from = 0;
            p.place = {Worlds::world_of(*was, p.place), 0};
        }
    }
    void clear() {
        packets_.clear();
        away_ = false;
    }
    size_t size() const { return packets_.size(); }

private:
    struct Packet {
        uint64_t from;  // 0: somebody who has left; the place then says which world it is of
        uint32_t id;
        Place place;
        bool outside;
        std::vector<uint8_t> bytes;
    };
    bool waits(uint64_t from, uint32_t id, bool away) const {
        return std::any_of(packets_.begin(), packets_.end(), [&](const Packet& p) {
            return p.from == from && p.id == id && !(away && p.outside);
        });
    }
    // The first of the packets here that need not wait any more goes into the buffer. Later: there is none.
    Take ready(const Worlds& worlds, uint64_t from, uint32_t id, void* buffer, int room, int* size) {
        if (worlds.away && !away_) {  // (what has waited on our way in to the sign is of the shared world as well)
            for (Packet& p : packets_) p.outside = true;
        }
        away_ = worlds.away;
        bool behind = false;  // one of theirs waits still
        for (size_t i = 0; i < packets_.size(); ++i) {
            const Packet& p = packets_[i];
            Take take = Take::Later;
            if (p.id != id || (p.from && (p.from != from || behind))) {
            } else if (worlds.loading && told_once(id)) {  // (nor does the game read these in a load)
            } else if (p.outside && worlds.away) {
            } else if (p.from) {
                take = worlds.judge(from, id, p.place);
            } else if (worlds.active && p.place.after < worlds.begun) {
                take = Take::Old;
            } else if (!worlds.uncounted && p.place.after <= worlds.done) {
                take = Take::Now;
            }
            if (take == Take::Later) {
                behind = behind || (p.id == id && p.from == from && !(worlds.away && p.outside));
                continue;
            }
            const int bytes = static_cast<int>(p.bytes.size());
            if (bytes <= room) std::memcpy(buffer, p.bytes.data(), p.bytes.size());
            *size = bytes <= room ? bytes : 0;
            packets_.erase(packets_.begin() + static_cast<ptrdiff_t>(i));
            return take;
        }
        return Take::Later;
    }

    std::vector<Packet> packets_;
    bool away_ = false;
};

}  // namespace coop::rests
