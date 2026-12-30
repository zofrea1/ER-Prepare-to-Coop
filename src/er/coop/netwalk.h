// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: how a character that another game moves gets from one told place to the next. No game code: netrate.cpp gives
// it what the game keeps, tests/er_netrate_test.h plays it.
//
// The game (3D4730 for enemies, people and horses, 3D62B0 for players) goes to the newest place at an even speed, in 1.1 (1.05)
// times the time that has passed since the place before, and stands there until the next one comes. It keeps nothing back and
// guesses nothing. So a place that comes a frame late finds the character standing; one that comes a frame early has the same way
// to go in less time, and above 16 m/s (people; +A0h, networkWarpDist) or 20 (players) the character is put there at once.
// At the game's 0.067 s, a frame of 31 ms on the sending side makes gaps of 67 and 100 ms in turn: 11, 2 and 6 m/s on an even walk.
//
// Here, as in the Dark Souls editions (src/ds3/coop/netrate.cpp; the reasons for each number are told in src/dsr/coop and
// src/coop), a way is given the gap plus a margin, so that a late place finds the character still walking. The margin is
// NetworkSmoothing, or each character's own by how evenly its places come (DynamicSmoothing). What counts as a jump is what the
// stream does that a walk does not explain, over no less than the game's own gap.
//
// When another game takes an enemy over, it goes on from where IT saw it: behind us, by its margin and the way of two packets.
// Our copy does not walk back that way, it keeps its lead and gives it up over the next steps.
//
// Our own game saves too (510120, chr+B4h): who is far off or out of our picture is moved in every 5th or 30th frame only. An enemy,
// a person or a horse is not even asked for its places in between, and the time since the last one counts wrongly at each change.
// How seldom we look says nothing about how evenly places come: the margin stands still then, and the time is the clock's. When it
// comes into the picture it stands where it was up to 30 frames ago: it is put where it belongs in that very frame, before it is
// seen. (In a crowd the farthest ones in the picture are saved too: such a step is no longer than those they are seen to make.)
// When its places come seldom too, for its runner does not see it either, the next one finds it in full view: it walks there.
// A player's walker takes its places in every frame all the same.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace coop::netwalk {

constexpr int kMaxSmoothing = 200;  // ms

// ---------------------------------------------------------------- DynamicSmoothing, the numbers of the other editions
constexpr double kDynMin = 0.025;
constexpr double kJitterGain = 2.5, kJitterFloor = 0.004;  // RFC 3550's jitter of the gaps
constexpr double kRiseRate = 0.08, kFallRate = 0.025;      // seconds of margin a second
constexpr double kOutlier = 0.25;                          // a gap this far off the mean counts as only this far
constexpr double kHitchMin = 0.04, kHitchRatio = 2.5;      // a long frame of ours
constexpr double kTailHalfLife = 4.0, kTailCapMin = 0.05;  // the latest a place came lately
constexpr double kLn2 = 0.6931471805599453;

constexpr double kJumpGap = 1.0 / 12;  // the jump's least time: five frames, the game's own gap at 60 frames a second
constexpr double kGapMost = 2.0;       // the game's: after so long a character is put there at once
constexpr double kStood = 0.01;        // m between two places: it stands
constexpr double kSeldom = 1.2;        // s; between two steps of one that its game moves every 30th frame (at 30 a second)
constexpr double kFirstStep = 0.25;    // m; the first step after standing is one frame's. More: its game moves it every 30th frame only
constexpr int kSeldomLooked = 5;       // Walk::every: 5 or 30 (2: in the picture, of many; that is often enough to learn from)
constexpr double kJustSeen = 0.1;      // s; so long after our game looks more often again it may be put where it belongs
constexpr double kQuarter = 1.5707963705062866;  // the game's: a turn of more than this is made at once

// ---------------------------------------------------------------- another runner
constexpr double kLeadMost = 4.0;                         // m; more is a jump
constexpr double kLeadLeast = 0.25, kLeadLongest = 0.8;   // s that a lead is given up in: at 1 m/s
constexpr double kCoast = 0.3;                            // s that it walks on by itself until the new runner is heard

// Our own frames, by the clock.
class Frames {
  public:
    void frame(double now) {
        const double dt = m_at > 0 ? now - m_at : 0.0, mean = m_mean;
        m_at = now;
        const double last = dt > 0 && dt < 1.0 ? dt : 0.0;
        m_last = last;
        if (last > 0 && !is_long(last)) m_mean = mean > 0 ? mean + (last - mean) / 32.0 : last;
    }
    // The frame that something of now belongs to: the one that our last tick ended, or the time since, if that is more.
    double around(double now) const { return std::max(m_at > 0 ? now - m_at : 0.0, m_last.load()); }
    double mean() const { return m_mean; }
    bool is_long(double f) const { return m_mean > 0 && f > kHitchMin && f > kHitchRatio * m_mean; }
    bool is_slow(double f) const { return m_mean > 0 && f > 1.5 * m_mean && f > m_mean + 0.008; }

  private:
    std::atomic<double> m_at{0}, m_last{0}, m_mean{0};  // (written once a frame, read by the threads that move characters)
};

struct Settings {
    double smooth = 0.033;  // NetworkSmoothing, s
    bool dynamic = true;    // DynamicSmoothing
    double period = 1.0 / 60;  // of the session's rate
    bool own_rate = false;  // the game's own rate: its steps stay, only a jump that is none is walked
};

// What the game has made of a place that has just come, and what is to become of it.
struct Walk {
    float to[3] = {};      // the place
    float go[3] = {};      // m/s; at_once: the whole way
    float facing = 0;      // rad, about the upright axis
    float turn[3] = {};    // rad/s; turn_at_once: the whole turn
    bool at_once = false, turn_at_once = false;
    float since = 0;       // the game's seconds since the place before
    float limit = 0;       // m/s, above it is a jump
    double slack = 1.1;    // the game's: of that time, what the way takes
    bool enemy = true;     // told only four times a second while it stands (sendrate.h), and may change hands
    int every = 1;         // our game moves it in every so many frames
    double seen = 0;       // s; for so long more often than at its last place
};

struct Stats {
    int places = 0, jumps = 0, walked = 0, stalls = 0, hands = 0;  // walked: the game would have jumped
    float lead = 0;  // the longest one given up, m
};

inline double length(const float v[3]) { return std::sqrt(double(v[0]) * v[0] + double(v[1]) * v[1] + double(v[2]) * v[2]); }

// One character that another game moves.
class Copy {
  public:
    void clear(const Settings& s) {
        *this = Copy{};
        m_smooth = s.smooth;
    }
    // Our game ran it until now. `speed`: how it walked, null when that is not known (it has just been made).
    void leaves_us(const float* speed, const Settings& s) {
        clear(s);
        if (!speed) return;
        m_handed = true;
        std::copy(speed, speed + 3, m_speed);
    }
    // Its places come from another game than before. (The first one after leaves_us is no change.)
    void runner(uint32_t changes) {
        if (m_runners_known && changes != m_runners && m_last > 0) m_handed = true;
        m_runners = changes;
        m_runners_known = true;
    }

    // A place has come, and the game has reckoned with it. Changes `w`.
    void place(Walk* w, const Frames& frames, double now, const Settings& s) {
        double gap = w->since;
        float way[3], turn[3];
        for (int i = 0; i < 3; ++i) {
            way[i] = static_cast<float>(w->at_once ? w->go[i] : w->go[i] * gap * w->slack);
            turn[i] = static_cast<float>(w->turn_at_once ? w->turn[i] : w->turn[i] * gap);
        }
        ++m_stats.places;
        const bool follows = m_last > 0 && now - m_last < kGapMost, handed = m_handed;
        const bool seldom = w->enemy && std::max(w->every, m_every) >= kSeldomLooked, back = seldom && w->every < m_every && w->seen < kJustSeen;
        m_handed = false;
        m_every = w->every;
        if (!(gap > 0) || gap > kGapMost || !(w->limit > 0)) {  // the game's word holds
            m_stats.jumps += w->at_once;
            stand_at(w->to, now);
            return;
        }
        if (seldom && follows && now > m_last) gap = now - m_last;
        if (s.own_rate) {
            m_handed = false;
            walk_what_is_no_jump(w, way, gap, follows, seldom, frames, now, s);
            return;
        }
        const bool would_jump = w->at_once;
        float step[3];
        for (int i = 0; i < 3; ++i) step[i] = follows ? w->to[i] - m_to[i] : 0.0f;
        const bool stands = follows && length(step) < kStood;
        // Who stands is named four times a second, and its first step then comes at any time: neither gap is a late place.
        if (m_mean <= 0) m_mean = std::min(gap, 1.5 * s.period);
        const bool rested = !handed && w->enemy && follows && (m_stands > 0 || stands) && gap > 1.5 * m_mean && length(step) < kFirstStep;
        if (!rested && !handed && follows && !seldom) {
            m_stats.stalls += m_cover > 0 && gap > m_cover + 0.004;
            learn(gap, frames, now, s);
        } else if (!s.dynamic) {
            m_smooth = s.smooth;
        }
        const double time = rested ? m_mean : std::max(gap, m_mean);
        const double cover = back ? m_mean + m_smooth : std::max(rested || handed ? 0.0 : gap * w->slack, time + m_smooth);

        const double speed = follows || handed ? std::min(length(m_speed), 2.0 * w->limit) : 0.0;
        if (handed && !back) begin_lead(way, turn, cover, now);
        const float left = m_lead_for > 0 ? static_cast<float>(std::max(0.0, 1.0 - (now - m_lead_at) / m_lead_for)) : 0.0f;
        if (left <= 0) m_lead_for = 0;
        for (int i = 0; i < 3; ++i) {
            m_to[i] = w->to[i];
            way[i] += m_lead[i] * left;
            w->to[i] += m_lead[i] * left;
        }
        const double metres = length(way);
        // Who has stood is told four times a second: a warp then comes after 0.25 s, in which 16 m/s are 4 m. The usual gap counts for
        // it. Not for one that its own game moves every 30th frame: it too is told again without having moved, but once between two
        // long steps (at 30 frames a second three times), and those steps are walked.
        const bool stood = m_stands > 1 && now - m_strode > kSeldom;
        const double due = stood ? std::min(gap, m_mean) : gap;
        if (stands) {
            ++m_stands;
        } else {
            if (m_stands > 0 && length(step) >= kFirstStep) m_strode = now;
            m_stands = 0;
        }
        m_last = now;
        m_cover = cover;
        for (int i = 0; i < 3; ++i) {
            if (follows && !handed) m_speed[i] = static_cast<float>(step[i] / time);
        }

        w->at_once = back || metres - speed * cover > w->limit * std::max(due, kJumpGap);
        if (w->at_once) m_lead_for = 0;
        if (w->at_once && !back) {
            ++m_stats.jumps;
            std::fill(m_speed, m_speed + 3, 0.0f);  // (what a jump covered is no speed)
        }
        m_stats.walked += would_jump && !w->at_once;
        for (int i = 0; i < 3; ++i) w->go[i] = w->at_once ? way[i] : metres < 0.001 ? 0.0f : static_cast<float>(way[i] / cover);

        if (w->enemy) {  // (a player's turn that is made at once is the game's word: a certain state of theirs)
            turn[1] += m_lead_turn * left;
            w->facing += m_lead_turn * left;
            w->turn_at_once = back || std::fabs(turn[1]) > kQuarter;
        }
        for (int i = 0; i < 3; ++i) w->turn[i] = w->turn_at_once ? turn[i] : static_cast<float>(turn[i] / cover);
    }

    double smoothing() const { return m_smooth; }
    double cover() const { return m_cover; }
    double last() const { return m_last; }  // when a place last came, 0: none yet
    double jitter() const { return m_jitter; }
    double tail() const { return m_tail; }
    double mean() const { return m_mean; }
    Stats take_stats() {
        const Stats s = m_stats;
        m_stats = {};
        return s;
    }

  private:
    // The game's own rate. Its test is way / gap > +A0h: a place that comes after 67 ms, with a third of the last way still to go,
    // put a gallop of 12 m/s down at once (1.34 m, seven times in six seconds; recorded 2026-12-24). The way that the walk explains
    // is taken off first, and such a way gets the time that places usually take. All else is as the game has reckoned it.
    void walk_what_is_no_jump(Walk* w, const float way[3], double gap, bool follows, bool seldom, const Frames& frames, double now, const Settings& s) {
        if (m_mean <= 0) m_mean = std::min(gap, 1.5 * s.period);
        if (follows && !seldom) learn(gap, frames, now, s);
        const double time = std::max(gap, m_mean), cover = time * w->slack;
        const double speed = follows ? std::min(length(m_speed), 2.0 * w->limit) : 0.0;
        const bool jump = w->at_once && length(way) - speed * cover > w->limit * std::max(gap, kJumpGap);
        if (w->at_once && !jump) {
            w->at_once = false;
            for (int i = 0; i < 3; ++i) w->go[i] = static_cast<float>(way[i] / cover);
            ++m_stats.walked;
        }
        m_stats.jumps += jump;
        for (int i = 0; i < 3; ++i) {
            m_speed[i] = follows && !jump ? static_cast<float>((w->to[i] - m_to[i]) / time) : 0.0f;
            m_to[i] = w->to[i];
        }
        m_last = now;
    }

    void stand_at(const float to[3], double now) {
        std::copy(to, to + 3, m_to);
        std::fill(m_speed, m_speed + 3, 0.0f);
        m_last = now;
        m_cover = 0;
        m_lead_for = 0;
        m_stands = 0;
    }

    // The gaps teach the margin: their jitter, or the latest a place came lately, whichever is more; up fast and down slowly.
    // What our own frames do to them is left out (half a frame always, a slow frame of ours whole, a long one not looked at).
    void learn(double gap, const Frames& frames, double now, const Settings& s) {
        const double frame = frames.around(now);
        if (!frames.is_long(frame)) {
            const bool slow = frames.is_slow(frame);
            const double d = std::max(-kOutlier, std::min(kOutlier, gap - m_mean));
            m_jitter += (std::max(0.0, std::fabs(d) - 0.5 * frame) - m_jitter) / 16.0;
            m_mean += d / 16.0;
            const double over = std::min(d - (slow ? frame : 0.5 * frame), std::max(2.0 * m_mean, kTailCapMin));
            m_tail = std::max(m_tail * std::exp(-gap * kLn2 / kTailHalfLife), over);
        }
        if (!s.dynamic) {
            m_smooth = s.smooth;
            return;
        }
        const double want = std::max(kDynMin, std::min(kMaxSmoothing / 1000.0, std::max(kJitterGain * m_jitter, m_tail) + kJitterFloor));
        const double dt = std::min(gap, 0.5);
        m_smooth = want > m_smooth ? std::min(want, m_smooth + kRiseRate * dt) : std::max(want, m_smooth - kFallRate * dt);
    }

    // How far we are ahead of the new runner: where we are and what we would have walked on, against where it has it.
    void begin_lead(const float way[3], const float turn[3], double cover, double now) {
        float lead[3];
        for (int i = 0; i < 3; ++i) lead[i] = static_cast<float>(m_speed[i] * cover) - way[i];
        const double metres = length(lead);
        ++m_stats.hands;
        m_lead_for = 0;
        if (metres > kLeadMost) return;
        std::copy(lead, lead + 3, m_lead);
        m_lead_turn = std::fabs(turn[1]) > kQuarter ? 0.0f : -turn[1];
        m_lead_at = now;
        m_lead_for = std::max(kLeadLeast, std::min(kLeadLongest, metres));
        m_stats.lead = std::max(m_stats.lead, static_cast<float>(metres));
    }

    float m_to[3] = {};     // the newest place, as it came
    float m_speed[3] = {};  // of the places, m/s
    double m_last = 0;
    double m_mean = 0, m_jitter = 0, m_tail = 0, m_smooth = 0;
    double m_cover = 0;   // the time that the newest way is given
    int m_every = 1;       // Walk::every at the last place
    int m_stands = 0;      // so many places in a row, up to the newest, were where the one before was
    double m_strode = -kSeldom;  // when it last made a long step out of standing
    bool m_handed = false;
    uint32_t m_runners = 0;
    bool m_runners_known = false;
    float m_lead[3] = {}, m_lead_turn = 0;
    double m_lead_at = 0, m_lead_for = 0;
    Stats m_stats;
};

// Whose word about an enemy holds. While it changes hands, the old runner's places still come for a moment, between the new
// one's: they are not taken.
class Runners {
  public:
    static constexpr double kOld = 0.5;  // s
    // A place of `who` has come from the game of `from`. False: it is the old runner's.
    bool takes(uint64_t who, uint64_t from, double now) {
        Who& w = m_who[who];
        if (w.runner == from) return true;
        if (w.before == from && now - w.at < kOld) return false;
        w = {from, w.runner, now, w.changes + (w.runner != 0)};
        return true;
    }
    uint32_t changes(uint64_t who) const {
        const auto it = m_who.find(who);
        return it == m_who.end() ? 0 : it->second.changes;
    }
    void clear() { m_who.clear(); }
    size_t known() const { return m_who.size(); }

  private:
    struct Who {
        uint64_t runner = 0, before = 0;
        double at = 0;
        uint32_t changes = 0;
    };
    std::unordered_map<uint64_t, Who> m_who;
};

// ---------------------------------------------------------------- the packet of places
// {u8 how many, then for each: the character (u32, then u16 << 3 | u8), its place and facing in 12 bytes, and 16 more when its
// last two bytes (what it stands on) are not below 0}: 4E2CF0 writes it, 4DC3C0 and CA8490 read it.
constexpr int kNameBytes = 7, kPlaceBytes = 12, kOnBytes = 16;

inline uint64_t name_of(uint32_t block, uint32_t set) { return block | static_cast<uint64_t>(set & 0x7FFFF) << 32; }

// Goes through a packet and takes those out that `takes(name)` refuses. Its new size; a packet that is not as it should be
// stays as it is (the game knows what to do with it).
template <class Takes>
int filter(uint8_t* packet, int size, Takes&& takes, int* taken_out) {
    const int n = size > 0 ? packet[0] : 0;
    int at = 1;
    for (int i = 0; i < n; ++i) {
        if (at + kNameBytes + kPlaceBytes > size) return size;
        const int16_t on = static_cast<int16_t>(packet[at + kNameBytes + 8] | packet[at + kNameBytes + 9] << 8);
        at += kNameBytes + kPlaceBytes + (on < 0 ? 0 : kOnBytes);
    }
    if (at > size) return size;
    int from = 1, to = 1, left = 0;
    for (int i = 0; i < n; ++i) {
        const uint8_t* p = packet + from;
        const uint32_t block = p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
        const uint32_t set = static_cast<uint32_t>(p[4] | p[5] << 8) << 3 | (p[6] & 7);
        const int16_t on = static_cast<int16_t>(p[kNameBytes + 8] | p[kNameBytes + 9] << 8);
        const int bytes = kNameBytes + kPlaceBytes + (on < 0 ? 0 : kOnBytes);
        if (takes(name_of(block, set))) {
            if (to != from) std::copy(p, p + bytes, packet + to);
            to += bytes;
            ++left;
        } else {
            ++*taken_out;
        }
        from += bytes;
    }
    packet[0] = static_cast<uint8_t>(left);
    return to;
}

}  // namespace coop::netwalk
