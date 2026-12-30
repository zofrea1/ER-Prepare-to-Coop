// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the book of spirit ashes in a session (spirits.cpp). `Mine` has what the others must know of our own spirits,
// `Copies` what the others have told us of theirs: which copies are to stand in our world, and when one has to go. The
// one rule of `Copies`: no copy without its owner. An owner's word, its leaving, its crash, its load and its absence from
// this world all end its copies.
//
// Players travel alone, so an owner is often far away, where our world has nothing loaded. The game would put a copy for
// such a place beside the session's host. So a copy stands only while its owner's block is loaded here, waits without
// end while it is not, and is made from what the owner says at that moment, not from an old word.
//
// No game code and no game memory here: tests/er_spirit_test.cpp runs this file alone. The caller holds the lock.

#include "roomlogic.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace coop::spiritbook {

constexpr int kPlayers = players::kMaxPlayers, kSlotsEach = 10, kFirstSlot = 20;  // slots 20 to 659, ten for each player
constexpr int kGames = players::kGamePlayers;                                     // ... the game's own: to 79, for six
static_assert(kFirstSlot + kPlayers * kSlotsEach == players::kSpiritsEnd);
constexpr int kNoGroup = -1;

// The game's own record of a spirit (packet 4E).
#pragma pack(push, 1)
struct Record {
    uint8_t flags;  // bit 0: hidden until it has appeared
    uint8_t pad[3];
    uint32_t block;    // where it appears ...
    uint64_t handle;   // [ChrIns+8]: the character set and the slot in it
    uint64_t owner;    // Steam id
    uint32_t entity;   // -1
    float pos[3];      // ... the place in the block
    float angle;
    int32_t npc, think, init;  // NpcParam, NpcThinkParam, CharaInitParam
    int32_t spirit;    // BuddyParam's row
    int32_t level;     // of the ash: 0 to 10
    int32_t monument;  // BuddyStoneParam's row
    uint32_t pad2;
};
#pragma pack(pop)
static_assert(sizeof(Record) == 0x48);

inline int first_slot(int group) { return kFirstSlot + group * kSlotsEach; }
inline bool slot_in_group(int slot, int group) {
    return group >= 0 && group < kPlayers && slot >= first_slot(group) && slot < first_slot(group) + kSlotsEach;
}

// Is a spirit with this owner ours? One without an owner was called when we had no session (see Mine::name).
inline bool is_own(uint64_t owner, uint64_t self) { return !owner || owner == self; }

// Who has which ten slots. The host gives them out: itself 0, a guest the lowest free number, for as long as it is in the
// session. (The game takes its session's player number, which only ever counts up: after five joins nobody could call a
// spirit any more.)
class Groups {
public:
    void clear() { of_.clear(); }
    // `most`: how many of them the game has.
    int give(uint64_t id, int most = kGames) {
        const auto at = of_.find(id);
        if (at != of_.end()) return at->second;
        for (int g = 1; g < most; ++g) {
            const bool used = std::any_of(of_.begin(), of_.end(), [g](const auto& e) { return e.second == g; });
            if (!used) return of_[id] = g;
        }
        return kNoGroup;
    }
    void set(uint64_t id, int group) {
        if (id && group >= 0 && group < kPlayers) of_[id] = group;
    }
    void drop(uint64_t id) { of_.erase(id); }
    int of(uint64_t id) const {
        const auto at = of_.find(id);
        return at == of_.end() ? kNoGroup : at->second;
    }
    const std::map<uint64_t, int>& all() const { return of_; }
    int last() const {
        int most = 0;
        for (const auto& e : of_) most = std::max(most, e.second);
        return most;
    }

private:
    std::map<uint64_t, int> of_;
};

// Our own living spirits.
class Mine {
public:
    void made(const Record& r) {
        gone(r.handle);
        list_.push_back(r);
    }
    bool gone(uint64_t handle) {
        const auto at = std::find_if(list_.begin(), list_.end(), [handle](const Record& r) { return r.handle == handle; });
        if (at == list_.end()) return false;
        list_.erase(at);
        return true;
    }
    void clear() { list_.clear(); }
    const std::vector<Record>& list() const { return list_; }

    // The game writes our id into a spirit when it makes one, and without a session our id is 0 to it. In a session it takes
    // such a spirit for somebody else's, and nobody decides its health. So it gets our id (`self`) as soon as the game knows
    // that. `owner_of(handle, &owner)`: false when no spirit stands under it.
    template <class OwnerOf, class SetOwner>
    int name(uint64_t self, OwnerOf owner_of, SetOwner set_owner) const {
        int named = 0;
        for (const Record& r : list_) {
            uint64_t owner = 0;
            if (!self || !owner_of(r.handle, &owner) || owner) continue;
            set_owner(r.handle, self);
            ++named;
        }
        return named;
    }
    // Those that are gone without a word leave the book: their handles.
    template <class OwnerOf>
    std::vector<uint64_t> look(uint64_t self, OwnerOf owner_of) {
        std::vector<uint64_t> out;
        for (const Record& r : list_) {
            uint64_t owner = 0;
            if (!owner_of(r.handle, &owner) || !is_own(owner, self)) out.push_back(r.handle);
        }
        for (const uint64_t handle : out) gone(handle);
        return out;
    }
    // What the others are told: in our name, also for one that was called before the session.
    std::vector<Record> tell(uint64_t self) const {
        std::vector<Record> out = list_;
        for (Record& r : out) r.owner = self;
        return out;
    }

private:
    std::vector<Record> list_;
};

// What `Copies` needs of the game.
class World {
public:
    virtual ~World() = default;
    virtual int slot(uint64_t handle) = 0;           // its slot, -1: not a handle of the spirits' set
    virtual bool row_matches(const Record& r) = 0;   // the game's data has this spirit, with these numbers
    virtual bool exists(uint64_t handle) = 0;        // a character stands in our world under it
    virtual bool player_here(uint64_t id) = 0;       // the player's character is in our world
    virtual uint32_t block_of(uint64_t id) = 0;      // the block the player stands in, -1: none (a load)
    virtual bool block_here(uint32_t block) = 0;     // it is loaded in our world
    virtual void ask(uint64_t owner) = 0;            // have the owner tell its spirits again
    virtual bool make(const Record& r) = 0;
    virtual void remove(uint64_t handle) = 0;
    virtual void log(const std::string& line) = 0;
    virtual std::string name(uint64_t id) = 0;       // for the log
};

class Copies {
public:
    static constexpr double kRetry = 1.0;    // seconds between two attempts to make one
    static constexpr int kAttempts = 10;     // with everything there that it needs
    static constexpr double kStood = 5.0;    // a copy that stood this long was made well: the attempts count from 0 again
    static constexpr double kAbsent = 3.0;   // an owner not here, or in a block not loaded here, for this long: they go
    static constexpr double kFresh = 2.5;    // so long the owner's word about the place holds
    static constexpr double kAskEvery = 2.0;

    explicit Copies(World* w) : w_(w) {}

    // The owner's word: a spirit of its own. `group`: the owner's ten slots. False: refused, and said why.
    bool told(uint64_t from, int group, const Record& r, double now) {
        const char* why = nullptr;
        const int slot = w_->slot(r.handle);
        if (r.owner != from) why = "it belongs to somebody else";
        else if (!slot_in_group(slot, group)) why = "its slot is not one of that player's ten";
        else if (r.level < -1 || r.level > 10) why = "its level is none of the game's";
        else if (r.entity != 0xFFFFFFFF) why = "it claims to be a character of the map";
        else if (!sound(r)) why = "its place is no place";
        else if (!w_->row_matches(r)) why = "the game's data has no such spirit";
        if (why) {
            refuse(from, slot, why);
            return false;
        }
        for (Copy& c : list_) {
            if (c.record.handle != r.handle) continue;
            if (!c.made) c.record = r, c.told = now;  // told again: where it is now
            return true;
        }
        // Its owner's words come in order: whatever was in this slot before is gone there.
        for (size_t i = 0; i < list_.size();) {
            if (list_[i].slot == slot) end(i, "its slot has a new spirit");
            else ++i;
        }
        Copy c;
        c.record = r;
        c.slot = slot;
        c.told = now;
        list_.push_back(c);
        return true;
    }
    void gone(uint64_t from, uint64_t handle) {
        for (size_t i = 0; i < list_.size(); ++i) {
            if (list_[i].record.handle != handle) continue;
            if (list_[i].record.owner != from) return refuse(from, list_[i].slot, "it tells of another player's spirit");
            return end(i, "it is gone in its owner's game");
        }
    }
    // The owner has none (it loads, goes home, travels), or is no longer in the session.
    void none(uint64_t owner, const char* why) {
        for (size_t i = 0; i < list_.size();) {
            if (list_[i].record.owner == owner) end(i, why);
            else ++i;
        }
    }
    void end_all(const char* why) {
        while (!list_.empty()) end(list_.size() - 1, why);
    }
    // Our own world was made again: nothing of the old one stands. What the others told us in the meantime holds.
    void world_new() {
        doomed_.clear();
        for (Copy& c : list_) {
            c.made = false;
            c.attempts = 0;
            c.next = 0;
            c.absent = -1;
            c.told = kLongAgo;
        }
    }

    // In the game's own step, while our world stands.
    void step(double now) {
        for (const uint64_t handle : doomed_) {
            if (w_->exists(handle)) w_->remove(handle);
        }
        doomed_.clear();
        std::vector<uint64_t> ask;
        for (Copy& c : list_) {
            const uint64_t owner = c.record.owner;
            const bool with_us = w_->player_here(owner), here = with_us && w_->block_here(w_->block_of(owner));
            if (here) c.absent = -1;
            else if (c.absent < 0) c.absent = now;
            if (c.made && !w_->exists(c.record.handle)) {
                say(c, "was taken out by the game");
                c.made = false;
                c.next = now + kRetry;
            }
            if (c.made) {
                if (now - c.stands_since >= kStood) c.attempts = 0;
                if (!here && now - c.absent >= kAbsent) {
                    w_->remove(c.record.handle);
                    say(c, with_us ? "removed: its owner is where nothing is loaded here; it comes back with the place"
                                   : "removed: its owner is not in this world");
                    c.made = false;
                    c.waits = true;
                }
                continue;
            }
            if (!here) {
                if (!c.waits && with_us) say(c, "waits: its owner is where nothing is loaded here");
                c.waits = true;
                c.attempts = 0;  // nothing is wrong with it
                continue;
            }
            c.waits = false;
            if (now < c.next || c.attempts >= kAttempts) continue;
            if (now - c.told > kFresh || !w_->block_here(c.record.block)) {
                // An old word, or its owner has just crossed into a block that is loaded here.
                if (now < c.asked + kAskEvery) continue;
                c.asked = now;
                if (std::find(ask.begin(), ask.end(), owner) == ask.end()) ask.push_back(owner);
                continue;
            }
            if (w_->exists(c.record.handle)) w_->remove(c.record.handle);  // (a left-over under the same number)
            ++c.attempts;
            c.next = now + kRetry;
            c.made = w_->make(c.record) && w_->exists(c.record.handle);
            c.stands_since = now;
            if (c.made) say(c, "stands here");
            else if (c.attempts == 1) say(c, "could not be made yet");
            else if (c.attempts == kAttempts) say(c, "the game does not make it: left alone until its owner is away or somebody loads");
        }
        for (const uint64_t owner : ask) w_->ask(owner);
    }

    // For a look at the slots: whether a character of another player's under this number has a right to stand here.
    bool knows(uint64_t handle) const {
        return std::any_of(list_.begin(), list_.end(),
                           [handle](const Copy& c) { return c.made && c.record.handle == handle; });
    }
    int told_count() const { return static_cast<int>(list_.size()); }
    int made_count() const {
        return static_cast<int>(std::count_if(list_.begin(), list_.end(), [](const Copy& c) { return c.made; }));
    }
    int refused() const { return refused_; }

private:
    static constexpr double kLongAgo = -1000000.0;
    struct Copy {
        Record record{};
        int slot = -1;
        bool made = false;
        bool waits = false;  // for its owner's block
        int attempts = 0;
        double next = 0;
        double absent = -1;  // since when its owner is not here, or in a block that is not loaded here
        double told = 0;     // the owner's last word
        double asked = kLongAgo;
        double stands_since = 0;
    };
    static bool sound(const Record& r) {
        if (r.block == 0xFFFFFFFF) return false;
        for (const float v : {r.pos[0], r.pos[1], r.pos[2], r.angle}) {
            if (!(v > -100000.0f && v < 100000.0f)) return false;  // (a NaN too)
        }
        return true;
    }
    void end(size_t i, const char* why) {
        const Copy c = list_[i];
        list_.erase(list_.begin() + static_cast<std::ptrdiff_t>(i));
        if (c.made) doomed_.push_back(c.record.handle);
        say(c, (std::string(c.made ? "removed: " : "forgotten before it stood here: ") + why).c_str());
    }
    void say(const Copy& c, const char* what) {
        char text[200];
        std::snprintf(text, sizeof(text), "%s's spirit %d (slot %d): %s", w_->name(c.record.owner).c_str(), c.record.spirit,
                      c.slot, what);
        w_->log(text);
    }
    void refuse(uint64_t from, int slot, const char* why) {
        if (++refused_ > 20) return;
        char text[200];
        std::snprintf(text, sizeof(text), "a spirit of %s (slot %d) is refused: %s", w_->name(from).c_str(), slot, why);
        w_->log(text);
    }

    World* w_;
    std::vector<Copy> list_;
    std::vector<uint64_t> doomed_;  // to be taken out in the next step
    int refused_ = 0;
};

}  // namespace coop::spiritbook
