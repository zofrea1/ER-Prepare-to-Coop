// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what a load waits for, and for how long, as one line in the log. The game loads in steps (MoveMapStep, 21 of
// them): the old place goes, the map where the player will stand comes, then all that lies around it. A step that is not done
// runs again in the next frame, so the time of each frame goes to what holds the load in it: our own game, or one of the
// things that only a session has (the host's answer about a block, its weather, the other players).

#include <cstdint>
#include <cstdio>
#include <string>

namespace coop::loadwaits {

enum class Wait {
    Own,      // our own game: files, characters, the next step
    Turn,     // a block is loaded, and the host has not been told yet: the game rations these notices (loadspeed.h)
    Answer,   // the host, or the member who runs a block, has not told us its state yet
    Weather,  // the host's weather, or a change of it
    Others,   // the game's own session steps
    kCount
};

constexpr double kTitleBetween = 15.0;
constexpr int kPlaceStep = 3, kCoarseStep = 4;  // the place where the player will stand, and its two coarse blocks
constexpr int kFirstStep = 0, kLastWaitStep = 16, kHorseWait = 17, kPlaying = 18, kSteps = 21;

inline const char* step_name(int step) {
    static const char* const kNames[kSteps] = {"BeginInit", "MsbLoad", "MsbLoadWait", "WorldResWait", "CurrentLodBlockWait", "LeaveSessionWait",
        "SignIn", "SignInWaitAndLogIn", "WaitChrTypeSyncReady", "CreateDrawPlan", "InitAnim", "FixedGridInitPos", "EscapeDeathLoop",
        "HitStabilizeWait", "HitStabilizeWaitPost", "HitStabilizeWaitPostPost", "TexStabilizeWait", "HorseWait", "MoveMap", "Cleanup",
        "Finish"};
    return step >= 0 && step < kSteps ? kNames[step] : "?";
}

// A block of the open world lies in a coarser one, twice as wide, and that in a third: m60_42_36_00, m60_21_18_01,
// m60_10_09_02. 0: there is no coarser one.
inline uint32_t coarser(uint32_t map) {
    const uint32_t area = map >> 24, size = map & 0xF;
    if ((area != 60 && area != 61) || size >= 2) return 0;
    return area << 24 | ((map >> 16 & 0xFF) >> 1) << 16 | ((map >> 8 & 0xFF) >> 1) << 8 | (size + 1);
}

// Whether a step waits for this block: the first two for the place's own ones, the last wait for all.
inline bool waits_for(int step, uint32_t place, uint32_t map) {
    if (step == kPlaceStep) return map == place;
    if (step == kCoarseStep) return map && (map == place || map == coarser(place) || map == coarser(coarser(place)));
    return true;
}

// The steps in which the game itself waits for the session: a leave, the sign-in, the character types, the common barrier.
inline bool session_step(int step) { return (step >= 5 && step <= 8) || step == kHorseWait; }

// One load. The times are seconds on any clock that only goes forward.
class Load {
public:
    // A step is done. True: with it the load has ended, and line() tells it.
    bool step_done(int step, double t) {
        // The old place goes; from the title there is none (and what went before the title is no part of this load).
        if (step == kPlaying || (step == kFirstStep && (!running_ || t - at_ > kTitleBetween))) {
            *this = Load();
            running_ = true;
            begun_ = at_ = framed_ = t;
            return false;
        }
        if (!running_ || step < 0 || step >= kSteps) return false;
        in_step_[step] += t - at_;
        at_ = t;
        running_ = step != kHorseWait;
        return !running_;
    }
    // A frame of a load that runs.
    void frame(Wait what, double t) {
        if (!running_) return;
        waited_[static_cast<int>(what)] += t - framed_;
        framed_ = t;
    }
    void blocks(int held) {
        if (held > held_) held_ = held;
    }
    bool running() const { return running_; }
    double took() const { return at_ - begun_; }
    double waited(Wait what) const { return waited_[static_cast<int>(what)]; }

    std::string line() const {
        char s[160];
        std::snprintf(s, sizeof(s), "%.1f s: ", took());
        std::string all = s;
        const char* comma = "";
        for (int i = 0; i < kSteps; ++i) {
            if (in_step_[i] < 0.05) continue;
            std::snprintf(s, sizeof(s), "%s%s %.1f", comma, step_name(i), in_step_[i]);
            all += s;
            comma = ", ";
        }
        std::snprintf(s, sizeof(s), "; of these it waited %.1f s to report blocks, %.1f s for answers about blocks (%d at most), %.1f s for the "
                      "weather, %.1f s in the session's steps", waited(Wait::Turn), waited(Wait::Answer), held_, waited(Wait::Weather),
                      waited(Wait::Others));
        return all + s;
    }

private:
    bool running_ = false;
    int held_ = 0;
    double begun_ = 0, at_ = 0, framed_ = 0;
    double in_step_[kSteps] = {}, waited_[static_cast<int>(Wait::kCount)] = {};
};

// The game's side (loadwaits.cpp): the hook at a step's end, and the game's frame on its main thread.
bool install();
void tick();
// The game's MoveMapStep, of the load that runs or of the world that stands; 0 before the first load.
uintptr_t map_step();
// In the last frame the load waited for answers about blocks, and for nothing else (Wait::Answer).
bool for_answers();
// The blocks that hold the load now, in words; "" when none does.
std::string blocks_held();

}  // namespace coop::loadwaits
