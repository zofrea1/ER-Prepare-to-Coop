// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the book of spirit ashes (src/er/coop/spiritbook.h): several games with a world each, whose owners call
// spirits, load, leave, crash, come back and walk to other blocks in any order. After every quiet moment each world must
// hold a copy of every living spirit of the players whose block it has loaded, made in that block, and no other.
// build_er_spirit_test.bat runs it.
#include "../src/er/coop/spiritbook.h"
#include "../src/er/coop/spiritlist.h"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <random>
#include <set>

using namespace coop::spiritbook;

namespace {
int g_checks = 0, g_failed = 0;
void check(bool ok, const char* what, int line) {
    ++g_checks;
    if (ok) return;
    if (++g_failed <= 20) std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

constexpr uint64_t handle_of(int slot) { return 0x10200000ull | static_cast<uint64_t>(slot); }

constexpr uint32_t kBlock = 0x3C2A2400;
struct FakeWorld final : World {
    std::map<uint64_t, uint64_t> chr;  // handle -> owner
    std::set<uint64_t> players;
    std::map<uint64_t, uint32_t> stands;  // where a player says it stands; not named: in kBlock
    std::set<uint32_t> loaded = {kBlock};
    std::vector<uint64_t> asked;
    bool data_ok = true;
    int fail_makes = 0;  // that many attempts fail
    int makes = 0, removes = 0;
    std::vector<std::string> lines;

    int slot(uint64_t handle) override { return handle >> 20 == 0x102 ? static_cast<int>(handle & 0xFFFFF) : -1; }
    bool row_matches(const Record&) override { return data_ok; }
    bool exists(uint64_t handle) override { return chr.count(handle) != 0; }
    bool player_here(uint64_t id) override { return players.count(id) != 0; }
    uint32_t block_of(uint64_t id) override {
        const auto at = stands.find(id);
        return at == stands.end() ? kBlock : at->second;
    }
    bool block_here(uint32_t block) override { return loaded.count(block) != 0; }
    void ask(uint64_t owner) override { asked.push_back(owner); }
    bool make(const Record& r) override {
        ++makes;
        CHECK(loaded.count(r.block));  // else the game puts it beside the host
        if (fail_makes > 0) {
            --fail_makes;
            return false;
        }
        CHECK(!chr.count(r.handle));  // the game would hand out the character that is there
        CHECK(players.count(r.owner));
        chr[r.handle] = r.owner;
        return true;
    }
    void remove(uint64_t handle) override {
        ++removes;
        chr.erase(handle);
    }
    void log(const std::string& line) override { lines.push_back(line); }
    std::string name(uint64_t id) override { return "#" + std::to_string(id); }
};

Record record(uint64_t owner, int slot, uint32_t block = kBlock) {
    Record r{};
    r.flags = 1;
    r.block = block;
    r.handle = handle_of(slot);
    r.owner = owner;
    r.entity = 0xFFFFFFFF;
    r.level = 3;
    return r;
}

void refusals() {
    FakeWorld w;
    w.players = {7, 8};
    Copies c(&w);
    CHECK(c.told(7, 1, record(7, 30), 0));
    CHECK(c.told(7, 1, record(7, 39), 0));
    CHECK(!c.told(7, 1, record(7, 29), 0));
    CHECK(!c.told(7, 1, record(7, 40), 0));
    CHECK(!c.told(7, 1, record(8, 31), 0));   // in another's name
    CHECK(!c.told(7, kNoGroup, record(7, 31), 0));
    CHECK(!c.told(7, kPlayers, record(7, first_slot(kPlayers)), 0));
    Record r = record(7, 31);
    r.handle = 0x20200000ull | 31;         // another set
    CHECK(!c.told(7, 1, r, 0));
    r = record(7, 31);
    r.pos[1] = std::strtof("nan", nullptr);
    CHECK(!c.told(7, 1, r, 0));
    r = record(7, 31);
    r.level = 11;
    CHECK(!c.told(7, 1, r, 0));
    r = record(7, 31);
    r.block = 0xFFFFFFFF;
    CHECK(!c.told(7, 1, r, 0));
    r = record(7, 31);
    r.entity = 1042360800;
    CHECK(!c.told(7, 1, r, 0));
    w.data_ok = false;
    CHECK(!c.told(7, 1, record(7, 31), 0));
    w.data_ok = true;
    c.step(0);
    CHECK(w.chr.size() == 2 && c.refused() == 11);
    c.gone(8, handle_of(30));              // not its own
    c.step(1);
    CHECK(w.chr.size() == 2);
    c.gone(7, handle_of(30));
    c.step(2);
    CHECK(w.chr.size() == 1 && c.told_count() == 1);
}

void ends() {
    FakeWorld w;
    w.players = {7, 8};
    Copies c(&w);
    c.told(7, 1, record(7, 30), 0);
    c.told(8, 2, record(8, 40), 0);
    c.step(0);
    CHECK(w.chr.size() == 2);
    c.told(7, 1, record(7, 30), 0);           // told again
    c.step(1);
    CHECK(w.makes == 2 && c.told_count() == 2);
    c.none(7, "left");
    c.step(2);
    CHECK(w.chr.size() == 1 && w.chr.count(handle_of(40)));
    // A player without a character here for three seconds: its copies go, and come back with it.
    w.players.erase(8);
    c.step(3);
    CHECK(w.chr.size() == 1);
    c.step(5);
    CHECK(w.chr.size() == 1);
    c.step(6.1);
    CHECK(w.chr.empty() && c.told_count() == 1);
    w.players.insert(8);
    c.step(7.5);                           // its place is an old word: asked first
    CHECK(w.chr.empty() && w.asked == std::vector<uint64_t>{8});
    c.told(8, 2, record(8, 40), 7.6);
    c.step(7.7);
    CHECK(w.chr.size() == 1);
    // Our own load.
    w.chr.clear();
    c.world_new();
    CHECK(c.made_count() == 0);
    c.told(8, 2, record(8, 40), 7.9);      // the answer to our question after the load
    c.step(8);
    CHECK(w.chr.size() == 1);
    c.end_all("over");
    c.step(9);
    CHECK(w.chr.empty() && c.told_count() == 0);
    // The end comes with a load: nothing of the old world may be taken out of the new one.
    c.told(8, 2, record(8, 40), 10);
    c.step(10);
    c.end_all("over");
    c.world_new();
    w.chr = {{handle_of(40), 99}};
    c.step(11);
    CHECK(w.chr.size() == 1);
}

void attempts() {
    FakeWorld w;
    w.players = {7};
    Copies c(&w);
    w.fail_makes = 3;
    c.told(7, 1, record(7, 30), 0);
    for (int i = 0; i < 40; ++i) {
        c.step(i * 0.25);
        if (!w.asked.empty()) c.told(7, 1, record(7, 30), i * 0.25);  // an old word is asked for again
        w.asked.clear();
    }
    CHECK(w.chr.size() == 1 && w.makes == 4);
    // The game never makes this one: ten attempts, then quiet, also when its owner tells it again.
    w.fail_makes = 1000;
    c.told(7, 1, record(7, 31), 20);
    for (int i = 0; i < 200; ++i) {
        c.told(7, 1, record(7, 31), 20 + i * 0.25);
        c.step(20 + i * 0.25);
    }
    CHECK(w.makes == 4 + Copies::kAttempts && c.told_count() == 2 && c.made_count() == 1);
    // Its owner goes and comes back: a new beginning.
    w.fail_makes = 0;
    w.loaded.clear();
    c.step(80);
    w.loaded = {kBlock};
    c.told(7, 1, record(7, 31), 81);
    c.step(81);
    CHECK(w.chr.size() == 2);
    // The owner is not here yet: no attempt is spent.
    FakeWorld v;
    Copies d(&v);
    d.told(7, 1, record(7, 30), 0);
    for (int i = 0; i < 100; ++i) d.step(i);
    CHECK(v.makes == 0 && d.told_count() == 1);
    v.players = {7};
    d.told(7, 1, record(7, 30), 101);
    d.step(101);
    CHECK(v.chr.size() == 1);
    // A left-over under the number: out first.
    FakeWorld u;
    u.players = {7};
    u.chr[handle_of(30)] = 5;
    Copies e(&u);
    e.told(7, 1, record(7, 30), 0);
    e.step(0);
    CHECK(u.chr.size() == 1 && u.chr[handle_of(30)] == 7 && u.removes == 1);
}

// The owner is in a dungeon that is not loaded here, for a long time; then it comes, goes and comes again.
void blocks() {
    constexpr uint32_t kDungeon = 0x1F050000, kNext = 0x3C2A2500;
    FakeWorld w;
    w.players = {7};
    w.stands[7] = kDungeon;
    Copies c(&w);
    CHECK(c.told(7, 1, record(7, 30, kDungeon), 0));
    double now = 0;
    const auto run = [&](double seconds, bool answers) {
        for (const double end = now + seconds; now < end; now += 0.05) {
            c.step(now);
            if (answers && !w.asked.empty()) c.told(7, 1, record(7, 30, w.block_of(7)), now);
            if (answers) w.asked.clear();
        }
    };
    run(3600, true);
    CHECK(w.makes == 0 && w.chr.empty() && c.told_count() == 1 && w.asked.empty());
    // It walks out, into a block that is loaded here. The record still names the dungeon: asked, then made in the new place.
    w.stands[7] = kNext;
    w.loaded.insert(kNext);
    run(1, false);
    CHECK(w.makes == 0 && w.asked.size() == 1);
    run(4, true);
    CHECK(w.makes == 1 && w.chr.size() == 1);
    // The block goes: for three seconds the copy stands on, then it is taken out, and waits.
    w.loaded.erase(kNext);
    run(2.5, true);
    CHECK(w.chr.size() == 1);
    run(1, true);
    CHECK(w.chr.empty() && w.removes == 1 && c.told_count() == 1);
    run(3600, true);
    CHECK(w.makes == 1);
    w.loaded.insert(kNext);
    run(4, true);
    CHECK(w.makes == 2 && w.chr.size() == 1);
    // A short gap, as at the edge of what is loaded: nothing is taken out.
    w.loaded.erase(kNext);
    run(2, true);
    w.loaded.insert(kNext);
    run(10, true);
    CHECK(w.makes == 2 && w.removes == 1 && w.chr.size() == 1);
    // The game takes it out eleven times in one visit, each time after a while: it comes back each time.
    for (int i = 0; i < 11; ++i) {
        w.chr.clear();
        run(8, true);
        CHECK(w.chr.size() == 1);
    }
    CHECK(w.makes == 13);
    // ... and at once, again and again: after ten attempts it is left alone.
    for (int i = 0; i < 400; ++i) {
        w.chr.clear();
        run(0.25, true);
    }
    CHECK(w.makes == 13 + Copies::kAttempts && w.chr.empty());
}

void groups() {
    Groups g;
    CHECK(g.give(11) == 1 && g.give(12) == 2 && g.give(11) == 1);
    // The sixth and the hundredth join get a place as the first did.
    for (uint64_t id = 100; id < 200; ++id) {
        CHECK(g.give(id) == 3);
        g.drop(id);
    }
    CHECK(g.give(13) == 3 && g.give(14) == 4 && g.give(15) == 5 && g.give(16) == kNoGroup);
    g.drop(12);
    CHECK(g.give(16) == 2 && g.of(12) == kNoGroup);
    CHECK(g.last() == 5 && g.give(17, kPlayers) == 6 && g.last() == 6);
    // With MaxPlayers above six: 63 guests, each with ten slots of their own.
    Groups many;
    for (int i = 1; i < kPlayers; ++i) CHECK(many.give(100 + static_cast<uint64_t>(i), kPlayers) == i);
    CHECK(many.give(999, kPlayers) == kNoGroup && many.last() == kPlayers - 1);
    CHECK(slot_in_group(first_slot(kPlayers - 1) + 9, kPlayers - 1) && !slot_in_group(first_slot(kPlayers - 1) + 10, kPlayers - 1));
    CHECK(first_slot(5) == 70 && first_slot(kPlayers - 1) == 650);
}

// Our own spirits in our game: whose they are to it, before, in and after a session (256000 with ownid.cpp's hook, 509950).
struct Own {
    uint64_t self;
    bool session = false;
    std::map<uint64_t, uint64_t> stands;  // handle -> [ChrIns+218h]
    Mine mine;
    explicit Own(uint64_t id) : self(id) {}

    uint64_t game_id() const { return session ? self : 0; }
    bool decides(uint64_t handle) const { return !session || stands.at(handle) == game_id(); }
    void call(int slot, uint32_t block = kBlock) {
        const Record r = record(game_id(), slot, block);
        stands[r.handle] = r.owner;
        mine.made(r);
    }
    auto owner_of() const {
        return [this](uint64_t handle, uint64_t* owner) {
            const auto at = stands.find(handle);
            if (at == stands.end()) return false;
            *owner = at->second;
            return true;
        };
    }
    int tick() {  // spirits.cpp, tick()
        if (!session) return 0;
        return mine.name(game_id(), owner_of(), [this](uint64_t handle, uint64_t id) {
            CHECK(stands.at(handle) == 0);
            stands[handle] = id;
        });
    }
    size_t look() { return mine.look(self, owner_of()).size(); }
};

// A spirit called before the session; the host opens it, a guest comes, the host closes, a second session.
void before_the_session() {
    Own host(5);
    FakeWorld guest;
    Copies copies(&guest);
    double now = 0;
    const auto guest_comes = [&] {
        guest.players = {5};
        copies.world_new();
        guest.chr.clear();
        for (const Record& r : host.mine.tell(host.self)) CHECK(copies.told(5, 0, r, now));
        copies.step(now += 1);
    };
    host.call(20);
    host.call(21);
    CHECK(host.look() == 0 && host.tick() == 0 && host.mine.list().size() == 2);
    host.session = true;
    CHECK(!host.decides(handle_of(20)));      // so it would stay without us
    CHECK(host.look() == 0);                  // (the look may come before the tick)
    CHECK(host.tick() == 2 && host.tick() == 0);
    CHECK(host.decides(handle_of(20)) && host.decides(handle_of(21)));
    host.call(22);
    CHECK(host.tick() == 0 && host.decides(handle_of(22)) && host.look() == 0);
    guest_comes();
    CHECK(guest.chr.size() == 3 && guest.chr[handle_of(20)] == 5 && copies.refused() == 0);
    host.stands.erase(handle_of(21));         // gone without a word
    CHECK(host.look() == 1 && host.mine.list().size() == 2);
    // The host closes: to the game our id is 0 again, and the spirits bear it still.
    host.session = false;
    copies.end_all("over");
    copies.step(now += 1);
    CHECK(guest.chr.empty());
    CHECK(host.look() == 0 && host.tick() == 0 && host.mine.list().size() == 2 && host.decides(handle_of(20)));
    host.call(23);
    CHECK(host.look() == 0 && host.mine.list().size() == 3);
    host.session = true;
    CHECK(host.tick() == 1 && host.look() == 0);
    for (const auto& [handle, owner] : host.stands) CHECK(host.decides(handle) && owner == 5);
    guest_comes();
    CHECK(guest.chr.size() == 3 && guest.chr.count(handle_of(23)) && copies.refused() == 0);
    // Another player's copy in our world is never ours, and never named.
    CHECK(!is_own(6, 5) && is_own(5, 5) && is_own(0, 5));
    host.stands[handle_of(23)] = 6;           // (another one's stands under a number of our book)
    CHECK(host.tick() == 0 && host.stands[handle_of(23)] == 6 && host.look() == 1);
    // The game does not say who we are (its hook has failed): nothing is written.
    Own lost(0);
    lost.call(20);
    lost.session = true;
    CHECK(lost.tick() == 0 && lost.stands[handle_of(20)] == 0);
}

// ---------------------------------------------------------------- the game's lists by player number (spiritlist.h)
// A map as the game has it, in memory of our own: the tree by hand, a list in each node.
struct Lists {
    using Node = coop::spiritlist::Node;
    using Element = coop::spiritlist::Element;
    std::vector<std::unique_ptr<Node>> nodes;
    std::vector<std::unique_ptr<Element>> elements;
    int heap = 0, other_heap = 0;
    Node end{};
    Lists() {
        end.nil = 1;
        end.left = end.right = end.parent = &end;
    }
    Element* element(uintptr_t chr) {
        elements.push_back(std::make_unique<Element>());
        Element* const e = elements.back().get();
        e->next = e->prev = e;
        e->chr = chr;
        return e;
    }
    Node* node(int number) {  // the game's own: made when it is not there
        if (Node* const n = coop::spiritlist::find(&end, number)) return n;
        nodes.push_back(std::make_unique<Node>());
        Node* const n = nodes.back().get();
        n->left = n->right = n->parent = &end;
        n->number = number;
        n->allocator = &heap;
        n->ends = element(0);
        Node* under = &end;
        for (Node* at = end.parent; !at->nil; at = number < at->number ? at->left : at->right) under = at;
        n->parent = under;
        if (under->nil) {
            end.parent = n;
        } else {
            (number < under->number ? under->left : under->right) = n;
        }
        return n;
    }
    void call(int number, uintptr_t chr) {
        Node* const n = node(number);
        Element* const e = element(chr);
        e->prev = n->ends->prev;
        e->next = n->ends;
        e->prev->next = e;
        n->ends->prev = e;
        ++n->count;
    }
    // Every list, forwards and backwards, by its number; the numbers in order.
    bool sound(std::map<int, std::vector<uintptr_t>>* out) const {
        out->clear();
        int last = -1;
        return walk(end.parent, &last, out);
    }
    bool walk(const Node* n, int* last, std::map<int, std::vector<uintptr_t>>* out) const {
        if (n->nil) return true;
        if (!walk(n->left, last, out) || n->number <= *last) return false;
        *last = n->number;
        std::vector<uintptr_t> there, back;
        for (const Element* e = n->ends->next; e != n->ends && there.size() < 99; e = e->next) there.push_back(e->chr);
        for (const Element* e = n->ends->prev; e != n->ends && back.size() < 99; e = e->prev) back.insert(back.begin(), e->chr);
        if (there != back || there.size() != n->count) return false;
        if (!there.empty()) (*out)[n->number] = there;
        return walk(n->right, last, out);
    }
    // 4B9390: a list whose number no player has goes.
    int ends(const std::set<int>& players) {
        int gone = 0;
        for (const auto& n : nodes) {
            if (players.count(n->number)) continue;
            gone += static_cast<int>(n->count);
            n->ends->next = n->ends->prev = n->ends;
            n->count = 0;
        }
        return gone;
    }
};

void numbers() {
    using coop::spiritlist::move;
    const auto ours = [](uintptr_t chr) { return chr < 1000; };
    std::map<int, std::vector<uintptr_t>> now;
    {
        Lists none;  // nobody has called one yet
        CHECK(move(&none.end, 0, 1, ours) == 0 && none.sound(&now) && now.empty());
        none.node(0);
        CHECK(move(&none.end, 0, 1, ours) == 0 && none.sound(&now) && now.empty());
    }
    {
        Lists l;  // what is not as expected stays as it is
        l.call(0, 5);
        l.call(0, 1005);
        CHECK(move(&l.end, 0, 1, ours) == -1);
        l.nodes[0]->ends->prev->chr = 6;
        l.node(1)->allocator = &l.other_heap;
        CHECK(move(&l.end, 0, 1, ours) == -1);
        l.node(1)->allocator = &l.heap;
        ++l.node(0)->count;
        CHECK(move(&l.end, 0, 1, ours) == -1);
        l.node(0)->count = 1;
        CHECK(move(&l.end, 0, 1, ours) == -1);
        l.node(0)->count = 2;
        CHECK(l.sound(&now) && now[0].size() == 2 && now.size() == 1);
        CHECK(move(&l.end, 0, 7, ours) == 0 && move(&l.end, 3, 0, ours) == 0 && l.sound(&now) && now[0].size() == 2);
        CHECK(move(&l.end, 0, 1, ours) == 2 && l.sound(&now) && now[1] == (std::vector<uintptr_t>{5, 6}) && now.size() == 1);
    }
    std::mt19937 dice(11);
    int kept = 0;
    for (int world = 0; world < 300; ++world) {
        Lists l;
        std::vector<uintptr_t> mine;
        std::set<int> players = {0};
        int number = 0;
        uintptr_t next = 1;
        for (int step = 0; step < 60; ++step) {
            switch (dice() % 6) {
                case 0: case 1:
                    if (mine.size() < 10) {
                        l.call(number, next);
                        mine.push_back(next++);
                    }
                    break;
                case 2:  // a guest's copy, only in a session
                    if (number == 1) {
                        const int who = 2 + static_cast<int>(dice() % 5);
                        players.insert(who);
                        l.call(who, 1000 + dice() % 1000);
                    }
                    break;
                case 3:  // the game keeps an empty list for our number
                    l.node(number);
                    break;
                default: {  // the session begins or ends, the guests go with it
                    const int to = 1 - number;
                    const int moved = move(&l.end, number, to, ours);
                    CHECK(moved == static_cast<int>(mine.size()));
                    kept += moved;
                    number = to;
                    players = {number};
                }
            }
            l.ends(players);
            CHECK(l.sound(&now));
            CHECK(now[number] == mine);
        }
    }
    std::printf("%d spirits kept over the beginning and the end of a session\n", kept);
}

// ---------------------------------------------------------------- several games
struct Mail {
    enum What { Made, Gone, None, Ask, Left } what;
    uint64_t from;
    Record r;
    uint64_t handle;
};
struct Game {
    uint64_t id;
    int group = -1;
    FakeWorld world;
    Copies copies{&world};
    Own own{0};
    Mine& mine = own.mine;
    bool loading = false, in = false;
    uint32_t block = kBlock;
    std::map<uint64_t, std::deque<Mail>> in_from;  // ordered for each sender only
};

struct Net {
    std::mt19937 rnd;
    std::vector<std::unique_ptr<Game>> all;
    Groups groups;
    double now = 0;
    bool open = true;  // the host's session; the host plays on alone while it is not
    int closed = 0, named = 0;
    explicit Net(unsigned seed, int players) : rnd(seed) {
        for (int i = 0; i < players; ++i) {
            all.push_back(std::make_unique<Game>());
            all.back()->id = all.back()->own.self = 1 + static_cast<uint64_t>(i);
        }
        open = roll(2) == 0;
        all[0]->in = true;
        all[0]->group = 0;
    }
    int roll(int n) { return static_cast<int>(rnd() % static_cast<unsigned>(n)); }
    int group_of(uint64_t id) { return id == 1 ? 0 : groups.of(id); }
    void post(Game& to, const Mail& m) { to.in_from[m.from].push_back(m); }
    void post_all(Game& from, Mail m) {
        m.from = from.id;
        for (auto& g : all) {
            if (g->in && g.get() != &from) post(*g, m);
        }
    }
    // Whether each player's character stands in each world: when both are in and neither loads.
    void see() {
        for (auto& g : all) {
            g->world.players.clear();
            g->world.loaded = {g->block};
            for (auto& o : all) {
                g->world.stands[o->id] = o->loading ? 0xFFFFFFFF : o->block;
                if (g->in && o->in && g != o && !o->loading) g->world.players.insert(o->id);
            }
        }
    }
    void load(Game& g) {
        if (!g.mine.list().empty()) post_all(g, {Mail::None, 0, {}, 0});
        g.mine.clear();
        g.own.stands.clear();
        g.copies.world_new();
        g.world.chr.clear();
        g.loading = true;
    }
    void loaded(Game& g) {
        g.loading = false;
        post_all(g, {Mail::Ask, 0, {}, 0});
    }
    void leave(Game& g) {
        g.in = false;
        g.loading = false;
        for (auto& o : all) {
            o->in_from.erase(g.id);
            if (o->in && o != all[static_cast<size_t>(g.id - 1)]) {
                o->copies.none(g.id, "left");
            }
        }
        groups.drop(g.id);
        g.mine.clear();
        g.own.stands.clear();
        g.in_from.clear();
        g.copies.end_all("over");
        g.copies.world_new();
        g.world.chr.clear();
    }
    void take(Game& g, uint64_t from) {
        auto& box = g.in_from[from];
        if (box.empty()) return;
        const Mail m = box.front();
        box.pop_front();
        switch (m.what) {
            case Mail::Made:
                if (!g.loading) CHECK(g.copies.told(from, group_of(from), m.r, now));
                break;
            case Mail::Gone: g.copies.gone(from, m.handle); break;
            case Mail::None: g.copies.none(from, "loads"); break;
            case Mail::Ask:
                for (Record r : g.mine.tell(g.id)) {
                    r.block = g.block;
                    for (auto& o : all) {
                        if (o->id == from && o->in) post(*o, {Mail::Made, g.id, r, 0});
                    }
                }
                break;
            case Mail::Left: break;
        }
    }
    void step() {
        now += 0.05;
        see();
        for (auto& g : all) {
            if (g->in && !g->loading) g->copies.step(now);
            for (const uint64_t owner : g->world.asked) {
                Game& o = *all[static_cast<size_t>(owner - 1)];
                if (o.in) post(o, {Mail::Ask, g->id, {}, 0});
            }
            g->world.asked.clear();
        }
        for (auto& g : all) {
            for (const auto& [handle, owner] : g->world.chr) CHECK(owner != g->id && all[owner - 1]->in);
            g->own.session = open && g->in;
            const bool look_first = roll(2) == 0;
            if (look_first) CHECK(g->own.look() == 0);
            named += g->own.tick();
            CHECK(g->own.look() == 0);
            for (const auto& [handle, owner] : g->own.stands) CHECK(g->own.decides(handle));
        }
    }
    void act() {
        Game& g = *all[static_cast<size_t>(roll(static_cast<int>(all.size())))];
        const int what = roll(100);
        if (g.id == 1 && roll(12) == 0) {
            if (open) {
                for (auto& o : all) {
                    if (o->id != 1 && o->in) leave(*o);
                }
                g.in_from.clear();
                g.copies.end_all("over");
                ++closed;
            }
            open = !open;
            g.own.session = open;
            return;
        }
        if (!g.in) {
            if (what < 30 && open) {
                g.in = true;
                g.group = groups.give(g.id);
                CHECK(g.group > 0);
                g.world.chr.clear();
                g.loading = true;
            }
            return;
        }
        if (g.loading) {
            if (what < 40) loaded(g);
            return;
        }
        if (what < 30 && g.mine.list().size() < 10) {
            for (int s = first_slot(g.group); s < first_slot(g.group) + 10; ++s) {
                bool used = false;
                for (const Record& r : g.mine.list()) used = used || r.handle == handle_of(s);
                if (used) continue;
                g.own.session = open && g.in;
                g.own.call(s, g.block);
                post_all(g, {Mail::Made, 0, g.mine.list().back(), 0});
                break;
            }
        } else if (what < 45 && !g.mine.list().empty()) {
            const uint64_t h = g.mine.list()[static_cast<size_t>(roll(static_cast<int>(g.mine.list().size())))].handle;
            g.mine.gone(h);
            g.own.stands.erase(h);
            post_all(g, {Mail::Gone, 0, {}, h});
        } else if (what < 50) {
            g.block = kBlock + static_cast<uint32_t>(roll(3));  // on foot, without a load; its spirits with it
        } else if (what < 60) {
            load(g);
            g.block = kBlock + static_cast<uint32_t>(roll(3));
        } else if (what < 66 && g.id != 1) {
            leave(g);
        }
    }
    void settle() {
        for (auto& g : all) {
            if (g->in && g->loading) loaded(*g);
        }
        for (int i = 0; i < 200; ++i) {
            for (auto& g : all) {
                for (auto& o : all) {
                    while (!g->in_from[o->id].empty()) take(*g, o->id);
                }
            }
            step();
        }
        for (auto& g : all) {
            size_t want = 0;
            for (auto& o : all) {
                if (!g->in || !o->in || g == o || g->block != o->block) continue;
                for (const Record& r : o->mine.list()) {
                    ++want;
                    CHECK(g->world.chr.count(r.handle) && g->world.chr[r.handle] == o->id);
                }
            }
            CHECK(g->world.chr.size() == want);
        }
    }
};

void soak(int seeds) {
    int closed = 0, named = 0;
    for (int seed = 1; seed <= seeds; ++seed) {
        Net net(static_cast<unsigned>(seed), 6);
        for (int round = 0; round < 8; ++round) {
            for (int i = 0; i < 400; ++i) {
                if (net.roll(4) == 0) net.act();
                Game& g = *net.all[static_cast<size_t>(net.roll(6))];
                if (g.in) net.take(g, 1 + static_cast<uint64_t>(net.roll(6)));
                net.step();
            }
            net.settle();
        }
        closed += net.closed;
        named += net.named;
    }
    std::printf("%d sessions closed, %d spirits named that were called before one\n", closed, named);
}
}  // namespace

int main(int argc, char** argv) {
    const int seeds = argc > 1 ? std::atoi(argv[1]) : 100;
    refusals();
    ends();
    attempts();
    blocks();
    groups();
    before_the_session();
    numbers();
    soak(seeds);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
