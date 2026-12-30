// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

// Elden Ring: the numbers behind the room for more players (players.cpp), without the game.
namespace coop::players {

constexpr int kGamePlayers = 6;  // the game's own: ourselves and five others
constexpr int kMaxPlayers = 64;

// The game's tables are made for this many as soon as the room is wanted at all, whatever MaxPlayers says: a player's place in
// the session is the host's, 0 for itself and its record of them + 1, and it stays the player's when others leave. Packet 7 is
// thrown away by a game with fewer records than that place, and the places below hang on it in every game of the session.
constexpr int kSlots = kMaxPlayers - 1;      // records of other players
constexpr uint32_t kSlotBytes = 0xAF0, kSlotsHead = 0x10;

// The set of the helpers' characters (WorldChrMan+10F90h). The game's 80 places: a horse for each player at its place 0 to 5;
// others 6 to 19; a player's spirits, ten, at (place + 2) * 10. The spirits' rule goes on as it is. The horses' would run into
// the others from the seventh player on, so theirs stand behind all spirits. The first six have what they always had.
constexpr int kHelpersEach = 10, kHorses = kGamePlayers;
constexpr int kSpiritsEnd = (kMaxPlayers - 1 + 2) * kHelpersEach + kHelpersEach;  // 660
constexpr int kHelpers = kSpiritsEnd + kMaxPlayers - kHorses;                     // 718
static_assert(kHelpers < 0x800, "a handle on the net has 11 bits for the place");
constexpr int horse_place(int player) { return player < kHorses ? player : kSpiritsEnd + player - kHorses; }
constexpr int horse_of(int place) {  // whose, -1: no horse's place
    return place >= 0 && place < kHorses ? place : place >= kSpiritsEnd && place < kHelpers ? place - kSpiritsEnd + kHorses : -1;
}
constexpr bool spirit_at(int place) { return place >= 2 * kHelpersEach && place < kSpiritsEnd; }  // (the game: below 80)
constexpr bool horse_at(int place) { return horse_of(place) >= 0; }

// Bytes of the game's memory for the network, 15 MB for its six: 16 MB up to eight players and 2 MB for each one more, as in the
// other editions; 128 MB for 64. What waits to be sent takes 150 KB a player (sendroom.h), what has come and is not read yet up
// to 600 KB.
constexpr uint64_t network_bytes(int players) {
    return 0x1000000ull + 0x200000ull * static_cast<uint64_t>(players > 8 ? players - 8 : 0);
}

// The session's player numbers, as the game gives them out: the next one that nobody has, 1 again after 9997.
class Numbers {
public:
    static constexpr int kEnd = 0x270E;
    static constexpr size_t kMost = 2 * kMaxPlayers;  // (one is taken before the host's word replaces it)
    void clear() { m_n = 0; }
    // `next`: the game's own count. `has_record(number)`: a player's record has it.
    template <typename Fn>
    int take(int* next, Fn&& has_record) {
        for (int tries = 0; tries < kEnd; ++tries) {
            if (!listed(*next) && !has_record(*next)) break;
            *next = *next + 1 >= kEnd ? 1 : *next + 1;
        }
        if (m_n == kMost) drop(m_list[0]);  // cannot be with 64 players
        m_list[m_n++] = *next;
        return *next;
    }
    void drop(int number) { m_n = static_cast<size_t>(std::remove(m_list.begin(), m_list.begin() + m_n, number) - m_list.begin()); }
    bool listed(int number) const { return std::find(m_list.begin(), m_list.begin() + m_n, number) != m_list.begin() + m_n; }
    size_t count() const { return m_n; }

private:
    std::array<int, kMost> m_list{};
    size_t m_n = 0;
};

// The HUD's tags over other players' heads. Its movie has six, for the first six entries of the party record. With more in the
// party they are for the nearest six others: who has one keeps it, and its place, until another is clearly nearer.
constexpr int kTags = 6;
constexpr float kTagKeeps = 0.6f;  // of the squared distance: another must be nearer by about a quarter
constexpr uint64_t kNoTag = ~0ull;
struct Other {
    uint64_t handle;
    float squared;  // of the distance; 1e12 for one who is not here
};
using Tags = std::array<uint64_t, kTags>;
inline Tags choose_tags(const Tags& had, std::vector<Other> others) {
    const auto place = [&had](uint64_t handle) {
        const auto at = std::find(had.begin(), had.end(), handle);
        return at == had.end() || handle == kNoTag ? -1 : static_cast<int>(at - had.begin());
    };
    for (Other& o : others) {
        if (place(o.handle) >= 0) o.squared *= kTagKeeps;
    }
    std::stable_sort(others.begin(), others.end(), [](const Other& a, const Other& b) { return a.squared < b.squared; });
    if (others.size() > kTags) others.resize(kTags);
    Tags now;
    now.fill(kNoTag);
    std::vector<uint64_t> fresh;
    for (const Other& o : others) {
        const int at = place(o.handle);
        if (at >= 0 && now[static_cast<size_t>(at)] == kNoTag) now[static_cast<size_t>(at)] = o.handle;
        else fresh.push_back(o.handle);
    }
    size_t next = 0;
    for (uint64_t& tag : now) {
        if (tag == kNoTag && next < fresh.size()) tag = fresh[next++];
    }
    return now;
}

}  // namespace coop::players
