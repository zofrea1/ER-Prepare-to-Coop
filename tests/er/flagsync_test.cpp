// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the Elden Ring flag exchange (src/er/coop/flagsync.h, flagtable.h): several simulated players, each
// with a store of its own world and one of the visited world, a network that keeps each sender's order and delays
// everything, loads in which nothing can be written, the game's copies that overwrite the store. No game code.
// tests\er\build_flag_test.bat builds and runs it. Exit code 0 when all pass.
#include "../../src/er/coop/flagsync.h"
#include "../../src/er/coop/flagtable.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>

using namespace coop;
using flagsync::Kind;
using flagsync::Role;

namespace {

int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

using flagsync::By;
// Which part of a player's game writes a flag in these tests: the same one for both ways, another one for another player.
flagsync::Writer whole(By by, uint32_t flag, uint64_t id) {
    flagsync::Writer w;
    w.by = by;
    w.who = id;
    if (by == By::Script) w.id = flag + 5, w.map = 0x3C2A2400 + static_cast<uint32_t>(id), w.slot = flag % 11;
    if (by == By::Talk) w.id = 100000000 + flag % 1000;
    return w;
}
By part_of(uint32_t flag, uint64_t id) { return static_cast<By>(1 + (flag + id) % 4); }
bool same(const flagsync::Writer& a, const flagsync::Writer& b) {
    return a.by == b.by && a.id == b.id && a.map == b.map && a.slot == b.slot && a.who == b.who;
}

double g_now = 100.0;
bool g_print = false;

using Store = std::map<uint32_t, std::vector<uint8_t>>;
bool get(const Store& s, uint32_t flag) {
    const auto it = s.find(flag / 1000);
    return it != s.end() && (it->second[flagtable::byte_of(flag)] & flagtable::bit_of(flag));
}
void set(Store* s, uint32_t flag, bool on) {
    std::vector<uint8_t>& b = (*s)[flag / 1000];
    if (b.empty()) b.assign(125, 0);
    uint8_t& x = b[flagtable::byte_of(flag)];
    x = static_cast<uint8_t>(on ? x | flagtable::bit_of(flag) : x & ~flagtable::bit_of(flag));
}

struct Mail {
    double at;
    uint64_t from, to;
    Kind kind;
    std::vector<uint8_t> body;
};
struct Player;
std::vector<std::unique_ptr<Player>> g_players;
std::deque<Mail> g_mail;
double g_delay = 0.05;

struct Player : flagsync::World {
    explicit Player(uint64_t i) : id(i) {}
    uint64_t id;
    Store own, visited, persons;  // persons: the empty one of a fight begun at a sign
    int state = 0;  // EFM+78h. The host in such a fight: 1, a guest: 2
    bool loading = false, in = false;
    int wrote_own_as_guest = 0, refused = 0;
    std::string last_line;
    struct Heard {
        uint32_t flag;
        bool on;
        flagsync::Writer writer;
        bool was;  // the store when we hear of it
    };
    std::vector<Heard> heard;
    bool forged = false;  // a message in our name that we did not send
    flagsync::Sync sync{this};

    bool away() const { return guest() ? state == 2 : state != 0; }  // in one of the people's own worlds
    Store& store() { return away() ? persons : state ? visited : own; }
    bool guest() const { return sync.role() == Role::Guest || sync.role() == Role::Invader; }

    bool get_block(uint32_t block, uint8_t* bytes) override {
        if (guest() ? !state : away()) return false;
        const auto it = store().find(block);
        if (it == store().end()) std::memset(bytes, 0, 125); else std::memcpy(bytes, it->second.data(), 125);
        return true;
    }
    bool write(uint32_t flag, bool on) override {
        CHECK(flagtable::shared(flag) || flagtable::of(flag).group == flagtable::kPulse || flagtable::told_moment(flag));
        if (loading) return false;
        if ((guest() && !state) || away()) {
            ++refused;
            return false;
        }
        set(&store(), flag, on);
        return true;
    }
    bool store_ready() override { return guest() ? state == 1 : state == 0; }
    bool stands_near = true, rests = false;
    bool clears_soon() override { return rests; }
    void scripts_begin_anew() {  // the game takes every flag of the moment off, and the co-op hears it
        for (auto& block : store()) {
            if (!flagtable::saved(block.first * 1000)) std::fill(block.second.begin(), block.second.end(), static_cast<uint8_t>(0));
        }
        rests = false;
        sync.flags_cleared();
    }
    bool reaches(uint32_t flag) override { return CHECK(flagtable::told_moment(flag)), stands_near; }
    void send(uint64_t to, Kind kind, const std::vector<uint8_t>& body) override;
    double now() override { return g_now; }
    void others_changed(uint32_t flag, bool on, const flagsync::Writer& writer) override {
        CHECK(writer.who && (writer.who != id || forged));
        if (heard.size() < 1000) heard.push_back({flag, on, writer, get(store(), flag)});
    }
    void log(const std::string& line) override {
        last_line = line;
        if (g_print) std::printf("   %llu: %s\n", static_cast<unsigned long long>(id), line.c_str());
    }

    // The game's own code changes a flag.
    void game_sets(uint32_t flag, bool on) { game_sets(flag, on, part_of(flag, id)); }
    void game_sets(uint32_t flag, bool on, By by) {
        if (get(store(), flag) == on) return;
        set(&store(), flag, on);
        flagsync::Writer w = whole(by, flag, id);
        w.who = 0;
        if (guest() || !away()) sync.changed_here(flag, on, w);  // (the owner passes on what the host's own world has)
    }
    bool wrote(uint32_t flag, By by, uint64_t who) const {
        return same(sync.writer(flag), by == By::Unknown && !who ? flagsync::Writer{} : whole(by, flag, who));
    }
};

Player& player(uint64_t id) { return *g_players[id - 1]; }

void Player::send(uint64_t to, Kind kind, const std::vector<uint8_t>& body) {
    CHECK(body.size() < 1000000);
    for (const auto& p : g_players) {
        if (p.get() == this || !p->in || (to && p->id != to)) continue;
        g_mail.push_back({g_now + g_delay, id, p->id, kind, body});
    }
}

void step(double seconds = 1.0 / 60) {
    g_now += seconds;
    while (!g_mail.empty() && g_mail.front().at <= g_now) {
        const Mail m = g_mail.front();
        g_mail.pop_front();
        if (player(m.to).in) player(m.to).sync.message(m.from, m.kind, m.body.data(), m.body.size());
    }
    for (const auto& p : g_players) p->sync.flush();
}
void settle() {
    for (int i = 0; i < 40; ++i) step(0.05);
}

constexpr uint32_t kWorld = 77;
void world(int players) {
    g_players.clear();
    g_mail.clear();
    g_delay = 0.05;
    for (int i = 1; i <= players; ++i) g_players.push_back(std::make_unique<Player>(i));
    player(1).in = true;
    player(1).sync.begin(Role::Host, kWorld, 1, 1);
}
// packet 43 or 10: the host's blocks of now, or an older copy of them.
void game_copy(Player& p, const Store& from, const std::vector<uint32_t>& blocks, bool emptied) {
    if (emptied) p.visited.clear();
    for (uint32_t b : blocks) {
        const auto it = from.find(b);
        p.visited[b] = it == from.end() ? std::vector<uint8_t>(125, 0) : it->second;
    }
    p.sync.store_overwritten(blocks, emptied);
}
void join(Player& p) {
    p.in = true;
    p.sync.begin(Role::Guest, kWorld, p.id, 1);
    player(1).sync.joined(p.id);
}
void arrive(Player& p) {  // the load into the host's world
    p.visited.clear();
    p.state = 1;
    p.sync.store_opened();
    p.sync.load_ended();
}

std::vector<uint32_t> g_world_flags, g_other_flags;
int differences(Player& p) {
    int n = 0;
    for (uint32_t f : g_world_flags) {
        if (get(p.visited, f) != get(player(1).own, f)) {
            if (n++ < 5) std::printf("   flag %u: host %d, player %llu %d\n", f, get(player(1).own, f),
                                     static_cast<unsigned long long>(p.id), get(p.visited, f));
        }
    }
    return n;
}

template <class T>
void put(std::vector<uint8_t>* to, const T& v) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    to->insert(to->end(), p, p + sizeof(v));
}

// ---------------------------------------------------------------- the tests
void table() {
    using namespace flagtable;
    CHECK(of(0).group == kUnknown);
    CHECK(of(101).group == kWorldStays);        // how far the story is
    CHECK(of(300).group == kWorldHosts && of(50).group == kWorldHosts);  // the burning tree, the first lap's mark
    CHECK(lasting_world(101) && lasting_world(300) && lasting_world(50));
    CHECK(of(3001).group == kEnding && !lasting_world(3001));  // the next journey is asked for
    CHECK(!lasting_world(1045520));             // no such flag, of no map
    CHECK(lasting_world(1099990123));           // unknown, of a tile, digit 0
    CHECK(!lasting_world(1099997123) && !lasting_world(1099992123) && !lasting_world(1099999123));
    // The bosses of the tiles' larger maps, whose scripts the first table had missed: Radahn, the Fire Giant, Borealis.
    for (const uint32_t f : {9130u, 9131u, 9412u, 1252380800u, 1252520800u, 1254560800u}) CHECK(of(f).group == kWorldWitnessed);
    for (const uint32_t f : {4651u, 4652u, 4657u, 4698u, 11102790u}) CHECK(of(f).group == kMachine);  // a grace's menu and who sits there
    for (const uint32_t f : {1054539200u, 1054539201u, 1054539205u, 1054539206u}) {
        CHECK(of(f).group == kWorldHosts && lasting_world(f));  // the host's alone, and everybody sees it
    }
    for (const uint32_t f : {9840u, 9841u}) CHECK(of(f).group == kWorldHosts && shared(f));  // a place's first clear sky: one for all
    for (uint32_t f = 9800; f <= 9810; ++f) CHECK(of(f).group == kMachine);  // the messages on the ground, drawn at each load
    // What a guest's talk writes for good: the Dung Eater's, Leda's, and the wares of two of the dead and of three prayerbooks.
    for (const uint32_t f : {11109957u, 2048459261u, 11109790u, 11109791u, 1037469310u, 1037469311u, 1037469313u}) {
        CHECK(of(f).group == kWorldDeed && shared(f));
    }
    // Of the moment, and told: none of them is a lasting flag, and a script's word counts for nine.
    int told = 0, words = 0;
    for (uint32_t block = 10000; block < 2100000; ++block) {
        for (const uint32_t digit : {2u, 3u, 5u}) {
            if (block % 10 != digit) continue;
            for (uint32_t f = block * 1000; f < block * 1000 + 1000; ++f) {
                if (!told_moment(f)) continue;
                CHECK(!shared(f) && !lasting_world(f) && !saved(f) && of(f).group != kPulse);
                ++told;
                words += told_by_scripts(f);
            }
        }
    }
    CHECK(told == 109 && words == 9);
    size_t calls = 0;
    const uint32_t* c = pulses(&calls);
    CHECK(calls == 51 && std::is_sorted(c, c + calls) && std::binary_search(c, c + calls, 4318u));
    for (size_t i = 0; i < calls; ++i) CHECK(of(c[i]).group == kPulse && !lasting_world(c[i]) && c[i] % 20 == 18);
    size_t n = 0, o = 0;
    const uint32_t *w = world_blocks(&n), *own = own_blocks(&o);
    CHECK(n == 731);
    CHECK(o == 426);
    for (size_t i = 1; i < n; ++i) CHECK(w[i - 1] < w[i]);
    for (size_t i = 0; i < o; ++i) CHECK(!std::binary_search(w, w + n, own[i]));
    int lasting = 0, said = 0, sends = 0;
    for (size_t i = 0; i < n; ++i) {
        for (uint32_t f = w[i] * 1000; f < w[i] * 1000 + 1000; ++f) {
            const Entry e = of(f);
            if (e.group == kTalk) {
                CHECK(shared(f) && !lasting_world(f) && saved(f));
                ++said;
                g_world_flags.push_back(f);  // (they go the same way)
            } else if (e.group != kUnknown && lasting_world(f)) {
                CHECK(shared(f));
                ++lasting;
                if (e.group != kWorldHosts) g_world_flags.push_back(f);  // those that any game may change
                sends += e.game_sends;
            } else if (e.group != kUnknown && e.group != kPulse) {
                CHECK(!shared(f));
                g_other_flags.push_back(f);
            }
        }
    }
    CHECK(lasting == 5264 && said == 1156);
    CHECK(!shared(3001) && !shared(1099999123) && shared(1099990123) && !shared(4318));  // an ending's; an unknown one, digit 9; a call
    std::printf("table: %d lasting flags and what was said in %zu blocks (%d the game sends), %zu others beside them, %zu own blocks\n",
                lasting, n, sends, g_other_flags.size(), o);
}

void apart() {  // a guest alone in a far block opens things; the host goes there later
    world(3);
    set(&player(1).own, g_world_flags[10], true);
    join(player(2));
    join(player(3));
    CHECK(!player(2).sync.ready());
    settle();
    CHECK(player(2).sync.ready());
    CHECK(player(2).own.empty() && player(2).visited.empty());  // nothing before the load
    arrive(player(2));
    arrive(player(3));
    settle();
    CHECK(get(player(2).visited, g_world_flags[10]));
    player(2).game_sets(g_world_flags[500], true);
    CHECK(player(2).sync.may_leave() == false);
    settle();
    CHECK(get(player(1).own, g_world_flags[500]) && get(player(3).visited, g_world_flags[500]));
    CHECK(player(2).sync.may_leave());
    CHECK(player(2).own.empty() && player(3).own.empty());
    // An NPC's step in one frame: old off, new on; whole and in order.
    player(3).game_sets(g_world_flags[500], false);
    player(3).game_sets(g_world_flags[501], true);
    settle();
    CHECK(!get(player(2).visited, g_world_flags[500]) && get(player(2).visited, g_world_flags[501]));
    // The highest numbers there are, above 2^31.
    for (const uint32_t f : {2250460308u, 2248460291u}) {
        player(3).game_sets(f, true);
        settle();
        CHECK(get(player(1).own, f) && get(player(2).visited, f) && !get(player(1).own, f - 0x80000000u));
        player(1).game_sets(f, false);
        settle();
        CHECK(!get(player(3).visited, f) && !get(player(2).visited, f));
    }
    // What one of the world's people has said to one, they have said to all; also in a block that holds nothing else.
    for (const uint32_t f : {10009302u, 12079006u}) {
        CHECK(flagtable::of(f).group == flagtable::kTalk);
        for (const uint64_t speaks : {1, 2}) {
            for (const bool on : {true, false}) {
                player(speaks).game_sets(f, on);
                settle();
                for (const auto& q : g_players) CHECK(get(q->store(), f) == on);
            }
        }
    }
    // What is not the world's stays where it is.
    for (size_t i = 0; i < g_other_flags.size(); i += 5) player(2).game_sets(g_other_flags[i], true);
    settle();
    for (size_t i = 0; i < g_other_flags.size(); i += 5) CHECK(!get(player(1).own, g_other_flags[i]));
}

// Every change says who made it: whose game, and what in it.
void who_wrote() {
    constexpr uint32_t kSaid = 10009302, kDoor = 1042360200, kStep = 3426, kOld = 9190;
    world(4);
    player(1).game_sets(kOld, true, By::Script);
    join(player(2));
    join(player(3));
    settle();
    arrive(player(2));
    arrive(player(3));
    settle();
    for (uint64_t g : {2, 3}) CHECK(player(g).heard.empty() && player(g).wrote(kOld, By::Unknown, 0));  // of before
    // The host's script, a guest's talk, another guest's door, and the talk's step in the same frame.
    player(1).game_sets(kStep, true, By::Script);
    settle();
    player(2).game_sets(kSaid, true, By::Talk);
    player(2).game_sets(kStep, false, By::Engine);
    settle();
    player(3).game_sets(kDoor, true, By::Object);
    settle();
    for (uint64_t g : {1, 2, 3}) {
        CHECK(player(g).wrote(kSaid, By::Talk, 2) && player(g).wrote(kStep, By::Engine, 2) && player(g).wrote(kDoor, By::Object, 3));
    }
    const auto& two = player(2).heard;  // the others' alone, before they are in the store, each once
    CHECK(two.size() == 2 && two[0].flag == kStep && two[0].on && !two[0].was && same(two[0].writer, whole(By::Script, kStep, 1)));
    CHECK(two.size() == 2 && two[1].flag == kDoor && same(two[1].writer, whole(By::Object, kDoor, 3)));
    CHECK(player(1).heard.size() == 3 && player(1).heard[1].flag == kStep && !player(1).heard[1].on && player(1).heard[1].was);
    CHECK(player(3).heard.size() == 3);
    // The same script in two games: whoever was first.
    player(1).game_sets(kStep, true, By::Script);
    step();
    player(3).game_sets(kStep, true, By::Script);
    settle();
    CHECK(player(1).wrote(kStep, By::Script, 1) && player(2).wrote(kStep, By::Script, 1));
    // A script undoes a talk's flag in the same frame: nobody has written anything.
    player(1).game_sets(kSaid, false, By::Script);
    player(1).game_sets(kSaid, true, By::Script);
    settle();
    for (uint64_t g : {1, 2, 3}) CHECK(player(g).wrote(kSaid, By::Talk, 2));
    // One who comes later knows of nothing before; what comes then, they hear of like the others.
    join(player(4));
    settle();
    arrive(player(4));
    settle();
    CHECK(get(player(4).visited, kSaid) && player(4).wrote(kSaid, By::Unknown, 0) && player(4).heard.empty());
    player(4).loading = true;  // also while nothing can be written
    player(2).game_sets(kSaid, false, By::Talk);
    settle();
    CHECK(player(4).wrote(kSaid, By::Talk, 2) && player(4).heard.size() == 1 && get(player(4).visited, kSaid));
    player(4).loading = false;
    player(4).sync.load_ended();
    CHECK(!get(player(4).visited, kSaid) && player(4).heard.size() == 1);
    // A flag that keeps changing in one game: the others get the last value, and who.
    for (int i = 0; i < 40; ++i) {
        player(3).game_sets(kDoor, !get(player(3).visited, kDoor), By::Talk);
        step();
    }
    settle();
    CHECK(player(3).sync.counters().restless > 0);
    for (uint64_t g : {1, 2, 3, 4}) CHECK(player(g).wrote(kDoor, By::Talk, 3));
    player(2).forged = true;
    // A guest that gives itself another's name, and a kind of writer that we do not know: the host says whose it was.
    for (const uint8_t what : {uint8_t{1 | 2 << 1}, uint8_t{0 | 77 << 1}}) {
        std::vector<uint8_t> body;
        put(&body, kWorld), put(&body, uint32_t{5000u + what}), put(&body, uint64_t{3}), put(&body, uint16_t{1}), put(&body, kSaid), put(&body, what);
        const flagsync::Writer says = whole(By::Talk, kSaid, 2);
        put(&body, says.id), put(&body, says.map), put(&body, says.slot);
        CHECK(player(1).sync.message(2, Kind::Changes, body.data(), body.size()));
        settle();
        for (uint64_t g : {1, 3, 4}) CHECK(player(g).sync.writer(kSaid).by == (what & 1 ? By::Talk : By::Unknown) && player(g).sync.writer(kSaid).who == 2 && get(player(g).store(), kSaid) == ((what & 1) != 0));
    }
    CHECK(flagsync::text(whole(By::Script, 1042362200, 2)) == "event 1042362205 (m60_42_36_02, slot " + std::to_string(1042362200 % 11) + ")");
    CHECK(flagsync::text(whole(By::Talk, 6000, 2)) == "talk t100000000");
    for (int b = 0; b <= static_cast<int>(By::kCount); ++b) CHECK(!flagsync::text(whole(static_cast<By>(b), 1, 2)).empty());
    player(2).sync.end();
    CHECK(player(2).wrote(kDoor, By::Unknown, 0));
}

// How large the full copy can be, and what of it is what people have said.
void copy_size() {
    size_t size[3] = {};
    for (int what = 0; what < 3; ++what) {
        world(2);
        size_t n = 0;
        const uint32_t* const blocks = flagtable::world_blocks(&n);
        for (size_t i = 0; i < n * 1000; ++i) {
            const uint32_t f = blocks[i / 1000] * 1000 + static_cast<uint32_t>(i % 1000);
            const flagtable::Group g = flagtable::of(f).group;
            if (g == flagtable::kUnknown || !flagtable::shared(f)) continue;
            if (what == 2 || (g == flagtable::kTalk) == (what == 1)) set(&player(1).own, f, true);
        }
        join(player(2));
        for (const Mail& m : g_mail) size[what] = std::max(size[what], m.body.size());
    }
    CHECK(size[0] == 6 + 704 * 129 && size[1] == 6 + 117 * 129 && size[2] == 6 + 731 * 129);
    std::printf("the full copy: at most %zu bytes, %zu of them for what was said and nothing else\n", size[2], size[2] - size[0]);
}

void both_at_once() {  // the host and a guest set the same flag to different values in the same moment
    world(3);
    join(player(2));
    join(player(3));
    settle();
    arrive(player(2));
    arrive(player(3));
    const uint32_t f = g_world_flags[100];
    player(1).game_sets(f, true);
    settle();
    player(1).game_sets(f, false);
    settle();
    player(1).game_sets(f, true);
    step();
    player(2).game_sets(f, true);
    step();
    player(2).game_sets(f, false);
    settle();
    CHECK(!get(player(1).own, f));
    CHECK(differences(player(2)) == 0 && differences(player(3)) == 0);
}

void in_one_frame() {  // a script takes flags off and puts them on again in one go, as the NPCs' steps do at every load
    world(3);
    const uint32_t f = g_world_flags[100], g = g_world_flags[101], h = g_world_flags[102];
    set(&player(1).own, f, true);
    set(&player(1).own, g, true);
    join(player(2));
    join(player(3));
    settle();
    arrive(player(2));
    arrive(player(3));
    settle();
    for (const uint64_t id : {1, 2}) {
        Player& p = player(id);
        const flagsync::Counters before = p.sync.counters();
        p.game_sets(f, false);
        p.game_sets(g, false);
        p.game_sets(f, true);
        if (id == 2) CHECK(!p.sync.may_leave());  // not before it is known what is left of it
        step();
        CHECK(p.sync.may_leave() == (id == 1));
        CHECK(p.sync.counters().sent == before.sent + 1 && p.sync.counters().undone == before.undone + 1);
        settle();
        for (const auto& q : g_players) CHECK(get(q->store(), f) && !get(q->store(), g));
        p.game_sets(g, true);  // three turns are one
        p.game_sets(g, false);
        p.game_sets(g, true);
        step();
        CHECK(p.sync.counters().sent == before.sent + 2);
        settle();
        for (const auto& q : g_players) CHECK(get(q->store(), g));
    }
    // The host's change comes while the guest's script has only touched the flag: the host's stands, for everybody.
    player(1).game_sets(h, true);
    step();
    player(2).game_sets(h, true);
    player(2).game_sets(h, false);
    settle();
    for (const auto& q : g_players) CHECK(get(q->store(), h));
    // It comes in the frame in which the guest's script has changed the flag for good, before that was sent: the guest's
    // comes later to the host, so it counts, for everybody.
    for (const bool on : {false, true}) {
        player(1).game_sets(h, on);
        player(1).sync.flush();
    }
    player(2).game_sets(h, false);
    settle();
    for (const auto& q : g_players) CHECK(!get(q->store(), h));
    // Many times in one frame is no quarrel of two games.
    for (int i = 0; i < 31; ++i) player(2).game_sets(h, i % 2 == 0);
    CHECK(get(player(2).visited, h));
    settle();
    CHECK(get(player(1).own, h) && player(2).sync.counters().contested == 0);
}

void old_copies() {  // a packet 43 that left before our change came
    world(2);
    join(player(2));
    settle();
    arrive(player(2));
    settle();
    const uint32_t f = g_world_flags[200];
    const Store old = player(1).own;
    player(2).game_sets(f, true);
    game_copy(player(2), old, {f / 1000}, false);
    CHECK(get(player(2).visited, f));
    settle();
    CHECK(get(player(1).own, f));
    // Packet 10 once more: empties everything.
    game_copy(player(2), old, {}, true);
    CHECK(get(player(2).visited, f));
    CHECK(player(2).sync.counters().untold == 0);
    // Much later a value in a packet that no message told of: ours stays, and it is counted.
    g_now += 60;
    game_copy(player(2), old, {f / 1000}, false);
    CHECK(get(player(2).visited, f) && differences(player(2)) == 0);
    CHECK(player(2).sync.counters().untold == 1);
}

void in_a_load() {  // what cannot be written during a load is there after it
    world(2);
    join(player(2));
    settle();
    arrive(player(2));
    settle();
    player(2).loading = true;
    player(1).game_sets(g_world_flags[3], true);
    settle();
    CHECK(!get(player(2).visited, g_world_flags[3]));
    player(2).loading = false;
    player(2).sync.load_ended();
    CHECK(get(player(2).visited, g_world_flags[3]) && differences(player(2)) == 0);
}

void before_the_tick() {  // another's value comes between our game's change and its sending
    world(2);
    join(player(2));
    settle();
    arrive(player(2));
    settle();
    const uint32_t f = g_world_flags[100];
    player(1).game_sets(f, true);
    settle();
    player(1).game_sets(f, false);
    step(0.001);
    g_now += 1;
    player(2).game_sets(f, false);
    player(2).game_sets(f, true);
    settle();
    CHECK(get(player(1).own, f) == get(player(2).visited, f));
}

// What was on in the host's world when we came, and what came on since: a boss of before us pays nothing.
void before_us() {
    world(3);
    constexpr uint32_t kOld = 9190, kNew = 9281, kWay = 12010850, kUndone = 1034450800;
    CHECK(flagtable::lasting_world(kOld) && flagtable::lasting_world(kNew) && flagtable::lasting_world(kWay));
    set(&player(1).own, kOld, true);
    set(&player(1).own, kUndone, true);
    set(&player(2).own, kNew, true);  // our own world is of no account
    Player& p = player(2);
    CHECK(!p.sync.on_at_first(kOld));
    join(p);
    settle();
    CHECK(p.sync.ready() && p.sync.on_at_first(kOld) && p.sync.on_at_first(kUndone) && !p.sync.on_at_first(kNew));
    player(1).game_sets(kWay, true);  // it falls while we are on the way in
    settle();
    arrive(p);
    settle();
    CHECK(get(p.visited, kWay) && !p.sync.on_at_first(kWay));
    player(1).game_sets(kNew, true);
    player(1).game_sets(kUndone, false);
    settle();
    CHECK(get(p.visited, kNew) && !p.sync.on_at_first(kNew) && !get(p.visited, kUndone) && p.sync.on_at_first(kUndone));
    join(player(3));  // another guest comes later: for this one they are of before
    settle();
    arrive(player(3));
    settle();
    CHECK(player(3).sync.on_at_first(kNew) && player(3).sync.on_at_first(kWay) && !player(3).sync.on_at_first(kUndone));
    CHECK(!p.sync.on_at_first(kNew));
    CHECK(!player(1).sync.on_at_first(kOld));  // the host has no before
    // The session ends, and the same player comes again: a new first copy.
    p.sync.end();
    CHECK(!p.sync.on_at_first(kOld));
    p.in = false;
    p.state = 0;
    p.visited.clear();
    join(p);
    settle();
    CHECK(p.sync.on_at_first(kNew) && p.sync.on_at_first(kWay) && p.sync.on_at_first(kOld));
}

void home() {  // after the load home nothing of the host's is written
    world(2);
    join(player(2));
    settle();
    arrive(player(2));
    settle();
    player(2).state = 0;
    player(1).game_sets(g_world_flags[7], true);
    settle();
    CHECK(player(2).own.empty());
    player(2).game_sets(g_world_flags[8], true);  // its own world's
    settle();
    CHECK(!get(player(1).own, g_world_flags[8]));
    CHECK(player(2).sync.may_leave());
    player(2).sync.end();
    CHECK(player(2).sync.role() == Role::None);
}

void two_scripts() {  // two games undo each other's change for ever
    world(2);
    join(player(2));
    settle();
    arrive(player(2));
    settle();
    size_t k = 300;
    while (flagtable::of(g_world_flags[k]).game_sends) ++k;
    const uint32_t f = g_world_flags[k];
    for (int i = 0; i < 600; ++i) {
        player(1).game_sets(f, true);
        player(2).game_sets(f, false);
        step();
    }
    settle();
    CHECK(player(1).sync.counters().contested + player(2).sync.counters().contested > 0);
    CHECK(g_mail.empty());
    player(2).game_sets(g_world_flags[k + 1], true);  // the others go on
    settle();
    CHECK(get(player(1).own, g_world_flags[k + 1]));
    // One of those the game sends itself: every change is passed on, as the game does it.
    k = 0;
    while (!flagtable::of(g_world_flags[k]).game_sends) ++k;
    const uint32_t own = g_world_flags[k];
    const int before = player(1).sync.counters().contested + player(2).sync.counters().contested;
    for (int i = 0; i < 200; ++i) {
        player(1).game_sets(own, i % 2 == 0);
        step();
    }
    settle();
    player(2).game_sets(own, true);
    settle();
    CHECK(get(player(1).own, own) && get(player(2).visited, own));
    CHECK(player(1).sync.counters().contested + player(2).sync.counters().contested == before);
}

void one_script() {  // a flag that one game alone changes all the time, for a while
    for (const uint64_t who : {1, 2}) {
        world(3);
        for (uint64_t g : {2, 3}) join(player(g));
        settle();
        for (uint64_t g : {2, 3}) arrive(player(g));
        settle();
        size_t k = 300;
        while (flagtable::of(g_world_flags[k]).game_sends) ++k;
        const uint32_t f = g_world_flags[k];
        for (int round = 0; round < 2; ++round) {
            const int before = player(who).sync.counters().sent;
            for (int i = 0; i < 301; ++i) {
                player(who).game_sets(f, i % 2 == (round ? 1 : 0));
                step();
            }
            CHECK(player(who).sync.counters().sent - before == 7);
            CHECK(who == 1 || !player(who).sync.may_leave());
            settle();
            for (const auto& p : g_players) CHECK(get(p->store(), f) == !round);
            CHECK(player(who).sync.counters().sent - before == 8);
        }
        CHECK(player(who).last_line.find("in this game alone") != std::string::npos);
        for (int i = 0; i < 20; ++i) {
            player(who).game_sets(f, i % 2 == 0);
            step();
        }
        for (const auto& p : g_players) CHECK(p->sync.counters().contested == 0);
        player(who).sync.flush(true);  // it leaves: at once
        step(0.1);
        step(0.1);
        for (const auto& p : g_players) CHECK(get(p->store(), f) == get(player(who).store(), f));
        step(0.2);
        CHECK(player(who).sync.may_leave());
    }
}

void calls() {  // one of the story's people is to be looked at anew: only the host's game has the script that does it
    constexpr uint32_t kCall = 4318;
    world(3);
    for (uint64_t g : {2, 3}) join(player(g));
    player(2).game_sets(kCall, true);  // in its own world, before the load
    settle();
    CHECK(!get(player(1).own, kCall));
    set(&player(2).own, kCall, false);
    for (uint64_t g : {2, 3}) arrive(player(g));
    settle();
    uint32_t led = 0;  // what the call is about
    for (uint32_t f : g_world_flags) {
        if (f > kCall && !flagtable::of(f).game_sends) led = led ? led : f;
    }
    // The call comes to the host with what led to it, though the script made it first; nobody else hears of it.
    player(2).game_sets(kCall, true);
    player(2).game_sets(led, true);
    CHECK(!player(2).sync.may_leave());
    step();
    CHECK(!get(player(2).visited, kCall));  // taken off here at once
    while (!get(player(1).own, kCall)) step(0.001);
    CHECK(get(player(1).own, led));
    settle();
    CHECK(!get(player(3).visited, kCall) && get(player(3).visited, led) && player(2).sync.may_leave());
    CHECK(player(3).sync.counters().refused == 0);
    CHECK(get(player(1).own, kCall));       // (no script here takes it off)
    // The host's own go to nobody, on or off.
    player(1).game_sets(kCall, false);
    settle();
    player(1).game_sets(kCall, true);
    settle();
    CHECK(!get(player(3).visited, kCall) && !get(player(2).visited, kCall) && player(1).sync.counters().sent == 0);
    player(1).game_sets(kCall, false);
    // One script calls every other frame: four in a second go out, and the last one is not lost.
    const int before = player(2).sync.counters().calls;
    int answered = 0;
    const auto answer = [&] {
        if (get(player(1).own, kCall)) ++answered;
        player(1).game_sets(kCall, false);
    };
    for (int i = 0; i < 120; ++i) {
        player(2).game_sets(kCall, true);
        step();
        answer();
    }
    const int sent = player(2).sync.counters().calls - before;
    CHECK(sent >= 7 && sent <= 9 && get(player(2).visited, kCall));
    for (int i = 0; i < 60; ++i) {
        step();
        answer();
    }
    CHECK(player(2).sync.counters().calls - before == sent + 1 && answered == sent + 1 && !get(player(2).visited, kCall));
    for (const auto& p : g_players) CHECK(p->sync.counters().contested == 0 && p->sync.counters().restless == 0);
    // The game's copy of the host's flags, made while the host's was on: it would hide our next one.
    Store copy = player(1).own;
    set(&copy, kCall, true);
    game_copy(player(2), copy, {kCall / 1000}, false);
    CHECK(!get(player(2).visited, kCall));
    player(2).visited = copy;
    player(2).sync.load_ended();
    CHECK(!get(player(2).visited, kCall));
    // It leaves: the call still goes, though one went a moment ago.
    player(2).game_sets(kCall, true);
    player(2).sync.flush();
    for (int i = 0; i < 8; ++i) step();  // (its receipt)
    CHECK(player(2).sync.may_leave());
    player(2).game_sets(kCall, true);
    player(2).sync.flush();
    CHECK(get(player(2).visited, kCall) && !player(2).sync.may_leave());
    player(2).sync.flush(true);
    CHECK(!get(player(2).visited, kCall));
    settle();
    CHECK(player(2).sync.may_leave() && get(player(1).own, kCall));
    // "Off" is nothing a guest may say, and an invader says nothing.
    std::vector<uint8_t> body;
    set(&player(1).own, kCall, true);
    put(&body, kWorld), put(&body, uint32_t{1000}), put(&body, uint64_t{3}), put(&body, uint16_t{1}), put(&body, kCall), put(&body, uint8_t{0}), put(&body, uint64_t{0}), put(&body, uint32_t{0});
    CHECK(player(1).sync.message(3, Kind::Changes, body.data(), body.size()) && get(player(1).own, kCall));
    CHECK(player(1).sync.counters().refused == 1);
    player(3).sync.begin(Role::Invader, kWorld, 3, 1);
    player(1).sync.joined(3);
    settle();
    set(&player(1).own, kCall, false);
    player(3).game_sets(kCall, true);
    settle();
    CHECK(!get(player(1).own, kCall) && player(3).sync.may_leave());
}

// A flag of the moment that a talk sets, and the scripts of the others wait for.
void moments() {
    constexpr uint32_t kSaid = 10002705, kWord = 16002731;  // a talk's; a script's, for one of the host's
    CHECK(flagtable::told_moment(kSaid) && !flagtable::told_by_scripts(kSaid) && flagtable::told_by_scripts(kWord));
    world(4);
    for (uint64_t g : {2, 3}) join(player(g));
    player(2).game_sets(kSaid, true, By::Talk);  // in its own world, before the load
    settle();
    CHECK(!get(player(1).own, kSaid));
    for (uint64_t g : {2, 3}) arrive(player(g));
    settle();
    uint32_t led = 0;
    for (uint32_t f : g_world_flags) {
        if (f > kSaid && !flagtable::of(f).game_sends) led = led ? led : f;
    }
    // On, and off in the next frame, as the talks do. The host and a friend beside us see it on for a moment, then off, and what
    // was written with it is there by then.
    const auto seen = [&](Player& p, Store Player::*where, uint32_t flag) {
        int frames = 0;
        for (int i = 0; i < 60; ++i) {
            step();
            if (!get(p.*where, flag)) continue;
            ++frames;
            CHECK(get(p.*where, led));
        }
        CHECK(!get(p.*where, flag));
        return frames;
    };
    player(2).game_sets(led, true);
    player(2).game_sets(kSaid, true, By::Talk);
    CHECK(!player(2).sync.may_leave());
    step();
    player(2).game_sets(kSaid, false, By::Talk);
    const int for_host = seen(player(1), &Player::own, kSaid);
    CHECK(for_host >= 14 && for_host <= 18);  // a quarter of a second
    CHECK(player(2).sync.may_leave() && player(1).sync.counters().moments == 1 && player(3).sync.counters().moments == 1);
    CHECK(!get(player(3).visited, kSaid) && !get(player(2).visited, kSaid) && player(2).sync.counters().moments == 0);
    // The host's own talk: both guests. Whoever is far off hears nothing of it, but the host does, wherever it stands.
    player(3).stands_near = false;
    player(1).game_sets(kSaid, true, By::Talk);
    settle();
    CHECK(get(player(2).visited, kSaid) && !get(player(3).visited, kSaid));  // and it stays, till the talk takes it off
    player(1).game_sets(kSaid, false, By::Talk);
    settle();
    CHECK(!get(player(2).visited, kSaid) && player(2).sync.counters().moments == 1);
    player(3).stands_near = true;
    // It is on at the host's from long ago: the friend hears of ours all the same.
    set(&player(1).own, kSaid, true);
    player(2).game_sets(kSaid, true, By::Talk);
    settle();
    CHECK(get(player(3).visited, kSaid));
    player(2).game_sets(kSaid, false, By::Talk);
    settle();
    CHECK(!get(player(3).visited, kSaid) && !get(player(1).own, kSaid));
    // A script that sets a talk's: that runs in every game by itself. One that the host's script waits for: told.
    player(2).game_sets(kSaid, true, By::Script);
    player(2).game_sets(kWord, true, By::Script);
    settle();
    CHECK(!get(player(1).own, kSaid) && !get(player(3).visited, kSaid));
    CHECK(get(player(1).own, kWord) && get(player(3).visited, kWord));
    player(1).game_sets(kWord, false, By::Script);
    settle();
    CHECK(!get(player(2).visited, kWord) && !get(player(3).visited, kWord));
    player(2).game_sets(kSaid, false, By::Script);
    // On and off in one go: nobody could have seen that.
    player(2).game_sets(kSaid, true, By::Talk);
    player(2).game_sets(kSaid, false, By::Talk);
    const int before = player(1).sync.counters().moments;
    settle();
    CHECK(player(1).sync.counters().moments == before);
    // In a load nothing is written, and nothing comes later; what was on goes with the world.
    player(3).state = 0;
    player(3).loading = true;
    player(2).game_sets(kSaid, true, By::Talk);
    settle();
    player(3).loading = false;
    arrive(player(3));
    settle();
    CHECK(!get(player(3).visited, kSaid) && player(3).sync.counters().refused == 0 && get(player(1).own, kSaid));
    player(2).game_sets(kSaid, false, By::Talk);
    settle();
    // No copy holds one: whoever comes gets it from the game, if at all. An invader neither says one nor hears one.
    player(1).game_sets(kSaid, true, By::Talk);
    settle();
    player(4).in = true;
    player(4).sync.begin(Role::Invader, kWorld, 4, 1);
    player(1).sync.joined(4);
    arrive(player(4));
    settle();
    CHECK(!get(player(4).visited, kSaid));
    player(4).game_sets(kWord, true, By::Script);
    player(1).game_sets(kSaid, false, By::Talk);
    settle();
    player(1).game_sets(kSaid, true, By::Talk);
    settle();
    CHECK(!get(player(1).own, kWord) && !get(player(4).visited, kSaid) && player(4).sync.may_leave());
    for (const auto& p : g_players) CHECK(p->sync.counters().refused == 0 && p->sync.counters().contested == 0);
    g_players[3]->in = false;
}

// All rest, each for itself: the flags of the moment go in every game, a little later here than there.
void moments_and_a_rest() {
    constexpr uint32_t kSaid = 10002705, kWord = 16002731, kOther = 1044352717;
    CHECK(flagtable::told_by_scripts(kOther) && !flagtable::saved(kSaid) && !flagtable::saved(kWord) && !flagtable::saved(kOther));
    world(3);
    for (uint64_t g : {2, 3}) join(player(g)), arrive(player(g));
    settle();
    // What was on before is of the old world, and goes. What the host's scripts set at their new beginning has overtaken our own
    // clearing at one guest: there it stays on over it, whether that comes at once or after a second.
    player(1).game_sets(kSaid, true, By::Talk);
    player(1).game_sets(kOther, true, By::Script);
    settle();
    CHECK(get(player(2).visited, kSaid) && get(player(2).visited, kOther) && get(player(3).visited, kOther));
    for (const int frames : {8, 60}) {
        for (Player* p : {&player(1), &player(2), &player(3)}) p->rests = true;
        player(1).scripts_begin_anew();
        player(3).scripts_begin_anew();
        player(1).game_sets(kWord, true, By::Script);
        for (int i = 0; i < frames; ++i) step();
        CHECK(get(player(2).visited, kWord) && get(player(3).visited, kWord));
        player(2).scripts_begin_anew();
        for (const uint64_t g : {2, 3}) CHECK(get(player(g).visited, kWord) && !get(player(g).visited, kSaid) && !get(player(g).visited, kOther));
        settle();
        CHECK(get(player(2).visited, kWord));
        // The next rest: nobody sets it again.
        for (const uint64_t g : {1, 2, 3}) player(g).rests = true;
        for (const uint64_t g : {1, 2, 3}) player(g).scripts_begin_anew();
        settle();
        for (const auto& p : g_players) CHECK(!get(p->store(), kWord));
    }
    // Told a moment before the rest, and still among those that stay on for a moment: of the old world all the same.
    player(1).game_sets(kOther, true, By::Script);
    for (int i = 0; i < 8; ++i) step();
    CHECK(get(player(2).visited, kOther));
    for (Player* p : {&player(1), &player(2), &player(3)}) p->rests = true;
    for (Player* p : {&player(1), &player(2), &player(3)}) p->scripts_begin_anew();
    CHECK(!get(player(2).visited, kOther));
    settle();
    CHECK(!get(player(2).visited, kOther) && !get(player(3).visited, kOther));
    // On, and off again before our own clearing is there: off.
    player(2).rests = true;
    player(1).game_sets(kWord, true, By::Script);
    settle();
    player(1).game_sets(kWord, false, By::Script);
    settle();
    CHECK(get(player(2).visited, kWord));  // (the scripts of the old world may still have to see it)
    player(2).scripts_begin_anew();
    CHECK(!get(player(2).visited, kWord));
    settle();
    CHECK(!get(player(2).visited, kWord) && !get(player(3).visited, kWord));
    // The host is first in every rest: what a guest has told it before its own clearing is of the old world.
    player(1).rests = true;
    player(2).game_sets(kWord, true, By::Script);
    settle();
    CHECK(get(player(1).own, kWord));
    player(1).scripts_begin_anew();
    settle();
    CHECK(!get(player(1).own, kWord));
    // A reset that never comes to the flags, for a load has cut it off: what was told goes its usual way.
    player(2).game_sets(kWord, false, By::Script);
    player(3).rests = true;
    player(1).game_sets(kSaid, true, By::Talk);
    settle();
    player(1).game_sets(kSaid, false, By::Talk);
    settle();
    player(3).rests = false;
    settle();
    CHECK(!get(player(3).visited, kSaid));
    for (const auto& p : g_players) CHECK(p->sync.counters().refused == 0 && p->sync.counters().contested == 0);
}

// The burning of the Erdtree and its like: whatever a guest's game says, the host's world and everybody's stay as they
// are; what the host's game does goes to all.
void the_hosts_alone() {
    constexpr uint32_t f = 1054539205;
    world(3);
    for (int i = 2; i <= 3; ++i) {
        join(player(i));
        arrive(player(i));
    }
    settle();
    const int refused = player(1).sync.counters().refused;
    player(2).game_sets(f, true);
    settle();
    CHECK(!get(player(1).own, f) && !get(player(3).visited, f) && player(1).sync.counters().refused == refused + 1);
    player(2).game_sets(f, false);
    settle();
    player(1).game_sets(f, true);
    settle();
    for (const auto& q : g_players) CHECK(get(q->store(), f));
    player(3).game_sets(f, false);
    settle();
    CHECK(get(player(1).own, f) && get(player(2).visited, f));
}

void broken() {
    world(2);
    join(player(2));
    settle();
    arrive(player(2));
    settle();
    std::mt19937 r(5);
    const Store before = player(1).own, guest = player(2).visited;
    for (int i = 0; i < 20000; ++i) {
        std::vector<uint8_t> body(r() % 200);
        for (uint8_t& b : body) b = static_cast<uint8_t>(r());
        if (r() % 2 && body.size() >= 4) std::memcpy(body.data(), &kWorld, 4);
        const Kind kind = static_cast<Kind>(r() % 4);
        const bool host = player(1).sync.message(2, kind, body.data(), body.size());
        const bool guest_took = player(2).sync.message(1, kind, body.data(), body.size());
        CHECK(!host && !guest_took);
    }
    CHECK(player(1).own == before && player(2).visited == guest);
    // From a stranger, and of another session.
    std::vector<uint8_t> none(18);
    const uint32_t other = 78;
    std::memcpy(none.data(), &other, 4);
    CHECK(!player(1).sync.message(2, Kind::Changes, none.data(), none.size()));
    std::memcpy(none.data(), &kWorld, 4);
    CHECK(!player(2).sync.message(9, Kind::Changes, none.data(), none.size()));
    CHECK(player(2).sync.message(1, Kind::Changes, none.data(), none.size()));
    CHECK(!player(1).sync.message(2, Kind::Copy, none.data(), 6));
    // A guest that names flags that are not the world's: the host takes none of them.
    std::vector<uint8_t> bad;
    put(&bad, kWorld), put(&bad, uint32_t{999}), put(&bad, uint64_t{2}), put(&bad, uint16_t{2});
    for (const uint32_t f : {g_other_flags[0], 1042367100u}) put(&bad, f), put(&bad, uint8_t{1}), put(&bad, uint64_t{0}), put(&bad, uint32_t{0});
    CHECK(player(1).sync.message(2, Kind::Changes, bad.data(), bad.size()));
    CHECK(player(1).own == before && player(1).sync.counters().refused == 2);
}

// The host's game goes into the world of one of the people, for a fight begun at a sign, and its own flags lie aside.
void host_away() {
    const uint32_t f = g_world_flags[100], g = g_world_flags[101], h = g_world_flags[102];
    world(4);
    set(&player(1).own, f, true);
    for (uint64_t id : {2, 3}) join(player(id));
    settle();
    for (uint64_t id : {2, 3}) arrive(player(id));
    settle();
    // Nothing of what the host's own game does goes out of there: its flags are not in the blocks that are read then.
    for (uint32_t s : g_world_flags) {
        const uint32_t b = s / 1000;
        CHECK(!((b >= 6 && b <= 8) || (b >= 60 && b <= 89) || (b >= 600 && b <= 699)));
    }
    const Store before = player(1).own;
    player(1).persons.clear();
    player(1).state = 1;
    player(1).game_sets(h, true);  // a script of that world
    player(2).game_sets(f, false);
    player(3).game_sets(g, true);
    settle();
    // Not written, nowhere; no receipt, so neither may go yet; the other guest does not hear of it before the host has it.
    CHECK(player(1).own == before && player(1).refused == 0 && player(1).sync.counters().refused == 0);
    CHECK(!get(player(1).persons, f) && get(player(1).persons, h) && !get(player(1).persons, g));
    CHECK(!player(2).sync.may_leave() && !player(3).sync.may_leave() && player(1).heard.empty());
    CHECK(get(player(3).visited, f) && !get(player(2).visited, g) && !get(player(2).visited, h));
    // Long after it, the game brings its own copy of the host's flags, as they were: ours stays, and that is no surprise.
    for (int i = 0; i < 12; ++i) step(1);
    game_copy(player(2), player(1).own, {f / 1000}, false);
    CHECK(!get(player(2).visited, f) && player(2).sync.counters().untold == 0 && player(2).sync.counters().put_back > 0);
    // One who is let in now waits for the copy, and does not get that person's world.
    join(player(4));
    settle();
    CHECK(!player(4).sync.ready());
    // One goes home before the host is back: what they did stays with the host.
    player(3).sync.end();
    player(3).in = false;
    player(1).sync.left(3);
    settle();
    player(1).state = 0;
    settle();
    CHECK(!get(player(1).own, f) && get(player(1).own, g) && !get(player(1).own, h));
    CHECK(player(1).sync.counters().kept == 2 && player(1).heard.size() == 2 && player(1).refused == 0);
    CHECK(player(1).wrote(g, part_of(g, 3), 3) && player(2).wrote(g, part_of(g, 3), 3));
    CHECK(player(2).sync.may_leave() && player(4).sync.ready());
    arrive(player(4));
    settle();
    CHECK(differences(player(2)) == 0 && differences(player(4)) == 0 && !get(player(4).visited, f) && get(player(4).visited, g));
    CHECK(player(4).wrote(g, By::Unknown, 0));  // of before they came
    // Slowly to and fro by two games, all of it taken in one frame: that is no fight over the flag.
    player(1).state = 1;
    for (int i = 0; i < 24; ++i) {  // (they do not hear of each other: 4 and 2 off, 2 and 4 on, and again)
        Player& p = player((i + 1) % 4 < 2 ? 4 : 2);
        p.game_sets(g, !get(p.visited, g));
        settle();
    }
    CHECK(get(player(2).visited, g));
    player(1).state = 0;
    settle();
    CHECK(player(1).sync.counters().contested == 0 && differences(player(4)) == 0);
    player(2).game_sets(g, false);
    settle();
    CHECK(!get(player(1).own, g) && !get(player(4).visited, g));
    // A message that comes in the very frame, before the tick: first the kept ones, then it.
    player(1).state = 1;
    player(2).game_sets(g, true);
    settle();
    player(2).game_sets(g, false);
    step();
    const Mail last = g_mail.back();
    g_mail.clear();
    player(1).state = 0;
    CHECK(player(1).sync.message(last.from, last.kind, last.body.data(), last.body.size()));
    settle();
    CHECK(!get(player(1).own, g) && player(2).sync.may_leave() && differences(player(2)) == 0 && differences(player(4)) == 0);
    // Someone who was let in and goes again before the host is back gets no copy.
    player(4).sync.end();
    player(4).in = false;
    player(1).sync.left(4);
    player(1).state = 1;
    player(1).sync.joined(4);
    player(1).sync.left(4);
    player(1).state = 0;
    g_mail.clear();
    player(4).in = true;
    player(1).sync.flush();
    CHECK(g_mail.empty());
    player(4).in = false;
    // The session ends in there: nothing is written any more, and the log says so.
    const Store then = player(1).own;
    player(1).state = 1;
    player(2).game_sets(h, true);
    settle();
    player(1).sync.end();
    CHECK(player(1).last_line.find("1 batches") != std::string::npos && player(1).own == then);
}

// A guest in such a world: what the others change meanwhile stands in the host's world when they are back in it.
void guest_away() {
    const uint32_t f = g_world_flags[100], g = g_world_flags[101];
    world(3);
    for (uint64_t id : {2, 3}) join(player(id));
    settle();
    for (uint64_t id : {2, 3}) arrive(player(id));
    settle();
    player(2).state = 2;
    player(2).sync.store_opened();
    player(1).game_sets(f, true);
    player(3).game_sets(g, true);
    player(2).game_sets(g_world_flags[102], true);  // that world's own scripts
    player(2).game_sets(4318, true);
    settle();
    CHECK(player(2).refused == 0 && !get(player(2).visited, f) && !get(player(2).persons, f) && player(2).heard.size() == 2);
    CHECK(!get(player(1).own, g_world_flags[102]) && !get(player(1).own, 4318) && player(2).sync.may_leave());
    player(2).state = 1;
    player(2).sync.store_opened();
    CHECK(get(player(2).visited, f) && get(player(2).visited, g) && differences(player(2)) == 0);
    settle();
    CHECK(player(2).refused == 0 && !get(player(1).own, 4318));
}

// Everything at random, for a long time; at the end all worlds are alike.
void storm(unsigned seed) {
    std::mt19937 r(seed);
    world(5);
    for (int i = 0; i < 300; ++i) set(&player(1).own, g_world_flags[r() % g_world_flags.size()], true);
    for (int i = 0; i < 100; ++i) set(&player(1).own, g_other_flags[r() % g_other_flags.size()], true);
    Store old_copy = player(1).own;
    double old_at = g_now;
    std::vector<double> load_until(6, 0);
    std::vector<Store> own_before(6);
    std::map<uint32_t, double> last_flip;
    std::vector<double> away_until(6, 0);
    int trips = 0;
    std::vector<double> restless_until(6, 0);  // a flag of each player's that its game changes in every frame, for a while
    std::vector<uint32_t> restless(6, 0);
    for (size_t k = 41, n = 0; n < 6; ++k) {
        if (!flagtable::of(g_world_flags[k]).game_sends) restless[n++] = g_world_flags[k];
    }
    for (int i = 0; i < 12000; ++i) {
        for (uint64_t g = 1; g <= 5; ++g) {
            Player& p = player(g);
            if (p.in && p.store_ready() && g_now < restless_until[g]) p.game_sets(restless[g], !get(p.store(), restless[g]));
        }
        g_delay = 0.01 + (r() % 100) * 0.002;
        for (Mail& m : g_mail) m.at = std::min(m.at, g_now + g_delay);  // one order for each sender and receiver
        if (g_now - old_at > 5) {
            old_copy = player(1).own;
            old_at = g_now;
        }
        const uint64_t id = 1 + r() % 5;
        Player& p = player(id);
        const int what = r() % 1000;
        // Now and then one is in the world of one of the people, for up to ten seconds: the host 0 <-> 1, a guest 1 <-> 2.
        for (uint64_t g = 1; g <= 5; ++g) {
            Player& q = player(g);
            if (!q.in || q.loading || (g > 1 && !q.state)) continue;
            if (!q.away() && r() % 3000 == 0) {
                q.persons.clear();
                q.state = g == 1 ? 1 : 2;
                away_until[g] = g_now + r() % 100 * 0.1;
                ++trips;
            } else if (q.away() && g_now > away_until[g]) {
                q.state = g == 1 ? 0 : 1;
                q.sync.store_opened();
            }
        }
        if (id > 1 && !p.in && what < 20) {
            for (int k = 0; k < 20; ++k) set(&p.own, g_world_flags[r() % g_world_flags.size()], true);
            own_before[id] = p.own;
            join(p);
        } else if (id > 1 && p.in && !p.state && p.sync.ready() && what < 100) {
            arrive(p);
        } else if (p.in && p.store_ready() && what < 300) {
            // Not faster than the guard for flags that two games fight over.
            const uint32_t f = r() % 4 ? g_world_flags[r() % 40] : g_world_flags[r() % g_world_flags.size()];
            if (g_now - last_flip[f] > 0.4 && std::find(restless.begin(), restless.end(), f) == restless.end()) {
                last_flip[f] = g_now;
                p.game_sets(f, !get(p.store(), f));
            }
        } else if (p.in && p.store_ready() && what < 302) {
            restless_until[id] = g_now + 0.1 * (r() % 40);
        } else if (id > 1 && p.state == 1 && !p.loading && what < 310) {
            p.loading = true;
            load_until[id] = g_now + 1 + r() % 20;
        } else if (id > 1 && p.state == 1 && !p.loading && what < 340) {
            std::vector<uint32_t> blocks;
            for (int k = 0; k < 10; ++k) blocks.push_back(g_world_flags[r() % g_world_flags.size()] / 1000);
            game_copy(p, old_copy, blocks, false);  // at most five seconds old
        } else if (id > 1 && p.state == 1 && !p.loading && what < 342) {
            game_copy(p, old_copy, {}, true);
        } else if (id > 1 && p.state == 1 && !p.loading && p.sync.may_leave() && what < 345) {
            p.state = 0;
            CHECK(p.own == own_before[id]);
            p.sync.end();
            p.in = p.loading = false;
            p.visited.clear();
            player(1).sync.left(id);
            for (auto it = g_mail.begin(); it != g_mail.end();) it = it->from == id || it->to == id ? g_mail.erase(it) : it + 1;
        }
        for (uint64_t g = 2; g <= 5; ++g) {
            if (player(g).loading && g_now > load_until[g]) {
                player(g).loading = false;
                player(g).sync.load_ended();
            }
        }
        step();
    }
    player(1).state = 0;
    settle();
    for (uint64_t g = 2; g <= 5; ++g) {
        Player& p = player(g);
        if (!p.in) continue;
        if (p.away()) {
            p.state = 1;
            p.sync.store_opened();
        }
        if (p.loading) {
            p.loading = false;
            p.sync.load_ended();
        }
        if (!p.state && p.sync.ready()) arrive(p);
    }
    settle();
    int players = 0, sent = 0, taken = 0, writers = 0;
    for (uint64_t g = 2; g <= 5; ++g) {
        Player& p = player(g);
        if (!p.in) continue;
        ++players;
        CHECK(differences(p) == 0);
        // Whoever it was, by a guest's word, was it by the host's too; and what that player's game did it with.
        for (uint32_t f : g_world_flags) {
            const flagsync::Writer w = p.sync.writer(f), hosts = player(1).sync.writer(f);
            if (w.by == By::Unknown) continue;
            CHECK(same(w, whole(part_of(f, w.who), f, w.who)));
            if (w.who != g) CHECK(same(w, hosts));
            writers += w.who != g;
        }
        CHECK(p.own == own_before[g]);
        CHECK(p.sync.may_leave());
        CHECK(p.refused == 0 && p.sync.counters().bad == 0 && p.sync.counters().untold == 0);
        sent += p.sync.counters().sent;
        taken += p.sync.counters().taken;
    }
    CHECK(writers > 100 && trips > 5 && player(1).refused == 0 && player(1).sync.counters().kept > 0);
    CHECK(player(1).sync.counters().contested == 0 && player(1).sync.counters().refused == 0);
    std::printf("storm %u: %d guests at the end, %d changes sent by them, %d taken; host: %s\n", seed, players, sent, taken,
                player(1).sync.state().c_str());
}

}  // namespace

int main(int argc, char** argv) {
    g_print = argc > 1 && std::strcmp(argv[1], "-v") == 0;
    table();
    apart();
    who_wrote();
    copy_size();
    both_at_once();
    in_one_frame();
    old_copies();
    in_a_load();
    before_the_tick();
    before_us();
    home();
    two_scripts();
    one_script();
    calls();
    moments();
    moments_and_a_rest();
    the_hosts_alone();
    host_away();
    guest_away();
    broken();
    for (unsigned seed = 1; seed <= 12; ++seed) storm(seed);
    std::printf(g_failed ? "%d check(s) FAILED\n" : "flagsync: all pass\n", g_failed);
    return g_failed ? 1 : 0;
}
