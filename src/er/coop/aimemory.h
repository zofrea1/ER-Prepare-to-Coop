// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what an enemy's AI remembers goes with the enemy when another player's game begins to run it.
//
// In a session one game runs an enemy, and which one changes every few seconds. Its target, its health and its effects are told
// to everybody by the game. What its script remembers is not. Each game keeps its own of that, and only the one that runs the enemy
// writes it and lets its clocks run:
//
//   - numbers of the script (64). Messmer's say which of his great attacks have been used: they come once in a fight. In a
//     game that has not run him yet they stand at 0, so they come once more at each player who gets him.
//   - timers (16), counted down. Maliketh counters no more than once in 15 seconds.
//   - when each attack was last begun: a script gives an attack that has not cooled down next to no weight.
//
// So the game that runs an enemy tells the others what changes in there, as it changes, and all of it to whoever has just
// loaded the enemy. The others write it into their own copy of it, and let the clocks run on. When the game hands one of them the enemy, its
// AI knows what it would know with a single player. (A message in the moment of the change would come too late: the new game
// chooses the first attack in the same frame. And the numbers cannot be read off the enemy's motions, as its attacks could.)
//
// One thing more is each game's own: whether the enemy is in a fight. Each time its AI goes into battle (2DA8F0), as in a game that
// gets it for the first time, the game calls the script's Initialize (324D06): 45 scripts set their numbers and timers back there,
// Maliketh's among them. But it is no new fight. So between Initialize and the first choice (324D1A) these are put back, if the
// last runner had the enemy in battle a moment ago (`begun`). The rest of Initialize each game needs for itself.
//
// Not carried over: the attack chain that runs (the game plans anew at each change), and the numbers that have a name instead of a place
// (er-port\runner-study.md 3c). Nothing here changes who runs an enemy, or when that changes. An invader has no part in it.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace coop::aimemory {

void install();
void tick();
void world_put_back();           // the game's reset begins: every fight from now on is a new one
void fight_lost(uint64_t name);  // of this boss, and the world stays as it is: it remembers nothing of it
#if FPSU_DIAGNOSTICS
void set_on(bool on);  // `cooldowns 0|1`
double heard_ago(uint64_t name);  // seconds since another game last told of this enemy; -1: never in this visit
#endif

// ---------------------------------------------------------------- the memory (tests\er_aimemory_test.h plays all of it)
constexpr int kNumbers = 64, kTimers = 16, kAttacks = 128;
constexpr float kLongest = 3600;  // the game counts an attack's seconds no further (2BD140)

struct Attack {
    int32_t number;
    float passed;  // seconds since it was begun
};
// One thing of it, as a message has it.
enum What : uint8_t { kNumber = 0, kTimer = 1, kAttack = 2, kBattle = 3 };
#pragma pack(push, 1)
struct Entry {
    uint8_t what;
    int32_t which;   // the number's or the timer's place, or the attack
    uint32_t value;  // the number as it is; a timer's seconds left or an attack's seconds, a float; 1: it is in battle
};
#pragma pack(pop)
static_assert(sizeof(Entry) == 9);
inline uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}
inline float seconds(uint32_t u) {
    float f;
    std::memcpy(&f, &u, sizeof(f));
    return f;
}

struct Memory {
    std::array<uint32_t, kNumbers> number{};
    std::array<float, kTimers> timer{};  // seconds left, 0: not running
    std::vector<Attack> attack;
    bool battle = false;  // it is in a fight (its AI's state is 6). Read, never written

    bool empty() const {
        return attack.empty() && std::all_of(number.begin(), number.end(), [](uint32_t n) { return n == 0; }) &&
               std::all_of(timer.begin(), timer.end(), [](float t) { return t <= 0; });
    }
    const Attack* find(int32_t which) const {
        for (const Attack& a : attack) {
            if (a.number == which) return &a;
        }
        return nullptr;
    }
    // The clocks run, as 2D4DD0 and 2BD140 let them. True: there was one.
    bool pass(float dt) {
        bool any = false;
        for (float& t : timer) {
            if (t > 0) t = std::max(t - dt, 0.0f), any = true;
        }
        for (Attack& a : attack) a.passed = std::min(a.passed + dt, kLongest), any = true;
        return any;
    }
    void take(const Entry& e) {
        const float t = seconds(e.value);
        if (e.what == kNumber && e.which >= 0 && e.which < kNumbers) number[e.which] = e.value;
        if (e.what == kBattle) battle = e.value != 0;
        if (e.what == kNumber || e.what == kBattle || !(t >= 0 && t <= 1e9f)) return;  // (and no NaN)
        if (e.what == kTimer && e.which >= 0 && e.which < kTimers) timer[e.which] = t;
        if (e.what != kAttack) return;
        for (Attack& a : attack) {
            if (a.number == e.which) return void(a.passed = t);
        }
        if (attack.size() < kAttacks) return attack.push_back({e.which, t});
        // (full: the oldest goes. No enemy has so many.)
        *std::max_element(attack.begin(), attack.end(), [](const Attack& a, const Attack& b) { return a.passed < b.passed; }) = {e.which, t};
    }
};

// ... where the game has it: in the AI (CSAiThink).
constexpr uintptr_t kTimersAt = 0x8C, kNumbersAt = 0x6CC, kAttacksAt = 0xDF10;  // (303A70, 303830, 303BA0)
constexpr uintptr_t kTargetingAt = 0xC950, kState = 0x30C;                         // what it goes for: its state, 6 is battle (33B130)
constexpr uintptr_t kFightAt = 0xD980;                                             // the script's fight (2DA8F0, 2DA1B0)
constexpr uintptr_t kLast = 0xC, kCount = 0x14, kRows = 0x18;                      // the attacks': the last one, how many, the rows
struct Row {  // as 2BCE50 makes one
    int32_t number;
    float passed;
    float none[2] = {-1, -1};
    uint8_t kind = 0, there = 1, unused[2] = {};
};
static_assert(sizeof(Row) == 0x14);

// `Io`: guarded read(address, out, n) and write(address, in, n), false when it cannot.
template <class Io>
bool read(const Io& io, uintptr_t ai, Memory* m) {
    int32_t count = 0;
    if (!ai || !io.read(ai + kNumbersAt, m->number.data(), sizeof(m->number)) || !io.read(ai + kTimersAt, m->timer.data(), sizeof(m->timer)) ||
        !io.read(ai + kAttacksAt + kCount, &count, sizeof(count)) || count < 0 || count > kAttacks) {
        return false;
    }
    for (float& t : m->timer) t = t > 0 ? t : 0;  // (one that has run out stands a little below 0)
    Row row[kAttacks];
    if (count && !io.read(ai + kAttacksAt + kRows, row, count * sizeof(Row))) return false;
    m->attack.clear();
    for (int i = 0; i < count; ++i) m->attack.push_back({row[i].number, row[i].passed});
    uintptr_t targeting = 0;
    int32_t state = 0;
    m->battle = io.read(ai + kTargetingAt, &targeting, sizeof(targeting)) && targeting && io.read(targeting + kState, &state, sizeof(state)) && state == 6;
    return true;
}
// What the script's Initialize sets back.
template <class Io>
bool write_script(const Io& io, uintptr_t ai, const Memory& m) {
    return io.write(ai + kNumbersAt, m.number.data(), sizeof(m.number)) && io.write(ai + kTimersAt, m.timer.data(), sizeof(m.timer));
}
template <class Io>
bool write(const Io& io, uintptr_t ai, const Memory& m) {
    Row row[kAttacks];
    const int32_t count = static_cast<int32_t>(std::min<size_t>(m.attack.size(), kAttacks));
    int32_t last = 0;
    float least = kLongest + 1;
    for (int i = 0; i < count; ++i) {
        row[i] = Row{m.attack[i].number, m.attack[i].passed};
        if (m.attack[i].passed < least) least = m.attack[i].passed, last = m.attack[i].number;
    }
    // (the rows first: a reader never finds more of them than there are)
    return (!count || io.write(ai + kAttacksAt + kRows, row, count * sizeof(Row))) &&
           io.write(ai + kAttacksAt + kCount, &count, sizeof(count)) && io.write(ai + kAttacksAt + kLast, &last, sizeof(last)) &&
           write_script(io, ai, m);
}

// ---------------------------------------------------------------- who tells whom
// What one game says of one enemy: what has changed, or (`whole`) all that is not empty. `ask`: it has just been loaded here,
// please tell all; whoever runs it answers, and with `ours` (it is run here) whoever has a copy.
struct Word {
    uint64_t enemy = 0;
    bool whole = false, ask = false, ours = false;
    std::vector<Entry> entries;
    uint64_t to = 0;  // for this one only; 0: for all
};

class Minds {
public:
    static constexpr float kOff = 0.25f;         // seconds: a clock that is less off is no news
    static constexpr double kWhole = 10.0;       // all of it so often while there is news, whatever was missed
    static constexpr double kSettled = 1.0;      // ... and so long after we have got an enemy
    static constexpr double kLate = 2.0;         // so long after that its last runner is still heard
    static constexpr double kGone = 1.0;         // not seen for so long: not loaded any more, or a load has made it anew
    static constexpr double kApart = 0.1;        // from one word about an enemy to the next
    static constexpr double kFirst = 5.0;        // we have moved it for so long: a battle that begins later is a new fight
    static constexpr double kStands = 60.0;      // ... and when it has not moved, at the latest so long after we got it
    static constexpr double kMost = 40.0;        // words a second about all enemies together, and at once
    static constexpr double kIdle = 20.0;        // ... of which the ones that fight nobody leave so many

    // An enemy that is loaded here: once a frame when we run it, else some ten times a second. `m`: what stands in its AI.
    // `stands`: the game does not move it now (its AI is not stepped). True: `m` is to be written back.
    bool look(uint64_t enemy, bool runs, bool stands, Memory* m, double now, std::vector<Word>* say) {
        One& e = all_[enemy];
        const bool fresh = !e.known || now - e.seen > kGone;
        if (fresh) e = One{}, e.known = true, say->push_back({enemy, false, true, runs, {}, 0});
        const float dt = fresh ? 0 : static_cast<float>(now - e.seen);
        refill(now);
        if (!runs) {
            lost(enemy, &e, *m, dt, say);
            e.seen = now;
            const bool any = m->pass(dt);  // its clocks stand here, and run where it is run
            e.last = *m;
            answer(enemy, &e, *m, now, say);
            return any;
        }
        if (fresh) {
            e.ran = e.heard = true, e.since = e.got_at = now, e.whole = now + kWhole;  // (nothing is told yet)
            e.got = *m;
        } else {
            if (e.ran) count(&e, *m, dt);
            else got(&e, now);
            if (e.unknown) say->push_back({enemy, false, true, true, {}, 0});
            e.unknown = false;
        }
        e.seen = now;
        e.last = *m;
        if (stands) e.until = std::max(e.until, std::min(e.until + dt, e.since + kStands));
        if (now > e.until) e.carry = false;
        m->battle = m->battle || e.carry;  // (it goes on, only this game's AI may not be so far)
        if (now < e.next) return false;
        Word w{enemy, false, false, false, news(e.told, *m), 0};
        e.changed = e.changed || !w.entries.empty();
        w.whole = now >= e.whole && (e.asked || e.changed) && (m->battle || !m->empty());
        for (const Attack& a : e.told.attack) w.whole = w.whole || !m->find(a.number);  // the game has emptied it: a rest
        if ((!w.whole && w.entries.empty()) || left_ < (m->battle ? 1 : kIdle)) return false;
        if (w.whole) w.entries = news(Memory{}, *m), e.whole = now + kWhole, e.asked = e.changed = false, e.behind = 0;
        e.next = now + kApart;
        tell(std::move(w), &e, say);
        return false;
    }
    // Another game's word of an enemy that is loaded here. True: `m` is to be written back.
    bool hear(const Word& w, uint64_t from, bool runs, Memory* m, double now, std::vector<Word>* say) {
        const auto it = all_.find(w.enemy);
        One* const e = it == all_.end() ? nullptr : &it->second;
        if (w.ask) {
            if (e && e->ran) e->whole = now, e->asked = true;  // (at the next look)
            if (e && w.ours) e->asker = from, e->asker_until = now + kLate;
            return false;
        }
        if (e && w.whole) e->heard = true;
        if (!runs || !e) {
            if (e) {
                const float dt = static_cast<float>(now - e->seen);
                lost(w.enemy, e, *m, dt, say);
                m->pass(dt);
                e->seen = now;
                if (w.whole) e->battle = false;
            }
            if (w.whole) *m = Memory{};
            for (const Entry& one : w.entries) {
                m->take(one);
                if (e && one.what == kBattle) e->battle = one.value != 0;
            }
            if (e) e->last = *m;
            return true;
        }
        // It is ours since just now, and this is what its last runner did with it at the very end. What we have done since stands.
        if (!e->ran) got(e, now);  // (in this very frame)
        if (now - e->since > kLate) return false;
        e->got.pass(static_cast<float>(now - e->got_at));
        e->got_at = now;
        bool any = false;
        for (const Entry& one : w.entries) {
            bool older = false;
            if (one.what == kNumber) {
                older = one.which >= 0 && one.which < kNumbers && m->number[one.which] == e->got.number[one.which];
            } else if (one.what == kTimer) {
                older = one.which >= 0 && one.which < kTimers && std::fabs(m->timer[one.which] - e->got.timer[one.which]) < kOff;
            } else if (one.what == kAttack) {
                const Attack* const a = m->find(one.which);
                older = !a || a->passed > seconds(one.value);
            } else if (one.what == kBattle) {
                e->battle = one.value != 0;
                e->carry = e->battle;
                e->until = now + kFirst;
            }
            if (older) m->take(one), e->got.take(one), e->told.take(one), any = true;
        }
        if (any) e->last = *m;
        return any;
    }
    // The script's Initialize has just been called for an enemy here, and it has not chosen yet. `m`: what stands there after it.
    // True: the numbers and timers of `m` are to be written back, for the fight is not new.
    bool begun(uint64_t enemy, Memory* m, double now) {
        const auto it = all_.find(enemy);
        if (it == all_.end()) return false;
        One& e = it->second;
        if (!e.ran) got(&e, now);  // (in this very frame)
        const bool carry = e.carry;  // (and again, if it loses its target for a moment: up to `until` it is the same fight)
        if (carry) m->number = e.last.number, m->timer = e.last.timer;  // (as they stood a frame ago)
        e.last.number = e.got.number = m->number;  // (a word of the last runner that is still under way comes on top of these)
        e.last.timer = m->timer;
        e.got.pass(static_cast<float>(now - e.got_at));
        e.got.timer = m->timer;
        e.got_at = now;
        return carry;
    }
    // The world is put back: whatever an AI still says, the next fight is a new one.
    void put_back() {
        for (auto& one : all_) one.second.battle = one.second.carry = false;
    }
    // A fight with it is lost, and the game does not put it back. `m`: what stands in its AI, to be written back: nothing.
    void lost_fight(uint64_t enemy, Memory* m) {
        *m = Memory{};
        const auto it = all_.find(enemy);
        if (it != all_.end()) it->second.battle = it->second.carry = false;
    }
    // After the looks at all of them.
    void looked(double now) {
        for (auto it = all_.begin(); it != all_.end();) it = now - it->second.seen > kGone ? all_.erase(it) : std::next(it);
    }
    void clear() { all_.clear(); }

private:
    struct One {
        bool known = false;
        bool ran = false;              // by us, at the last look
        double seen = 0, since = 0;    // ... and since when
        double whole = 0, next = 0;    // when all of it is told next; nothing before then
        bool asked = false;            // all of it is to be told then, else only if something has changed since the last time
        bool changed = false;
        bool heard = false;            // it was ours, or somebody has told us all of it, since it was loaded
        bool unknown = false;          // ... nobody had when we got it: to be asked for
        float behind = 0, stood = 0;   // the copies' clocks have run so much further than ours; ours have stood so long
        Memory last;                   // as it stood here at `seen`
        Memory told;                   // what the others have of us, its clocks counted on as the AI's are
        Memory got;                    // as we got it, at `got_at`
        double got_at = 0;
        bool battle = false;           // its last runner had it in battle
        bool carry = false;            // ... and an Initialize here is no new fight, up to `until`
        double until = 0;
        uint64_t asker = 0;            // who wants to hear all of it, up to `asker_until`
        double asker_until = 0;
    };
    static std::vector<Entry> news(const Memory& told, const Memory& now) {
        std::vector<Entry> all;
        for (int i = 0; i < kNumbers; ++i) {
            if (now.number[i] != told.number[i]) all.push_back({kNumber, i, now.number[i]});
        }
        for (int i = 0; i < kTimers; ++i) {
            if (std::fabs(now.timer[i] - told.timer[i]) > kOff) all.push_back({kTimer, i, bits(now.timer[i])});
        }
        for (const Attack& a : now.attack) {
            const Attack* const before = told.find(a.number);
            if (!before || std::fabs(a.passed - before->passed) > kOff) all.push_back({kAttack, a.number, bits(a.passed)});
        }
        if (now.battle != told.battle) all.push_back({kBattle, 0, now.battle});
        return all;
    }
    // The clocks of an AI run only when the game moves the enemy: not at all, or every 30th frame, when nobody here sees it. All of
    // them have gone on by the same time then; what stands apart from that the script has done. -1: no clock tells.
    static float went(const Memory& before, const Memory& now, float most) {
        float by = -1;
        for (const Attack& a : now.attack) {  // (an attack that has begun anew is back at 0)
            const Attack* const b = before.find(a.number);
            if (b && a.passed < kLongest && a.passed >= b->passed && a.passed - b->passed <= most) by = std::max(by, a.passed - b->passed);
        }
        if (by >= 0) return by;
        for (int i = 0; i < kTimers; ++i) {  // (a script can set one to anything)
            const float d = before.timer[i] - now.timer[i];
            if (now.timer[i] > 0 && d >= 0 && d <= most && (by < 0 || d < by)) by = d;
        }
        return by;
    }
    static void count(One* e, const Memory& m, float dt) {
        const float by = went(e->last, m, e->stood + dt + 0.05f), step = by < 0 ? dt : by;
        e->stood = step > 0 ? 0 : e->stood + dt;
        e->behind += dt - step;
        e->told.pass(step);
    }
    void refill(double now) {
        left_ = std::min(left_ + std::max(now - filled_, 0.0) * kMost, kMost);
        filled_ = now;
    }
    void tell(Word&& w, One* e, std::vector<Word>* say) {
        if (w.whole) e->told = Memory{};
        for (const Entry& one : w.entries) e->told.take(one);
        if (!w.whole && w.entries.empty()) return;
        left_ = std::max(left_ - 1, 0.0);
        say->push_back(std::move(w));
    }
    // We run it now, as its last runner has told it to us and to the others. What stands there differently by now we have done.
    static void got(One* e, double now) {
        e->last.pass(static_cast<float>(now - e->seen));
        e->seen = now;
        e->last.battle = e->battle;
        e->ran = true;
        e->since = e->got_at = now;
        e->unknown = !e->heard;
        e->whole = now + (e->heard ? kSettled : kLate);  // (ours would empty a copy that knows more: first the answer)
        e->heard = true;
        e->asked = true;
        e->behind = e->stood = 0;
        e->got = e->told = e->last;
        e->carry = e->battle;
        e->until = now + kFirst;
    }
    // Another game runs it now: what we did last and nobody knows.
    void lost(uint64_t enemy, One* e, Memory m, float dt, std::vector<Word>* say) {
        if (!e->ran) return;
        count(e, m, dt);
        m.battle = m.battle || e->carry;
        e->ran = e->carry = false;
        e->battle = m.battle;
        Memory told = e->told;
        if (std::fabs(e->behind) > kOff) {  // (the clocks of the copies are wrong: all of them)
            told.attack.clear();
            for (int i = 0; i < kTimers; ++i) told.timer[i] = m.timer[i] > 0 ? -1.0f : 0;
        }
        tell({enemy, false, false, false, news(told, m), 0}, e, say);
    }
    // A game that has just loaded it and runs it at once: only we others know what it was.
    void answer(uint64_t enemy, One* e, Memory m, double now, std::vector<Word>* say) {
        if (!e->asker) return;
        if (now > e->asker_until || (m.empty() && !e->battle)) return void(e->asker = 0);
        if (left_ < 1) return;
        m.battle = e->battle;
        left_ -= 1;
        say->push_back({enemy, true, false, false, news(Memory{}, m), e->asker});
        e->asker = 0;
    }
    std::unordered_map<uint64_t, One> all_;
    double left_ = kMost, filled_ = 0;
};

}  // namespace coop::aimemory
