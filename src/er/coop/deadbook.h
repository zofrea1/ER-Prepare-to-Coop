// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the host's own book of the shared world's dead. What a team has killed stays dead until someone rests, wherever
// everybody goes meanwhile.
//
// The game's memory of the blocks that are not loaded (ChrNonActiveBlockManager) is one player's, and forgets with that
// player's way. Read in 2.7.2.0:
//   - A death that a friend tells of (packet 45) is written down only when its block is "kept" (50B369 -> 61F710): in the open
//     world at most one tile beyond the loaded ones. The host at the Roundtable Hold or three tiles away throws it away.
//   - Whenever a tile comes or goes, all blocks are forgotten that are not kept (6362C0 -> 515150).
//   - It has room for 32 blocks, those without a dead one too, and the oldest goes first (515990).
//   - A load switches it off and empties it (515140); it is on again before the first block comes (50BEC0).
// Nobody else remembers either: whoever loads a block that nobody has is told by the host. So a camp that a guest had cleared
// and left stood again for whoever came next, the guest too, unless the host was near (played on 27 December 2026: 3 of 3 with
// the host far away, 0 of 1 with the host one tile beside).
//
// So the host's game keeps a list of its own.
//   in:  every death of the session, once: told by packet 45, or seen here (killpay.cpp knows both);
//   out: a block that is loaded here (517DCE), and the answer to whoever loads one that we have not (CA4B10), each together
//        with what the game's memory says.
// It ends as the game's memory does: with a rest or time passed at a grace, with a load that takes nothing along (a world that
// starts over), and as soon as nobody else is in the session. Then the game's own rule is all there is. While the host is in a
// person's world, it lies there untouched.
//
// What does not belong in it. After a rest the game's memory is empty, and whoever is to stay dead all the same is laid down or
// put away by a script and its flag. So those need no book, and without it nothing can go wrong with them:
//   - Bosses, the night's riders among them, and whom a script kills: packet 45 says 0 runes for both (killpay.cpp). They are
//     noted, not told of.
//   - Who has fallen in a boss fight that was lost, or that everybody has run out of, the second chief as well as the helpers: they
//     stand again, and the game's own memory is made to say so too. (Alone a lost fight is a death, and a death a new world.)
// No script brings a dead character back without a rest (of 2004[..] only [51] would, and no event file has it), and an
// absolution calms who is angry, not who is dead (event 1037460719 asks for the second flag of a person's four, never the
// fourth). So nobody whom the book lays down is meant to stand.
// No game code here: tests/er_deadbook_test.h, and tests/er_worldkeep_test.h plays whole sessions with it.

#include "teamlogic.h"
#include "worldkeep.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace coop::deadbook {

// ---------------------------------------------------------------- the game's form
// One block: a head, and a word for each who is dead or without their things. A list: a head of its own, blocks, and an empty one.
struct Head {
    uint32_t kind, block, size, counts;  // (counts: the words, and from bit 14 the characters that the block has)
};
constexpr uint32_t kBlock = 0x43425343, kList = 0x20524843, kListForm = 0x21042700, kNoBlock = 0xFFFFFFFF;
constexpr uint32_t kMostRoom = 0x800;  // (516160 takes no more)

constexpr uint32_t kDead = 1, kTaken = 2, kNamed = 1u << 30;
constexpr uint32_t word_of(uint32_t number) { return ((number & 0x0FFFFFFF) | (number >= 0x10000000 ? 1u << 28 : 0)) << 2; }  // 5162B0
constexpr uint32_t number_of(uint32_t word) { return word >> 2 & 0x1FFFFFFF; }                                                // 516120
constexpr bool says(uint32_t word) { return word & kNamed && word & (kDead | kTaken); }                                       // 516140

class Book {
public:
    static constexpr size_t kMostBlocks = 1000;  // (then the one goes in which nobody has fallen for the longest time)

    struct Death {
        uint32_t block, number;
        uint32_t place;  // the character's place in the block: a boss is known by it (place_of)
        uint32_t room;   // how many characters the block has, 0: not known
        bool told;       // whoever loads the block is told. Not for a boss, nor for whom a script has killed
        bool taken;      // our player has had what it leaves
    };
    void fell(const Death& d, double now) {
        const uint32_t word = word_of(d.number) | kDead;
        if (d.block == kNoBlock || !says(word)) return;
        if (!blocks_.count(d.block) && blocks_.size() >= kMostBlocks) {
            const auto oldest = std::min_element(blocks_.begin(), blocks_.end(), [](const auto& a, const auto& b) { return a.second.last < b.second.last; });
            blocks_.erase(oldest);
            ++dropped_;
        }
        Block& b = blocks_[d.block];
        b.last = now;
        b.room = std::max(b.room, std::min(d.room, kMostRoom));
        One* one = b.find(d.number);
        if (!one) {
            if (b.all.size() >= kMostRoom) return void(++dropped_);
            b.all.push_back({number_of(word)});
            one = &b.all.back();
        }
        const bool again = one->stands;
        one->told = d.told || (one->told && !again);  // (both owners of a block may tell of one death)
        one->taken = d.taken || (one->taken && !again);
        one->stands = false;
        one->place = d.place;
        one->at = now;
    }
    // What the game writes about a block when it goes: our player has had the things of these. Who is dead we know.
    void had(uint32_t block, uint32_t room, const uint32_t* words, size_t n) {
        const auto b = blocks_.find(block);
        if (b == blocks_.end()) return;
        b->second.room = std::max(b->second.room, std::min(room, kMostRoom));
        for (size_t i = 0; i < n; ++i) {
            One* const one = says(words[i]) && words[i] & kTaken ? b->second.find(number_of(words[i])) : nullptr;
            if (one && !one->stands) one->taken = true;
        }
    }
    // Who has fallen in there since then stands again.
    int rise(uint32_t block, double since) {
        const auto b = blocks_.find(block);
        int n = 0;
        if (b == blocks_.end()) return n;
        for (One& one : b->second.all) {
            if (one.stands || one.at < since) continue;
            one.stands = true;
            ++n;
        }
        return n;
    }
    // Has the character at this place fallen since then? (and not been put back)
    bool fallen(uint32_t block, uint32_t place, double since) const {
        const auto b = blocks_.find(block);
        return b != blocks_.end() && std::any_of(b->second.all.begin(), b->second.all.end(), [&](const One& o) {
                   return !o.stands && o.place == place && o.at >= since;
               });
    }
    // The game says of these too that they are dead: not of those who stand again. How many that were.
    int correct(uint32_t block, uint32_t* words, size_t n) const {
        const auto b = blocks_.find(block);
        int put = 0;
        for (size_t i = 0; b != blocks_.end() && i < n; ++i) {
            const One* const one = says(words[i]) ? b->second.find(number_of(words[i])) : nullptr;
            if (!one || !one->stands) continue;
            words[i] &= ~(kDead | kTaken);
            ++put;
        }
        return put;
    }
    // The same for a whole list (50D2B0 reads it so), and what our player has had. below 0: it is no list.
    int correct_list(uint8_t* data, size_t size) {
        Head h;
        if (!data || size < sizeof(h)) return -1;
        std::memcpy(&h, data, sizeof(h));
        if (h.kind != kList || h.block != kListForm) return -1;
        int put = 0;
        for (size_t at = sizeof(h); size - at >= sizeof(h); at += h.size) {
            std::memcpy(&h, data + at, sizeof(h));
            const uint32_t n = h.counts & 0x3FFF;
            if (!h.size || h.block == kNoBlock) break;
            if (h.kind != kBlock || h.size > size - at || sizeof(h) + n * 4 > h.size) return -1;
            std::vector<uint32_t> words(n);
            if (!n) continue;
            std::memcpy(words.data(), data + at + sizeof(h), n * 4);
            had(h.block, h.counts >> 14 & 0x3FFF, words.data(), n);
            if (const int k = correct(h.block, words.data(), n)) {
                put += k;
                std::memcpy(data + at + sizeof(h), words.data(), n * 4);
            }
        }
        return put;
    }

    int dead(uint32_t block) const {
        const auto b = blocks_.find(block);
        return b == blocks_.end() ? 0 : count(b->second);
    }
    // The block for the game to read, with what its own memory has about it. Empty: nothing to say.
    std::vector<uint8_t> block(uint32_t block, uint32_t room = 0, std::vector<uint32_t> words = {}) const {
        correct(block, words.data(), words.size());
        words.erase(std::remove_if(words.begin(), words.end(), [](uint32_t w) { return !says(w); }), words.end());
        if (const auto b = blocks_.find(block); b != blocks_.end()) {
            room = std::max(room, b->second.room);
            for (const One& one : b->second.all) {
                if (!one.told || one.stands) continue;
                const uint32_t word = word_of(one.number) | kDead | (one.taken ? kTaken : 0);
                const auto same = std::find_if(words.begin(), words.end(), [&](uint32_t w) { return number_of(w) == one.number; });
                if (same != words.end()) *same |= word;
                else words.push_back(word);
            }
        }
        std::vector<uint8_t> out;
        const uint32_t n = static_cast<uint32_t>(std::min<size_t>(words.size(), kMostRoom));
        if (!n) return out;
        const Head h{kBlock, block, static_cast<uint32_t>(sizeof(Head)) + ((n * 4 + 15) & ~15u), std::min(std::max(room, n), kMostRoom) << 14 | n};
        out.resize(h.size);
        std::memcpy(out.data(), &h, sizeof(h));
        std::memcpy(out.data() + sizeof(h), words.data(), n * 4);
        return out;
    }
    // What of it is to be read (518400's third argument).
    static uint32_t length(const std::vector<uint8_t>& block) {
        Head h{};
        if (block.size() >= sizeof(h)) std::memcpy(&h, block.data(), sizeof(h));
        return static_cast<uint32_t>(sizeof(h)) + (h.counts & 0x3FFF) * 4;
    }
    // A list with this block alone, or with none, as packet 43 has it.
    static std::vector<uint8_t> list(const std::vector<uint8_t>& block) {
        const Head first{kList, kListForm, 0, 0}, last{kBlock, kNoBlock, 0, 0};
        std::vector<uint8_t> out(sizeof(first) + block.size() + sizeof(last));
        std::memcpy(out.data(), &first, sizeof(first));
        if (!block.empty()) std::memcpy(out.data() + sizeof(first), block.data(), block.size());
        std::memcpy(out.data() + sizeof(first) + block.size(), &last, sizeof(last));
        return out;
    }

    void clear() { blocks_.clear(), dropped_ = 0; }
    size_t blocks() const { return blocks_.size(); }
    int dropped() const { return dropped_; }  // deaths, or whole blocks, for which there was no room
    int all() const {
        int n = 0;
        for (const auto& [name, b] : blocks_) n += count(b);
        return n;
    }
    template <class Fn>  // fn(block, dead, noted only, standing again)
    void each(Fn fn) const {
        for (const auto& [name, b] : blocks_) {
            const auto n = [&](auto is) { return static_cast<int>(std::count_if(b.all.begin(), b.all.end(), is)); };
            fn(name, count(b), n([](const One& o) { return !o.told && !o.stands; }), n([](const One& o) { return o.stands; }));
        }
    }

private:
    struct One {
        uint32_t number, place = 0;
        double at = 0;
        bool told = false, taken = false, stands = false;
    };
    struct Block {
        uint32_t room = 0;
        double last = 0;
        std::vector<One> all;
        One* find(uint32_t number) {
            for (One& o : all) {
                if (o.number == number) return &o;
            }
            return nullptr;
        }
        const One* find(uint32_t number) const { return const_cast<Block*>(this)->find(number); }
    };
    static int count(const Block& b) {
        return static_cast<int>(std::count_if(b.all.begin(), b.all.end(), [](const One& o) { return o.told && !o.stands; }));
    }
    std::map<uint32_t, Block> blocks_;
    int dropped_ = 0;
};

// ---------------------------------------------------------------- the boss fights
// The place that a boss's name (chrname.h, +8) has in packet 45: 1, 8 bits for the set, 20 for the place.
constexpr uint32_t place_of(uint32_t selector) { return selector & 0xFFFFF; }

// Since when each boss fight of the session goes on, whoever is in it.
class Arenas {
public:
    static constexpr double kLate = 3;   // seconds: so late may we know of a fight
    static constexpr double kGone = 60;  // ... and so long may no bar be up between two forms, two waves, or in a scene

    struct Arena {
        std::vector<teamlogic::Boss> bosses, last;  // whoever had a bar in it, and those who had one at last
        double begun = 0, seen = 0;
        std::vector<uint32_t> blocks() const {
            std::vector<uint32_t> out;
            for (const teamlogic::Boss& b : bosses) {
                if (!std::count(out.begin(), out.end(), b.block)) out.push_back(b.block);
            }
            return out;
        }
        // All who had a bar at last have fallen in it.
        bool won(const Book& book) const {
            return std::all_of(last.begin(), last.end(), [&](const teamlogic::Boss& b) { return book.fallen(b.block, place_of(b.selector), begun); });
        }
        int rise(Book* book) const {
            int n = 0;
            for (const uint32_t b : blocks()) n += book->rise(b, begun);
            return n;
        }
    };

    // One player stands or lies in this fight now. (Who lies may have lost it already: they begin none.)
    void fought(const teamlogic::Fight& f, bool stands, double now) {
        if (!f.with_boss()) return;
        auto a = find(f);
        if (a == all_.end() && !stands) return;
        if (a == all_.end()) a = all_.insert(all_.end(), Arena{{}, {}, now - kLate, now - 1});
        if (a->seen < now) a->last.clear();
        a->seen = now;
        for (const teamlogic::Boss& b : f.boss) {
            if (b.name == -1) continue;
            add(&a->bosses, b);
            add(&a->last, b);
        }
    }
    // It is lost: nobody stands in it any more, and whoever takes it up again begins a new one.
    std::optional<Arena> lost(const teamlogic::Fight& f) {
        const auto a = find(f);
        if (a == all_.end()) return {};
        const Arena out = *a;
        all_.erase(a);
        return out;
    }
    // One that nobody has been in for a while.
    std::optional<Arena> over(double now) {
        const auto a = std::find_if(all_.begin(), all_.end(), [&](const Arena& x) { return now - x.seen >= kGone; });
        if (a == all_.end()) return {};
        const Arena out = *a;
        all_.erase(a);
        return out;
    }
    void clear() { all_.clear(); }

private:
    static void add(std::vector<teamlogic::Boss>* to, const teamlogic::Boss& b) {
        if (std::none_of(to->begin(), to->end(), [&](const teamlogic::Boss& o) { return o.same(b); })) to->push_back(b);
    }
    // (By its map: of two forms, and of champions one after the other, no two need have their bars up at once.)
    std::vector<Arena>::iterator find(const teamlogic::Fight& f) {
        return std::find_if(all_.begin(), all_.end(), [&](const Arena& a) {
            return std::any_of(std::begin(f.boss), std::end(f.boss), [&](const teamlogic::Boss& b) {
                return b.name != -1 && std::any_of(a.bosses.begin(), a.bosses.end(), [&](const teamlogic::Boss& o) { return o.block == b.block; });
            });
        });
    }
    std::vector<Arena> all_;
};

// ---------------------------------------------------------------- the game's side (deadbook.cpp)
worldkeep::Now world();  // how our game stands to the shared world now (deaths.cpp asks as well)
void tick();             // on the game's thread, before anything that begins a load
void fell(const Book::Death& d);             // a death of the session, told of or seen here
void fight_lost(const teamlogic::Fight& f);  // nobody fights these bosses any more
void world_put_back();   // a rest, or time passed at a grace: everybody stands again
void report();           // the test command "dead": what the book has, and the game's memory
int install();           // how many of its places are not in

}  // namespace coop::deadbook
