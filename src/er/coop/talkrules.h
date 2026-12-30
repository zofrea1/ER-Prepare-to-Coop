// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a co-op guest speaks with the people of the host's world, buys from them and uses every service, as the host does.
// Here is what can be decided without the game; guesttalks.cpp puts it to the talk scripts.
//
//   the answer     354 of the game's 364 talks ask "am I a client", and end at once on a yes. A co-op guest hears no.
//   what is said   is the world's: the marks go to the host and to everybody, as a deed does (flagsync.h).
//   a payment      is gone from the guest's bag for good. So nothing is taken unless it counts in the host's world and at home:
//                    wares     a bell bearing, a scroll, a prayerbook: they open at home in the same moment, wherever that
//                              person's story stands there;
//                    own use   Rennala's rebirth, the flasks, an exchange: the player has something for it;
//                    a story's taken where that story stands alike in both worlds, for then all that comes of it goes home.
//                              Where it does not the host's world is paid, and the thing stays in the bag, to be given at home.
//                              But only once: a talk that asks for it again in this visit hears that it is gone;
//                    stays     the Celestial Dew: it forgives by a script, for all people at once. The host's are forgiven,
//                              and the guest still has it for their own.
//   two at once    each has a menu of their own. When what one of them says or gives moves something, the other's talk with the
//                  same person ends, as it does when somebody rests at a grace; else a second answer would follow the first to
//                  a question that is settled. Anger and death end it by themselves: the talks watch for both.
//
// No game code here: tests\er\talkrules_test.cpp compiles this alone.

#include <cstdint>
#include <map>

namespace coop::talkrules {

// "Am I a client" is answered with no for a co-op guest. Not in the talk of the figure that ends the game: its choices are the
// host's (endings.h).
bool open_to_guests(uint32_t talk);

// Things are named as in the game's bag: the kind in the four highest bits (0 a weapon, 1 armour, 2 a talisman, 4 the rest).
enum class Pay : uint8_t { Story, Wares, Own, Stays };
// `flag`: of Wares, the one that opens them; else 0.
Pay pays(uint32_t talk, uint32_t item, uint32_t* flag);
// The flag opens wares, for what a player hands in.
bool opens_wares(uint32_t flag);

// What the talks of this visit have been paid with and the player still has.
class Purse {
public:
    void keep(uint32_t item, int count) { kept_[item] += count; }
    // What a talk is to hear of `has`.
    int left(uint32_t item, int has) const {
        const auto it = kept_.find(item);
        return it == kept_.end() ? has : has > it->second ? has - it->second : 0;
    }
    bool empty() const { return kept_.empty(); }
    void clear() { kept_.clear(); }

private:
    std::map<uint32_t, int> kept_;
};

// Our own talk with somebody, while another player speaks to the same person.
class Settled {
public:
    // Another player's talk has changed that flag of the world. (The talks at a grace are no matter: everybody sits at their own.)
    void another(uint32_t talk, uint32_t flag, double now);
    bool ends(uint32_t talk, double now) const;
    void clear() { at_.clear(); }

private:
    std::map<uint32_t, double> at_;
};
// What a talk script asks to know whether somebody rests: it ends when that is on.
constexpr uint32_t kSomebodyRests = 9000;

}  // namespace coop::talkrules
