// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/knellway.h (every situation, every ground, every way) and of knellview.h (the view ended in each
// way it can end), of knellask.h (the question to the other game, over a slow link, while things happen on both sides, and the
// launch behind their yes) and of knellhold.h (held in the ring, and let go whatever happens).
// The game here notes what is done to it.
#include "../src/er/coop/knellask.h"
#include "../src/er/coop/knellhold.h"
#include "../src/er/coop/knellview.h"
#include "../src/er/coop/knellway.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace knell_test {

using namespace coop::knell;

struct Fake {
    Situation s;
    Body b;
    Ground g;
    bool own = false, place = true, loads = true;
    std::string did;  // p: put there, k: the world is kept, l: a load
    Situation situation() const { return s; }
    Body body() const { return b; }
    bool is_place(int) const { return place; }
    Ground ground(int) const { return g; }
    void put(const Ground& there, int) { did += there.known ? 'p' : '!'; }
    bool own_world() const { return own; }
    void keep_world() { did += 'k'; }
    bool load(int) {
        did += 'l';
        return loads;
    }
};

inline int run() {
    int failed = 0;
    for (int bits = 0; bits < 1 << 17; ++bits) {
        for (const Way way : {Way::Best, Way::InPlace, Way::Load}) {
            const auto bit = [bits](int i) { return (bits >> i & 1) != 0; };
            Fake f;
            f.s.together = bit(0), f.s.standing = bit(1), f.s.down = bit(2), f.s.boss_fight = bit(3), f.s.combat = bit(4);
            f.g.known = bit(5), f.g.mounted = bit(6), f.own = bit(7), f.place = bit(8), f.loads = bit(9);
            f.s.invaded = bit(14);
            f.g.nothing = bit(15);  // a sign whose ground is gone
            f.b.resting = bit(10), f.b.resetting = bit(11), f.b.off_ground = bit(12), f.b.item_refused = bit(13);
            f.b.thrown = bit(16);  // the bell has us in the air
            const No before = plan(f, 0, way).no;
            const bool untouched = f.did.empty();
            const Went w = go(f, 0, way);
            const bool free = !f.b.resting && !f.b.resetting && (f.b.thrown || (!f.b.off_ground && !f.b.item_refused));
            const bool may = f.s.together && f.s.standing && !f.s.down && !f.s.boss_fight && !f.s.invaded && f.place && free;
            const bool here = f.g.known && !f.g.mounted;
            const std::string load = f.own ? "kl" : "l";
            const std::string want = !may ? "" : way == Way::Load ? load : f.g.nothing ? "" : here ? "p" : way == Way::InPlace ? "" : load;
            bool ok = f.did == want && w.began == (!want.empty() && (want == "p" || f.loads));
            ok = ok && (w.no == No::None) == !want.empty();
            ok = ok && (!w.began || w.way == (want == "p" ? Way::InPlace : Way::Load));
            ok = ok && untouched && before == w.no;  // asked before, it says the same and does nothing
            // combat is the map's rule, not the Knell's
            ok = ok && road(f.s) == (refusal(f.s) == No::None && !f.s.combat);
            // the reason said is one that holds
            const bool holds[] = {!want.empty(), !f.s.together, !f.s.standing, f.s.down, f.s.boss_fight, f.s.invaded, !f.place, may && (!here || f.g.nothing),
                                  f.b.resting, f.b.resetting, f.b.off_ground, f.b.item_refused};
            ok = ok && holds[static_cast<int>(w.no)] && passes(w.no) == (w.no == No::Resetting || w.no == No::OffGround);
            if (!ok && ++failed <= 3) {
                std::printf("FAILED: situation %03X, way %d: did \"%s\", not \"%s\", says: %s\n", bits, static_cast<int>(way), f.did.c_str(),
                            want.c_str(), no_name(w.no));
            }
        }
    }
    return failed;
}

// ---------------------------------------------------------------- the view
struct Screen : Eyes {
    Id camera = 0, named = 0;  // 0: on us; no prompt
    size_t number = 0, of = 0;
    bool hidden = false;
    int looks = 0, prompts = 0, ends = 0;
    End why = End::None;
    void look_at(Id who) override { camera = who, ++looks; }
    void prompt(const Mate& m, size_t n, size_t many) override { named = m.id, number = n, of = many, ++prompts; }
    void no_prompt() override { named = 0; }
    void hide_keys(bool on) override { hidden = on; }
    void opened() override {}
    void ended(End w) override { why = w, ++ends; }
};
struct Player {
    Screen screen;
    View view{screen};
    Frame f;
    Player() {
        f.now = 10;
        f.hits = 3;  // (from before)
        f.mates = {{7, true, 40, Hindrance::None}, {8, true, 12, Hindrance::None}, {9, false, -1, Hindrance::None}};
    }
    void tick() {
        f.now += 1.0 / 60;
        view.tick(f);
    }
    void press(bool Frame::*key) {
        f.*key = true;
        tick();
        f.*key = false;
        tick();
    }
    bool back_with_us() const { return !view.is_open() && !view.shown() && !screen.camera && !screen.named; }
};

inline int view() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok && ++failed <= 8) std::printf("FAILED: %s\n", what);
    };
    // Every way out, from a view whose camera is on somebody and from one that has nobody to show. A key is held as it ends.
    struct Out {
        End why;
        std::function<void(Frame&)> happens;
    };
    const Out outs[] = {
        {End::Hit, [](Frame& f) { ++f.hits; }},
        {End::Fallen, [](Frame& f) { f.no = No::Down; }},
        {End::Load, [](Frame& f) { f.no = No::NotHere; }},
        {End::Session, [](Frame& f) { f.no = No::NoSession; }},
        {End::Boss, [](Frame& f) { f.no = No::BossFight; }},
        {End::Invader, [](Frame& f) { f.no = No::Invader; }},
        {End::Torn, [](Frame& f) { f.torn = true; }},
        {End::Menu, [](Frame& f) { f.menu = true; }},  // a menu, the map, our page
        {End::Nobody, [](Frame& f) { f.mates.clear(); }},
        {End::Walked, [](Frame& f) { f.walked = 1.1f; }},
        {End::Walked, [](Frame& f) { f.walked = 1e9f; }},
        {End::Back, [](Frame& f) { f.back = true; }},
        {End::Chosen, [](Frame& f) { f.go = true; }},
        {End::TooLong, [](Frame& f) { f.now += 121; }},
    };
    for (const Out& out : outs) {
        for (const bool seen : {true, false}) {
            for (const bool held : {true, false}) {
                Player p;
                for (Mate& m : p.f.mates) m.seen = m.seen && seen;
                check(p.view.open(p.f) && p.view.is_open() && p.screen.hidden && p.screen.named == 8, "it opens on the nearest");
                check(p.screen.camera == (seen ? 8 : 0), "the camera goes to them when they are here");
                for (int i = 0; i < 30; ++i) p.tick();
                check(p.view.is_open() && !p.screen.ends, "it stays open");
                p.f.left = held;
                p.tick();
                out.happens(p.f);
                p.tick();
                const std::string what = std::string("the view ends (") + end_name(out.why) + ")";
                check(p.back_with_us() && p.screen.why == out.why && p.screen.ends == 1, what.c_str());
                check(p.screen.hidden, "the key that is held as it ends is still hidden");
                check(p.view.take_chosen() == (out.why == End::Chosen ? (held ? 7 : 8) : 0) && !p.view.take_chosen(), "who is chosen");
                // It stays shut, and the keys come back when they are let go.
                for (int i = 0; i < 5; ++i) p.tick();
                check(p.back_with_us() && p.screen.ends == 1 && p.screen.hidden == p.f.keys(), "it stays shut");
                p.f.left = p.f.go = p.f.back = false;
                p.f.other = p.screen.hidden;  // (up or down)
                p.tick();
                check(p.screen.hidden == p.f.other, "the item does not change as the view ends");
                p.f.other = false;
                p.tick();
                check(!p.screen.hidden && p.view.idle(), "the keys are the game's again");
            }
        }
    }
    // It does not open against any of them.
    for (int i = 0; i < 8; ++i) {
        Player p;
        if (i < 5) p.f.no = static_cast<No>(i + 1);
        if (i == 5) p.f.menu = true;
        if (i == 6) p.f.mates.clear();
        const bool open = p.view.open(p.f);
        check(open == (i == 7) && (open || (p.back_with_us() && !p.screen.looks && !p.screen.prompts && !p.screen.hidden)), "it does not open");
        check(!open || !p.view.open(p.f), "it does not open twice");
    }
    {   // The key that used the item is no answer. Then left and right around the ring.
        Player p;
        p.f.go = p.f.back = p.f.left = true;
        p.view.open(p.f);
        for (int i = 0; i < 10; ++i) p.tick();
        check(p.view.is_open() && p.view.shown() == 8, "what is held at the opening does nothing");
        p.f.go = p.f.back = p.f.left = false;
        p.tick();
        std::string seen;
        for (int i = 0; i < 4; ++i) p.press(&Frame::right), seen += std::to_string(p.view.shown());
        for (int i = 0; i < 4; ++i) p.press(&Frame::left), seen += std::to_string(p.view.shown());
        check(seen == "97898798", "left and right go around");
        check(p.screen.of == 3 && p.view.is_open(), "the number of them");
    }
    {   // The one shown leaves: the next is shown. Their character goes and comes back: the camera goes and comes back.
        Player p;
        p.view.open(p.f);
        p.f.mates.erase(p.f.mates.begin() + 1);
        p.tick();
        check(p.view.shown() == 7 && p.screen.camera == 7 && p.screen.named == 7 && p.screen.of == 2, "the one shown leaves");
        p.f.mates[0].seen = false;
        p.tick();
        check(p.view.shown() == 7 && p.screen.camera == 0 && p.screen.named == 7, "their character goes");
        p.f.mates[0].seen = true;
        p.tick();
        check(p.view.shown() == 7 && p.screen.camera == 7, "their character comes back");
        for (const Hindrance h : {Hindrance::BossFight, Hindrance::Loading, Hindrance::Fallen, Hindrance::Watched}) {
            p.f.mates[0].hindrance = h;
            p.press(&Frame::go);
            check(p.view.is_open() && !p.view.take_chosen(), "who cannot be gone to is not chosen");
        }
        p.f.mates[0].hindrance = Hindrance::None;
        p.press(&Frame::go);
        check(p.back_with_us() && p.view.take_chosen() == 7, "who can be gone to is chosen");
    }
    // Anything in any order.
    std::mt19937 dice(5);
    const auto roll = [&dice](int n) { return static_cast<int>(dice() % static_cast<unsigned>(n)); };
    long opened = 0;
    for (int run = 0; run < 400; ++run) {
        Player p;
        int ends = 0;
        for (int i = 0; i < 400; ++i) {
            switch (roll(14)) {
                case 0: p.f.left = !p.f.left; break;
                case 1: p.f.right = !p.f.right; break;
                case 2: p.f.go = !p.f.go; break;
                case 3: p.f.back = roll(3) == 0; break;
                case 4: p.f.hits += roll(4) == 0; break;
                case 5: p.f.no = roll(3) ? No::None : static_cast<No>(roll(6)); break;
                case 6: p.f.menu = roll(4) == 0; break;
                case 7: p.f.walked = roll(4) ? 0.5f : 2.0f; break;
                case 8:
                    if (!p.f.mates.empty()) p.f.mates.erase(p.f.mates.begin() + roll(static_cast<int>(p.f.mates.size())));
                    break;
                case 9:
                    if (p.f.mates.size() < 5) p.f.mates.push_back({static_cast<Id>(100 + i), roll(2) == 0, static_cast<float>(roll(90) - 5), Hindrance::None});
                    break;
                case 10:
                    if (!p.f.mates.empty()) {
                        Mate& m = p.f.mates[static_cast<size_t>(roll(static_cast<int>(p.f.mates.size())))];
                        m.seen = !m.seen;
                        m.hindrance = static_cast<Hindrance>(roll(5));
                    }
                    break;
                case 11: p.f.now += roll(20) == 0 ? 130 : 0; break;
                default:
                    if (p.view.open(p.f)) {
                        ++opened;
                        p.f.walked = 0;
                    }
            }
            const long hits = p.f.hits;
            const bool was = p.view.is_open();
            p.tick();
            ends += was && !p.view.is_open();
            const Mate* shown = nullptr;
            for (const Mate& m : p.f.mates) shown = m.id == p.view.shown() ? &m : shown;
            bool ok = p.screen.ends == ends && p.f.hits == hits;
            if (p.view.is_open()) {
                ok = ok && p.f.no == No::None && !p.f.menu && p.f.walked <= 1 && shown && p.screen.hidden;
                ok = ok && p.screen.named == shown->id && p.screen.camera == (shown->seen ? shown->id : 0);
                ok = ok && p.screen.of >= 1 && p.screen.number >= 1 && p.screen.number <= p.screen.of;
            } else {
                ok = ok && p.back_with_us() && (!p.screen.hidden || p.f.keys() || was);
            }
            check(ok, "anything in any order");
            if (!ok) return failed;
            p.view.take_chosen();
        }
    }
    check(opened > 2000, "the random runs open the view often");
    return failed;
}

// ---------------------------------------------------------------- the question to the other game
// The teammate's game, and ours that asks it. What each sends arrives in order, some time later.
struct Theirs {
    Side s{true, true, false, false, false};
    int at = 100;       // where they stand: another number each frame
    bool gone = false;  // our game knows that they have left
};
struct Ours {
    Situation s{true, true, false, false, false};
    Body b;
    struct Packet {
        double when = 0;
        uint32_t number = 0;
        bool answer = false;
        Word word = Word::Come;
        int at = 0;
    };
    std::deque<Packet> link;
    Theirs them;
    double now = 0, delay = 0.05;
    int asked = 0, went = 0, place = 0, ends = 0;
    bool load_begins = true, clean = true;  // nothing has happened to us since the choice
    bool rides = false, place_ok = true;
    float slow = 1;  // the launch's motion: 1 as it is, 0 it stops at its start, below 0 it does not come
    double thrown_at = -1;
    int throws = 0;
    Lost why = Lost::TooLong;
    Word no = Word::Come;
    No mine = No::None;
    Errand<Ours, int> errand{*this};

    No situation() const { return refusal(s); }
    No body() const { return refusal(b); }
    bool here(Id who) const { return who == 7 && !them.gone; }
    void ask(Id, uint32_t number) {
        ++asked;
        link.push_back({now + delay, number, false, Word::Come, 0});
    }
    No road(int) const { return refusal(s) != No::None ? refusal(s) : refusal(b) != No::None ? refusal(b) : place_ok ? No::None : No::NoPlace; }
    bool launch() {
        if (rides) return false;
        ++throws, thrown_at = now;
        return b.thrown = true;
    }
    float risen() const { return thrown_at < 0 || slow < 0 || now <= thrown_at ? -1.0f : static_cast<float>((now - thrown_at) * slow); }
    Went go(int to) {
        Went w;
        w.no = road(to);
        w.began = w.no == No::None && load_begins;
        if (w.began) {
            ++went, ++ends, place = to;
            errand.over(No::NotHere);  // (session.cpp tells of the load from within)
        }
        return w;
    }
    void lost(Id, Lost w, Word theirs, No ours) { ++ends, why = w, no = theirs, mine = ours; }

    void choose() {
        clean = true;
        b.thrown = false, thrown_at = -1, throws = 0;
        errand.begin(7, now);
    }
    void step() {
        now += 1.0 / 60;
        ++them.at;
        while (!link.empty() && link.front().when <= now) {
            const Packet p = link.front();
            link.pop_front();
            if (p.answer) {
                errand.answer(7, p.number, p.word, p.at, now);
            } else {
                link.push_back({now + delay, p.number, true, word(them.s), them.at});
            }
        }
        errand.tick(now, false);
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) step();
    }
    // Until their game has answered and the answer is on its way.
    void until_answered() {
        while (link.empty() || !link.front().answer) step();
    }
};

inline int ask() {
    int failed = 0;
    using E = Errand<Ours, int>;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok && ++failed <= 8) std::printf("FAILED: %s\n", what);
    };
    {
        Ours o;
        o.choose();
        o.until_answered();
        const int then = o.them.at;
        o.run(2);
        check(o.went == 1 && o.place > then && o.asked == 2 && o.ends == 1 && !o.errand.who(), "nothing is in the way: we go to where they stand");
    }
    // Their game says no: on the way home or the session ending first of all, then a load, a death, a boss fight.
    for (int bits = 0; bits < 1 << 5; ++bits) {
        const auto bit = [bits](int i) { return (bits >> i & 1) != 0; };
        const Side s{!bit(0), !bit(1), bit(2), bit(3), bit(4)};
        const Word want = bit(0) ? Word::Leaves : bit(1) ? Word::Loading : bit(2) ? Word::Fallen : bit(3) ? Word::BossFight
                          : bit(4) ? Word::Moment : Word::Come;
        check(word(s) == want, "what their game says");
        Ours o;
        o.them.s = s;
        o.choose();
        o.run(Errand<Ours, int>::kLimit + 1);
        check(o.went == (want == Word::Come) && o.ends == 1 && !o.errand.who(), "we go only when their game says so");
        if (want == Word::Moment) check(o.why == Lost::TooLong && o.asked > 5 && o.asked < 25, "off the ground for good: asked again, then no more");
        if (want != Word::Come && want != Word::Moment) check(o.why == Lost::TheirNo && o.no == want && o.asked == 1, "their no is told");
    }
    // Something happens to us while the answer is on its way: we stay, also when it is over again before the answer comes.
    struct Case {
        const char* what;
        No no;
        std::function<void(Ours&, bool)> happens;
    };
    const Case cases[] = {
        {"we die", No::Down, [](Ours& o, bool on) { o.s.down = on; }},
        {"we load", No::NotHere, [](Ours& o, bool on) { o.s.standing = !on; }},
        {"a boss fight begins", No::BossFight, [](Ours& o, bool on) { o.s.boss_fight = on; }},
        {"an invader comes near", No::Invader, [](Ours& o, bool on) { o.s.invaded = on; }},
        {"we leave the session", No::NoSession, [](Ours& o, bool on) { o.s.together = !on; }},
        {"we sit down at a grace", No::Resting, [](Ours& o, bool on) { o.b.resting = on; }},
        {"the item is gone", No::Item, [](Ours& o, bool on) { o.b.item_refused = on; }},
    };
    {   // Combat is nothing to it, before the choice and after.
        Ours o;
        o.s.combat = true;
        o.choose();
        o.run(2);
        check(o.went == 1 && o.throws == 1, "we go in combat");
        check(!road(o.s), "... where the map does not");
    }
    for (const Case& c : cases) {
        for (const bool over_again : {true, false}) {
            if (over_again && (c.no == No::Resting || c.no == No::Item)) continue;  // (looked at with the question and with the trip)
            Ours o;
            o.delay = 0.5;
            o.choose();
            o.until_answered();
            c.happens(o, true);
            if (over_again) {
                o.step();
                c.happens(o, false);
            }
            o.run(10);
            check(!o.went && o.ends == 1 && o.why == Lost::Ours && o.mine == c.no, c.what);
        }
        Ours o;  // ... and it was so before the choice
        c.happens(o, true);
        o.choose();
        o.run(1);
        check(!o.went && !o.asked && o.ends == 1, "nobody is asked while something is in our way");
    }
    {   // A load that begins and ends between two of our frames is told.
        Ours o;
        o.delay = 0.5;
        o.choose();
        o.until_answered();
        o.errand.over(No::NotHere);
        o.run(10);
        check(!o.went && o.ends == 1, "a load that no frame has seen");
        o.errand.over(No::NoSession);
        check(o.ends == 1, "no errand, nothing to end");
    }
    {   // The answer comes in the very frame in which something has happened, before our own tick has seen it.
        Ours o;
        o.choose();
        o.s.boss_fight = true;
        o.errand.answer(7, 2, Word::Come, 5, o.now);
        check(!o.went && o.ends == 1 && o.mine == No::BossFight, "an answer in the frame of the boss's fog");
    }
    {   // A hit, or a menu.
        Ours o;
        o.choose();
        o.errand.tick(o.now, true);
        o.run(1);
        check(!o.went && o.ends == 1 && o.why == Lost::Ours, "a hit ends it");
    }
    {   // Another choice meanwhile: the first one's answer is not for it.
        Ours o;
        o.delay = 0.5;
        o.choose();
        o.run(0.2);
        o.choose();
        while (o.went == 0 && o.now < 5) o.step();
        check(o.went == 1 && o.now > 0.69 + E::kUp && o.asked == 3, "an answer to an earlier question");
        check(!o.errand.answer(7, 1, Word::Come, 5, o.now) && o.went == 1, "an answer when nobody waits");
    }
    {
        Ours o;
        o.choose();
        check(!o.errand.answer(8, 2, Word::Come, 5, o.now) && o.errand.who() == 7, "an answer of somebody else");
        o.them.gone = true;
        o.run(1);
        check(!o.went && o.ends == 1 && o.why == Lost::Gone, "they leave");
    }
    {   // Their word was "in a moment", and the same answer again is none to a new question.
        Ours o;
        o.choose();
        o.errand.answer(7, 2, Word::Moment, 5, o.now);
        check(!o.errand.answer(7, 2, Word::Come, 5, o.now) && !o.went, "one answer to a question");
    }
    {
        Ours o;
        o.delay = 60;
        o.choose();
        o.run(4.9);
        check(o.errand.who() == 7, "we wait");
        o.run(70);
        check(!o.went && o.ends == 1 && o.why == Lost::TooLong, "no answer");
    }
    {
        Ours o;
        o.load_begins = false;
        o.choose();
        o.run(2);
        check(!o.went && o.ends == 1 && o.why == Lost::NoLoad, "the game does not begin the load");
    }
    // A ladder of theirs, a jump or a rest's reset of ours: we go when it is over, to where they stand then.
    for (int i = 0; i < 4; ++i) {
        Ours o;
        bool& waits = i == 0 ? o.them.s.off_ground : i == 2 ? o.b.resetting : o.b.off_ground;
        if (i == 3) {
            o.choose();
            o.until_answered();  // (it begins while the answer is on its way)
        }
        waits = true;
        if (i < 3) o.choose();
        o.run(2);
        check(!o.went && !o.ends, "we wait for the ground");
        waits = false;
        const int then = o.them.at;
        o.run(2.2);
        check(o.went == 1 && o.place >= then && o.ends == 1 && o.throws == 1, "... and go");
    }
    // ---- thrown up
    const auto until_thrown = [](Ours& o) {
        o.choose();
        while (!o.errand.rising() && o.errand.who()) o.step();
        return o.now;
    };
    struct Launch {
        const char* what;
        float slow;
        double from, to;  // seconds from their yes to the trip
    };
    for (const Launch& l : {Launch{"the trip begins when we have come down", 1, E::kUp, E::kUp + 0.05}, Launch{"no launch is seen: we go", -1, E::kStarts, E::kStarts + 0.05},
                            Launch{"the launch hangs: we go", 0, E::kRise, E::kRise + 0.05}}) {
        Ours o;
        o.slow = l.slow;
        const double yes = until_thrown(o);
        check(!o.went && o.throws == 1, "thrown up with their yes, and not gone yet");
        while (!o.went && o.now < yes + 5) o.step();
        check(o.now - yes >= l.from - 0.001 && o.now - yes <= l.to && o.ends == 1 && o.throws == 1 && !o.errand.rising(), l.what);
    }
    {   // On a horse as before.
        Ours o;
        o.rides = true;
        o.choose();
        o.run(0.15);
        check(o.went == 1 && !o.throws, "a rider goes at once");
    }
    {   // Who is not going is not thrown.
        Ours o;
        o.place_ok = false;
        o.choose();
        o.run(1);
        check(!o.went && !o.throws && o.ends == 1 && o.mine == No::NoPlace, "no place: nobody is thrown up");
    }
    for (const Case& c : cases) {  // something happens in the air
        if (c.no == No::Item) continue;  // (it is behind us)
        Ours o;
        until_thrown(o);
        c.happens(o, true);
        o.run(3);
        check(!o.went && o.ends == 1 && o.throws == 1 && o.why == Lost::Ours && o.mine == c.no && !o.errand.rising(), c.what);
    }
    for (const bool gone : {true, false}) {
        Ours o;
        until_thrown(o);
        if (gone) {
            o.them.gone = true;
        } else {
            o.errand.tick(o.now, true);
        }
        o.run(3);
        check(o.went == (gone ? 0 : 1) && o.ends == 1 && o.throws == 1 && (!gone || o.why == Lost::Gone),
              "they leave: we stay; a hit in the air holds nobody back");
    }
    {   // They walk on while we are thrown up: we come to where they are.
        Ours o;
        o.delay = 0.1;
        until_thrown(o);
        o.run(3);
        check(o.went == 1 && o.asked == 2 && o.them.at - o.place - (3 - E::kUp) * 60 <= (E::kUp - E::kAsk + 0.1) * 60, "asked once more: the newest place");
    }
    {   // ... and that answer does not come, or comes too late: the place we have.
        Ours o;
        o.delay = 0.1;
        until_thrown(o);
        o.delay = 2;
        o.run(3);
        check(o.went == 1 && o.asked == 2 && o.ends == 1, "no second answer: we go all the same");
    }
    {   // They begin a boss fight meanwhile.
        Ours o;
        until_thrown(o);
        o.them.s.boss_fight = true;
        o.run(3);
        check(!o.went && o.ends == 1 && o.why == Lost::TheirNo && o.no == Word::BossFight, "their boss fight begins: we stay");
    }
    {   // A rest's reset begins in the air: we wait for its end, and are not thrown again.
        Ours o;
        until_thrown(o);
        o.b.resetting = true;
        o.run(2);
        check(!o.went && !o.ends && o.errand.who() == 7, "the reset is waited for");
        o.b.resetting = false;
        o.run(0.5);
        check(o.went == 1 && o.throws == 1 && o.ends == 1, "... and we go without another launch");
    }
    // Anything in any order.
    std::mt19937 dice(11);
    const auto roll = [&dice](int n) { return static_cast<int>(dice() % static_cast<unsigned>(n)); };
    long went = 0, chosen = 0;
    for (int run = 0; run < 5000; ++run) {
        Ours o;
        o.delay = 0.02 + roll(40) * 0.01;
        double since = -1;
        std::vector<int> come;  // their places in the frames in which one could come to them
        for (int i = 0; i < 900; ++i) {
            const bool calm = roll(8) != 0;
            switch (roll(60)) {
                case 0: o.s.together = calm; break;
                case 1: o.s.standing = calm; break;
                case 2: o.s.down = !calm; break;
                case 3: o.s.boss_fight = !calm; break;
                case 4: o.s.combat = !calm; break;
                case 5: o.b.off_ground = !calm; break;
                case 6: o.b.resetting = !calm; break;
                case 7: o.b.resting = !calm; break;
                case 8: o.them.s.stays = calm; break;
                case 9: o.them.s.standing = calm; break;
                case 10: o.them.s.down = !calm; break;
                case 11: o.them.s.boss_fight = !calm; break;
                case 12: o.them.s.off_ground = !calm; break;
                case 13: o.them.gone = !calm; break;
                default: break;
            }
            const int before = o.went, ends = o.ends;
            const bool open = o.errand.who() != 0;
            if (open && refusal(o.s) != No::None) o.clean = false;
            if (word(o.them.s) == Word::Come) come.push_back(o.them.at + 1);  // (as step() numbers them)
            o.step();
            bool ok = o.ends - ends == (open && !o.errand.who() ? 1 : 0);
            if (o.went != before) {
                ++went;
                ok = ok && open && o.clean && refusal(o.s) == No::None && refusal(o.b) == No::None && !o.them.gone;
                ok = ok && std::find(come.begin(), come.end(), o.place) != come.end() && o.them.at - o.place <= (o.delay + E::kUp + 0.1) * 60;
                ok = ok && o.throws == 1;
            }
            ok = ok && (!o.errand.who() || o.now - since <= E::kLimit + E::kRise + 0.02);
            if (!o.errand.who() && roll(30) == 0) {
                const int was = o.ends;
                o.choose();
                since = o.now;
                ++chosen;
                ok = ok && o.ends - was == (o.errand.who() ? 0 : 1);
            }
            check(ok, "anything in any order, and their game asked");
            if (!ok) return failed;
        }
    }
    if (went < 2000 || chosen < went + 2000) std::printf("(%ld times chosen, %ld times gone)\n", chosen, went);
    check(went >= 2000 && chosen >= went + 2000, "the random runs go often, and often they do not");
    return failed;
}

// ---------------------------------------------------------------- held in the ring
// A character as the game steps it: the ring's motion runs until its end, but for the frames in which it is held.
struct Ringer {
    Still still;
    Hold hold;
    Stance s;
    double now = 100, frame = 1.0 / 60, length = 3;
    bool wanted = true, ticks = true;
    int held = 0;

    explicit Ringer(uintptr_t chr = 0x1000) { s.chr = chr, s.ring = 1.15f; }
    void step() {
        now += frame;
        const bool stands = still.holds(s.chr, now);
        held += stands;
        if (!stands && s.ring >= 0) s.ring += static_cast<float>(frame);
        if (s.ring > length) s.ring = -1;
        if (!ticks) return;
        if (hold.tick(now, wanted, s)) {
            still.keep(s.chr, now);
        } else {
            still.free(s.chr);
        }
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) step();
    }
    bool moves() {
        const float was = s.ring;
        step();
        return s.ring != was;
    }
};

inline int hold() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok && ++failed <= 8) std::printf("FAILED: %s\n", what);
    };
    for (const double fps : {15.0, 30.0, 60.0, 240.0}) {
        Ringer r;
        r.frame = 1 / fps;
        r.run(0.2);
        check(!r.hold.on() && r.moves(), "the bell rings first");
        r.run(60);
        check(r.hold.on() && !r.hold.torn() && r.s.ring >= kStill && r.s.ring < kStill + 2.5 / fps && r.s.ring < 1.8667f, "held before anything can break in");
        r.wanted = false;
        r.step();
        check(!r.hold.on() && r.moves(), "let go in the frame in which it is over");
        r.run(3);
        check(r.s.ring < 0 && r.held > 0, "the ring plays to its end");
        // The next ring.
        r.s.ring = 1.0f, r.wanted = true;
        r.run(2);
        check(r.hold.on(), "held again in another ring");
    }
    {   // Never for good.
        Ringer r;
        r.run(Hold::kLimit + 3);
        check(!r.hold.on() && !r.hold.torn() && r.s.ring < 0, "not longer than the limit, whatever is wanted");
        r.s.ring = 1.5f;
        check(!r.hold.tick(r.now, true, r.s), "... nor again for the same view");
    }
    {   // Our part of the frame does not come any more: a scene, a load, a fault.
        Ringer r;
        r.run(5);
        r.ticks = false;
        r.run(Still::kLease + 0.1);
        check(r.moves(), "nobody renews it: the game goes on");
    }
    {   // A slow frame does not let go.
        Ringer r;
        r.run(5);
        const float at = r.s.ring;
        r.now += 0.3;
        r.step();
        check(r.s.ring == at && r.hold.on(), "a slow frame");
    }
    for (int i = 0; i < 5; ++i) {
        Ringer r;
        r.run(3);
        if (i == 0) r.s.ring = -1;  // a stagger, a fall: another motion
        if (i == 1) r.s.chr = 0x2000, r.s.ring = 1.5f;
        if (i == 2) r.s.chr = 0;
        if (i == 3) r.s.mounted = true;
        if (i == 4) r.hold.let_go(), r.still.free(r.s.chr);  // the launch
        r.run(Hold::kGone + 0.05);
        check(!r.hold.on() && r.hold.torn() == (i < 4) && !r.still.holds(r.s.chr, r.now), "something else has our character");
        r.s = {0x1000, false, 1.5f};
        r.step();
        check(!r.hold.on(), "not again for the same view");
        r.wanted = false;
        r.step();
        check(!r.hold.torn(), "it is forgotten with the view");
    }
    {   // One frame without a word of the motion is none.
        Ringer r;
        r.run(3);
        const float at = std::exchange(r.s.ring, -1.0f);
        r.step();
        r.s.ring = at;
        r.run(1);
        check(r.hold.on(), "a frame that says nothing");
    }
    for (const Stance& s : {Stance{0x1000, true, 1.5f}, Stance{0, false, 1.5f}, Stance{0x1000, false, -1}, Stance{0x1000, false, 1.9f}, Stance{0x1000, false, 1.2f}}) {
        Hold h;
        check(!h.tick(1, true, s) && !h.on() && !h.torn(), "on a horse, without a ring, or too late in it: not held");
    }
    {   // Many of them, and more than there is room for.
        Still s;
        check(!s.any() && !s.holds(1, 0) && !s.holds(0, 0), "nobody");
        for (uintptr_t i = 1; i <= Still::kMost + 5; ++i) s.keep(i, 10);
        s.keep(0, 10);
        int n = 0;
        for (uintptr_t i = 0; i <= Still::kMost + 5; ++i) n += s.holds(i, 10.2);
        check(s.any() && n == Still::kMost && !s.holds(0, 10), "as many as there is room for");
        s.free(3);
        check(!s.holds(3, 10.2) && s.holds(4, 10.2) && !s.holds(4, 10.6), "one is let go, the others when their time is over");
        s.keep(900, 11);
        check(s.holds(900, 11.4) && !s.holds(5, 11), "their room is used again");
    }
    {   // The others' word.
        Others o;
        o.told(7, true, 10);
        o.told(8, true, 11);
        const auto who = [&o](double now) {
            uint64_t sum = 0;
            o.each(now, [&sum](uint64_t id) { sum += id; });
            return sum;
        };
        check(who(12) == 15 && who(13.5) == 8 && who(14) == 0 && !o.any(), "whoever does not say it again is let go");
        o.told(7, true, 20);
        o.told(7, false, 20.1);
        check(who(20.2) == 0, "... and whoever says that it is over");
        for (int i = 0; i < 100; ++i) o.told(7, true, 30 + i * kSay);
        check(who(30 + 99 * kSay + 1) == 7, "held as long as it is said");
        o.clear();
        check(!o.any(), "the session is over");
    }
    // Anything in any order: held only while it is wanted and in the ring, and afterwards the motion goes on.
    std::mt19937 dice(3);
    const auto roll = [&dice](int n) { return static_cast<int>(dice() % static_cast<unsigned>(n)); };
    int held = 0;
    for (int run = 0; run < 500; ++run) {
        Ringer r;
        for (int i = 0; i < 600; ++i) {
            switch (roll(40)) {
                case 0: r.wanted = !r.wanted; break;
                case 1: r.s.ring = 1.0f; break;
                case 2: r.s.ring = roll(4) ? r.s.ring : -1.0f; break;
                case 3: r.s.mounted = roll(4) == 0; break;
                case 4: r.s.chr = roll(4) ? 0x1000 : static_cast<uintptr_t>(roll(3)) * 0x1000; break;
                case 5: r.frame = 1.0 / (20 + roll(200)); break;
                default: break;
            }
            r.step();
            const bool stands = r.still.holds(r.s.chr, r.now);
            held += stands;
            check(!stands || (r.wanted && r.s.chr && !r.s.mounted && r.hold.on()), "held only while it is wanted");
        }
        r.wanted = false;
        r.s = {0x1000, false, 1.5f};
        r.step();
        check(r.moves(), "in the end nobody is held");
        if (failed) return failed;
    }
    check(held > 2000, "the random runs hold often");
    return failed;
}

}  // namespace knell_test
