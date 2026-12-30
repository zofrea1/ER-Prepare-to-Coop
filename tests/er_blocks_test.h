// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Offline test of src/er/coop/blockanswer.h with the real teamlogic.cpp: two to five players rest, load, walk from block to
// block, join and leave over links with delay, and the game's own talk about blocks goes on between them as its code of
// 2.7.2.0 does it (packets 35, 36, 42, 43, 45, 22, and which of them a loading game reads). A load asks for its blocks soon
// after it has begun, and ends when they are complete. Players also go to a fight at a sign, into a world of its own, and
// come back. What must hold: no world has anything of the time before its last reset, every loaded block is complete in the
// end, no load waits for ever, and whoever has been killed since the last rest is dead for everybody, whoever's reset came
// last. (Three holes of the game's own are left out of that: World::nobody_tells, alone, leave.)
#include "../src/er/coop/blockworlds.h"
#include "../src/er/coop/blockanswer.h"
#include "../src/er/coop/teamlogic.h"
#include "../src/er/coop/worldorder.h"

#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace blocks_test {

using namespace coop::teamlogic;
using coop::rests::Blocks;
using coop::rests::Kept;
using coop::rests::Place;
using coop::rests::Told;
using coop::rests::WorldOrder;

constexpr int kBlocks = 5;

// Stands for the lock around Kept: nothing of the game's may be called under it.
struct Guard {
    int held = 0;
    void lock() { ++held; }
    void unlock() { --held; }
};

struct Block {
    std::map<uint32_t, uint32_t> dead;  // enemy -> the world (its reset's number) in which it died
    uint32_t flag = 0, flag_of = 0;     // one flag that lasts until a rest: its value and that world
};
struct Entry {  // the game's record of a loaded block
    bool own = false, host = false, done = false;
};
struct Packet {
    double at;
    Id from;
    int id;  // the game's number, 0: ours, 0x6E: the marker, with a second word: the one for the flags
    std::vector<uint32_t> w;
    std::vector<uint8_t> bytes;
    Message m;
};


struct World;
struct Node : Game {
    World* w = nullptr;
    Id id = 0;
    bool host = false, here = false, loaded = false;
    bool begun = false;             // ... the world that loads has begun: its blocks are asked for
    double map_at = 0, load_ends = 0, reset_ends = 0;
    uint32_t sign = 0;              // the fight at a sign that we are in
    double follows_at = 0;          // ... we go in there after the host then, 0: no
    coop::rests::Worlds known;      // as of the last frame
    WorldOrder order;
    Kept kept_packets;
    Guard guard;
    std::map<uint32_t, Block> kept; // ... and what our game has kept of the world outside
    double slow = 0;  // our own messages come this much later
    double came_at = 0;
    Team team{*this};
    uint32_t epoch = 0;  // the reset whose world this game shows
    uint32_t came_to = 0;  // ... and that of the world it has come into, which it learns with the host's first word
    uint32_t world_now() const { return team.uncounted() ? came_to : epoch; }
    std::map<uint32_t, Block> live, store;
    std::map<uint32_t, Entry> entries;
    std::map<uint32_t, Id> owner;
    std::map<uint32_t, std::set<Id>> has;  // host: who has the block loaded
    std::map<Id, std::deque<Packet>> in;   // what has come, per sender
    std::set<uint32_t> after_load;
    std::map<Id, uint32_t> lasting;  // the host's lasting flags as last told
    // Flags of the moment that scripts tell of one by one (1A), and the world that each was set in. A reset takes them off in the
    // middle, and the scripts set new ones in the same frame.
    std::map<uint32_t, uint32_t> marks;
    double flags_at = 0;            // the reset that runs comes to them then, 0: it has, or none runs
    uint32_t flags_of = 0;          // the world whose flags stand here
    double marks_from = 0;          // what was told before that is not looked for: we were elsewhere, or a host's load took it
    bool old_build = false;         // it knows nothing of a marker for the flags
    Blocks blocks;
    int cut = 0, whole = 0, asked = 0, anew = 0;  // what our code did

    double now() override;
    void send(Id to, const Message& m) override;
    bool in_world() override { return loaded; }
    bool resetting() override { return reset_ends > now(); }
    void reset_world() override;
    bool mark(uint32_t n) override;
    void death_goes_on(Release) override {}
    bool can_show(Id) override { return false; }
    void show(Id) override {}
    void nobody_to_show() override {}
    void reload_goes(Reload) override {}
    void fight_lost(const Fight&) override {}
    bool fight_runs(const Fight&) override { return false; }
    bool bosses_dead(const Fight&) override { return false; }
    void refused(Id) override {}
    void scene_goes_on() override {}
    void teammate_died(Id) override {}
    void fight_begun(Id, const Fight&) override {}
    void rested(Id, Why, uint32_t) override {}
    void log(const std::string&) override {}
    std::string name(Id i) override { return "P" + std::to_string(i); }

    Id owner_of(uint32_t b) const {
        const auto it = owner.find(b);
        return it == owner.end() ? 0 : it->second;
    }
    void load(uint32_t b);
    void unload(uint32_t b);
    void start_load(const std::set<uint32_t>& then);
    void to_a_sign(uint32_t fight);
    void back_from_the_sign(const std::set<uint32_t>& then);
    void set_owner(uint32_t b, Id who);
    void told_loaded(Id from, uint32_t b, bool on);
    void ask(uint32_t b, Id who);
    void answer(Id to, int kind, uint32_t b);
    void take(const std::vector<uint8_t>& p);
    void hear(bool old, std::vector<uint8_t> p);
    void kill(uint32_t b);
    void set_flag(uint32_t b);
    void tell_flag();
    void frame();
};

struct World {
    double t = 0, lag_min = 0.01, lag_max = 0.1;
    std::mt19937 rng;
    std::vector<std::unique_ptr<Node>> nodes;
    std::map<std::pair<Id, Id>, double> last_game, last_ours;
    std::vector<std::pair<Id, Packet>> wire;
    uint32_t next_enemy = 1, lasting = 1;
    struct Death {
        uint32_t world;  // the reset of that world
        double at;
    };
    std::map<uint32_t, std::map<uint32_t, Death>> truth;  // block -> everybody killed
    struct Mark {
        uint32_t world;
        double at;
        Id by;
    };
    std::map<uint32_t, Mark> marks;  // every flag told
    int failed = 0;
    bool late_tick;  // the game reads what has waited before our code knows that the load is over
    std::string scene;

    World(unsigned seed, std::string name) : rng(seed), late_tick((seed & 1) != 0), scene(std::move(name)) {}
    double rnd(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }
    bool chance(double per_second) { return rnd(0, 1) < per_second / 60; }
    void fail(const std::string& what) {
        if (++failed <= 3) std::printf("FAILED [%s] at %.2f: %s\n", scene.c_str(), t, what.c_str());
    }
    Node* node(Id id) {
        for (auto& n : nodes) {
            if (n->id == id && n->here) return n.get();
        }
        return nullptr;
    }
    Node* host() { return nodes[0].get(); }
    Node* add() {
        nodes.push_back(std::make_unique<Node>());
        Node* n = nodes.back().get();
        n->w = this;
        n->id = nodes.size();
        n->host = nodes.size() == 1;
        if (n->host) {
            n->here = n->loaded = true;
            n->team.begin(true, n->id);
        }
        return n;
    }
    void join(Node* n, const std::set<uint32_t>& stands_in) {
        const Id id = n->id;
        n->live.clear();
        n->store.clear();
        n->entries.clear();
        n->owner = host()->owner;  // (the host's list comes with the join)
        n->has.clear();
        n->in.clear();
        n->order.only([](uintptr_t) { return false; });
        n->kept_packets.clear();
        n->epoch = 0;
        n->came_to = host()->team.own().ordered;
        n->came_at = t;
        n->reset_ends = n->slow = n->flags_at = 0;
        n->marks.clear();
        n->flags_of = n->came_to;
        n->marks_from = t;
        n->sign = 0;
        n->follows_at = 0;
        n->known = {};
        n->here = true;
        n->team.begin(false, id);
        for (auto& o : nodes) {
            if (o.get() == n || !o->here) continue;
            n->team.joined(o->id, o->host);
            o->team.joined(id, false);
        }
        n->loaded = true;
        n->start_load(stands_in);
    }
    // Holes of the game's own, which are not looked at here. Whoever answers may not know all the dead: they load and have not
    // read of them, or are at a sign and have put them away for that time. Who has come after they fell never hears of them.
    void nobody_tells(Id to, uint32_t b, const std::map<uint32_t, uint32_t>& told) {
        for (auto d = truth[b].begin(); d != truth[b].end();) {
            const bool gone = !told.count(d->first) && node(to) && d->second.at <= node(to)->came_at;
            d = gone ? truth[b].erase(d) : std::next(d);
        }
    }
    // ... and when the last friend goes, the host knows what it knows: with nobody here the game reads no packets.
    void alone(const Node& host) {
        for (auto& b : truth) {
            for (auto d = b.second.begin(); d != b.second.end();) {
                bool known = false;  // (what it knows of a world that its own reset has still to make will be gone)
                for (const auto* m : {&host.live, &host.store, &host.kept}) {
                    const auto of = m->find(b.first);
                    known = known || (of != m->end() && of->second.dead.count(d->first) && d->second.world == host.epoch);
                }
                d = known ? std::next(d) : b.second.erase(d);
            }
        }
    }
    void leave(Node* n) {
        n->here = false;
        n->loaded = false;
        n->team.end();
        for (auto& o : nodes) {
            // (Whatever they have told us of and we have not read, in a load, goes with them: the game closes their way.)
            if (o->here) {
                for (const Packet& p : o->in[n->id]) {
                    if (p.id == 0x45) truth[p.w[0]].erase(p.w[1]);
                }
            }
            o->in.erase(n->id);
            o->order.only([n](uintptr_t way) { return way != n->id; });
            const coop::rests::Worlds was = o->team.worlds();
            o->kept_packets.left(n->id, was.find(n->id));
        }
        for (const auto& p : wire) {
            if (p.second.from == n->id && p.second.id == 0x45) truth[p.second.w[0]].erase(p.second.w[1]);
        }
        for (auto m = marks.begin(); m != marks.end();) m = m->second.by == n->id ? marks.erase(m) : std::next(m);
        for (auto& o : nodes) {
            if (o->here) o->team.left(n->id);
        }
        wire.erase(std::remove_if(wire.begin(), wire.end(),
                                  [n](const auto& p) { return p.first == n->id || p.second.from == n->id; }), wire.end());
        Node* h = host();
        for (uint32_t b = 1; b <= kBlocks; ++b) h->told_loaded(n->id, b, false);
        if (std::count_if(nodes.begin(), nodes.end(), [](const auto& o) { return o->here; }) == 1) alone(*h);
    }
    void game_send(Id from, Id to, int id, std::vector<uint32_t> words, std::vector<uint8_t> bytes = {}) {
        double& last = last_game[{from, to}];
        last = std::max(last + 1e-5, t + rnd(lag_min, lag_max) + (rnd(0, 1) < 0.02 ? rnd(0.2, 1) : 0));
        wire.push_back({to, {last, from, id, std::move(words), std::move(bytes), {}}});
    }
    void game_send_all(Id from, int id, const std::vector<uint32_t>& words) {
        for (auto& o : nodes) {
            if (o->here && o->id != from) game_send(from, o->id, id, words);
        }
    }
    void step() {
        t += 1.0 / 60;
        std::stable_sort(wire.begin(), wire.end(), [](const auto& a, const auto& b) { return a.second.at < b.second.at; });
        size_t due = 0;
        while (due < wire.size() && wire[due].second.at <= t) ++due;
        for (size_t i = 0; i < due; ++i) {
            Node* to = node(wire[i].first);
            if (!to) continue;
            std::deque<Packet>& in = to->in[wire[i].second.from];
            if (wire[i].second.id == 0x6E) {
                to->order.marker(static_cast<uintptr_t>(wire[i].second.from), wire[i].second.w[0], wire[i].second.w.size() > 1, [&](uint32_t id) {
                    return static_cast<uint32_t>(std::count_if(in.begin(), in.end(), [&](const Packet& p) { return p.id == static_cast<int>(id); }));
                });
            }
            in.push_back(wire[i].second);
        }
        wire.erase(wire.begin(), wire.begin() + static_cast<ptrdiff_t>(due));
        for (auto& n : nodes) {
            if (n->here) n->frame();
        }
        for (auto& n : nodes) {
            if (!n->here) continue;
            for (const auto& m : n->marks) {
                if (m.second < n->flags_of) fail(n->name(n->id) + ": a flag of world " + std::to_string(m.second) + " in world " + std::to_string(n->flags_of));
            }
            for (const auto& b : n->live) {
                const std::string where = n->name(n->id) + ", world " + std::to_string(n->epoch) + ", block " + std::to_string(b.first);
                for (const auto& d : b.second.dead) {
                    if (d.second < n->epoch) fail(where + ": an enemy is dead since world " + std::to_string(d.second));
                }
                if (b.second.flag && b.second.flag_of < n->epoch) fail(where + ": a flag of world " + std::to_string(b.second.flag_of));
            }
        }
    }
    void run(double seconds) {
        for (const double end = t + seconds; t < end;) step();
    }
    bool until(double most, const std::function<bool()>& done) {
        for (const double end = t + most; t < end && !done();) step();
        return done();
    }
    Id owner_of_host(uint32_t b) { return host()->owner_of(b); }
    void quiet_end() {
        for (auto& n : nodes) n->slow = 0;
        run(20);
        for (auto& n : nodes) {
            if (n->here && n->sign) n->back_from_the_sign({1});
        }
        run(40 + Blocks::kBothLoad);
        for (auto& n : nodes) {
            if (!n->here) continue;
            if (!n->loaded) fail(n->name(n->id) + " loads for ever");
            for (const auto& e : n->entries) {
                if (!e.second.done) {
                    fail(n->name(n->id) + " still waits for block " + std::to_string(e.first) + (e.second.own ? "" : ", the owner's part") +
                         (e.second.host ? "" : ", the host's part"));
                }
                if (n->blocks.waits_for_owner(e.first)) fail("somebody is asked again for ever");
            }
            if (n->epoch != host()->epoch) fail(n->name(n->id) + " has not done the last reset");
            for (const auto& m : marks) {
                if (m.second.world != n->flags_of || m.second.at <= n->marks_from || n->marks.count(m.first)) continue;
                fail(n->name(n->id) + ": a flag is missing that " + n->name(m.second.by) + " has told since the last rest, at " + std::to_string(m.second.at));
                break;
            }
            for (const auto& b : n->live) {
                for (const auto& d : truth[b.first]) {
                    if (d.second.world == n->epoch && !b.second.dead.count(d.first)) {
                        fail(n->name(n->id) + ", block " + std::to_string(b.first) + ": an enemy stands that was killed since the last rest, number " +
                             std::to_string(d.first) + ", the block is " + (owner_of_host(b.first) == n->id ? "ours" : "another's"));
                        break;
                    }
                }
                for (const auto& d : b.second.dead) {
                    if (d.second < n->epoch) fail(n->name(n->id) + ", block " + std::to_string(b.first) + ": an enemy is missing after the rest");
                }
            }
            if (!n->host && !n->entries.empty() && n->lasting[1] == 0) fail(n->name(n->id) + " has never got the lasting flags");
        }
    }
};

inline double Node::now() { return w->t; }
inline void Node::send(Id to, const Message& m) {
    for (auto& o : w->nodes) {
        if (o.get() == this || !o->here || (to && o->id != to)) continue;
        double& last = w->last_ours[{id, o->id}];
        last = std::max(last + 1e-5, w->t + w->rnd(w->lag_min, w->lag_max) + o->slow);
        w->wire.push_back({o->id, {last, id, 0, {}, {}, m}});
    }
}
inline bool Node::mark(uint32_t n) {
    if (!loaded) return false;
    w->game_send_all(id, 0x6E, {n});
    return true;
}
inline void Node::reset_world() {
    epoch = team.begun();
    for (auto& b : live) b.second = Block{};
    store.clear();
    reset_ends = w->t + w->rnd(0.15, 0.6);
    flags_at = w->t + w->rnd(0.02, 0.1);
}
// A script here sets a flag of the moment, for everybody.
inline void Node::tell_flag() {
    if (!loaded || sign || team.uncounted()) return;
    const uint32_t flag = w->next_enemy++;
    marks[flag] = flags_of;
    // (An old build's are told apart by the one marker alone, which it sends when its reset is done.)
    if (!old_build || !resetting()) w->marks[flag] = {flags_of, w->t, id};
    w->game_send_all(id, 0x1A, {flag, flags_of});
}
// The host's list of owners (MapOwner_*), and the question again (CB1A70 -> C93700 -> C938A0).
inline void Node::set_owner(uint32_t b, Id who) {
    owner[b] = who;
    ask(b, who);
    w->game_send_all(id, 0x36, {b, static_cast<uint32_t>(who)});
}
inline void Node::told_loaded(Id from, uint32_t b, bool on) {
    if (on) {
        has[b].insert(from);
        if (!owner_of(b)) {
            set_owner(b, from);
            if (from != id) answer(from, 2, b);
        } else if (from != id) {
            answer(from, 1, b);
            if (owner_of(b) == id) answer(from, 0, b);
        }
    } else {
        has[b].erase(from);
        if (owner_of(b) == from) set_owner(b, has[b].empty() ? 0 : *has[b].begin());
    }
}
inline void Node::ask(uint32_t b, Id who) {
    const auto e = entries.find(b);
    if (e == entries.end() || e->second.done || e->second.own) return;
    if (!who || who == id) {
        if (host) {
            e->second.done = true;
        } else {
            e->second.host = false;
            w->game_send(id, w->host()->id, 0x42, {2, b});
        }
    } else {
        w->game_send(id, who, 0x42, {0, b});
    }
}
inline void Node::load(uint32_t b) {
    live[b] = store[b];
    store.erase(b);
    Entry& e = entries[b] = Entry{};
    const Id who = owner_of(b);
    if (!who || who == id) {
        e.done = host;
    } else {
        w->game_send(id, who, 0x42, {0, b});
        e.host = host;
    }
    if (host) told_loaded(id, b, true);
    else w->game_send(id, w->host()->id, 0x35, {b, 1});
}
inline void Node::unload(uint32_t b) {
    store[b] = live[b];
    live.erase(b);
    entries.erase(b);
    if (host) told_loaded(id, b, false);
    else w->game_send(id, w->host()->id, 0x35, {b, 0});
}
inline void Node::start_load(const std::set<uint32_t>& then) {
    if (!loaded) return;
    while (!live.empty()) unload(live.begin()->first);
    if (host) marks.clear(), marks_from = w->t;
    if (flags_at) {  // the game leaves them out then, and our code does it (rests.cpp)
        flags_at = 0;
        marks.clear();
        flags_of = team.begun();
    }
    team.loading();
    loaded = begun = false;
    after_load = then;
    map_at = w->t + w->rnd(0.3, 1.5);
    load_ends = w->t + w->rnd(2, 20);
}
// Into the world of one of the game's people, where nothing of the shared world is loaded, and back out of it: the game puts
// in again what it had taken along on the way in.
inline void Node::to_a_sign(uint32_t fight) {
    if (!loaded || sign) return;
    team.set_sign(sign = fight, false);
    start_load({});
    kept.swap(store);
    store.clear();
}
inline void Node::back_from_the_sign(const std::set<uint32_t>& then) {
    if (!loaded || !sign) return;
    start_load(then);
    marks.clear(), marks_from = w->t;
    team.set_sign(sign = 0, false);
    store.swap(kept);
    kept.clear();
}
// 0: the owner's part, 1: the host's lasting flags, 2: all that the host knows.
inline void Node::answer(Id to, int kind, uint32_t b) {
    if (kind && !host) return;
    std::vector<uint8_t> p;
    const auto word = [&](uint32_t v) { p.insert(p.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); };
    word(b);
    word(kind == 1 ? 0 : b % 3);
    for (uint32_t i = 0; kind != 1 && i < b % 3; ++i) word(0xD000 + i);
    const Block none;
    const Block& a = live.count(b) ? live[b] : store.count(b) ? store[b] : none;
    if (kind != 1) w->nobody_tells(to, b, a.dead);
    if (kind == 1) {
        for (int i = 0; i < 4; ++i) word(0);
    } else {
        word(static_cast<uint32_t>(a.dead.size() * 8));
        for (const auto& d : a.dead) word(d.first), word(d.second);
        word(kind == 0 ? 4 : 0);
        if (kind == 0) word(world_now());
        word(0);
        word(8);
        word(a.flag), word(a.flag_of);
    }
    word(kind ? 4 : 0);
    if (kind) word(w->lasting);
    w->game_send(id, to, 0x43, {}, std::move(p));
}
// As the game reads it (C9AA60, C94210).
inline void Node::take(const std::vector<uint8_t>& p) {
    coop::rests::BlockAnswer a;
    if (!a.read(p.data(), static_cast<int>(p.size()))) return w->fail("the game gets an answer it cannot read");
    const auto word = [&](int at) {
        uint32_t v;
        std::memcpy(&v, p.data() + at, 4);
        return v;
    };
    if (word(4) > 2) w->fail("the kept dungeons are wrong");
    const auto e = entries.find(a.block);
    if (e == entries.end() || e->second.done) return;
    Block& b = live[a.block];
    for (uint32_t i = 0; i < a.size[a.Dead]; i += 8) b.dead[word(a.at[a.Dead] + static_cast<int>(i))] = word(a.at[a.Dead] + static_cast<int>(i) + 4);
    if (a.size[a.States] && word(a.at[a.States]) < epoch) w->fail("the enemies of an older world stand here");
    if (a.size[a.UntilRest]) {
        b.flag = word(a.at[a.UntilRest]);
        b.flag_of = word(a.at[a.UntilRest] + 4);
        e->second.own = true;
    }
    if (a.size[a.Lasting]) {
        lasting[1] = word(a.at[a.Lasting]);
        e->second.host = true;
    }
    e->second.done = e->second.own && e->second.host;
}
// rests.cpp's part (receive_each).
inline void Node::hear(bool old, std::vector<uint8_t> p) {
    if (old) {
        int length = static_cast<int>(p.size());
        p.resize(4096);
        const uint32_t block = *reinterpret_cast<uint32_t*>(p.data());
        const Block before = live.count(block) ? live[block] : Block{};
        const Told told = blocks.hear(p.data(), &length, 4096, id, [&](uint32_t b) { return owner_of(b); },
                                      [&](uint32_t b, uint8_t* to, int room) {
                                          if (room < 8 || b != block) return 0;
                                          std::memcpy(to, &before.flag, 4);
                                          std::memcpy(to + 4, &before.flag_of, 4);
                                          return 8;
                                      });
        if (told == Told::Broken) return w->fail("an answer of the game's is not understood");
        p.resize(static_cast<size_t>(length));
        cut += told != Told::AsItIs;
        const bool waited = entries.count(block) && !entries[block].done;
        take(p);
        if (live.count(block) && (live[block].flag != before.flag || live[block].dead != before.dead)) {
            w->fail("an older world's answer has changed ours");
        }
        if (told == Told::Whole) {
            ++whole;
            if (waited && !entries[block].done) w->fail("our own block is not complete at once");
        }
        return;
    }
    take(p);
}
inline void Node::kill(uint32_t b) {
    if (!live.count(b) || owner_of(b) != id || resetting() || !loaded) return;
    const uint32_t enemy = w->next_enemy++;
    live[b].dead[enemy] = world_now();
    w->truth[b][enemy] = {world_now(), w->t};
    w->game_send_all(id, 0x45, {b, enemy, world_now()});
}
inline void Node::set_flag(uint32_t b) {
    if (!live.count(b) || owner_of(b) != id || resetting() || !loaded) return;
    live[b].flag = w->next_enemy++;
    live[b].flag_of = world_now();
    if (!host) w->game_send(id, w->host()->id, 0x22, {b, live[b].flag, world_now()});
}
inline void Node::frame() {
    bool ends = false;
    if (!loaded && !begun && w->t >= map_at) {
        begun = true;
        epoch = team.begun();
        for (uint32_t b : after_load) load(b);
    }
    if (!loaded && begun && w->t >= load_ends &&
        std::all_of(entries.begin(), entries.end(), [](const auto& e) { return e.second.done; })) {
        loaded = true;
        if (!w->late_tick) team.load_ended();
        else ends = true;
    }
    // what a loading game does not read stays where it is, in its order (each number has a queue of its own)
    const auto each = [&](int id_, bool early, const std::function<void(const Packet&)>& f) {
        if (!early && !loaded) return;
        for (auto& q : in) {
            for (;;) {
                const auto p = std::find_if(q.second.begin(), q.second.end(), [&](const Packet& o) { return o.id == id_; });
                if (p == q.second.end()) break;
                const Packet now_ = std::move(*p);
                q.second.erase(p);
                f(now_);
            }
        }
    };
    // ... and the packets about the world, as rests.cpp has them read (receive_each)
    const coop::rests::Worlds worlds = team.worlds();
    for (const auto& q : in) {
        if (!worlds.comes(q.first, known)) continue;
        order.come(static_cast<uintptr_t>(q.first), [&](uint32_t id_) {
            return static_cast<uint32_t>(std::count_if(q.second.begin(), q.second.end(), [&](const Packet& p) { return p.id == static_cast<int>(id_); }));
        });
    }
    known = worlds;
    const auto about = [&](int id_, bool early, const std::function<void(Id, const std::vector<uint32_t>&, bool)>& f) {
        for (auto& q : in) {
            const Id from = q.first;
            const uintptr_t way = static_cast<uintptr_t>(from);
            for (;;) {
                uint32_t room[1024];
                bool old = false;
                const auto read = [&](void* to, Place* place) {
                    if (guard.held) w->fail("the game's queue is read under our lock");
                    if (!early && !loaded) return 0;
                    const auto p = std::find_if(q.second.begin(), q.second.end(), [&](const Packet& o) { return o.id == id_; });
                    if (p == q.second.end()) return 0;
                    *place = order.next(way, static_cast<uint32_t>(id_));
                    const void* bytes = p->bytes.empty() ? static_cast<const void*>(p->w.data()) : p->bytes.data();
                    const int length = static_cast<int>(p->bytes.empty() ? p->w.size() * 4 : p->bytes.size());
                    std::memcpy(to, bytes, static_cast<size_t>(length));
                    q.second.erase(p);
                    order.read(way, static_cast<uint32_t>(id_));
                    return length;
                };
                const int size = kept_packets.next(guard, worlds, from, static_cast<uint32_t>(id_), room, sizeof(room), read,
                                                   [](const void*, int) { return true; }, [&](int length) {
                                                       if (guard.held) w->fail("an old packet is changed under our lock");
                                                       old = id_ == 0x43;
                                                       return old ? length : 0;
                                                   });
                if (size <= 0) break;
                if (!early && !loaded) w->fail("a loading game is given what it does not read");
                f(from, std::vector<uint32_t>(room, room + size / 4), old);
            }
        }
    };
    each(0x35, true, [&](const Packet& p) { told_loaded(p.from, p.w[0], p.w[1] != 0); });
    each(0x36, true, [&](const Packet& p) {
        owner[p.w[0]] = p.w[1];
        ask(p.w[0], p.w[1]);
    });
    blocks.ask(id, w->t, [&](uint32_t b) { return owner_of(b); }, [&](Id o) { return team.stale(o); },
               [&](Id o) { return worlds.both_load(o); },
               [&](Id o, uint32_t b) {
                   ++asked;
                   ask(b, o);
               });
    uint8_t answer_[256];
    const Blocks::Anew due = blocks.anew(answer_, sizeof(answer_), w->t, [&](uint32_t b, uint8_t* to, int) {
        std::memcpy(to, &live[b].flag, 4);
        std::memcpy(to + 4, &live[b].flag_of, 4);
        return 8;
    });
    if (due.size) {
        ++anew;
        take(std::vector<uint8_t>(answer_, answer_ + due.size));
        if (entries.count(due.block) && !entries[due.block].own) w->fail("a block has not begun anew");
    }
    about(0x43, true, [&](Id, const std::vector<uint32_t>& w_, bool old) {
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(w_.data());
        hear(old, std::vector<uint8_t>(bytes, bytes + w_.size() * 4));
    });
    each(0x42, true, [&](const Packet& p) { answer(p.from, static_cast<int>(p.w[0]), p.w[1]); });
    about(0x45, false, [&](Id, const std::vector<uint32_t>& w_, bool) { (live.count(w_[0]) ? live : store)[w_[0]].dead[w_[1]] = w_[2]; });
    about(0x22, false, [&](Id, const std::vector<uint32_t>& w_, bool) {
        if (live.count(w_[0])) return;
        store[w_[0]].flag = w_[1];
        store[w_[0]].flag_of = w_[2];
    });
    about(0x1A, false, [&](Id, const std::vector<uint32_t>& w_, bool) { marks[w_[0]] = w_[1]; });
    // the scripts' turn
    if (flags_at && w->t >= flags_at) {
        flags_at = 0;
        marks.clear();
        flags_of = team.begun();
        if (!old_build && team.begun() > team.own().reset) w->game_send_all(id, 0x6E, {team.begun(), 1});
        tell_flag();  // the first line of a script that has begun anew
    }
    // our tick
    if (ends) team.load_ended();
    each(0, true, [&](const Packet& p) { team.message(p.from, p.m); });
    for (const auto& q : in) team.marker(q.first, order.last(static_cast<uintptr_t>(q.first)));
    each(0x6E, false, [](const Packet&) {});
    team.set_sign(sign, false);  // (each tick, as team.cpp does: also in a load)
    team.tick();
    epoch = team.begun();  // (a newcomer's: the host's count, with its first word)
    if (!flags_at) flags_of = epoch;
}

#define BLOCKS_CHECK(x) \
    if (!(x)) w.fail("line " + std::to_string(__LINE__) + ": " #x)

struct Scene {
    const char* name;
    void (*run)(World& w, Node& a, Node& b, Node* c);
    bool third;
};
inline const Scene kScenes[] = {
    {"a guest rests while the host loads, and walks on", [](World& w, Node& a, Node& b, Node*) {
         b.load(2);
         w.run(3);
         for (int i = 0; i < 4; ++i) b.kill(2);
         w.run(3);
         b.unload(2);
         w.run(3);
         BLOCKS_CHECK(a.store[2].dead.size() == 4);
         ++w.lasting;
         a.start_load({1});
         a.load_ends = w.t + 20;
         w.run(1);
         b.team.want_reset(Why::Rest);
         w.run(3);
         BLOCKS_CHECK(b.epoch == 1 && a.epoch == 0 && a.store[2].dead.size() == 4);
         b.load(2);
         w.run(3);  // the host still loads
         BLOCKS_CHECK(!a.loaded && b.live[2].dead.empty() && b.entries[2].done && b.whole > 0 && b.lasting[1] == w.lasting);
         b.kill(2);
         b.set_flag(2);
         const uint32_t flag = b.live[2].flag;
         w.run(30);
         BLOCKS_CHECK(a.epoch == 1 && b.live[2].dead.size() == 1 && b.live[2].flag == flag && b.asked == 0);
     }, false},
    {"the host has done the rest too: its answer stays as it is", [](World& w, Node& a, Node& b, Node* c) {
         b.load(2);
         w.run(3);
         b.kill(2);
         w.run(1);
         b.team.want_reset(Why::Rest);
         w.run(8);
         b.kill(2);
         b.kill(2);
         b.set_flag(2);
         w.run(3);
         b.unload(2);
         w.run(8);  // (the markers are in)
         w.leave(c);
         w.join(c, {2});  // knows nothing of the two
         w.run(40);
         BLOCKS_CHECK(a.epoch == 1 && b.epoch == 1 && a.cut + b.cut + c->cut == 0);
         BLOCKS_CHECK(c->live[2].dead.size() == 2 && c->live[2].flag && c->entries[2].done);
     }, true},
    {"the host rests while a guest who owns a block loads", [](World& w, Node& a, Node& b, Node*) {
         b.load(3);
         w.run(3);
         b.kill(3);
         b.kill(3);
         w.run(2);
         w.lag_min = w.lag_max = 0.5;  // its "I have left it" is under way for long
         b.start_load({1});
         b.load_ends = w.t + 15;
         a.team.want_reset(Why::Rest);
         w.step();
         w.step();
         BLOCKS_CHECK(a.owner_of(3) == b.id && a.epoch == 1);
         a.load(3);
         w.run(5);
         BLOCKS_CHECK(!b.loaded && a.cut > 0 && a.live[3].dead.empty() && a.entries[3].done && a.owner_of(3) == a.id);
         a.kill(3);
         w.run(30);
         BLOCKS_CHECK(a.live[3].dead.size() == 1 && b.epoch == 1);
     }, false},
    {"one resets late and owns the block, another one loads it", [](World& w, Node& a, Node& b, Node* c) {
         c->load(4);
         w.run(3);
         c->kill(4);
         c->kill(4);
         w.run(2);
         c->slow = 3;  // hears of the rest three seconds later
         b.team.want_reset(Why::Rest);
         w.run(1);
         BLOCKS_CHECK(b.epoch == 1 && a.epoch == 1 && c->epoch == 0);
         b.load(4);
         w.run(1);
         BLOCKS_CHECK(b.cut > 0 && b.live[4].dead.empty() && !b.entries[4].done && b.blocks.waits_for_owner(4));
         w.run(1.6);
         while (c->epoch == 0 || c->resetting()) w.step();
         c->kill(4);  // after its reset
         w.run(6);
         BLOCKS_CHECK(b.asked == 1 && b.entries[4].done && b.live[4].dead == c->live[4].dead && b.live[4].dead.size() == 1);
     }, true},
    {"... and the owner leaves meanwhile", [](World& w, Node& a, Node& b, Node* c) {
         c->load(4);
         w.run(3);
         c->kill(4);
         w.run(2);
         c->slow = 3;
         b.team.want_reset(Why::Rest);
         w.run(1);
         b.load(4);
         w.run(1);
         BLOCKS_CHECK(!b.entries[4].done);
         if (w.rnd(0, 1) < 0.5) w.leave(c);
         else c->unload(4);
         w.run(2);
         BLOCKS_CHECK(b.owner_of(4) == b.id && b.entries[4].done && b.live[4].dead.empty() && a.epoch == 1);
         // (one who has left the session is asked once more at most: that goes nowhere)
         BLOCKS_CHECK(b.asked <= (c->here ? 0 : 1));
         w.run(1);
         BLOCKS_CHECK(!b.blocks.waits_for_owner(4));
     }, true},
    {"somebody comes while the others rest", [](World& w, Node& a, Node& b, Node* c) {
         c->load(4);
         w.run(3);
         w.leave(&b);
         w.run(1);
         w.join(&b, {4});
         b.map_at = w.t + (w.rnd(0, 1) < 0.5 ? 0.4 : 2.5);  // the block is asked for before the rest, or after it
         b.load_ends = w.t + 6;
         // c's first word is under way for long, or the host's is
         const Id silent = w.rnd(0, 1) < 0.5 ? c->id : a.id;
         std::vector<std::pair<Id, Packet>> held;
         const auto run = [&](double seconds) {
             for (const double end = w.t + seconds; w.t < end; w.step()) {
                 for (auto p = w.wire.begin(); p != w.wire.end();) {
                     const bool it = p->first == b.id && p->second.id == 0 && p->second.from == silent;
                     if (it) held.push_back(std::move(*p));
                     p = it ? w.wire.erase(p) : p + 1;
                 }
             }
         };
         run(0.2);
         c->kill(4);  // told in the answer, and waits for the load, unread
         run(1.3);
         a.team.want_reset(Why::Rest);
         run(1);
         BLOCKS_CHECK(a.epoch == 1 && c->epoch == 1 && !b.loaded);
         run(4);
         c->kill(4);
         run(0.5);
         BLOCKS_CHECK(!b.loaded && !b.entries[4].done);  // nobody knows of which world the answer is
         for (auto& p : held) p.second.at = w.t, w.wire.push_back(std::move(p));
         w.run(5);
         BLOCKS_CHECK(b.loaded && b.epoch == 1 && b.live[4].dead == c->live[4].dead && c->live[4].dead.size() == 1);
         c->kill(4);
         w.run(3);
         BLOCKS_CHECK(b.live[4].dead.size() == 2);
     }, true},
    {"one puts the world back before us, and kills", [](World& w, Node& a, Node& b, Node* c) {
         b.load(4), b.load(3);
         w.run(2);
         c->load(4);
         w.run(2);
         b.kill(4), b.kill(3);
         w.run(2);
         c->slow = 4;  // hears of the rest four seconds later
         b.team.want_reset(Why::Rest);
         w.run(1.5);
         BLOCKS_CHECK(b.epoch == 1 && a.epoch == 1 && c->epoch == 0 && c->live[4].dead.size() == 1);
         b.kill(4), b.kill(4), b.kill(3);
         w.run(1.7);  // (some packets come a second late, and what is on its way goes with who leaves)
         BLOCKS_CHECK(c->epoch == 0 && c->live[4].dead.size() == 1);  // (they are of the world to come)
         const bool goes = w.rnd(0, 1) < 0.5;
         const std::map<uint32_t, uint32_t> four = b.live[4].dead, three = b.live[3].dead;
         if (goes) w.leave(&b);
         w.run(5);
         BLOCKS_CHECK(four.size() == 2 && three.size() == 1);
         for (Node* n : {&a, c}) {
             BLOCKS_CHECK(n->epoch == 1 && (n->live.count(4) ? n->live : n->store)[4].dead == four && n->store[3].dead == three);
         }
     }, true},
    {"killed outside while two are in a fight at a sign", [](World& w, Node& a, Node& b, Node* c) {
         a.kill(1), c->load(2);
         w.run(2);
         a.to_a_sign(7601);
         b.to_a_sign(7601);
         BLOCKS_CHECK(w.until(30, [&] { return a.loaded && b.loaded && a.owner_of(1) == c->id; }));
         c->kill(1), c->kill(2), c->kill(2);
         w.run(2);
         BLOCKS_CHECK(a.live.empty() && a.store[1].dead.empty() && a.store[2].dead.empty());
         c->unload(2);
         w.run(1);
         a.back_from_the_sign({2});
         b.back_from_the_sign({2});
         BLOCKS_CHECK(w.until(40, [&] { return a.loaded && b.loaded; }));
         w.run(3);
         for (Node* n : {&a, &b}) BLOCKS_CHECK(n->live[2].dead.size() == 2 && n->store[1].dead.size() == 2);
     }, true},
    {"killed right before following into a fight at a sign", [](World& w, Node& a, Node& b, Node*) {
         a.to_a_sign(7601);
         if (w.rnd(0, 1) < 0.5) a.load_ends = w.t + 12;
         BLOCKS_CHECK(w.until(2.4, [&] { return b.owner_of(1) == b.id; }));
         if (w.rnd(0, 1) < 0.5) w.last_game[{b.id, a.id}] = w.t + 1;  // the word that they come overtakes it
         b.kill(1), b.kill(1);
         b.to_a_sign(7601);
         BLOCKS_CHECK(w.until(40, [&] { return a.loaded && b.loaded; }));
         w.run(2);
         BLOCKS_CHECK(a.store[1].dead.empty() && a.kept_packets.size() == 2);
         a.back_from_the_sign({1});  // (the first one back has the block: nobody else tells it of the dead)
         BLOCKS_CHECK(w.until(40, [&] { return a.loaded; }));
         b.back_from_the_sign({2});
         w.run(1);
         BLOCKS_CHECK(a.live[1].dead.size() == 2);
     }, false},
    {"two are in a fight at a sign while the third one rests, and kills", [](World& w, Node& a, Node& b, Node* c) {
         a.kill(1);
         a.kill(1);
         w.run(2);
         a.to_a_sign(7601);
         b.to_a_sign(7601);
         BLOCKS_CHECK(w.until(30, [&] { return a.loaded && b.loaded && a.owner_of(1) == c->id; }));
         c->team.want_reset(Why::Rest);
         w.run(8);
         BLOCKS_CHECK(a.epoch == 0 && b.epoch == 0 && c->epoch == 1 && c->live[1].dead.empty());
         for (int i = 0; i < 3; ++i) c->kill(1);
         c->set_flag(1);
         const Block after = c->live[1];
         w.run(2);
         a.back_from_the_sign({1});
         b.back_from_the_sign({1});
         BLOCKS_CHECK(w.until(40, [&] { return a.loaded && b.loaded; }));
         w.run(5);
         BLOCKS_CHECK(a.epoch == 1 && b.epoch == 1 && after.dead.size() == 3);
         // (Not the flag that lasts until a rest: c has told it with the answer in the load, and the reset behind the load has
         // wiped it. It comes with the next answer about that block.)
         for (Node* n : {&a, &b, c}) BLOCKS_CHECK(n->live[1].dead == after.dead);
     }, true},
    {"a rest that comes as our load begins", [](World& w, Node& a, Node& b, Node* c) {
         b.kill(1), a.kill(1), c->kill(1);
         w.run(1);
         b.start_load({1});
         b.map_at = w.t + 1.4;
         w.run(0.3);
         a.team.want_reset(Why::Rest);
         BLOCKS_CHECK(w.until(0.9, [&] { return !a.resetting() && !c->resetting() && a.epoch == 1 && c->epoch == 1; }) && !b.begun);
         a.kill(1), c->kill(1);
         BLOCKS_CHECK(w.until(35, [&] { return b.loaded; }));
         w.run(5);
         BLOCKS_CHECK(a.live[1].dead.size() == 1 && b.live[1].dead == a.live[1].dead && b.epoch == 1);
     }, true},
    {"two loads that wait for each other", [](World& w, Node& a, Node& b, Node* c) {
         Node* d = w.add();
         w.join(d, {1});
         w.run(25);
         c->start_load({3});
         c->map_at = w.t + 0.1, c->load_ends = w.t + 90;
         w.run(1);
         a.start_load({});
         a.load_ends = w.t + 6;
         d->team.want_reset(Why::Rest);
         BLOCKS_CHECK(w.until(2, [&] { return b.epoch == 1 && d->epoch == 1 && !b.resetting() && !d->resetting(); }));
         w.run(0.5);
         b.start_load({3, 5});
         b.map_at = w.t + 0.1, b.load_ends = w.t + 2;
         w.run(1);
         d->team.want_reset(Why::Rest);
         BLOCKS_CHECK(w.until(8, [&] { return a.epoch == 2 && a.loaded; }) && a.resetting());
         a.start_load({3, 5});  // in the middle of its reset: its word is still that none is done
         a.map_at = w.t + 0.1, a.load_ends = w.t + 2;
         w.run(1);
         c->unload(3);  // now a has the one that b needs, and b has the one that a needs
         w.run(1.3);
         BLOCKS_CHECK(a.owner_of(3) == a.id && a.owner_of(5) == b.id && a.epoch == 2 && b.epoch == 1);
         w.run(Blocks::kBothLoad - 4);
         BLOCKS_CHECK(!a.loaded && !b.loaded && a.anew + b.anew == 0);
         w.run(6);
         BLOCKS_CHECK(a.loaded && b.loaded && a.anew + b.anew > 0);
     }, true},
    {"the owner of a block has an older world, and a load of forty seconds", [](World& w, Node& a, Node& b, Node* c) {
         const uint32_t block = w.rnd(0, 1) < 0.5 ? 4 : 5;
         b.start_load({block});
         b.map_at = w.t + 0.1, b.load_ends = w.t + 40;
         BLOCKS_CHECK(w.until(3, [&] { return a.owner_of(block) == b.id && c->owner_of(block) == b.id; }));
         a.team.want_reset(Why::Rest);
         if (w.rnd(0, 1) < 0.5) w.run(1.5);
         else BLOCKS_CHECK(w.until(1, [&] { return c->resetting(); }));  // (its own word is held back by the load)
         c->start_load({block});
         c->map_at = w.t + 0.1, c->load_ends = w.t + 2;
         w.run(35);
         BLOCKS_CHECK(!b.loaded && !c->loaded && b.epoch == 0 && c->epoch == 1 && c->blocks.waits_for_owner(block));
         w.run(8);
         BLOCKS_CHECK(b.loaded && b.epoch == 1 && c->loaded && c->asked > 0 && a.anew + b.anew + c->anew == 0);
     }, true},
    {"a load to a player who loads still, after a rest", [](World& w, Node& a, Node& b, Node* c) {
         c->start_load({4});
         c->load_ends = w.t + 15;
         BLOCKS_CHECK(w.until(5, [&] { return c->begun && c->entries[4].done && a.owner_of(4) == c->id; }));
         a.team.want_reset(Why::Rest);
         w.run(2);
         BLOCKS_CHECK(a.epoch == 1 && c->epoch == 0 && !c->loaded);
         a.start_load({4});
         a.load_ends = w.t + 3;
         BLOCKS_CHECK(w.until(16, [&] { return c->loaded; }));
         BLOCKS_CHECK(w.until(6, [&] { return a.loaded; }));
         w.run(3);
         BLOCKS_CHECK(a.epoch == 1 && b.epoch == 1 && c->epoch == 1);
     }, true},
};

inline int scene(const Scene& s) {
    int failed = 0;
    for (unsigned seed = 1; seed <= 200; ++seed) {
        World w(seed, std::string(s.name) + ", seed " + std::to_string(seed));
        Node* a = w.add();
        a->load(1);
        Node* b = w.add();
        w.join(b, {1});
        Node* c = nullptr;
        if (s.third) w.join(c = w.add(), {1});
        w.run(30);
        s.run(w, *a, *b, c);
        w.quiet_end();
        failed += w.failed;
    }
    return failed;
}

inline int random_run(unsigned seed, long* cut, long* whole, long* asked, long* anew) {
    World w(seed, "blocks at random, seed " + std::to_string(seed));
    w.lag_max = w.rnd(0.03, 0.4);
    w.add()->load(1);
    const int guests = 1 + static_cast<int>(w.rnd(0, 3.999));
    for (int i = 0; i < guests; ++i) w.join(w.add(), {1});
    if (seed % 5 == 0) w.nodes[seed / 5 % w.nodes.size()]->old_build = true;
    const auto block = [&] { return 1 + static_cast<uint32_t>(w.rnd(0, kBlocks - 0.001)); };
    for (const double end = w.rnd(60, 200); w.t < end;) {
        for (auto& n : w.nodes) {
            if (!n->here) {
                if (w.chance(0.1)) w.join(n.get(), {block()});
                continue;
            }
            if (!n->host && w.chance(0.01)) {
                w.leave(n.get());
                continue;
            }
            if (!n->loaded) continue;
            if (n->sign) {  // everybody goes back when the host does
                if (n->host ? w.chance(0.1) : !w.host()->sign) n->back_from_the_sign({block(), block()});
                continue;
            }
            if (n->follows_at && w.t >= n->follows_at) {
                n->follows_at = 0;
                if (w.host()->sign) {  // (their last blow may have killed)
                    if (w.rnd(0, 1) < 0.5) n->kill(block());
                    n->to_a_sign(7601);
                    continue;
                }
            }
            if (w.chance(0.05)) n->slow = w.rnd(0, 1) < 0.5 ? 0 : w.rnd(0, 4);
            if (w.chance(1)) {
                const uint32_t b = block();
                if (!n->live.count(b)) n->load(b);
                else if (n->live.size() > 1) n->unload(b);
            }
            if (w.chance(2)) n->kill(block());
            if (w.chance(1)) n->set_flag(block());
            if (w.chance(3)) n->tell_flag();
            if (w.chance(0.08)) n->team.want_reset(Why::Rest);
            if (w.chance(0.04)) n->start_load({block(), block()});
            if (n->host && w.chance(0.04)) {
                for (auto& o : w.nodes) {  // others go in after the host, and fight on until then
                    if (o->here && o->loaded && !o->host && w.rnd(0, 1) < 0.6) o->follows_at = w.t + w.rnd(0, 2.5);
                }
                n->to_a_sign(7601);
            }
        }
        if (w.chance(0.2)) ++w.lasting;
        w.step();
    }
    w.quiet_end();
    for (auto& n : w.nodes) {
        *cut += n->cut;
        *whole += n->whole;
        *asked += n->asked;
        *anew += n->anew;
    }
    return w.failed;
}

// The packet alone: nonsense and short ones are not taken, whatever is in them.
inline int nonsense() {
    std::mt19937 rng(7);
    int failed = 0;
    for (int i = 0; i < 200000; ++i) {
        const int length = static_cast<int>(rng() % 96), room = 128;
        std::vector<uint8_t> p(static_cast<size_t>(room) + 64, 0xAB);
        for (int k = 0; k < length; ++k) p[static_cast<size_t>(k)] = rng() % 3 ? 0 : static_cast<uint8_t>(rng() % 12);
        int now = length;
        const int own = static_cast<int>(rng() % 90);
        const Told told = coop::rests::take_old_out(p.data(), &now, room, rng() % 2 == 0, [&](uint8_t* to, int left) {
            if (own > left) return 0;
            std::memset(to, 1, static_cast<size_t>(own));
            return own;
        });
        coop::rests::BlockAnswer a;
        for (size_t k = static_cast<size_t>(room); k < p.size(); ++k) failed += p[k] != 0xAB;
        if (told == Told::Broken) failed += now != length;
        else failed += !a.read(p.data(), now) || (told != Told::AsItIs && (a.size[0] || a.size[1] || a.size[2]));
    }
    return failed;
}

// Two loads that wait for each other, blockanswer.h alone: when the net counts, and when it does not.
inline int two_loads() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) ++failed, std::printf("FAILED [two loads] %s\n", what);
    };
    Blocks blocks;
    double t = 1000;
    uint64_t owner = 7;
    coop::rests::Worlds worlds;
    worlds.active = worlds.loading = true;
    for (const uint64_t id : {7, 8}) {
        worlds.others.emplace_back();
        worlds.others.back().id = id, worlds.others.back().loads = true;
    }
    uint8_t to[64];
    int flags = 8;
    const auto own_flags = [&](uint32_t, uint8_t* p, int) { return std::memset(p, 0xF1, 8), flags; };
    const auto owner_of = [&](uint32_t) { return owner; };
    const auto waits = [&](double seconds) {  // how long until the net has it, 0: not in this time
        for (const double from = t; t < from + seconds; t += 0.25) {
            blocks.ask(1, t, owner_of, [](uint64_t) { return true; }, [&](uint64_t id) { return worlds.both_load(id); }, [](uint64_t, uint32_t) {});
            const Blocks::Anew a = blocks.anew(to, sizeof(to), t, own_flags);
            if (a.owner) return check(a.owner == owner && a.block == 0xB5 && (a.size == 0) == (flags == 0), "whose block it is"), t - from;
        }
        return 0.0;
    };
    const uint32_t old[] = {0xB5, 2, 0xD0, 0xD1, 4, 0xDEAD, 0, 0, 4, 0xF0, 0};
    uint8_t answer[256];
    std::memcpy(answer, old, sizeof(old));
    int length = sizeof(old);
    check(blocks.hear(answer, &length, sizeof(answer), 1, owner_of, own_flags) == Told::Waits, "an owner's old answer");
    const double enough = Blocks::kBothLoad;
    worlds.others[0].loads = false;
    check(waits(200) == 0, "the owner stands: they put their world back at once");
    worlds.others[0].loads = true, worlds.loading = false;
    check(waits(200) == 0, "we stand, and nobody waits for our load");
    worlds.loading = true;
    check(waits(enough - 5) == 0, "a slow load");
    worlds.others[0].loads = false;
    waits(1);
    worlds.others[0].loads = true;
    check(waits(enough - 5) == 0, "and one more: it counts from the start");
    owner = 8;
    check(waits(enough - 5) == 0, "another owner: from the start");
    flags = 0;
    check(waits(20) > 0 && blocks.waits_for_owner(0xB5), "our game has no flags to give: it goes on waiting");
    flags = 8;
    const double at = waits(100);
    check(at > enough - 1 && at < enough + 1 && !blocks.waits_for_owner(0xB5), "and is tried again");
    coop::rests::BlockAnswer a;
    check(a.read(to, 16 + 5 * 4 + 8) && !std::memcmp(to, old, 16) && !a.size[a.Dead] && !a.size[a.States] && !a.size[a.Objects] &&
              a.size[a.UntilRest] == 8 && to[a.at[a.UntilRest]] == 0xF1 && !a.size[a.Lasting],
          "nobody is dead in it, and the flags are ours");
    check(waits(200) == 0, "once only");
    return failed;
}

// Single packets of one friend (7), and what our game gets of them when it asks: worldorder.h alone.
inline int single_packets() {
    using namespace coop::rests;
    int failed = two_loads();
    const auto check = [&](bool ok, const char* what) {
        if (!ok) ++failed, std::printf("FAILED [single packets] %s\n", what);
    };
    struct Link {
        WorldOrder order;
        Kept kept;
        Guard guard;
        Worlds worlds;
        int under = 0;  // calls of the game's under our lock
        std::deque<std::pair<uint32_t, char>> queue;  // the number, and a letter that says which one it is
        void comes(uint32_t id, char letter) { queue.push_back({id, letter}); }
        void marker(uint32_t n, bool flags = false) {
            order.marker(1, n, flags, [&](uint32_t id) {
                return static_cast<uint32_t>(std::count_if(queue.begin(), queue.end(), [&](const auto& q) { return q.first == id; }));
            });
        }
        void come() {
            order.come(1, [&](uint32_t id) {
                return static_cast<uint32_t>(std::count_if(queue.begin(), queue.end(), [&](const auto& q) { return q.first == id; }));
            });
        }
        std::string asks(uint32_t id, uint64_t from = 7) {  // all that the game gets now
            std::string got;
            char letter = 0;
            const auto read = [&](void* to, Place* place) {
                under += guard.held;
                *place = order.next(1, id);
                const auto q = std::find_if(queue.begin(), queue.end(), [&](const auto& one) { return one.first == id; });
                if (from != 7 || q == queue.end()) return 0;
                *static_cast<char*>(to) = q->second;
                queue.erase(q);
                order.read(1, id);
                return 1;
            };
            // (a flag that is saved, 'S', is not of the world: rests.cpp's about_the_world)
            const auto all = [&](const void* p, int) { return under += guard.held, id != kOneFlag || *static_cast<const char*>(p) != 'S'; };
            const auto drop = [&](int) { return under += guard.held, 0; };
            while (kept.next(guard, worlds, from, id, &letter, 1, read, all, drop) > 0) got += letter;
            return got;
        }
    };
    const auto together = [](Link& l, uint32_t done, uint32_t first) {
        l.worlds.active = true;
        l.worlds.begun = l.worlds.done = done;
        Worlds::One one;
        one.id = 7;
        one.known = true;
        one.first = one.said = first;
        l.worlds.others.push_back(one);
    };
    {
        Link l;  // a rest of theirs lies between the two, and ours is still to come
        together(l, 4, 4);
        l.comes(kDeadEnemies, 'a'), l.marker(5), l.comes(kDeadEnemies, 'b'), l.comes(kEnemyHealth, 'h');
        check(l.asks(kDeadEnemies) == "a", "of this world: now; of the next one: not yet");
        check(l.asks(kEnemyHealth) == "h", "what is told again and again does not wait");
        l.worlds.begun = 5;
        check(l.asks(kDeadEnemies).empty(), "our reset runs: not yet");
        l.worlds.done = 5;
        l.worlds.loading = true;
        check(l.asks(kDeadEnemies).empty(), "the game does not read these in a load");
        l.worlds.loading = false;
        check(l.asks(kDeadEnemies) == "b" && l.kept.size() == 0, "our reset is done");
    }
    {
        Link l;  // flags of the moment: their scripts begin anew, and tell theirs, some frames before their reset is done
        together(l, 4, 4);
        l.comes(kOneFlag, 'a'), l.comes(kDeadEnemies, 'x'), l.marker(5, true), l.comes(kOneFlag, 'b'), l.comes(kDeadEnemies, 'y'), l.comes(kOneFlag, 'S');
        check(l.asks(kOneFlag) == "aS", "one of this world, and one that a rest does not touch: now");
        check(l.asks(kDeadEnemies) == "xy" && l.order.last(1) == 0, "the flags' marker says nothing of the enemies, nor that the reset is done");
        l.marker(5), l.comes(kOneFlag, 'c'), l.comes(kDeadEnemies, 'z');
        check(l.asks(kOneFlag).empty() && l.asks(kDeadEnemies).empty() && l.order.last(1) == 5, "our reset is still to come");
        l.worlds.begun = 5;
        check(l.asks(kOneFlag).empty(), "it runs, and will take off what stands here");
        l.worlds.done = 5;
        check(l.asks(kOneFlag) == "bc", "both of the new world: the second marker of the same reset says nothing new");
        check(l.asks(kDeadEnemies) == "z", "and is the one for the enemies");
    }
    {
        Link l;  // we have done ours, and they come to it only now
        together(l, 5, 4);
        l.comes(kOneFlag, 'a'), l.comes(kOneFlag, 'S'), l.marker(5, true), l.comes(kOneFlag, 'b');
        check(l.asks(kOneFlag) == "Sb", "of their world before: dropped, but for what lasts");
        l.marker(6, true), l.comes(kOneFlag, 'c'), l.marker(6);
        check(l.asks(kOneFlag).empty(), "of the next world");
        l.marker(7, true), l.comes(kOneFlag, 'd'), l.marker(7);
        l.worlds.begun = l.worlds.done = 7;
        check(l.asks(kOneFlag) == "d", "two rests, and we did both at once");
    }
    {
        Link l;  // a build that has the one marker alone
        together(l, 5, 4);
        l.comes(kOneFlag, 'a'), l.marker(5), l.comes(kOneFlag, 'b');
        check(l.asks(kOneFlag) == "b", "it counts for the flags too");
    }
    {
        Link l;  // in the fight at a sign a flag is not kept for the way back: it may be of that place
        together(l, 4, 4);
        l.worlds.away = l.worlds.others[0].apart = true;
        l.comes(kOneFlag, 'a'), l.comes(kDeadEnemies, 'x');
        check(l.asks(kOneFlag) == "a" && l.asks(kDeadEnemies).empty(), "a flag comes at once there");
        l.worlds.others[0].apart = false;
        l.comes(kOneFlag, 'b');
        l.come();
        check(l.asks(kOneFlag) == "b", "also one from before they stood in there");
        l.worlds.loading = true;
        l.marker(5, true), l.comes(kOneFlag, 'c');
        check(l.asks(kOneFlag).empty(), "of the next world");
        l.worlds.begun = l.worlds.done = 5;
        check(l.asks(kOneFlag).empty(), "a load: the game does not read them");
        l.worlds.loading = false;
        check(l.asks(kOneFlag) == "c", "after it");
    }
    {
        Link l;  // their first word has overtaken their marker: what lies before it is of the world before
        together(l, 5, 5);
        l.comes(kDeadEnemies, 'a'), l.marker(5), l.comes(kDeadEnemies, 'b');
        check(l.asks(kDeadEnemies) == "b", "the marker behind a packet says that it is old");
        check(!l.under && !l.guard.held, "the game is not called under our lock");
    }
    {
        Link l;  // it waits for our reset, and by then we are in a fight at a sign
        together(l, 4, 4);
        l.marker(5), l.comes(kDeadEnemies, 'a');
        check(l.asks(kDeadEnemies).empty(), "not yet");
        l.worlds.begun = l.worlds.done = 5;
        l.worlds.away = l.worlds.others[0].apart = true;
        check(l.asks(kDeadEnemies).empty(), "it is of the world outside");
        l.comes(kDeadEnemies, 'b');
        check(l.asks(kDeadEnemies).empty(), "and so is this");
        l.worlds.others[0].apart = false;  // they have come to our fight
        l.comes(kDeadEnemies, 'c'), l.comes(kDeadEnemies, 'd');
        check(l.asks(kDeadEnemies) == "cd", "what they tell beside us in there is not held back by what waits outside");
        l.worlds.others[0].apart = true;  // they are out again before us
        l.comes(kDeadEnemies, 'e');
        check(l.asks(kDeadEnemies).empty(), "of the world outside again");
        l.worlds.away = l.worlds.others[0].apart = false;
        l.comes(kDeadEnemies, 'f');
        check(l.asks(kDeadEnemies) == "abef", "all of them when we are back, in their order");
    }
    {
        Link l;  // at a sign together: what waits in there for a reset keeps its row, and passes what waits outside
        together(l, 4, 4);
        l.worlds.away = l.worlds.others[0].apart = true;
        l.comes(kDeadEnemies, 'x');
        check(l.asks(kDeadEnemies).empty(), "of the world outside");
        l.worlds.others[0].apart = false;
        l.marker(5), l.comes(kDeadEnemies, 'a');
        check(l.asks(kDeadEnemies).empty(), "our reset is still to come");
        l.worlds.begun = l.worlds.done = 5;
        l.comes(kDeadEnemies, 'b');
        check(l.asks(kDeadEnemies) == "ab", "in their order in there as well");
    }
    {
        Link l;  // we load into a fight at a sign, and they follow
        together(l, 4, 4);
        Worlds before = l.worlds;
        const auto turns = [&](bool away, bool apart) {
            before = l.worlds;
            l.worlds.away = away, l.worlds.others[0].apart = apart;
            return l.worlds.comes(7, before);
        };
        check(!turns(true, true), "we have gone in, they have not");
        l.comes(kDeadEnemies, 'a'), l.comes(kDeadEnemies, 'b'), l.comes(kObjects, 'o'), l.comes(kEnemyHealth, 'h');
        check(turns(true, false) && !l.worlds.comes(8, before), "now they stand in there as well");
        l.come();
        l.comes(kDeadEnemies, 'c'), l.comes(kObjects, 'p');
        check(!turns(true, false), "once only");
        check(l.asks(kDeadEnemies) == "c" && l.asks(kObjects) == "p", "what they tell beside us in there comes at once");
        check(l.asks(kEnemyHealth) == "h" && l.kept.size() == 3, "what they told before that is of the world outside");
        l.comes(kDeadEnemies, 'd');
        check(l.asks(kDeadEnemies) == "d", "nothing more is held back");
        check(!turns(false, false), "back again");
        check(l.asks(kDeadEnemies) == "ab" && l.asks(kObjects) == "o" && l.kept.size() == 0, "and now that is given to the game");
    }
    {
        Link l;  // whoever has told it leaves
        together(l, 4, 4);
        l.marker(5), l.comes(kDeadEnemies, 'a');
        check(l.asks(kDeadEnemies).empty(), "not yet");
        const Worlds::One was = l.worlds.others[0];
        l.worlds.others[0].id = 8;
        l.kept.left(7, &was);
        check(l.asks(kDeadEnemies, 8).empty(), "still not yet");
        l.worlds.begun = l.worlds.done = 5;
        check(l.asks(kDeadEnemies, 8) == "a", "it comes with the next one's packets");
    }
    // Somebody is in another world than we are (a fight at a sign): their enemies are not ours, by whatever name.
    for (const bool we_are_in : {true, false}) {
        Link l;
        together(l, 4, 4);
        l.worlds.away = we_are_in;
        l.worlds.others[0].elsewhere = l.worlds.others[0].apart = true;
        for (const uint32_t id : {uint32_t{kEnemyHealth}, uint32_t{kEnemyPlaces}, uint32_t{kEnemyEffects}, uint32_t{kHit}, uint32_t{kHitEffect}}) {
            l.comes(id, 'x');
            check(l.asks(id).empty(), "health, places and blows of the other world are not taken");
        }
        l.comes(kDeadEnemies, 'd'), l.comes(kObjects, 'o');
        check(l.asks(kDeadEnemies).empty() && l.asks(kObjects).empty(), "nor what has died there");
        check(l.kept.size() == (we_are_in ? 2u : 0u), "what is told outside waits for our way back, what is told in there is dropped");
        l.comes(kOneFlag, 'S'), l.comes(kOneFlag, 'f');
        check(l.asks(kOneFlag) == "Sf", "flags have rules of their own");
        l.worlds.away = false;
        l.worlds.others[0].elsewhere = l.worlds.others[0].apart = false;
        check(l.asks(kDeadEnemies) == (we_are_in ? "d" : ""), "back in one world");
        l.comes(kEnemyHealth, 'h');
        check(l.asks(kEnemyHealth) == "h", "and everything counts again");
    }
    for (const uint32_t id : kOrdered) check(!of_the_moment(id), "no packet is in both lists");
    for (const uint32_t id : {0x01u, 0x07u, 0x08u, 0x18u, 0x19u, 0x35u, 0x36u, 0x42u, 0x6Eu}) check(!of_the_moment(id), "the players' own and the lists' always pass");
    {
        using coop::blockworlds::Loaded, coop::blockworlds::kApart, coop::blockworlds::kNone, coop::blockworlds::plain;
        constexpr uint32_t kHold = 0x0B0A0000, kField = 0x3C2A2300;
        Loaded in;  // the host's game, in the dark Hold
        check(in.listed(kHold) == kHold && in.ours(kHold) == kHold && in.ours(kHold | kApart) == kNone, "outside a block has the map's number");
        check(in.add(kHold) && in.add(kHold) && in.count() == 1, "noted once");
        check(in.listed(kHold) == (kHold | kApart) && in.listed(kField) == kField, "in there it has one of its own");
        check(in.ours(kHold | kApart) == kHold && in.ours(kHold) == kNone && in.ours(kField) == kField, "the friend's Hold is not ours");
        check(plain(kHold | kApart) == kHold && plain(kHold) == kHold && plain(~0u) == ~0u && in.ours(~0u) == ~0u, "no block stays none");
        in.take(kField), in.take(kHold), in.take(kHold);
        check(in.count() == 0 && in.listed(kHold) == kHold, "gone with its unload");
        for (uint32_t i = 1; i <= Loaded::kMost; ++i) check(in.add(i << 8), "room for all that the game allows");
        check(!in.add(0x3D000000) && !in.has(0x3D000000), "a full list says so");
        // The game's lists as trees by number: the host in the dark Hold and two friends in the ordinary one.
        std::map<uint32_t, uint64_t> owners;
        std::map<uint64_t, Loaded> games;
        const auto loads = [&](uint64_t who, bool apart) {
            if (apart) games[who].add(kHold);
            owners.emplace(games[who].listed(kHold), who);
        };
        const auto mine = [&](uint64_t who) {
            const auto o = owners.find(games[who].listed(kHold));
            return o != owners.end() && o->second == who;
        };
        loads(2, false), loads(1, true), loads(3, false);
        check(mine(1) && mine(2) && !mine(3), "each world has one owner");
    }
    return failed;
}

}  // namespace blocks_test
