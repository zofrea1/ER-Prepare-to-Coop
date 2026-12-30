// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the gold signs of the story's helpers (Sorcerer Rogier before Margit) for the friends of a session. The game's
// scripts put such a sign into a friend's game as well, but the game shuts every sign for who is in another's world. In the
// other editions each player may summon, and here too: a friend's "yes" goes to the host, whose game calls the helper as if
// the host had answered, and tells everybody as it always does.
//
// The helper must be loaded in the host's game. If the host is too far away for that, the friend is told so.
// This file holds the rules without the game (tests/er_summonlist_test.h).

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace coop::helpsigns {

constexpr uint8_t kHelperSign = 0x14, kHelper = 0x15;  // the type of such a sign (3B18230), and the character that comes
constexpr int kPlaces = 2;                             // helpers at the same time, as the game has it for who is alone

// Three helpers of the expansion have a player's white sign (type 0): Needle Knight Leda before Rellana (2048440720), Dryleaf Dane at
// the Church of the Bud (2044460730) and Redmane Freyja at Rauh Base (2044480700). Nothing in their scripts needs it: those are the
// same as for all the others, and Freyja has the helpers' sign at her two other places. Whoever comes by a player's sign has the
// character type of our friends: no gold on them, no word that they come, die or go (look.h, notices.h), and they do not count as a
// helper. So in a session theirs becomes a sign like the others'. A real player's sign names no character of the story.
constexpr uint8_t kPlayersSign = 0;
constexpr bool plain_helper(uint8_t type, uint32_t entity) { return type == kPlayersSign && entity != 0; }

// A friend's game, for one sign that the game has shut.
struct Seen {
    bool friend_here = false;   // we are a friend in the host's world, and in no fight at a sign
    bool host_calls = false;    // the host's game knows of this (an older one does not)
    bool storys = false;        // the sign is one of the story's
    uint8_t type = 0;
    bool white_may_come = false;  // the region lets white phantoms come, by the game's own rule
    bool shut = false;            // ... and nothing has shut the net of signs (a boss fight)
    int helpers = 0;
    bool taken = false;  // the host's game says that this helper is called already
};
constexpr bool opens(const Seen& s) {
    return s.friend_here && s.host_calls && s.storys && s.type == kHelperSign && s.white_may_come && !s.shut && s.helpers < kPlaces &&
           !s.taken;
}

// Which helpers are called, as the host's game has it. When one comes, the game takes away the sign that was answered, in the
// game that calls; the same sign in the friends' games stays, so the host tells them. A helper counts as called from the yes on
// and while the sign's flag for it is on in the host's game: a rest and the host's load clear it (all 80 in the game's scripts),
// and the friends' copies of it stay on when the host alone loads. Then the friends clear theirs, or who joins later would get
// them from a friend's game, and the script puts no sign there for them.
class Taken {
public:
    struct One {
        uint32_t entity = 0, on = 0, off = 0;  // the helper; the flags for "is called" and "has gone"
        double seen = 0;
    };
    bool add(uint32_t entity, uint32_t on, uint32_t off, double now) {  // true: the friends are to be told
        if (!entity || has(entity) || all_.size() >= 16) return false;
        all_.push_back({entity, on, off, now});
        return true;
    }
    bool has(uint32_t entity) const {
        for (const One& o : all_) {
            if (o.entity == entity) return true;
        }
        return false;
    }
    // Between the call's end and the flag there may be a moment with neither: only after two seconds is the sign free again.
    template <class Called, class Free>
    void tick(double now, bool standing, const Called& called, const Free& freed) {
        for (size_t i = 0; i < all_.size();) {
            One& o = all_[i];
            if (!standing || called(o)) o.seen = now;
            if (now - o.seen <= 2) {
                ++i;
                continue;
            }
            const One gone = o;
            all_.erase(all_.begin() + static_cast<std::ptrdiff_t>(i));
            freed(gone);
        }
    }
    void remove(uint32_t entity) {
        for (size_t i = 0; i < all_.size(); ++i) {
            if (all_[i].entity == entity) return void(all_.erase(all_.begin() + static_cast<std::ptrdiff_t>(i)));
        }
    }
    void clear() { all_.clear(); }
    const std::vector<One>& all() const { return all_; }

private:
    std::vector<One> all_;
};

// The host's game, for a friend's yes.
enum class Do : uint8_t { Wait, Call, Forget, Far };
struct Asked {
    bool standing = false;  // the host stands in the world, no load
    bool out = false;       // the helper is called, or here
    bool loaded = false;    // the helper's character is in the host's game
    int helpers = 0;
    double waited = 0;
};
constexpr double kPatience = 15;
constexpr Do next(const Asked& a) {
    if (!a.standing) return a.waited < kPatience ? Do::Wait : Do::Far;
    if (a.out || a.helpers >= kPlaces) return Do::Forget;
    return a.loaded ? Do::Call : Do::Far;
}

// Who is called stands on a list of the game's until they come, ten seconds later. When a player's figure appears after a load, the
// host's game takes the call of the sign that this player came by off that list: every call with the player's number on the server.
// Our players have none, 0, and one of the story's characters has 0 there too: each friend who arrived called off whoever was on
// the way. Their sign stayed, for the game deletes the call alone.
constexpr bool arrival_ends_call(uint32_t server_number) { return server_number != 0; }
// A new call ends every older one with the same text, for the game keeps one call for each player. A player's text is their Steam
// id; one of the story's characters has none, and so the game keeps only the last of them who was called. Alone that is a second
// helper's sign, touched within the ten seconds. In a session a friend is where an invader comes in, and another at a helper's sign.
// So before a new call, whoever else is on the way gets a text of their own. An older call for the same character still ends.
using CallText = std::array<wchar_t, 17>;
inline CallText text_of_call(uint32_t who, uint32_t new_one) {
    CallText text{};
    if (who == new_one) return text;
    int digits = 1;
    for (uint32_t rest = who / 10; rest; rest /= 10) ++digits;
    text[0] = L'~';  // (in no Steam id)
    for (int i = digits; i; --i, who /= 10) text[static_cast<size_t>(i)] = static_cast<wchar_t>(L'0' + who % 10);
    return text;
}
// An invader's sign is called in the same step in which it is left. One that stands without a call brings nobody any more, and the
// game leaves no second sign of the same character beside it: such a sign goes before the next try. Not while somebody else is on
// the way, and not while the party is full: the new sign would stand there without a call as well.
struct Sign {
    bool stands = false, called = false;
    bool others = false;  // somebody else of the story's is on the way
    bool room = false;    // in the party
};
constexpr bool dead_sign(const Sign& s) { return s.stands && !s.called && !s.others && s.room; }

// What a friend sends is looked at before the game gets it.
inline bool sound(uint32_t entity, uint32_t on, uint32_t off, const float pos[3], float angle) {
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(pos[i]) || std::fabs(pos[i]) > 20000) return false;
    }
    return entity >= 10000000 && on >= 10000000 && off >= 10000000 && on != off && std::isfinite(angle);
}

int install();  // from rules::install. How many of its hooks did not go in
// One of the story's characters with a sign, in this game: their call runs; their character is loaded.
bool called(uint32_t entity);
bool loaded(uint32_t entity);
// An invader's sign (intruders.h) that brings nobody any more goes by the game's own way. True: there was one.
bool clear_dead_sign(uint32_t entity);
// A friend's load in which the world starts over for everybody, before its scripts begin: the helpers of the old world are gone. The
// host's answer about the map can be older than that (it loads more slowly), and the script would bring the helper back as one of
// nobody's.
void world_starts_over();
// A rest in a session, in every game for itself. In the game nobody rests while a helper is out: the flags of the moment go, the
// script begins anew, switches the helper off and waits for "is called". So whoever is out and alive as the reset begins is called
// again right behind the clearing of the flags, before the scripts begin.
void world_put_back();
void flags_cleared();
void tick();    // each frame, the game's main thread

}  // namespace coop::helpsigns
