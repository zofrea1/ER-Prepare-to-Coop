// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/signbook.h, the summon signs of the Vigil Soapstone: whole sessions of players who come, go and
// leave signs over slow links; the pictures on the ground through loads and a world whose middle moves; when one may be left;
// and the signs in the Death Knell's view.
#include "../src/er/coop/bossrooms.h"
#include "../src/er/coop/knellview.h"
#include "../src/er/coop/signbook.h"

#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace signs_test {

using namespace coop::signs;

struct Checks {
    int failed = 0;
    void operator()(bool ok, const char* what) {
        if (!ok && ++failed <= 8) std::printf("FAILED: %s\n", what);
    }
};

// ---------------------------------------------------------------- who knows of which sign
struct Room;
struct Net {
    Room* room = nullptr;
    uint64_t me = 0;
    uint64_t self() const { return me; }
    void send(uint64_t to, uint32_t world, const Sign& s) const;
};
struct Player {
    Net net;
    Shared<Net> signs{net};
    std::set<uint64_t> knows;  // who is in the session, for this game
    bool in = false;
};
struct Room {
    struct Packet {
        double at;
        uint64_t from, to;
        uint32_t world;
        int kind;  // 0: about a sign, 1: `sign.owner` has joined, 2: ... has left, 3: ... stands in the world
        Sign sign;
    };
    double now = 0;
    uint32_t world = 1;
    std::map<uint64_t, std::unique_ptr<Player>> all;
    std::map<std::pair<uint64_t, uint64_t>, std::deque<Packet>> links;  // in order, from each to each
    std::map<uint64_t, Sign> truth;
    std::mt19937 dice;

    explicit Room(unsigned seed) : dice(seed) {
        for (uint64_t id = 1; id <= 5; ++id) {
            auto p = std::make_unique<Player>();
            p->net = {this, 0x0110000100000000ull + id};
            all[p->net.me] = std::move(p);
        }
    }
    void post(uint64_t from, uint64_t to, int kind, const Sign& s) {
        links[{from, to}].push_back({now + (dice() % 300) / 1000.0, from, to, world, kind, s});
    }
    uint64_t host() const { return all.begin()->first; }
    void open() {
        ++world;
        Player& h = *all[host()];
        h.in = true;
        h.signs.begin(world);
    }
    // The host lets them in, tells them who is here and everybody else who comes, each over their own link; a second later they
    // stand in the world, and the host says that too.
    void join(uint64_t id) {
        Player& p = *all[id];
        p.in = true;
        p.signs.begin(world);
        p.knows = {host()};
        for (auto& [other, q] : all) {
            if (other == id || !q->in) continue;
            Sign who, them;
            who.owner = id;
            them.owner = other;
            if (other == host()) {
                q->knows.insert(id);
                continue;
            }
            post(host(), other, 1, who);
            post(host(), id, 1, them);
        }
        for (int n = 0; n < 25; ++n) step();
        if (p.in) {
            for (auto& [other, q] : all) {
                if (other == id || !q->in) continue;
                Sign who;
                who.owner = id;
                if (other == host()) q->signs.arrived(id);
                else post(host(), other, 3, who);
            }
        }
    }
    void leave(uint64_t id) {
        Player& p = *all[id];
        p.in = false;
        p.signs.end();
        truth.erase(id);
        for (auto& [other, q] : all) {
            Sign who;
            who.owner = id;
            if (other != id && q->in) post(id, other, 2, who);  // its goodbye, behind all it has sent
        }
    }
    void close() {
        for (auto& [id, p] : all) p->in = false, p->signs.end(), p->knows.clear();
        truth.clear();
    }
    void step() {
        now += 1.0 / 30;
        for (auto& [way, link] : links) {
            while (!link.empty() && link.front().at <= now) {
                const Packet k = link.front();
                link.pop_front();
                Player& p = *all[k.to];
                if (!p.in || k.world != world) {
                    if (k.kind == 0) p.signs.heard(k.from, k.world, k.sign);  // (nothing of another session may count)
                    continue;
                }
                const uint64_t who = k.sign.owner;
                if (k.kind == 0) {
                    if (p.knows.count(k.from)) p.signs.heard(k.from, k.world, k.sign);  // (session.cpp: nobody we do not know)
                } else if (k.kind == 1) {
                    if (all[who]->in) p.knows.insert(who);
                } else if (k.kind == 3) {
                    if (p.knows.count(who)) p.signs.arrived(who);
                } else if (k.kind == 2) {
                    p.knows.erase(who);
                    p.signs.left(who);
                }
            }
        }
    }
    bool same() const {
        for (const auto& [id, p] : all) {
            if (!p->in) {
                if (!p->signs.book().all().empty()) return false;
                continue;
            }
            if (p->signs.book().all().size() != truth.size()) return false;
            for (const auto& [owner, s] : truth) {
                const Sign* const here = p->signs.book().of(owner);
                if (!here || here->serial != s.serial || here->at.map != s.at.map || here->region != s.region) return false;
            }
        }
        return true;
    }
};
inline void Net::send(uint64_t to, uint32_t world, const Sign& s) const {
    if (world != room->world) return;
    for (const uint64_t other : std::set<uint64_t>(room->all[me]->knows)) {
        if ((!to || to == other) && room->all[other]->in) room->post(me, other, 0, s);
    }
}

inline int telling(int runs) {
    Checks check;
    for (int run = 0; run < runs && check.failed < 3; ++run) {
        Room r(static_cast<unsigned>(run) + 1);
        const auto roll = [&r](int n) { return static_cast<int>(r.dice() % static_cast<unsigned>(n)); };
        for (int sessions = 0; sessions < 3; ++sessions) {
            r.open();
            for (int i = 0; i < 300; ++i) {
                const uint64_t id = r.host() + static_cast<uint64_t>(roll(5));
                Player& p = *r.all[id];
                if (roll(12) == 0) {
                    // (nobody comes back before the others have heard the goodbye: session.cpp's knock takes longer)
                    if (!p.in) {
                        for (int n = 0; n < 12; ++n) r.step();
                        r.join(id);
                    } else if (id != r.host()) {
                        r.leave(id);
                    }
                } else if (roll(6) == 0 && p.in) {
                    Sign s;
                    s.at.map = 0x3C2A2400u + static_cast<uint32_t>(roll(200));
                    s.region = static_cast<uint32_t>(roll(3));
                    r.truth[id] = p.signs.leave(s);
                } else if (roll(20) == 0 && p.in) {
                    p.signs.take_away();
                    r.truth.erase(id);
                }
                r.step();
                if (i % 60 == 59) {
                    for (int n = 0; n < 40; ++n) r.step();
                    check(r.same(), "everybody knows the last sign of each player who is there, and no other");
                    for (const auto& [me, q] : r.all) {
                        if (!q->in) continue;
                        for (const Sign& s : q->signs.book().all()) {
                            const Sign* const found = q->signs.book().find(id_of(s));
                            check(found == q->signs.book().of(s.owner) && is_sign(id_of(s)) && !is_sign(s.owner), "a sign is found by its id");
                        }
                    }
                }
            }
            r.close();  // with messages still on their way
        }
    }
    // Whoever has chosen a sign has not chosen the one that takes its place.
    for (uint32_t serial = 1; serial < 200; ++serial) {
        for (const uint64_t owner : {0x0110000100000001ull, 0x01100001FFFFFFFFull}) {
            check(id_of(owner, serial) != id_of(owner, serial + 1) && id_of(owner, serial) != id_of(owner + 1, serial), "each sign has an id of its own");
        }
    }
    return check.failed;
}

// ---------------------------------------------------------------- the pictures
struct World {
    std::set<uint32_t> loaded;
    float middle[3] = {};
    struct Effect {
        bool own = false, living = false, held = false;
        float at[3] = {}, angle = 0;
    };
    std::vector<Effect> effects{1};  // a handle is its number, 0 none
    bool makes = true;
    bool twice = false, dead_moved = false;

    bool where(const Place& p, float at[3]) const {
        if (!loaded.count(p.map)) return false;
        for (int i = 0; i < 3; ++i) at[i] = p.pos[i] - middle[i] + (i == 0 ? static_cast<float>(p.map) * 100 : 0);
        return true;
    }
    size_t make(bool own, const float at[3], float angle) {
        if (!makes) return 0;
        Effect e{own, true, true, {at[0], at[1], at[2]}, angle};
        effects.push_back(e);
        return effects.size() - 1;
    }
    bool alive(size_t& h) const { return h && effects[h].living; }
    void move(size_t& h, const float at[3], float angle) {
        dead_moved |= !effects[h].living;
        std::copy(at, at + 3, effects[h].at);
        effects[h].angle = angle;
    }
    void end(size_t& h) {
        twice |= !effects[h].held;
        effects[h].living = effects[h].held = false;
        h = 0;
    }
    void load() {  // the game ends every effect; whoever holds one still has to let it go
        for (Effect& e : effects) e.living = false;
    }
    size_t held() const {
        return static_cast<size_t>(std::count_if(effects.begin(), effects.end(), [](const Effect& e) { return e.held; }));
    }
};

inline int pictures(int runs) {
    Checks check;
    for (int run = 0; run < runs && check.failed < 3; ++run) {
        std::mt19937 dice(static_cast<unsigned>(run) + 7);
        const auto roll = [&dice](int n) { return static_cast<int>(dice() % static_cast<unsigned>(n)); };
        World w;
        Pictures<World, size_t> drawn(w);
        Book book;
        uint32_t serial = 0;
        bool here = true, as_others = false;
        double now = 0, refused_until = 0;
        for (int i = 0; i < 400; ++i) {
            now += 1.0 / 30;
            switch (roll(12)) {
                case 0:
                case 1: {
                    Sign s;
                    s.owner = static_cast<uint64_t>(1 + roll(4));
                    s.serial = ++serial;
                    s.at.map = static_cast<uint32_t>(roll(4));
                    for (float& x : s.at.pos) x = static_cast<float>(roll(100));
                    s.at.angle = static_cast<float>(roll(6));
                    book.put(s);
                    break;
                }
                case 2: book.take(static_cast<uint64_t>(1 + roll(4))); break;
                case 3: w.loaded.insert(static_cast<uint32_t>(roll(4))); break;
                case 4: w.loaded.erase(static_cast<uint32_t>(roll(4))); break;
                case 5: w.middle[roll(3)] += static_cast<float>(roll(3) - 1) * 256; break;
                case 6: here = roll(4) != 0; break;
                case 7: w.load(); break;
                case 8: w.makes = roll(3) != 0; break;
                case 9: as_others = roll(2) == 0; break;
                default: break;
            }
            const size_t tried = w.effects.size();
            drawn.tick(book.all(), 1, as_others, here, now);
            if (!w.makes && here) refused_until = now + 1.1;
            size_t want = 0, there = 0;
            for (const Sign& s : book.all()) {
                float at[3];
                if (!here || !w.where(s.at, at)) continue;
                ++want;
                there += static_cast<size_t>(std::count_if(w.effects.begin(), w.effects.end(), [&](const World::Effect& e) {
                    return e.living && e.held && e.own == (s.owner == 1 && !as_others) && std::equal(at, at + 3, e.at) && e.angle == s.at.angle;
                }));
            }
            check(w.held() == drawn.many() && !w.twice && !w.dead_moved, "each effect is let go once");
            check(w.held() <= want, "no picture without a sign");
            if (now > refused_until) check(there >= want && w.held() == want, "every sign whose block is loaded lies where it was left");
            check(w.effects.size() - tried <= 4, "none is made again and again");
        }
        const size_t made = w.effects.size();
        w.makes = here = true;
        for (int i = 0; i < 60; ++i) drawn.tick(book.all(), 1, as_others, here, now += 1.0 / 30);
        check(w.effects.size() <= made + book.all().size(), "what is there stays as it is");
        drawn.tick({}, 1, as_others, true, now);
        check(!w.held() && !drawn.many(), "the session is over: none is left on the ground");
    }
    return check.failed;
}

// ---------------------------------------------------------------- whom a sign is for, a boss's hall, a changed place, the line
inline int places() {
    Checks check;
    // The regions are the game's: Stormveil before Godrick's door and his hall, the Roundtable Hold, Limgrave.
    constexpr uint32_t kBeforeDoor = 1000001, kHall = 1000000, kHold = 1110000, kLimgrave = 6100000;
    const auto sign = [](uint32_t region, bool invaded) {
        Sign s;
        s.owner = 7, s.serial = 1, s.region = region, s.invaded = invaded;
        return s;
    };
    const Sign hold = sign(kHold, false), field = sign(kLimgrave, true);
    check(offered(hold, false, false) && offered(field, false, false), "co-op players go to every sign");
    check(!offered(hold, true, false) && !offered(hold, true, true), "no invader sees or reaches one in the Hold");
    check(offered(field, true, true), "an invader goes to one in the field");
    check(!offered(field, true, false), "... not once the region's answer has changed");

    // The hall, by the bosses that are fought: Godrick, a dragon of the fields, Radahn (by his script), a mod's boss in a dungeon.
    using coop::bossrooms::in_a_hall;
    const auto fight = [](int32_t name, uint32_t block) {
        coop::teamlogic::Fight f;
        f.boss[1] = {name, 1, block};
        return f;
    };
    check(in_a_hall(fight(904750000, 0x0A000000)) && in_a_hall(fight(904730000, 0x3C332400)) && in_a_hall(fight(5, 0x1E010000)),
          "whose fight has a hall");
    check(!in_a_hall(fight(904500600, 0x3C2B2400)) && !in_a_hall({}), "a boss of the fields has none, and no fight neither");

    const auto fighter = [](uint32_t region, bool same_map, float metres) {
        Fighter f;
        f.region = region, f.same_map = same_map, f.metres = metres;
        return f;
    };
    const Sign inside = sign(kHall, false), outside = sign(kBeforeDoor, true);
    check(fought_at(inside, fighter(kHall, true, 60)) && fought_at(inside, fighter(kHall, true, 140)) && fought_at(inside, fighter(kHall, true, -1)),
          "a sign anywhere in the hall is closed while somebody fights there");
    check(!fought_at(outside, fighter(kHall, true, 3)), "... and one right before the door is open");
    check(!fought_at(inside, fighter(kBeforeDoor, true, 3)), "another fight than the hall's does not close it");
    const Sign shared = sign(kLimgrave, true), unknown = sign(0, false);
    check(fought_at(shared, fighter(kLimgrave, true, 40)) && !fought_at(shared, fighter(kLimgrave, true, 400)) &&
              fought_at(shared, fighter(kLimgrave, false, -1)),
          "a region that a hall shares with the land: by the distance, and closed when that is not known");
    check(fought_at(unknown, fighter(kHall, true, 40)) && !fought_at(unknown, fighter(kHall, true, 90)) &&
              !fought_at(unknown, fighter(kHall, false, -1)) && fought_at(inside, fighter(0, true, -1)),
          "a region that is not known");

    // What was on its way when a session ended comes into the next one, or into none.
    Room room(1);
    Player& us = *room.all[room.host()];
    const uint64_t them = room.all.rbegin()->first;
    check(!us.signs.heard(them, 0, field) && !us.signs.heard(them, 5, field), "without a session no sign is heard of");
    us.signs.begin(6);
    check(!us.signs.heard(them, 5, field) && !us.signs.heard(us.net.me, 6, field) && us.signs.book().all().empty(),
          "nor one of another session, nor our own from elsewhere");
    check(us.signs.heard(them, 6, field) && us.signs.book().of(them), "one of this session is");

    Place at;
    at.map = 0x3C2C2400;
    check(!place_is_gone(at, 0x3C2C2400, true) && place_is_gone(at, 0x3C2C2410, false), "an open tile that the meteor has changed");
    at.map = 0x0B000000;
    check(!place_is_gone(at, 0x0B000000, false) && place_is_gone(at, 0x0B000000, true), "the capital of before the burning");
    at.map = 0x0B050000;
    check(!place_is_gone(at, 0x0B050000, true), "... and the one of after it");

    // One line on the screen, three who write it. Whoever watches a teammate from beside a sign reads the teammate's name.
    std::string screen;
    NameLine line;
    const auto frame = [&](bool view, bool fallen, bool beside, bool notice = false) {
        switch (line.tick(view, fallen, beside, notice)) {
            case NameLine::Do::Show: screen = "sign"; break;
            case NameLine::Do::Empty: screen.clear(); break;
            case NameLine::Do::Nothing: break;
        }
    };
    frame(false, false, true);
    check(screen == "sign", "beside a sign one reads whose it is");
    frame(false, false, false);
    check(screen.empty() && !line.on(), "a step away the line is gone");
    frame(false, false, true);
    frame(false, true, true);
    check(screen.empty(), "a fall takes it away");
    screen = "Spectating";
    for (int i = 0; i < 40; ++i) frame(false, true, true);
    check(screen == "Spectating", "and nothing of ours is over whom we watch");
    frame(false, false, true);
    check(screen == "sign", "up again beside it");
    for (int i = 0; i < 40; ++i) {
        frame(false, false, true, true);
        check(screen.empty(), "the name is not over the game's notice");
    }
    frame(false, false, true);
    check(screen == "sign", "and is back behind it");
    screen = "view";
    frame(true, false, true);
    frame(true, false, false);
    check(screen == "view", "the Knell's view has the line for itself");
    return check.failed;
}

// ---------------------------------------------------------------- when one may be left; the Knell's view
inline int leaving() {
    Checks check;
    for (int bits = 0; bits < 1 << 8; ++bits) {
        const auto bit = [bits](int i) { return (bits >> i & 1) != 0; };
        const Placing p{bit(0), bit(1), bit(2), bit(3), bit(4), bit(5), bit(6), bit(7)};
        const No no = refusal(p);
        const bool may = p.together && !p.invading && p.standing && !p.down && !p.boss_fight && !p.elsewhere;
        check((no == No::None) == (may && !p.off_ground && p.floor), "a sign is left on firm ground, in the session, by who is no invader");
        check(greys(no) == !may, "the Soapstone is grey but for the spot");
        const bool holds[] = {true, !p.together, p.invading, !p.standing, p.down, p.boss_fight, p.elsewhere, p.off_ground, !p.floor};
        check(holds[static_cast<int>(no)] && *no_name(no), "the reason said is one that holds");
    }
    // A jump over a slope, on foot and on a horse whose saddle is 1.3 m up: a sign is left only while the feet or the hooves are
    // at the floor, and it lies on the floor then, never in the air. (Seen: 1.0 m up, 0.3 s into a jump, no fall yet.)
    for (const float saddle : {0.0f, 1.3f}) {
        int left = 0, refused = 0;
        for (int frame = 0; frame <= 60; ++frame) {
            const float t = static_cast<float>(frame) / 60, up = 4.2f * t - 4.9f * t * t, floor = 70.1f - 0.2f * t;
            const float feet = up > 0 ? floor + up : floor;
            const Footing on = footing(feet + saddle, feet, floor);
            Placing p;
            p.together = p.standing = true;
            p.off_ground = !on.stands;  // the game's own words say nothing: neither a ladder nor a fall
            if (refusal(p) == No::OffGround) {
                ++refused;
                check(feet - floor > 0.3f, "who stands may leave one");
                continue;
            }
            ++left;
            const float lies = feet + saddle + on.down;
            check(lies - floor < 0.01f && floor - lies < 0.01f, "a sign lies on the floor, not in the air");
        }
        check(left >= 10 && refused >= 30, "in a jump none is left");
    }
    check(!footing(71.1f, 71.1f, 70.1f).stands, "the jump of the test");
    check(footing(70.1f, 70.1f, 70.1f).stands && footing(70.1f, 70.1f, 70.1f).down == 0, "on flat ground it lies at the feet");
    check(footing(70.0f, 70.0f, 71.5f).stands && footing(70.0f, 70.0f, 71.5f).down == 0, "under a low roof it stays at the feet");
    check(!footing(70, 70, std::nanf("")).stands, "no height, no sign");
    struct Screen : coop::knell::Eyes {
        coop::knell::Id camera = 0;
        void look_at(coop::knell::Id who) override { camera = who; }
        void prompt(const coop::knell::Mate&, size_t, size_t) override {}
        void no_prompt() override {}
        void hide_keys(bool) override {}
        void opened() override {}
        void ended(coop::knell::End) override {}
    } screen;
    using coop::knell::Hindrance;
    const uint64_t player = 0x0110000100000002ull, one = id_of(player, 1), next = id_of(player, 2);
    const auto mate = [](uint64_t id, bool seen, float metres, Hindrance h) {
        coop::knell::Mate m;
        m.id = id, m.seen = seen, m.metres = metres, m.hindrance = h, m.sign = is_sign(id);
        return m;
    };
    coop::knell::Frame f;
    f.now = 1;
    f.mates = {mate(player, false, 900, Hindrance::None), mate(one, true, 5, Hindrance::BossFight)};
    coop::knell::View view(screen);
    const auto press = [&](bool coop::knell::Frame::*key) {
        f.*key = true, f.now += 0.1, view.tick(f);
        f.*key = false, f.now += 0.1, view.tick(f);
    };
    check(view.open(f) && view.shown() == player && !screen.camera, "it opens on a player, however near a sign is");
    press(&coop::knell::Frame::right);
    check(view.shown() == one && screen.camera == one, "the sign is the next, and the camera goes there");
    press(&coop::knell::Frame::go);
    check(view.is_open() && !view.take_chosen(), "nobody goes into a boss's room while the fight is on");
    f.mates[1] = mate(next, true, 7, Hindrance::None);
    view.tick(f);
    check(view.shown() == player, "the sign shown is replaced: its owner is shown, not another place under the same finger");
    press(&coop::knell::Frame::left);
    press(&coop::knell::Frame::go);
    check(!view.is_open() && view.take_chosen() == next, "a sign is chosen");
    f.mates = {mate(next, false, -1, Hindrance::None)};
    check(view.open(f) && view.shown() == next, "a sign alone, far away");
    f.mates.clear();
    view.tick(f);
    check(!view.is_open() && !screen.camera, "it is gone, and nobody is left");
    return check.failed;
}

}  // namespace signs_test
