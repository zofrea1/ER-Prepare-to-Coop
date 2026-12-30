// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a character's body in the physics world, for a horse that has just been called (mounts.cpp).
//
// Whoever is put somewhere has the new place at once (45FF50), but the body stays where it was. Only a full frame of the
// physics (466070) puts the body at the place; a cheap one (465DA0), for characters the game does not give every frame to,
// moves on from the body and takes the character there. A character that has just been made has a mark for that, +1DFh: its
// first frame is a full one, whatever its rate (460AA0). A horse that is called has no such mark, only the wish for one full
// frame ([ChrIns+1C4h] bit 1), and that is taken off with the frame, whether the horse had one or not (401AC0).

#include "log.h"
#include "peek.h"

#include <cmath>
#include <cstdint>

namespace coop::horsebody {

constexpr uintptr_t kFirstFrame = 0x1DF;  // u8: the next frame is a full one, and takes the mark off

inline uintptr_t of(uintptr_t chr) { return peek::ptr_at(peek::ptr_at(chr ? chr + 0x190 : 0) + 0x68); }

struct Note {
    int rate = 0;         // ChrIns+B4h: 0 every frame, 2, 5, 30 every so many, below 0 none
    int kind = 0;         // of its last frame: 1 none, 2 full, 3 cheap, 4 by a ray to the ground
    uint8_t ground = 0, no_fall = 0, first = 0, wish = 0;
    uint32_t meets = 0;   // what the body collides with; its low seven bits 1: nothing
    float high = 0;       // above our own place
    float body = 0;       // the body above the character's place
    float speed = 0;      // upwards
    bool same(const Note& o) const {
        return rate == o.rate && kind == o.kind && ground == o.ground && no_fall == o.no_fall && first == o.first && meets == o.meets;
    }
};
inline Note look(uintptr_t horse, float our_height) {
    Note n;
    const uintptr_t body = of(horse);
    if (!body) return n;
    n.rate = peek::value<int>(horse + 0xB4, -9);
    n.wish = peek::value<uint8_t>(horse + 0x1C4, 0);
    n.kind = peek::value<int>(body + 0x388, 0);
    n.ground = peek::value<uint8_t>(body + 0x92, 0);
    n.no_fall = peek::value<uint8_t>(body + 0x1D2, 0);
    n.first = peek::value<uint8_t>(body + kFirstFrame, 0);
    n.meets = peek::value<uint32_t>(body + 0xC8, 0);
    const float at = peek::value<float>(body + 0x74, 0);
    const uintptr_t shape = peek::ptr_at(peek::ptr_at(body + 0x98) + 0x88);
    n.high = at - our_height;
    n.body = shape ? peek::value<float>(shape + 0x84, at) - at : 0;
    n.speed = peek::value<float>(body + 0x124, 0);
    return n;
}

// The frames after a whistle, kept where something changes, and written down only when the horse fell.
class Trace {
public:
    void begin(double now) {
        count_ = frames_ = 0;
        at_ = now;
    }
    void frame(const Note& n, double now) {
        ++frames_;
        if (count_ == kKept || (frames_ > 6 && count_ && n.same(notes_[count_ - 1].note) && now - notes_[count_ - 1].after - at_ < 0.25)) return;
        notes_[count_++] = {n, static_cast<float>(now - at_), frames_};
    }
    void write() const {
        for (int i = 0; i < count_; ++i) {
            const Note& n = notes_[i].note;
            LOG_INFO("[coop] Torrent: frame %d, %.3f s: %.2f m above us, its body %.2f m above it, %.1f m/s; rate %d, frame of kind %d%s%s%s, wish %02X, "
                     "meets %08X",
                     notes_[i].frame, notes_[i].after, n.high, n.body, n.speed, n.rate, n.kind, n.ground ? ", on the ground" : "",
                     n.no_fall ? ", held up" : "", n.first ? ", marked as new" : "", n.wish, n.meets);
        }
    }

private:
    static constexpr int kKept = 24;
    struct Kept {
        Note note;
        float after = 0;
        int frame = 0;
    };
    Kept notes_[kKept];
    int count_ = 0, frames_ = 0;
    double at_ = 0;
};

}  // namespace coop::horsebody
