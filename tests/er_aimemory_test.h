// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: what an enemy's AI remembers when another player's game begins to run it (src/er/coop/aimemory.h). Two or
// three games, each with its own copy of the AI's memory as the game lays it out, links with delay, and an enemy whose script
// has what the bosses' scripts have: a great attack that comes once in a fight (Messmer, 513000: number 2), attacks with a
// cooldown (all of them), and a counter with a timer of its own (Maliketh, 211000: timer 1). Its Initialize sets the first and
// the last back, as 45 scripts do, and the game calls it when an AI goes into battle.
#include "../src/er/coop/aimemory.h"
#include "../src/er/coop/chrname.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <random>
#include <vector>

namespace aimemory_test {

using namespace coop::aimemory;

constexpr uint64_t kEnemy = 0x1000000A'3C2C2400;
constexpr double kFrame = 1.0 / 60;
constexpr int kFights = 12;

// The AI (CSAiThink) as the game has it, and what the game does with it there.
struct Think {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0xEA00, 0xCD), targeting = std::vector<uint8_t>(0x320, 0xCD);
    template <class T>
    T& at(uintptr_t offset) { return *reinterpret_cast<T*>(bytes.data() + offset); }
    uintptr_t address() { return reinterpret_cast<uintptr_t>(bytes.data()); }
    Think() { reset(); }
    void reset() {  // 2BF6C0, 2BCC70
        std::memset(&at<uint8_t>(0x6CC), 0, 0x100);
        std::memset(&at<uint8_t>(0x8C), 0, 0x40);
        std::memset(&at<uint8_t>(0xDF18), 0, 0xA18);
        at<const uint8_t*>(0xC950) = targeting.data();
        state(0) = state(4) = 0;    // 33A6C0
        at<uint16_t>(0xD988) = 1;  // 2D8500
    }
    int& state(int off) { return *reinterpret_cast<int*>(targeting.data() + 0x30C + off); }
    void goes_on(bool battle) {  // the step of the AI: 33B..., 2DA8F0
        state(4) = state(0);
        state(0) = battle ? 6 : 0;
        const bool now = state(4) != state(0) && battle;
        if (!at<uint8_t>(0xD988)) return;
        at<uint8_t>(0xD989) = now;
        if (now) at<uint8_t>(0xD988) = 0;
    }
    // 324C80 before the script's Activate: its Initialize is due. (2DA1B0 comes after it, and our part with it.)
    bool initializes() { return at<uint8_t>(0xD989) && state(0) == 6; }
    void clocks(float dt) {  // 2D4DD0, 2BD140
        for (int i = 0; i < 16; ++i) {
            float& t = at<float>(0x8C + i * 4);
            if (t > 0) t -= dt;
        }
        for (int i = 0; i < at<int>(0xDF24); ++i) {
            float& t = at<float>(0xDF10 + 0x1C + i * 0x14);
            t = std::fmin(t + dt, 3600.0f);
        }
    }
    void begun(int attack) {  // 2BCE50, for a table that is not full
        int i = 0;
        while (i < at<int>(0xDF24) && at<int>(0xDF28 + i * 0x14) != attack) ++i;
        const uintptr_t row = 0xDF28 + i * 0x14;
        if (i == at<int>(0xDF24)) {
            ++at<int>(0xDF24);
            at<int>(row) = attack;
            at<float>(row + 8) = at<float>(row + 12) = -1;
            at<uint16_t>(row + 16) = 0x100;
        }
        at<float>(row + 4) = 0;
        at<int>(0xDF1C) = attack;
    }
    float passed(int attack) {  // 2BCD10: never is a very long time
        for (int i = 0; i < at<int>(0xDF24); ++i) {
            const uintptr_t row = 0xDF28 + i * 0x14;
            if (at<int>(row) == attack && at<uint8_t>(row + 17)) return at<float>(row + 4);
        }
        return 3.4e38f;
    }
    uint32_t& number(int i) { return at<uint32_t>(0x6CC + i * 4); }
    float& timer(int i) { return at<float>(0x8C + i * 4); }
};
struct Direct {
    bool read(uintptr_t at, void* out, size_t n) const { return std::memcpy(out, reinterpret_cast<const void*>(at), n), true; }
    bool write(uintptr_t at, const void* in, size_t n) const { return std::memcpy(reinterpret_cast<void*>(at), in, n), true; }
};

struct Fight {
    int games = 2;
    double way = 0.03;         // one way
    double hands = 4;          // it changes hands about so often
    double overlap = 0;        // the new game begins so long before the old one stops; below 0: after
    bool mend = true;
    double end = 180;
    double rest = -1;          // everybody rests then
    double joins = -1;         // the last game loads the enemy only then
    bool puts_back = true;     // our part between the script's Initialize and its choice
    double first = 0;          // no change of hands before this time
    double wakes = 0;          // so long after a game has got the enemy its AI goes into battle
    bool drops = false;        // ... each time, also when it was there before
    double loads = -1;         // the last game is in a load then, for five seconds
};
struct Came {
    int great = 0;             // the great attack, once in a fight
    float soonest = 1e9f;      // of the attacks with a cooldown of 12 s: the least time between two of the same
    float counters = 1e9f;     // ... between two counters
    int attacks = 0, changes = 0;
    int crossed = 0;           // acts that came again as the word of the first was still on its way
    size_t bytes = 0;          // sent by all
};
constexpr int kGreat = 3020, kCounter = 3016;

inline Came play(const Fight& f, int seed) {
    struct Letter {
        double at;
        Word word;
        uint64_t from;
    };
    struct Game {
        Think think;
        Minds minds;
        std::deque<Letter> in;
        bool here = true, runs = false, ran = false, away = false;
        double awake = 0;
        double look = 0;
        int lines = 0;
    };
    std::vector<std::unique_ptr<Game>> game;
    for (int i = 0; i < f.games; ++i) {
        game.push_back(std::make_unique<Game>());
        game.back()->look = i * 0.017;  // (they do not look in the same frame)
    }
    if (f.joins >= 0) game.back()->here = false;
    std::mt19937 dice(static_cast<unsigned>(seed));
    const auto random = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(dice); };
    Came came;
    std::vector<double> last(4000, -1e9);
    int owner = 0;
    game[0]->runs = true;
    double change = std::max(f.first, random(0.5, 1.5) * f.hands), next_act = 1.0, stops_at = -1, starts_at = -1;
    int stops = -1, starts = -1;
    bool rested = false;
    const auto say = [&](int from, std::vector<Word>& words) {
        for (const Word& w : words) {
            for (int to = 0; to < f.games; ++to) {
                if (to == from || (w.to && w.to != static_cast<uint64_t>(to + 1))) continue;
                game[to]->in.push_back({f.way, w, from + 1ull});
                came.bytes += 15 + w.entries.size() * sizeof(Entry);
            }
        }
        words.clear();
    };
    std::vector<Word> words;
    Memory m;
    const auto crossed = [&](int act, double now) { return now - last[act] < f.way + 3 * kFrame; };
    for (double now = 0; now < f.end; now += kFrame) {
        if (f.joins >= 0 && now >= f.joins && !game.back()->here) {
            game.back()->here = true;
            game.back()->think.reset();
        }
        if (f.rest >= 0 && now >= f.rest && !rested) {
            rested = true;
            for (auto& g : game) g->think.reset();
            std::fill(last.begin(), last.end(), -1e9);
        }
        if (f.loads >= 0) {
            Game& g = *game.back();
            const bool away = now >= f.loads && now < f.loads + 5;
            if (away && !g.away) {
                if (owner == f.games - 1) game[0]->runs = true, game[0]->awake = now + f.wakes, owner = 0, ++came.changes;
                g.runs = false, starts = stops = -1;
            }
            if (!away && g.away) g.think.reset();
            g.away = away, g.here = !away;
        }
        // the game gives it to another
        if (now >= change && starts < 0 && stops < 0) {
            int to = owner;
            const auto can = [&](int i) {  // (nobody gets what they have just loaded)
                return i < f.games - 1 || (now >= f.joins + 0.5 && (f.loads < 0 || now < f.loads - 0.5 || now >= f.loads + 5.5));
            };
            for (int i = 0; i < 100 && (to == owner || !can(to)); ++i) to = static_cast<int>(random(0, f.games - 0.001));
            if (!can(to)) to = owner;
            if (to != owner) stops = owner, starts = to;
            stops_at = now + (f.overlap > 0 ? f.overlap : 0);
            starts_at = now + (f.overlap < 0 ? -f.overlap : 0);
            owner = to;
            came.changes += stops >= 0;
            change = now + random(0.5, 1.5) * f.hands;
        }
        if (stops >= 0 && now >= stops_at) game[stops]->runs = false, stops = -1;
        bool plans = false;  // a new runner chooses in the same frame
        if (starts >= 0 && now >= starts_at) {
            game[starts]->runs = true, game[starts]->awake = now + f.wakes;
            plans = starts == owner, starts = -1;
        }
        for (int i = 0; i < f.games; ++i) {
            Game& g = *game[i];
            for (Letter& l : g.in) l.at -= kFrame;
            while (!g.in.empty() && g.in.front().at <= 0) {
                if (f.mend && g.here && read(Direct{}, g.think.address(), &m) &&
                    g.minds.hear(g.in.front().word, g.in.front().from, g.runs, &m, now, &words)) {
                    write(Direct{}, g.think.address(), m);
                }
                g.in.pop_front();
                say(i, words);
            }
            if (f.mend && g.here && (g.runs || g.ran || now >= g.look)) {
                g.look = now + 0.1;
                g.ran = g.runs;
                if (read(Direct{}, g.think.address(), &m) && g.minds.look(kEnemy, g.runs, false, &m, now, &words)) write(Direct{}, g.think.address(), m);
                g.minds.looked(now);
                say(i, words);
            }
            if (!g.here || !g.runs) continue;
            g.think.clocks(static_cast<float>(kFrame));  // (only where it runs)
            const bool fights = now >= g.awake || (!f.drops && g.think.state(0) == 6);
            g.think.goes_on(fights);
            if (!fights) continue;
            const bool new_fight = g.think.initializes();
            if (i != owner || (now < next_act && !plans && !new_fight)) continue;
            if (new_fight) {
                g.think.number(2) = 0;
                g.think.timer(1) = 0;
                g.think.at<uint8_t>(0xD988) = 1;
                if (f.mend && f.puts_back && read(Direct{}, g.think.address(), &m) && g.minds.begun(kEnemy, &m, now)) {
                    write_script(Direct{}, g.think.address(), m);
                }
            }
            // The script's next act. A chain that a change has cut is planned anew, so a change makes one sooner.
            next_act = now + random(1.5, 3.5);
            int act;
            if (now > 20 && g.think.number(2) == 0 && random(0, 1) < 0.9) {
                act = kGreat;
                g.think.number(2) = 1;
                crossed(act, now) ? void(++came.crossed) : void(++came.great);
            } else if (g.think.timer(1) <= 0 && random(0, 1) < 0.3) {
                act = kCounter;
                g.think.timer(1) = 15;
                if (crossed(act, now)) ++came.crossed;
                else came.counters = std::fmin(came.counters, static_cast<float>(now - last[act]));
            } else {
                std::vector<int> can;
                for (int a = 3000; a < 3008; ++a) {
                    if (g.think.passed(2000000 + a) >= 12) can.push_back(a);
                }
                if (can.empty()) continue;
                act = can[static_cast<size_t>(random(0, static_cast<double>(can.size()) - 0.001))];
                if (crossed(act, now)) ++came.crossed;
                else came.soonest = std::fmin(came.soonest, static_cast<float>(now - last[act]));
            }
            g.think.begun(2000000 + act);
            last[act] = now;
            ++came.attacks;
        }
    }
    return came;
}

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("  AI MEMORY: %s\n", what);
    };
    {   // the layout: what is read is what the game wrote, and what we write the game reads
        Think a, b;
        a.number(0) = 7, a.number(63) = bits(-1.5f), a.timer(0) = 12, a.timer(15) = 3, a.timer(4) = -0.01f;
        a.begun(2003003), a.clocks(2), a.begun(2003006);
        Memory m, n;
        check(read(Direct{}, a.address(), &m) && m.number[0] == 7 && m.number[63] == bits(-1.5f), "the numbers are read");
        check(m.timer[0] == 10 && m.timer[15] == 1 && m.timer[4] == 0, "the timers are read");
        check(m.attack.size() == 2 && m.find(2003003) && m.find(2003003)->passed == 2 && m.find(2003006)->passed == 0, "the attacks are read");
        std::vector<uint8_t> before = b.bytes;
        check(write(Direct{}, b.address(), m) && read(Direct{}, b.address(), &n) && n.number == m.number && n.timer == m.timer, "written and read again");
        check(b.passed(2003003) == 2 && b.passed(2003006) == 0 && b.at<int>(0xDF1C) == 2003006, "the game finds the attacks we wrote");
        b.begun(2003003);
        check(b.at<int>(0xDF24) == 2 && b.passed(2003003) == 0, "... and writes into the same row");
        const auto same = [&](size_t from, size_t to) { return std::memcmp(b.bytes.data() + from, before.data() + from, to - from) == 0; };
        check(same(0, 0x8C) && same(0xCC, 0x6CC) && same(0x7CC, 0xC950) && same(0xC958, 0xDF18) && same(0xDF10 + 0x18 + 0xA00, 0xEA00), "nothing beside it is touched");
        check(!m.battle, "it is in no fight");
        a.goes_on(true);
        check(read(Direct{}, a.address(), &m) && m.battle, "... and now it is");
        a.at<int>(0xDF24) = 129;
        check(!read(Direct{}, a.address(), &m), "a count that cannot be is no memory");
    }
    {   // words of another build, or broken ones
        Memory m;
        m.take({kNumber, 64, 1}), m.take({kNumber, -1, 1}), m.take({kTimer, 16, bits(1)}), m.take({kTimer, 0, 0x7FC00000}), m.take({9, 0, 1});
        m.take({kAttack, 5, bits(-3)});
        check(m.empty(), "what is out of range is not taken");
        for (int i = 0; i < 200; ++i) m.take({kAttack, i, bits(static_cast<float>(200 - i))});
        check(m.attack.size() == 128 && m.find(199) && m.find(100) && !m.find(0), "a full table loses its oldest");
    }
    // The fights. Without our part the game's own way is seen; with it nothing comes too soon, whoever runs the enemy.
    Fight f;
    int without = 0, soon = 0, counters = 0;
    size_t most = 0;
    for (int seed = 1; seed <= kFights; ++seed) {
        f.mend = false;
        const Came old = play(f, seed);
        without += old.great, soon += old.soonest < 11, counters += old.counters < 14;
    }
    check(without == 2 * kFights, "without our part the great attack comes once more with the second player");
    check(soon == kFights && counters * 4 > 3 * kFights, "... and attacks come again long before their cooldown is over");
    f.mend = true;
    const auto fights = [&](const char* what, int times) {
        int great = 0, early = 0, few = 0, changes = 0, crossed = 0;
        for (int seed = 1; seed <= kFights; ++seed) {
            const Came c = play(f, seed);
            great += c.great != times;
            early += c.soonest < 11.5f || c.counters < 14.5f;
            few += c.attacks < 40;
            changes += c.changes;
            crossed += c.crossed;
            most = std::max(most, c.bytes);
        }
        char s[200];
        std::snprintf(s, sizeof(s), "%s: of %d fights %d with the great attack not %d time(s), %d with an attack too soon, %d with too few attacks",
                      what, kFights, great, times, early, few);
        check(!great && !early && !few && changes > 10 * kFights, s);
        std::snprintf(s, sizeof(s), "%s: at %d of %d changes an act came again whose word was still on its way", what, crossed, changes);
        check(crossed * 25 < changes, s);
    };
    fights("two players", 1);
    f.way = 0.15;
    fights("300 ms ping", 1);
    f.overlap = 0.15;
    fights("the new game begins before the old one stops", 1);
    f.overlap = -0.3;
    fights("nobody runs it for a moment", 1);
    f.games = 3, f.overlap = 0, f.way = 0.05, f.hands = 1.5;
    fights("three players, often", 1);
    f.joins = 60;
    fights("the third comes in the middle", 1);
    f.joins = -1, f.rest = 90;
    fights("a rest: it is a new enemy", 2);
    f = Fight{};
    f.first = 40;
    fights("the other game gets it for the first time after the great attack", 1);
    f.way = 0.15, f.overlap = -0.1;
    fights("... at 300 ms ping, and nobody runs it for a moment", 1);
    f = Fight{};
    f.first = 40, f.wakes = 0.4;
    fights("the AI of the new game needs some steps to go into battle", 1);
    f.first = 0, f.wakes = 0.2, f.drops = true;
    fights("each game's AI goes into battle anew at each change", 1);
    f = Fight{}, f.loads = 60;
    fights("one of two is in a load for a while", 1);
    f.games = 3, f.hands = 2;
    fights("one of three is in a load for a while", 1);
    {   // ... and if what the script sets back at the beginning of a fight is left so
        f = Fight{}, f.first = 40, f.puts_back = false;
        int again = 0;
        for (int seed = 1; seed <= kFights; ++seed) again += play(f, seed).great > 1;
        check(again == kFights, "without it the great attack comes once more: the script's Initialize has wiped its mark");
    }
    char s[80];
    std::snprintf(s, sizeof(s), "%.0f bytes a second for one enemy, to two others", most / 180.0);
    check(most < 200 * 180, s);
    {   // Names, by what stood in the game on 25 December: Margit in Stormveil (block m10_00_00_00, place 18h), not by names of our own.
        using namespace coop::chrname;
        uint8_t chr[0x80] = {};
        const uint8_t to_find[8] = {0x18, 0, 0, 0x10, 0, 0, 0, 0x0A}, packets[8] = {0, 0, 0, 0x0A, 0x18, 0, 0, 0};
        std::memcpy(chr + 0x08, to_find, 8), std::memcpy(chr + 0x70, packets, 8);
        uint64_t name = 0, other = 0;
        std::memcpy(&name, chr + kAt, 8), std::memcpy(&other, chr + kPacketsAt, 8);
        check(valid(name) && selector(name) == 0x10000018 && block(name) == 0x0A000000, "the name of a real enemy is one");
        check(!valid(other) && !valid(other << 32 | other >> 32), "the packets' name for it is not, either way round");
        check(!valid(0) && !valid(~0ull) && !valid(0x0A000000'FFFFFFFF), "nobody has no name");
    }
    {   // The part looks after itself.
        using Say = coop::chrname::Check::Say;
        coop::chrname::Check c;
        int said = 0;
        for (double t = 0; t < 30; t += 0.1) said += c.seen(0, 0, t) != Say::Nothing || c.seen(9, 1, t) != Say::Nothing;
        check(!said, "nobody loaded, or one known: nothing to say");
        for (double t = 30; t < 34; t += 0.1) said += c.seen(9, 0, t) != Say::Nothing;
        check(!said && c.seen(9, 1, 34) == Say::Nothing && c.seen(9, 0, 35) == Say::Nothing, "for a moment, as at a load");
        for (double t = 35; t < 90; t += 0.1) said += c.seen(9, 0, t) == Say::Nobody;
        check(said == 1, "enemies are loaded and none is known: one line");
        said = 0;
        for (double t = 0; t < 300; t += 0.1) said += c.told(true, true, static_cast<uint32_t>(t / 20), t) != Say::Nothing;
        for (double t = 300; t < 600; t += 0.1) said += c.told(false, true, 15, t) != Say::Nothing;
        check(!said, "words go out, or nobody fights");
        for (double t = 600; t < 900; t += 0.1) said += c.told(static_cast<int>(t * 10) % 30 == 0, true, 15, t) == Say::Silent;
        check(said == 1, "a fight of which nothing is told: one line");
        coop::chrname::Check left;
        said = left.told(true, true, 4112, 0) != Say::Nothing;
        for (double t = 0; t < 5; t += 0.1) said += left.told(true, true, 4112, t) != Say::Nothing;
        for (double t = 5; t < 300; t += 0.1) said += left.told(true, false, 4112, t) != Say::Nothing;
        coop::chrname::Check still;
        for (double t = 0; t < 300; t += 0.1) said += still.told(t < 1 || t > 20, true, 761, t) != Say::Nothing;
        check(!said, "one attack, then a scene in which the world stands still in the next one: no fight");
        check(!said, "the last one has left in the middle of the fight: nobody is there to be told (seen 2026-12-25)");
    }
    {   // The game empties an AI (a rest): the copy is emptied too, also where nothing else happens.
        Minds a, b;
        Memory ma, mb;
        std::vector<Word> said, none;
        a.look(kEnemy, true, false, &ma, 0, &said);
        ma.number[2] = 1, ma.timer[1] = 15, ma.take({kAttack, 2003000, bits(0)});
        a.look(kEnemy, true, false, &ma, 0.1, &said);
        for (const Word& w : said) if (!w.ask) b.hear(w, 1, false, &mb, 0.1, &none);
        check(!mb.empty() && mb.find(2003000), "the copy has it");
        ma = Memory{}, said.clear();
        a.look(kEnemy, true, false, &ma, 0.3, &said);
        for (const Word& w : said) if (!w.ask) b.hear(w, 1, false, &mb, 0.3, &none);
        check(mb.empty(), "... and is empty with it");
    }
    {   // A script that counts in every frame does not fill the line.
        Minds a;
        Memory m;
        std::vector<Word> said;
        for (int i = 0; i < 600; ++i) m.number[1] = static_cast<uint32_t>(i), a.look(kEnemy, true, false, &m, i * kFrame, &said);
        check(said.size() > 60 && said.size() <= 102, "a number that changes in each frame is told ten times a second");
    }
    {   // What is done in the last frame before the change is still heard, and does not undo what the new game did since.
        Minds a, b;
        Memory ma, mb;
        std::vector<Word> from_a, from_b;
        for (double t = 0; t < 0.75; t += 0.1) a.look(kEnemy, true, false, &ma, t, &from_a), b.look(kEnemy, false, false, &mb, t, &from_b);
        check(from_a.size() == 1 && from_a[0].ask && from_a[0].ours, "an AI that remembers nothing is no news, but who runs it asks too");
        from_a.clear();
        if (from_b.size() != 1 || !from_b[0].ask) return check(false, "who has just loaded it asks"), failed;
        ma.number[5] = 5;
        a.look(kEnemy, true, false, &ma, 0.8, &from_a), from_a.clear();
        check(!a.hear(from_b[0], 1, true, &ma, 0.85, &from_a) && !b.hear(from_b[0], 1, false, &mb, 0.85, &from_b), "a question changes nothing");
        a.look(kEnemy, true, false, &ma, 0.95, &from_a);
        if (from_a.size() != 1 || !from_a[0].whole) return check(false, "... and is answered with all of it"), failed;
        check(b.hear(from_a[0], 1, false, &mb, 0.98, &from_b) && mb.number[5] == 5, "... which is taken");
        from_a.clear(), from_b.clear();
        ma.number[2] = 1, ma.number[3] = 5, ma.take({kAttack, 2003000, bits(0)});  // ... and it is taken away
        b.look(kEnemy, true, false, &mb, 1.0, &from_b);
        mb.number[3] = 9;
        a.look(kEnemy, false, false, &ma, 1.0, &from_a);
        if (from_a.size() != 1 || from_a[0].whole || from_a[0].entries.size() != 3) return check(false, "the last word of who ran it"), failed;
        check(b.hear(from_a[0], 1, true, &mb, 1.1, &from_b) && mb.number[2] == 1 && mb.number[3] == 9 && mb.find(2003000), "... is taken, but for what is newer");
        check(!b.hear(from_a[0], 1, true, &mb, 4.0, &from_b), "... and not when we have run it for long");
    }
    // Two games, one enemy, step by step.
    struct Pair {
        Minds a, b, c;
        Memory ma, mb, mc;
        double now = 50;
        std::vector<Word> none, said;
        size_t words = 0, asks = 0;
        // The one with the enemy, and the others hear it at once.
        void look(Minds& who, Memory& m, bool runs, bool stands = false) {
            said.clear();
            who.look(kEnemy, runs, stands, &m, now, &said);
            for (const Word& w : said) {
                ++(w.ask ? asks : words);
                if (&who != &a) a.hear(w, 2, false, &ma, now, &none);
                if (&who != &b) b.hear(w, 1, false, &mb, now, &none);
            }
        }
        // For so long a runs it; its clocks go as the game's do, one frame of `every`.
        void a_runs(double time, int every = 1, bool stands = false) {
            for (int i = 0; i < time * 60; ++i, now += kFrame) {
                look(a, ma, true, stands);
                if (i % 6 == 0) look(b, mb, false);
                if (!stands && i % every == every - 1) ma.pass(static_cast<float>(every * kFrame));
            }
        }
    };
    {   // whether it is the same fight
        const auto after = [](bool battle, double time, bool stands) {
            Pair p;
            p.ma.battle = battle, p.ma.number[1] = 1, p.ma.timer[0] = 80;
            p.a_runs(1);
            for (int i = 0; i < time * 60; ++i, p.now += kFrame) {
                p.look(p.b, p.mb, true, stands);
                if (!stands) p.mb.pass(static_cast<float>(kFrame));
            }
            p.mb.number[1] = 0, p.mb.timer[0] = 0;  // Initialize
            const bool back = p.b.begun(kEnemy, &p.mb, p.now);
            return back && p.mb.number[1] == 1 && std::fabs(p.mb.timer[0] - (stands ? 79 : 79 - time)) < 0.2 ? 1 : back ? -1 : 0;
        };
        check(after(true, 0, false) == 1, "a fight that goes on here: its notes stand again, and the timer has run on");
        check(after(true, 2, false) == 1, "... also when the AI needs two seconds");
        check(after(false, 0, false) == 0 && after(false, 1, false) == 0, "its last runner had it in no fight: this one is new");
        check(after(true, 8, false) == 0, "it has given up here, and begins anew later");
        check(after(true, 8, true) == 1, "... but it was not moved in that time");
        check(after(true, 70, true) == 0, "... for a minute at the most");
    }
    {   // its AI goes into battle, loses its target for a moment and finds it again
        Pair p;
        p.ma.battle = true, p.ma.number[1] = 1;
        p.a_runs(1);
        for (int i = 0; i < 3; ++i) {
            for (int n = 0; n < 60; ++n, p.now += kFrame) p.look(p.b, p.mb, true);
            p.mb.number[1] = 0;
            check(p.b.begun(kEnemy, &p.mb, p.now) && p.mb.number[1] == 1, "each Initialize of the first seconds: it is the same fight");
        }
    }
    {   // the world is put back: with a new runner that has not come so far, and with a copy
        for (const bool runs : {true, false}) {
            Pair p;
            p.ma.battle = true, p.ma.number[1] = 1;
            p.a_runs(1);
            if (runs) p.look(p.b, p.mb, true);
            p.b.put_back(), p.mb = Memory{};
            p.now += kFrame;
            p.look(p.b, p.mb, true);
            p.mb.number[1] = 7;  // what its Initialize sets
            check(!p.b.begun(kEnemy, &p.mb, p.now) && p.mb.number[1] == 7, runs ? "after a rest a fight is new, for who runs it" : "after a rest a fight is new, for a copy");
        }
    }
    {   // everybody has fallen to a boss that nobody has hurt, and a friend stood outside: it stays as it is there
        for (const bool runs : {false, true}) {
            Pair p;
            p.ma.battle = true, p.ma.number[1] = 1, p.ma.take({kAttack, 2003000, bits(0)});
            p.a_runs(1);
            if (runs) p.look(p.b, p.mb, true);
            p.b.lost_fight(kEnemy, &p.mb);
            check(p.mb.empty(), "a lost fight is forgotten");
            for (int i = 0; i < 12; ++i, p.now += kFrame) p.look(p.b, p.mb, runs);
            if (runs) check(!p.ma.number[1] && p.ma.attack.empty(), "... and the others hear that");
            std::vector<Word> answers;
            p.b.hear({kEnemy, false, true, true, {}, 0}, 3, runs, &p.mb, p.now, &p.none);
            p.b.look(kEnemy, runs, false, &p.mb, p.now + 0.05, &answers);
            check(answers.empty(), "... whoever comes back and asks hears nothing of it");
        }
    }
    {   // our own script's Initialize for a new fight, with nobody else
        Minds a;
        Memory m;
        std::vector<Word> said;
        m.number[1] = 1, a.look(kEnemy, true, false, &m, 1, &said), m.number[1] = 0;
        check(!a.begun(kEnemy, &m, 1.01) && m.number[1] == 0 && !a.begun(kEnemy + 1, &m, 1.01), "a fight of our own begins as the game has it");
    }
    {   // The last word of who ran it comes just after Initialize.
        Pair p;
        p.ma.battle = true;
        p.a_runs(1);
        p.ma.number[2] = 1, p.said.clear();  // the great attack, in the last frame
        p.a.look(kEnemy, false, false, &p.ma, p.now, &p.said);
        p.b.begun(kEnemy, &p.mb, p.now);
        const std::vector<Word> last = p.said;
        p.look(p.b, p.mb, true);
        check(last.size() == 1 && p.b.hear(last[0], 1, true, &p.mb, p.now + 0.05, &p.none) && p.mb.number[2] == 1, "a word that comes after Initialize");
    }
    {   // ... and says that the fight had just begun there, too
        Pair p;
        p.ma.number[1] = 1;
        p.a_runs(1);
        p.look(p.b, p.mb, true);
        p.mb.number[1] = 0;
        check(!p.b.begun(kEnemy, &p.mb, p.now), "nobody has told us of a fight: a new one");
        const Word last{kEnemy, false, false, false, {{kBattle, 0, 1}, {kNumber, 1, 2}}, 0};
        check(p.b.hear(last, 1, true, &p.mb, p.now + 0.05, &p.none) && p.mb.number[1] == 2, "... and what its last runner did in it comes on top");
    }
    {   // a load within the session: the AIs are made anew, and what we knew before it is old
        for (const bool runs : {false, true}) {
            Pair p;
            p.ma.number[2] = 1, p.ma.take({kAttack, 2003000, bits(0)}), p.ma.battle = true;
            p.a_runs(2);
            p.now += 6, p.ma = Memory{};
            p.b.look(kEnemy, false, false, &p.mb, p.now, &p.none);  // (b has seen it all the time)
            p.words = p.asks = 0;
            p.look(p.a, p.ma, runs);
            check(!p.words && p.asks == 1 && p.mb.number[2] == 1 && p.mb.find(2003000), runs ? "after a load who runs it tells no zeros, and asks"
                                                                                       : "after a load nothing is told, and all of it asked for");
        }
    }
    {   // a game that has loaded it a moment ago and runs it at once
        Pair p;
        p.ma.number[2] = 1, p.ma.battle = true, p.ma.timer[1] = 15;
        p.a_runs(2);
        std::vector<Word> asks, answers;
        p.c.look(kEnemy, true, false, &p.mc, p.now, &asks);
        if (asks.size() != 1 || !asks[0].ask || !asks[0].ours) return check(false, "who runs an enemy after a load asks as well"), failed;
        p.b.hear(asks[0], 3, false, &p.mb, p.now + 0.03, &p.none);
        p.b.look(kEnemy, false, false, &p.mb, p.now + 0.05, &answers);
        if (answers.size() != 1 || answers[0].to != 3) return check(false, "... and a game that knew it before answers, to that one only"), failed;
        check(p.c.hear(answers[0], 2, true, &p.mc, p.now + 0.08, &p.none) && p.mc.number[2] == 1 && p.mc.timer[1] > 12, "... which is taken");
        p.mc.number[2] = 0;
        check(p.c.begun(kEnemy, &p.mc, p.now + 0.1) && p.mc.number[2] == 1, "... and known when its AI goes into battle");
        answers.clear();
        p.b.look(kEnemy, false, false, &p.mb, p.now + 0.15, &answers);
        check(answers.empty(), "... once");
    }
    {   // it is asked for only by a game that has not heard all of it
        Pair p;
        p.ma.number[2] = 1, p.ma.battle = true;
        p.a_runs(2);
        p.asks = 0;
        p.look(p.b, p.mb, true);
        check(!p.asks, "a game that has heard all of an enemy does not ask for it when it gets it");
    }
    for (const bool still : {true, false}) {  // both take it for theirs for a moment: the one that ran it before answers in any case
        Pair p;
        p.ma.number[2] = 1, p.ma.battle = true;
        p.a_runs(2);
        std::vector<Word> answers;
        p.a.hear({kEnemy, false, true, true, {}, 0}, 3, true, &p.ma, p.now, &p.none);
        for (int i = 0; i < 12; ++i, p.now += kFrame) p.a.look(kEnemy, still, false, &p.ma, p.now, &answers);
        const bool all = std::any_of(answers.begin(), answers.end(), [&](const Word& w) {
            return w.whole && w.to == (still ? 0u : 3u) && std::any_of(w.entries.begin(), w.entries.end(), [](const Entry& e) { return e.what == kNumber && e.which == 2; });
        });
        check(all, still ? "whoever runs an enemy tells all of it to one that thinks the same" : "... also when it loses it in that moment");
    }
    // ... or gets it some time after the load. a, who ran it, has just fallen and is the one who comes back; b had a copy.
    for (const double way : {0.03, 0.15, 0.6}) {
        struct Post {
            double at;
            bool to_b;
            Word word;
        };
        Pair p;
        p.ma.number[2] = 1, p.ma.battle = true, p.ma.take({kAttack, 2003000, bits(0)});
        p.a_runs(2);
        std::deque<Post> post;
        std::vector<Word> words;
        const double loaded = p.now;
        for (int i = 0; i < 6 * 60; ++i, p.now += kFrame) {
            const bool runs = p.now > loaded + 2.5;  // (whom it is given to is said every 3 s)
            for (size_t n = 0; n < post.size();) {
                if (post[n].at > p.now) { ++n; continue; }
                const Post one = post[n];
                post.erase(post.begin() + static_cast<ptrdiff_t>(n));
                if (one.to_b) p.b.hear(one.word, 3, false, &p.mb, p.now, &p.none);
                else p.c.hear(one.word, 2, runs, &p.mc, p.now, &p.none);
            }
            words.clear(), p.c.look(kEnemy, runs, false, &p.mc, p.now, &words);
            for (const Word& w : words) post.push_back({p.now + way, true, w});
            words.clear(), p.b.look(kEnemy, false, false, &p.mb, p.now, &words);
            for (const Word& w : words) post.push_back({p.now + way, false, w});
            if (runs) p.mc.pass(static_cast<float>(kFrame));
            if (runs && !p.mc.find(2003006)) p.mc.take({kAttack, 2003006, bits(0)});  // it goes for somebody at once
        }
        check(p.mc.number[2] == 1 && p.mc.find(2003000), "a game that gets an enemy some time after its load asks once more");
        check(p.mb.number[2] == 1 && p.mb.find(2003000) && p.mb.find(2003006), "... and empties nobody's copy before it knows");
    }
    {   // the clocks of an enemy that the game does not move, or seldom
        for (const int every : {0, 30, 5}) {
            Pair p;
            p.ma.take({kAttack, 2003000, bits(3)}), p.ma.take({kAttack, 2003001, bits(9)}), p.ma.timer[1] = 200;
            p.a_runs(2);
            p.words = 0;
            p.a_runs(60, every ? every : 1, !every);
            char what[100];
            std::snprintf(what, sizeof(what), "an enemy moved every %d frame(s) is no news: %zu words in a minute", every ? every : -1, p.words);
            check(p.words <= 1, what);
            Pair next = p;
            p.ma.take({kAttack, 2003001, bits(0)});
            p.a_runs(0.2);
            check(p.words <= 3 && p.mb.find(2003001)->passed < 0.5f, "... and what it does is told at once");
            next.look(next.a, next.ma, false);
            const float off = next.mb.find(2003000)->passed - next.ma.find(2003000)->passed, late = next.mb.timer[1] - next.ma.timer[1];
            check(std::fabs(off) < 0.6f && std::fabs(late) < 0.6f, "... and who gets it next has its clocks as they stood");
        }
    }
    {   // forty enemies that change without end, and one that fights
        Minds a;
        std::vector<Memory> m(61);
        std::vector<Word> said;
        size_t of_all = 0, of_one = 0;
        m[60].battle = true;
        for (int i = 0; i < 1200; ++i) {
            for (size_t n = 0; n < m.size(); ++n) {
                m[n].number[1] = static_cast<uint32_t>(i / 10);
                a.look(kEnemy + n, true, false, &m[n], 10 + i * kFrame, &said);
            }
        }
        for (const Word& w : said) of_all += !w.ask, of_one += !w.ask && w.enemy == kEnemy + 60;
        char what[120];
        std::snprintf(what, sizeof(what), "all enemies together have a ceiling: %zu words in 20 s, %zu of the one that fights, of 120", of_all, of_one);
        check(of_all <= 850 && of_one >= 118, what);
    }
    {   // the first act of a new runner, and the enemy goes back at once
        Pair p;
        p.ma.battle = true, p.ma.take({kAttack, 2003000, bits(2)});
        p.a_runs(1);
        p.mb.take({kAttack, 2003005, bits(0)}), p.mb.number[2] = 1;  // chosen in the very frame in which it was given
        p.now += 0.08;
        p.look(p.b, p.mb, true);
        check(p.ma.find(2003005) && p.ma.number[2] == 1, "the first act of a new runner is told at once");
    }
    return failed;
}

}  // namespace aimemory_test
