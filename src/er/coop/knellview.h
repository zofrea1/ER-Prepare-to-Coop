// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the Death Knell's view on the teammates and their summon signs: whom it shows, what the keys do, and every way
// it can end. No game code: knell.cpp tells it once a frame what there is, tests/er_knell_test.h ends it in each of these ways.
//
// There is one way out, close(). It gives the camera back, takes the prompt away and says why; the keys stay hidden from
// the game until they are let go, or the press that closed the view would roll or jump. (A second press of B is the game's: it
// rolls or steps back as soon as the ring lets go of us.)
//
// Combat does not end it (knellway.h). A hit does.

#include "knellway.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace coop::knell {

using Id = uint64_t;

// Why somebody cannot be gone to now. They can still be looked at where a picture is possible. Watched: never by us, for we
// invade their world; an invader may see where they are, and that is all.
enum class Hindrance : uint8_t { None, BossFight, Loading, Fallen, Watched };

struct Mate {
    Id id = 0;
    bool seen = false;  // their character is here, on ground that our game has loaded: the camera can go to them
    float metres = -1;  // from us; below 0: not known
    Hindrance hindrance = Hindrance::None;
    bool sign = false;  // not the player, but the summon sign that one has left (signs.h). `seen`: the ground there is loaded
};

// One frame as the view sees it.
struct Frame {
    double now = 0;
    No no = No::None;    // what is in the way of the Knell itself (knellway.h)
    bool menu = false;   // a menu of the game's, the map, or our settings page is open
    long hits = 0;       // how many hits have cost us health so far
    bool torn = false;   // something has taken our character out of the ring it was held in (knellhold.h): a stagger, a fall
    float walked = 0;    // metres from where we stood when the view opened (knell.cpp keeps that place)
    std::vector<Mate> mates;
    bool left = false, right = false, go = false, back = false;  // held now
    bool other = false;  // ... and those that do nothing here, and nothing in the game either: up and down (spell and item)
    bool keys() const { return left || right || go || back || other; }
};

enum class End : uint8_t {
    None,
    Back,     // the player closed it
    Chosen,   // ... or chose somebody
    Hit,      // a hit that cost health
    Fallen,
    Load,     // a load or a trip, or our character is gone
    Session,  // the session is over, or we are leaving it
    Boss,     // a boss fight has begun for us
    Invader,  // one has come near us
    Torn,     // a stagger that cost no health, a fall: the game has our character
    Menu,     // a menu, the map or our page has opened: they are never open together with the view
    Walked,   // we moved on: the camera is not with us, so we would run blind
    Nobody,   // the last teammate has left, and the last sign is gone
    TooLong,
};
inline const char* end_name(End e) {
    static const char* const kNames[] = {"-", "closed by the player", "chosen", "we were hit", "we have fallen", "a load",
                                         "the session is over", "a boss fight", "an invader is near", "we were torn out of the ring",
                                         "a menu or the map has opened", "we moved on",
                                         "nobody is left to go to", "it was open for two minutes"};
    return kNames[static_cast<int>(e)];
}
// The player sees no reason for this end: a line says so.
inline bool unasked(End e) {
    return e == End::Hit || e == End::Boss || e == End::Invader || e == End::Torn || e == End::Nobody;
}

// What the view does to the game.
class Eyes {
public:
    virtual ~Eyes() = default;
    virtual void look_at(Id who) = 0;  // the camera; 0: back on us
    virtual void prompt(const Mate& m, size_t number, size_t of) = 0;
    virtual void no_prompt() = 0;
    virtual void hide_keys(bool on) = 0;
    virtual void opened() = 0;
    virtual void ended(End why) = 0;
};

class View {
public:
    static constexpr double kLimit = 120;       // as in the other editions
    static constexpr float kStep = 1;           // metres
    static constexpr double kPromptEvery = 0.25;  // the distances in the prompt

    explicit View(Eyes& eyes) : eyes_(eyes) {}

    bool is_open() const { return open_; }
    bool idle() const { return !open_ && !hidden_; }  // tick() has nothing to do
    Id shown() const { return open_ ? shown_ : 0; }
    // Whom the player has chosen, once.
    Id take_chosen() {
        const Id who = chosen_;
        chosen_ = 0;
        return who;
    }

    bool open(const Frame& f) {
        if (open_ || f.no != No::None || f.menu || f.mates.empty()) return false;
        open_ = true;
        chosen_ = 0;
        since_ = f.now;
        hits_ = f.hits;
        was_ = f;  // (what is held already has not been pressed for the view)
        eyes_.hide_keys(hidden_ = true);
        eyes_.opened();
        show(f, nearest(f));
        return true;
    }

    // Every frame, also while it is closed.
    void tick(const Frame& f) {
        if (!open_) {
            if (hidden_ && !f.keys()) eyes_.hide_keys(hidden_ = false);
            return;
        }
        const bool left = f.left && !was_.left, right = f.right && !was_.right, go = f.go && !was_.go, back = f.back && !was_.back;
        was_ = f;
        if (const End why = over(f, back); why != End::None) return close(why);
        const size_t many = f.mates.size();
        size_t at = 0;
        while (at < many && f.mates[at].id != shown_) ++at;
        if (at == many) {
            at = nearest(f);  // the one shown has left
        } else if (left != right && many > 1) {
            at = (at + (left ? many - 1 : 1)) % many;
        } else if (go && f.mates[at].hindrance == Hindrance::None) {
            chosen_ = shown_;
            return close(End::Chosen);
        }
        show(f, at);
    }

    void close(End why) {
        if (!open_) return;
        open_ = false;
        shown_ = 0;
        if (looking_) eyes_.look_at(looking_ = 0);
        eyes_.no_prompt();
        eyes_.ended(why);
    }

private:
    End over(const Frame& f, bool back) const {
        switch (f.no) {
            case No::None: break;
            case No::NoSession: return End::Session;
            case No::Down: return End::Fallen;
            case No::BossFight: return End::Boss;
            case No::Invader: return End::Invader;
            default: return End::Load;
        }
        if (f.menu) return End::Menu;
        if (f.hits != hits_) return End::Hit;
        if (f.torn) return End::Torn;
        if (f.mates.empty()) return End::Nobody;
        if (!(f.walked <= kStep)) return End::Walked;
        if (back) return End::Back;
        return f.now - since_ > kLimit ? End::TooLong : End::None;
    }
    // A player before a sign, whom the camera can go to before one it cannot, the nearer before the farther.
    static size_t nearest(const Frame& f) {
        const auto away = [](const Mate& m) { return m.metres < 0 ? 1e30f : m.metres; };
        return static_cast<size_t>(std::min_element(f.mates.begin(), f.mates.end(),
                                                    [&](const Mate& a, const Mate& b) {
                                                        return a.sign != b.sign   ? b.sign
                                                               : a.seen != b.seen ? a.seen
                                                                                  : away(a) < away(b);
                                                    }) - f.mates.begin());
    }
    void show(const Frame& f, size_t at) {
        const Mate& m = f.mates[at];
        const bool other = m.id != shown_;
        shown_ = m.id;
        // Their character goes (a load, too far away) and comes back: the camera is with us meanwhile, the prompt stays.
        const Id look = m.seen ? m.id : 0;
        if (look != looking_) eyes_.look_at(looking_ = look);
        if (other || f.now >= prompt_at_) {
            prompt_at_ = f.now + kPromptEvery;
            eyes_.prompt(m, at + 1, f.mates.size());
        }
    }

    Eyes& eyes_;
    bool open_ = false, hidden_ = false;
    Id shown_ = 0, looking_ = 0, chosen_ = 0;  // whom the prompt names; whom the camera follows, 0 us
    double since_ = 0, prompt_at_ = 0;
    long hits_ = 0;
    Frame was_;
};

}  // namespace coop::knell
