// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the voices (src/er/coop/talk.cpp and talklogic.h) with the hooks in: the game's talkers are rebuilt here as its
// code has them (EA2B10, E9CE20, E9D110, E9D2D0, E9D380, E9D7D0), with their fields where the game has them, and talk scripts that
// speak, wait and open menus. One game: first as the one whose player is spoken to, then as a friend's who stands by and gets the
// words of the first. Built by build_flag_test.bat.
#include "../../src/er/coop/flagtable.h"

#include "../../src/er/coop/talk.cpp"

#include <excpt.h>
#include "fakeflags.h"

#include <algorithm>
#include <functional>

using namespace coop;
using namespace fake;
using talklogic::Word;

namespace {
int g_failed = 0;
void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)

constexpr uint64_t kMate = 77, kOther = 88;
double g_now = 100;
bool g_loading = false, g_in_game = true;
session::Part g_part;
bool g_part_in = false;
struct Sent {
    double at;
    Word word;
};
std::vector<Sent> g_sent;
std::map<uint64_t, uintptr_t> g_mates;
}  // namespace

namespace core {
bool write(uintptr_t to, const void* from, size_t n) {
    std::memcpy(reinterpret_cast<void*>(to), from, n);
    return true;
}
}  // namespace core
namespace coop::session {
void add_part(const Part& part) {
    g_part = part;
    g_part_in = true;
}
bool send(uint64_t to, const void* data, uint32_t size) {
    CHECK(to == 0);
    CHECK(size == 29);
    const uint8_t* const d = static_cast<const uint8_t*>(data);
    CHECK(d[4] == 42);
    Sent s{g_now, {}};
    std::memcpy(&s.word, d + 5, sizeof(Word));
    g_sent.push_back(s);
    return true;
}
}  // namespace coop::session
namespace coop::game {
double now() { return g_now; }
bool loading() { return g_loading; }
bool in_game() { return g_in_game; }
uintptr_t player_of(uint64_t id) { return g_mates.count(id) ? g_mates[id] : 0; }
}  // namespace coop::game
namespace coop::team {
std::string name(uint64_t id) { return std::to_string(id); }
}  // namespace coop::team

namespace {

template <class T>
T& field(uintptr_t at, uintptr_t offset) {
    return *reinterpret_cast<T*>(at + offset);
}

// ---------------------------------------------------------------- the world
struct Chr {
    alignas(16) uint8_t body[0x600] = {};
    uint8_t modules[0x100] = {}, module[0x40] = {};
    float at[3] = {};
    bool dead = false, in_play = true;
    uintptr_t to_us() { return fake::at(body); }
};
std::vector<Chr*> g_chrs;
bool is_dead(uintptr_t chr) {
    for (Chr* c : g_chrs) if (c->to_us() == chr) return c->dead;
    return true;
}
bool in_play(uintptr_t chr) {
    for (Chr* c : g_chrs) if (c->to_us() == chr) return c->in_play;
    return false;
}
float* position(uintptr_t chr, float* to) {
    for (Chr* c : g_chrs) if (c->to_us() == chr) std::copy(c->at, c->at + 3, to);
    return to;
}
uintptr_t of_handle(uintptr_t, const uint64_t* handle) {
    for (Chr* c : g_chrs) if (field<uint64_t>(c->to_us(), 8) == *handle) return c->to_us();
    return 0;
}
uintptr_t g_vtable[0x600 / 8];
void make(Chr& c, uint32_t slot, float x) {
    field<uintptr_t>(c.to_us(), 0) = fake::at(g_vtable);
    field<uint64_t>(c.to_us(), 8) = 0x5000000000ull | slot;
    field<uintptr_t>(c.to_us(), 0x58) = fake::at(&c);
    field<uint64_t>(c.to_us(), 0x70) = 0x9000000000ull | slot;
    field<uintptr_t>(c.to_us(), 0x190) = fake::at(c.modules);
    field<uintptr_t>(fake::at(c.modules), 0x50) = fake::at(c.module);
    field<uintptr_t>(fake::at(c.module), 8) = c.to_us();
    field<uint64_t>(fake::at(c.module), 0x28) = ~0ull;
    c.at[0] = x;
    g_chrs.push_back(&c);
}
float metres(const Chr& a, const Chr& b) { return std::abs(a.at[0] - b.at[0]); }

alignas(16) uint8_t g_world[0x1E600], g_talks[0x9400], g_fe[0x100];
uintptr_t g_world_ptr = at(g_world), g_talks_ptr = at(g_talks), g_fe_ptr = at(g_fe);
uint32_t& speaker() { return field<uint32_t>(g_talks_ptr, 0x92D0); }
bool g_menu = false;
bool menu_open() { return g_menu; }
// The menu manager, its menus, the open dialog, and the classes: a talk's, the start menu, the map.
uintptr_t g_kinds[3], g_dialog = 0, g_menus[8], g_menu_man[32], g_menu_man_ptr = at(g_menu_man);
void open_menu(int kind) {
    g_menu = kind >= 0;
    if (kind >= 0) g_dialog = at(&g_kinds[kind]);
}
Chr g_me, g_mate, g_other;

// ---------------------------------------------------------------- the lines
struct Param {
    float seconds;
    int gesture;
};
std::map<int, Param> g_rows = {{500100, {2, -1}}, {500101, {2, 20017}}, {500102, {2, -1}}, {600100, {3, -1}}, {600101, {3, -1}},
                               {700100, {1, -1}}, {10001200, {2, -1}}};
struct ParamRow {
    uint8_t bytes[0x50];
};
std::map<int, ParamRow> g_table;
uint8_t g_our_body = 1;
void game_row(talk::Row* out, int row, uint8_t body) {
    const auto it = g_table.find(row);
    out->at = it == g_table.end() ? 0 : fake::at(it->second.bytes);
    out->id = static_cast<uint32_t>(row);
    out->version = 4;
    out->body = body;
}
talk::Row row_now(int row) {
    talk::Row r;
    call(&game_row, &r, row, g_our_body);
    return r;
}

struct Voice {
    uint32_t talk;
    int row;
    int body;
    double from, to;  // `to` 0: is said
};
std::vector<Voice> g_voices;
int speaking() {
    return static_cast<int>(std::count_if(g_voices.begin(), g_voices.end(), [](const Voice& v) { return v.to == 0; }));
}
int g_most = 0;  // voices at once
void quiet(uint32_t talk) {
    for (Voice& v : g_voices) if (v.talk == talk && v.to == 0) v.to = g_now;
}
struct Text {
    int text = -1;
    double at = -1;
    uint8_t body = 0, free = 0, caption = 0;
} g_text_up;
std::vector<int> g_texts;
bool g_subtitles = true;
double g_fades = 0.4;
void game_text(int text, uint8_t body, uint8_t free, uint8_t, uint8_t caption) {
    if (!g_subtitles) return;
    if (g_text_up.text != text || g_now - g_text_up.at > 0.1) g_texts.push_back(text);
    g_text_up = {text, g_now, body, free, caption};
}
uint64_t game_open(uintptr_t) { return g_now - g_text_up.at < g_fades; }

void game_stop(uintptr_t l) {
    const uint8_t free = field<uint8_t>(l, 0x2F);
    field<uint16_t>(l, 0x2F) = 0;
    field<uint8_t>(l, 0x2D) = 0;
    quiet(field<uint32_t>(l, 0));
    const uintptr_t chr = of_handle(0, &field<uint64_t>(l, 0x40));
    if (chr) field<uint64_t>(field<uintptr_t>(field<uintptr_t>(chr, 0x190), 0x50), 0x28) = ~0ull;
    field<int>(l, 0x34) = -1;
    field<uint64_t>(l, 4) = ~0ull;
    field<uint8_t>(l, 0x14) = 0;
    if (!free) field<float>(g_talks_ptr, 0x92F0) = 1.0f;
}
bool game_next(uintptr_t l) {
    const int row = field<int>(l, 4) + field<int>(l, 8) + 1;
    const talk::Row r = row_now(row);
    if (!r.at) {
        game_stop(l);
        return false;
    }
    ++field<int>(l, 8);
    quiet(field<uint32_t>(l, 0));
    g_voices.push_back({field<uint32_t>(l, 0), row, r.body, g_now, 0});
    g_most = std::max(g_most, speaking());
    field<int>(l, 0x34) = r.body ? row * 10 : row * 10 + 1;
    field<uint8_t>(l, 0x38) = r.body;
    field<float>(l, 0x58) = g_rows[row].seconds;
    field<float>(l, 0x54) = 0;
    return true;
}
void now_speaks(uintptr_t l) {
    field<uint64_t>(g_talks_ptr, 0x92D8) = field<uint64_t>(g_talks_ptr, 0x92D0);
    field<uint64_t>(g_talks_ptr, 0x92D0) = field<uint64_t>(l, 0x40);
    field<uint8_t>(g_talks_ptr, 0x92C8) = field<uint8_t>(l, 0x2F);
    field<int>(g_talks_ptr, 0x92E0) = field<int>(l, 4) + field<int>(l, 8);
}
void game_start(uintptr_t l, int row, int, int, uint8_t free, uint8_t caption) {
    if (!row_now(row).at) return;
    if (field<int>(l, 0x1C) == row) {
        field<int>(l, 4) = row;
        field<int>(l, 8) = field<int>(l, 0x20) - 1;
        field<int>(l, 0x18) = field<int>(l, 0x28);
        std::memset(reinterpret_cast<void*>(l + 0x1C), 0xFF, 0x10);
    } else {
        field<int>(l, 4) = row;
        field<int>(l, 8) = -1;
    }
    if (game_next(l)) {
        field<uint8_t>(l, 0x2F) = free;
        field<uint8_t>(l, 0x30) = caption;
        field<uint8_t>(l, 0x2D) = 1;
        now_speaks(l);
    }
    const uintptr_t chr = of_handle(0, &field<uint64_t>(l, 0x40));
    field<uint64_t>(field<uintptr_t>(field<uintptr_t>(chr, 0x190), 0x50), 0x28) = field<uint64_t>(g_me.to_us(), 8);
    field<uint8_t>(l, 0x2E) = 1;
}
int g_logged_lines = 0;  // in the game's play log
void game_turn(uintptr_t l, const float* seconds) {
    if (!field<uint8_t>(l, 0x2D)) return;
    float& at = field<float>(l, 0x54);
    at += *seconds;
    const bool pressed = !field<uint8_t>(l, 0x2F) && !field<uint8_t>(l, 0x2E) && field<uint8_t>(g_talks_ptr, 0x92C0);
    if (at >= field<float>(l, 0x58) || pressed) game_next(l);
    if (field<uint8_t>(l, 0x2E)) ++g_logged_lines;
    field<uint8_t>(l, 0x2E) = 0;
    if (field<int>(l, 0x34) != -1) {
        call(&game_text, field<int>(l, 0x34), field<uint8_t>(l, 0x38), field<uint8_t>(l, 0x2F), uint8_t{0}, field<uint8_t>(l, 0x30));
    }
    if (field<uint8_t>(l, 0x14)) {
        field<int>(l, 0x20) = field<int>(l, 8);
        field<int>(l, 0x1C) = field<int>(l, 4);
        field<int>(l, 0x28) = field<int>(l, 0x18);
        game_stop(l);
    }
}
void game_speaks(uintptr_t l) {
    if (field<uint8_t>(l, 0x2D)) now_speaks(l);
}
int game_gesture(uintptr_t module) {
    const uint64_t handle = field<uint64_t>(field<uintptr_t>(module, 8), 8);
    if (handle != field<uint64_t>(g_talks_ptr, 0x92D0)) return -1;
    const talk::Row r = row_now(field<int>(g_talks_ptr, 0x92E0));
    return r.at ? field<int>(r.at, 0x3C) : -1;
}
void game_gone(uintptr_t l) {
    if (speaker() == field<uint32_t>(l, 0x40)) field<uint64_t>(g_talks_ptr, 0x92D0) = ~0ull;
    quiet(field<uint32_t>(l, 0));
    std::memset(reinterpret_cast<void*>(l), 0xDD, 0xC0);
}

struct Person {
    Chr chr;
    alignas(16) uint8_t talker[0x60] = {}, line[0xC0] = {};
    std::function<void(uintptr_t)> script;
    bool here = true;
    uintptr_t l() { return fake::at(line); }
};
std::vector<Person*> g_people;
void make_person(Person& p, uint32_t talk, uint32_t slot, float x) {
    make(p.chr, slot, x);
    const uintptr_t l = p.l();
    field<uint32_t>(l, 0) = talk;
    field<uint64_t>(l, 4) = ~0ull;
    std::memset(p.line + 0x1C, 0xFF, 0x10);
    field<int>(l, 0x34) = -1;
    field<uint64_t>(l, 0x40) = field<uint64_t>(p.chr.to_us(), 8);
    field<uint8_t>(p.chr.to_us(), 0x6C) = 26;
    field<uintptr_t>(fake::at(p.talker), 0x28) = l;
    field<uint8_t>(fake::at(p.talker), 0x38) = 1;
    g_people.push_back(&p);
}
void game_talker(uintptr_t t, float seconds) {
    const uintptr_t l = field<uintptr_t>(t, 0x28);
    if (field<uint64_t>(g_talks_ptr, 0x92D0) == field<uint64_t>(l, 0x40)) {
        field<uint64_t>(g_talks_ptr, 0x92D8) = field<uint64_t>(g_talks_ptr, 0x92D0);
        field<uint64_t>(g_talks_ptr, 0x92D0) = ~0ull;
        field<uint8_t>(g_talks_ptr, 0x92C8) = 0;
        field<int>(g_talks_ptr, 0x92E0) = -1;
    }
    if (!field<uint8_t>(t, 0x38)) return;
    for (Person* p : g_people) {
        if (p->l() != l) continue;
        if (is_dead(p->chr.to_us()) || !in_play(p->chr.to_us()) || metres(p->chr, g_me) >= 17) return;
        call(&game_speaks, l);
        if (p->script) p->script(l);
        call(&game_turn, l, static_cast<const float*>(&seconds));
        field<uint8_t>(fake::at(p->chr.module), 0x18) = field<uint8_t>(l, 0x2D);
    }
}

// ---------------------------------------------------------------- the talk scripts' commands
void talk_to_player(uintptr_t l, int row, uint8_t free) {  // command 1
    if (free && speaker() != ~0u) return;
    if (!free) {
        for (Person* p : g_people) {
            if (!p->here || !field<uint8_t>(p->l(), 0x2D)) continue;
            field<int>(p->l(), 0x18) = 6;
            field<uint8_t>(p->l(), 0x14) = 1;
        }
        if (field<uint8_t>(l, 0x14)) field<uint8_t>(l, 0x14) = 0;
    }
    call(&game_start, l, row, -1, -1, free, uint8_t{0});
}
bool talk_ended() { return speaker() == ~0u && !(call(&game_open, g_fe_ptr) & 0xFF); }  // question 2
// The usual talk (t...x14): wait until nobody speaks, a line, wait for its end, the next.
struct Says {
    std::vector<int> rows;
    double pause = 0;  // between two lines
    size_t next = 0;
    bool waits = false;
    double ended = -1e9;
    void operator()(uintptr_t l) {
        if (waits && !talk_ended()) return;
        if (waits) ended = g_now;
        if (g_now - ended < pause) {
            waits = false;
            return;
        }
        waits = false;
        if (next == rows.size() || !talk_ended()) return;
        talk_to_player(l, rows[next++], 0);
        waits = true;
    }
};

Person g_kale, g_witch, g_grace;

void frame() {
    g_now += 1.0 / 60;
    talk::tick();
    for (Person* p : g_people) if (p->here) call(&game_talker, fake::at(p->talker), 1.0f / 60);
    field<uint8_t>(g_talks_ptr, 0x92C0) = 0;
}
void run(double seconds) {
    for (int i = static_cast<int>(seconds * 60 + 0.5); i > 0; --i) frame();
}
void hears(uint64_t who, Word w) {
    uint8_t m[29] = {};  // (the session has looked at the header)
    m[4] = 42;
    std::memcpy(m + 5, &w, sizeof(w));
    g_part.message(who, 42, m, sizeof(m));
}
Word word(Person& p, uint8_t kind, int line, int row) {
    Word w;
    w.kind = kind;
    w.body = 0;
    w.talk = field<uint32_t>(p.l(), 0);
    w.person = field<uint64_t>(p.chr.to_us(), 0x70);
    w.team = 26;
    w.line = line;
    w.row = row;
    return w;
}
bool says(Person& p, int row) {
    return std::any_of(g_voices.begin(), g_voices.end(),
                       [&](const Voice& v) { return v.to == 0 && v.talk == field<uint32_t>(p.l(), 0) && v.row == row; });
}
bool text_shown(int text) { return g_text_up.text == text && g_now - g_text_up.at < 0.02; }
void anew() {
    if (g_part.end) g_part.end();
    for (Person* p : g_people) {
        p->script = nullptr;
        p->here = true;
        p->chr.dead = false;
        p->chr.in_play = true;
        field<uint8_t>(p->chr.to_us(), 0x6C) = 26;
        field<uint8_t>(fake::at(p->talker), 0x38) = 1;
        if (field<uint8_t>(p->l(), 0x2D)) game_stop(p->l());
        std::memset(p->line + 0x1C, 0xFF, 0x10);  // nothing broken off
    }
    g_kale.chr.at[0] = 0, g_witch.chr.at[0] = 6, g_grace.chr.at[0] = 3;
    g_me.at[0] = 2, g_mate.at[0] = 1, g_other.at[0] = 5;
    g_mates = {{kMate, g_mate.to_us()}, {kOther, g_other.to_us()}};
    g_menu = g_loading = false;
    g_subtitles = true;
    g_fades = 0.4;
    field<uint8_t>(g_talks_ptr, 0x92C0) = 0;
    field<uint64_t>(g_talks_ptr, 0x92D0) = field<uint64_t>(g_talks_ptr, 0x92D8) = ~0ull;
    field<float>(g_talks_ptr, 0x92EC) = field<float>(g_talks_ptr, 0x92F0) = 0;
    run(3);
    g_part.begin(session::Role::Guest, 1);
    run(3);
    g_voices.clear(), g_texts.clear(), g_sent.clear();
    g_most = 0;
    g_logged_lines = 0;
}
std::string told() {
    std::string s;
    for (const Sent& x : g_sent) s += std::string(1, "pes"[x.word.kind]) + std::to_string(x.word.row) + " ";
    return s;
}

// ---------------------------------------------------------------- what is told
void test_told() {
    anew();
    g_kale.script = Says{{500100, 700100}};
    run(12);
    CHECK(told() == "s500100 p500101 p500102 e500102 s700100 e700100 ");
    CHECK(g_sent.size() == 6 && g_sent[0].word.talk == 226006000 && g_sent[0].word.person == 0x9000000064ull && g_sent[1].word.line == 500100 &&
          g_sent[0].word.body == 1 && g_sent[0].word.caption == 0 && g_sent[0].word.team == 26);
    CHECK(g_logged_lines == 2);

    // A page turned early, the last one too, is told at once.
    anew();
    g_kale.script = Says{{500100}};
    run(0.5);
    CHECK(told() == "s500100 ");
    field<uint8_t>(g_talks_ptr, 0x92C0) = 1;
    run(0.1);
    CHECK(told() == "s500100 p500101 ");
    field<uint8_t>(g_talks_ptr, 0x92C0) = 1;
    run(0.1);
    field<uint8_t>(g_talks_ptr, 0x92C0) = 1;
    run(0.1);
    CHECK(told() == "s500100 p500101 p500102 e500102 ");

    // Broken off, and gone on with from its page: the others hear it from there.
    anew();
    g_kale.script = Says{{500100}};
    run(2.5);
    field<uint8_t>(g_kale.l(), 0x14) = 1;
    run(1.5);
    CHECK(told() == "s500100 p500101 e500101 ");
    g_kale.script = Says{{500100}};
    run(0.5);
    CHECK(told() == "s500100 p500101 e500101 s500101 ");

    // Our player walks away: nobody says anything here any more. Back again, it is told from the next page on.
    anew();
    g_kale.script = Says{{500100}};
    run(1);
    g_me.at[0] = 40;
    run(1);
    CHECK(told() == "s500100 e500100 ");
    g_me.at[0] = 2;
    run(1.2);
    CHECK(told() == "s500100 e500100 p500101 ");
    // The map is put away.
    g_kale.here = false;
    uint8_t kept[0xC0];
    std::memcpy(kept, g_kale.line, sizeof(kept));
    call(&game_gone, g_kale.l());
    run(0.1);
    CHECK(told() == "s500100 e500100 p500101 e500101 ");
    std::memcpy(g_kale.line, kept, sizeof(kept));
    field<uint8_t>(g_kale.l(), 0x2D) = 0;

    // A grace, and who comes to it: their own.
    anew();
    g_grace.script = Says{{10001200}};
    run(1);
    CHECK(says(g_grace, 10001200) && g_sent.empty());
    CHECK(!talklogic::ones_own(226006000) && talklogic::ones_own(1000) && talklogic::ones_own(2000) && talklogic::ones_own(3000));

    // No session: nothing.
    anew();
    g_part.end();
    g_kale.script = Says{{500100}};
    run(1);
    CHECK(says(g_kale, 500100) && g_sent.empty());
}

// ---------------------------------------------------------------- what is heard
void test_heard() {
    anew();
    uint8_t before[0x1C], in[0x1C];
    std::memcpy(before, g_talks + 0x92C8, sizeof(before));
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    bool untouched = true;
    int gestures = 0;
    for (int i = 0; i < 60 * 5; ++i) {
        frame();
        std::memcpy(in, g_talks + 0x92C8, sizeof(in));
        untouched = untouched && std::memcmp(before, in, sizeof(in)) == 0 && field<float>(g_talks_ptr, 0x92F0) == 0;
        // Our own scripts hear nothing of it.
        CHECK(talk_ended());
        if (i == 30) {
            CHECK(says(g_kale, 500100) && text_shown(5001001));  // the words for the talker's body type, out of our own table
            CHECK(g_text_up.free == 1);
            CHECK(field<uint64_t>(at(g_kale.chr.module), 0x28) == field<uint64_t>(g_mate.to_us(), 8));  // they look at the talker
            CHECK(field<uint8_t>(at(g_kale.chr.module), 0x18) == 1);
            CHECK(call(&game_gesture, at(g_kale.chr.module)) == -1);
        }
        if (call(&game_gesture, at(g_kale.chr.module)) == 20017) ++gestures;
        CHECK(call(&game_gesture, at(g_witch.chr.module)) == -1);
        // (the button for a line's next page is our own player's)
        if (i == 60) field<uint8_t>(g_talks_ptr, 0x92C0) = 1;
    }
    CHECK(untouched);
    CHECK(gestures > 110 && gestures < 130);
    CHECK(says(g_kale, 500102) && g_voices.size() == 3 && g_voices[1].from - g_voices[0].from > 1.9);
    run(2);
    CHECK(!speaking() && g_voices.size() == 3 && field<uint8_t>(at(g_kale.chr.module), 0x18) == 0);
    CHECK(g_sent.empty() && g_logged_lines == 0);  // what is heard is not told on, and not in our player's log
    CHECK(call(&game_gesture, at(g_kale.chr.module)) == -1);

    // Farther from them than the game gives a person their turn, up to 30 m from the one who is spoken to.
    anew();
    g_me.at[0] = 30;
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(3);
    CHECK(says(g_kale, 500101) && text_shown(5001011) && field<uint8_t>(at(g_kale.chr.module), 0x18) == 1);
    g_me.at[0] = 31.5f;
    run(0.05);
    CHECK(!speaking() && !text_shown(5001011) && field<uint8_t>(at(g_kale.chr.module), 0x18) == 0);
    hears(kMate, word(g_kale, talklogic::kPage, 500100, 500102));
    run(1);
    CHECK(!speaking() && g_voices.size() == 2);
    // Back again: from the page that is said then.
    g_me.at[0] = 20;
    hears(kMate, word(g_kale, talklogic::kPage, 500100, 500102));
    run(0.1);
    CHECK(says(g_kale, 500102));
}

void silent(void (*change)(), int line) {
    anew();
    change();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(1);
    check(g_voices.empty() && g_texts.empty(), "silence, no text", line);
    CHECK(speaker() == ~0u);
}
#define SILENT(change) silent([] { change; }, __LINE__)
void test_not_the_person() {
    SILENT(g_kale.chr.dead = true);
    SILENT(g_kale.chr.in_play = false);
    SILENT(field<uint8_t>(at(g_kale.talker), 0x38) = 0);
    SILENT(g_kale.here = false);
    SILENT(field<uint8_t>(g_kale.chr.to_us(), 0x6C) = 27);  // has turned on the players here, not there
    SILENT(g_kale.chr.at[0] = -40);  // somewhere else than the teammate they speak to
    SILENT(g_mate.at[0] = 40);
    SILENT(g_mates.clear());  // no teammate here: in another world, or on the way
    SILENT(g_loading = true);
    SILENT(g_part.end());
    anew();
    Word w = word(g_kale, talklogic::kStart, 500100, 500100);
    w.person ^= 1;  // the same talk, another person: some have a dozen
    hears(kMate, w);
    run(1);
    CHECK(g_voices.empty());
    w = word(g_kale, talklogic::kStart, 900000, 900000);  // no such row here
    hears(kMate, w);
    run(1);
    CHECK(g_voices.empty() && g_texts.empty());
    w = word(g_grace, talklogic::kStart, 10001200, 10001200);
    hears(kMate, w);
    run(1);
    CHECK(g_voices.empty());
    // They die, or go, while they speak.
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    CHECK(speaking() == 1);
    g_kale.chr.dead = true;
    run(0.05);
    CHECK(!speaking() && !text_shown(5001001));
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    CHECK(speaking() == 1);
    field<uint8_t>(g_kale.chr.to_us(), 0x6C) = 27;
    run(0.05);
    CHECK(!speaking() && !text_shown(5001001));
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    g_kale.here = false;  // no turn any more
    run(0.6);
    CHECK(!speaking());
    // The map is put away under a line: nothing of it is touched again.
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    g_kale.here = false;
    uint8_t kept[0xC0], gone[0xC0];
    std::memcpy(kept, g_kale.line, sizeof(kept));
    call(&game_gone, g_kale.l());
    std::memcpy(gone, g_kale.line, sizeof(gone));
    hears(kMate, word(g_kale, talklogic::kEnd, 500100, 500100));
    run(1);
    CHECK(std::memcmp(gone, g_kale.line, sizeof(gone)) == 0);
    std::memcpy(g_kale.line, kept, sizeof(kept));
    field<uint8_t>(g_kale.l(), 0x2D) = 0;
}

// ---------------------------------------------------------------- our own talk goes first
void test_ours_first() {
    // Ours begins, with another person: theirs is silent in that moment, not a frame later.
    for (const bool same : {false, true}) {
        anew();
        hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
        run(1);
        CHECK(speaking() == 1);
        Person& ours = same ? g_kale : g_witch;
        ours.script = Says{{600100}};
        run(0.05);
        CHECK(says(ours, 600100) && speaking() == 1 && g_most == 1 && text_shown(6001000));
        CHECK(speaker() == field<uint32_t>(ours.l(), 0x40));
        CHECK(told() == "s600100 ");
        // Theirs goes on, in their game: not here, while ours has its lines and the moment between them.
        run(1);
        hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));
        run(1);
        CHECK(says(ours, 600100) && speaking() == 1);
        run(4.2);  // both pages said, the text still up
        CHECK(!speaking());
        hears(kMate, word(g_kale, talklogic::kPage, 500100, 500102));
        run(0.6);
        CHECK(!speaking());
        run(1);
        hears(kMate, word(g_kale, talklogic::kStart, 700100, 700100));
        run(0.1);
        CHECK(says(g_kale, 700100) && g_most == 1);
        CHECK(field<int>(g_witch.l(), 0x18) != 6);
    }
    // A line that leaves the player free (command 1 with a 1) begins only while nobody speaks: theirs does not count.
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(1);
    bool asked = false;
    g_witch.script = [&](uintptr_t l) {
        if (!asked) talk_to_player(l, 700100, 1);
        asked = true;
    };
    run(0.05);
    CHECK(says(g_witch, 700100) && speaking() == 1);
    // A menu, a list of choices, or the time a script holds our player.
    for (const bool menu : {true, false}) {
        anew();
        hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
        run(1);
        if (menu) open_menu(0);
        else field<float>(g_talks_ptr, 0x92EC) = 5.0f;
        run(0.05);
        CHECK(!speaking() && !text_shown(5001001));
        hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));
        run(1);
        CHECK(!speaking());
    }
    // The start menu and the map are no talk: the line goes on, and so does the next page. After one of them closes, the pointer to
    // its dialog stays behind: the list that opens later counts.
    for (const int kind : {1, 2}) {
        anew();
        hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
        run(1);
        open_menu(kind);
        run(0.05);
        CHECK(speaking() == 1 && text_shown(5001001));
        hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));
        run(1);
        CHECK(speaking() == 1);
        open_menu(-1);
        run(0.05);
        CHECK(speaking() == 1);
        open_menu(0);
        run(0.05);
        CHECK(!speaking());
    }
    // The text of ours is still up, and its script waits for it.
    anew();
    g_witch.script = Says{{700100, 600100}};
    run(1.2);
    CHECK(!speaking());
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.1);
    CHECK(!speaking());
    run(0.5);
    CHECK(says(g_witch, 600100) && g_most == 1);

    // Without subtitles there is no text to go by: who speaks to us, and the pause a script makes between two lines.
    anew();
    g_subtitles = false;
    g_witch.script = Says{{700100, 600100}, 0.6};
    run(0.5);
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.1);
    CHECK(says(g_witch, 700100) && speaking() == 1);
    run(0.7);
    CHECK(!speaking());
    hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));
    run(0.1);
    CHECK(!speaking());
    run(0.6);
    CHECK(says(g_witch, 600100) && g_most == 1);
    // A text of ours that stays up for longer.
    anew();
    g_fades = 3;
    g_witch.script = Says{{700100, 600100}};
    run(1 + 1.0 / 60 + 1.6);
    CHECK(!speaking() && !talk_ended());
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.1);
    CHECK(!speaking() && g_voices.size() == 1);

    // A line of ours was broken off at this row: theirs does not go on with it, and ours can still be gone on with.
    anew();
    g_kale.script = Says{{500100}};
    run(2.5);
    field<uint8_t>(g_kale.l(), 0x14) = 1;
    field<int>(g_kale.l(), 0x18) = 3;
    run(3);
    CHECK(field<int>(g_kale.l(), 0x1C) == 500100 && field<int>(g_kale.l(), 0x20) == 1);
    g_voices.clear();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    CHECK(says(g_kale, 500100));
    CHECK(field<int>(g_kale.l(), 0x1C) == 500100 && field<int>(g_kale.l(), 0x20) == 1);
    // ... and what our game asks of that person is not answered by theirs.
    const int why = field<int>(g_kale.l(), 0x18);
    field<uint8_t>(g_kale.l(), 0x14) = 1;
    field<int>(g_kale.l(), 0x18) = 6;
    run(0.05);
    CHECK(!speaking() && field<int>(g_kale.l(), 0x18) == why);
    CHECK(field<int>(g_kale.l(), 0x1C) == 500100 && field<int>(g_kale.l(), 0x20) == 1);
}

// ---------------------------------------------------------------- people who call out by themselves
void calls(Person& p, int row, uint8_t free) {
    p.script = [=, asked = false](uintptr_t l) mutable {
        if (!asked) talk_to_player(l, row, free);
        asked = true;
    };
}
void test_calls() {
    // A teammate came near first, we a second later: the call goes on, once, and is ours from there.
    for (const bool alone : {false, true}) {
        anew();
        hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
        run(1);
        calls(g_kale, 500100, 1);
        // (who has their turn later in the same frame finds somebody speaking, as after any line of ours)
        uint32_t found = 0;
        g_witch.script = [&](uintptr_t) { found = speaker(); };
        frame();
        CHECK(found == field<uint32_t>(g_kale.l(), 0x40));
        g_witch.script = nullptr;
        run(0.1);
        CHECK(g_voices.size() == 1 && says(g_kale, 500100) && told() == "s500100 ");
        CHECK(speaker() == field<uint32_t>(g_kale.l(), 0x40) && field<uint8_t>(g_talks_ptr, 0x92C8) == 1 &&
              field<int>(g_talks_ptr, 0x92E0) == 500100);
        CHECK(field<uint64_t>(at(g_kale.chr.module), 0x28) == field<uint64_t>(g_me.to_us(), 8));
        CHECK(g_logged_lines == 1);
        // It does not end with the teammate's, and nobody else's comes in.
        if (alone) g_part.left(kMate);
        else hears(kMate, word(g_kale, talklogic::kEnd, 500100, 500100));
        hears(kOther, word(g_witch, talklogic::kStart, 600100, 600100));
        run(7);
        CHECK(told() == "s500100 p500101 p500102 e500102 " && !speaking() && g_voices.size() == 3 && g_most == 1);
        CHECK(std::abs(g_voices[0].to - g_voices[0].from - 2) < 0.05 && speaker() == ~0u);
        CHECK(call(&game_gesture, at(g_kale.chr.module)) == -1);
    }
    // They are on its second page when we come: from there.
    anew();
    hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));
    run(1);
    calls(g_kale, 500100, 1);
    run(0.1);
    CHECK(g_voices.size() == 1 && says(g_kale, 500101) && told() == "s500101 ");
    // Another call, and the same words in a talk that holds our player: ours begins.
    for (const int row : {600100, 500100}) {
        anew();
        hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
        run(1);
        calls(g_kale, row, row == 600100);
        run(0.1);
        CHECK(g_voices.size() == 2 && says(g_kale, row) && speaking() == 1 && g_voices[1].from - g_voices[0].from > 0.9);
    }
    // One of ours that was broken off goes on from its own page.
    anew();
    calls(g_kale, 500100, 1);
    run(2.5);
    field<uint8_t>(g_kale.l(), 0x14) = 1;
    run(3);
    g_voices.clear();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(1);
    CHECK(says(g_kale, 500100));
    calls(g_kale, 500100, 1);
    run(0.1);
    CHECK(says(g_kale, 500101) && speaking() == 1);
}

// ---------------------------------------------------------------- one long frame
void test_stall() {
    for (const double stall : {0.3, 0.55, 3.0}) {
        // In the talker's game: the others are not told that it is over.
        anew();
        g_kale.script = Says{{500100}};
        run(0.3);
        g_now += stall;
        run(0.3);
        CHECK(says(g_kale, 500100) && told() == "s500100 ");
        run(8);
        CHECK(told() == "s500100 p500101 p500102 e500102 ");
        // In the listener's: it is said to its end.
        anew();
        hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
        run(0.3);
        g_now += stall;
        run(0.3);
        CHECK(says(g_kale, 500100) && g_voices.size() == 1);
        run(8);
        CHECK(g_voices.size() == 3 && !speaking());
    }
}

// A person who has no turn for some frames goes on after them.
void test_short_gap() {
    for (const bool ours : {false, true}) {
        anew();
        if (ours) g_kale.script = Says{{500100}};
        else hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
        run(0.5);
        g_kale.here = false;
        run(0.3);
        g_kale.here = true;
        run(0.5);
        CHECK(says(g_kale, 500100) && g_voices.size() == 1 && told() == (ours ? "s500100 " : ""));
    }
}

// ---------------------------------------------------------------- the log
void test_log() {
    const auto with = [](const std::vector<std::string>& lines, const char* what) {
        return static_cast<size_t>(std::count_if(lines.begin(), lines.end(), [&](const std::string& s) { return s.find(what) != std::string::npos; }));
    };
    // A long evening in one session: every line is in it.
    anew();
    std::vector<std::string> lines;
    g_lines = &lines;
    for (int i = 0; i < 80; ++i) {
        g_kale.script = Says{{500100}};
        run(8);
    }
    CHECK(g_sent.size() == 320 && with(lines, ": told") == 320 && with(lines, "not in this log") == 0);
    // A flood is cut in each minute, and the log says by how much.
    for (const bool end : {false, true}) {
        anew();
        run(61);  // (a new minute)
        lines.clear();
        g_sent.clear();
        for (int i = 0; i < 1200; ++i) {
            g_kale.script = Says{{700100}};
            field<uint8_t>(g_talks_ptr, 0x92C0) = 1;
            frame();
            frame();
        }
        g_kale.script = nullptr;
        if (end) g_part.end();
        else run(65);
        CHECK(g_sent.size() > 60 && with(lines, "not in this log") == 1);
        CHECK(with(lines, ": told") == 60 && with(lines, (" " + std::to_string(g_sent.size() - 60) + " more lines").c_str()) == 1);
    }
    g_lines = nullptr;
}

// ---------------------------------------------------------------- one teammate at a time
void test_two() {
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    hears(kOther, word(g_witch, talklogic::kStart, 600100, 600100));
    run(0.5);
    CHECK(says(g_kale, 500100) && speaking() == 1);
    // Both speak to the same one.
    hears(kOther, word(g_kale, talklogic::kStart, 700100, 700100));
    run(0.5);
    CHECK(says(g_kale, 500100) && speaking() == 1);
    // Between two lines of the first the other does not come in.
    hears(kMate, word(g_kale, talklogic::kEnd, 500100, 500100));
    run(1);
    CHECK(!speaking());
    hears(kOther, word(g_witch, talklogic::kPage, 600100, 600101));
    run(0.5);
    CHECK(!speaking());
    hears(kMate, word(g_kale, talklogic::kStart, 700100, 700100));
    run(0.5);
    CHECK(says(g_kale, 700100));
    // The first has been silent for a while.
    run(4);
    hears(kOther, word(g_witch, talklogic::kStart, 600100, 600100));
    run(0.5);
    CHECK(says(g_witch, 600100) && g_most == 1);
    // And one who has gone is waited for by nobody.
    g_other.at[0] = 60;
    run(0.1);
    CHECK(!speaking());
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.1);
    CHECK(says(g_kale, 500100));
    g_part.left(kMate);
    CHECK(!speaking());
}

// ---------------------------------------------------------------- it ends as theirs does
void test_ends() {
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));  // turned early
    run(0.05);
    CHECK(says(g_kale, 500101) && speaking() == 1 && g_most == 1 && text_shown(5001011));
    hears(kMate, word(g_kale, talklogic::kEnd, 500100, 500101));
    CHECK(!speaking());
    run(0.05);
    CHECK(!text_shown(5001011));
    // Our copy is there first: the page is not said twice.
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(2.2);
    CHECK(says(g_kale, 500101));
    hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));
    run(1);
    CHECK(g_voices.size() == 2 && says(g_kale, 500101));
    // The end of another line is not this one's; the next line to another person is, wherever that one is.
    hears(kMate, word(g_kale, talklogic::kEnd, 700100, 700100));
    CHECK(speaking() == 1);
    hears(kOther, word(g_kale, talklogic::kEnd, 500100, 500101));
    CHECK(speaking() == 1);
    g_witch.chr.at[0] = 500;
    hears(kMate, word(g_witch, talklogic::kStart, 600100, 600100));
    run(0.5);
    CHECK(!speaking());
    // A travel of ours, the end of the session.
    anew();
    hears(kMate, word(g_kale, talklogic::kStart, 500100, 500100));
    run(0.5);
    g_part.before_trip();
    CHECK(!speaking());
    hears(kMate, word(g_kale, talklogic::kPage, 500100, 500101));
    run(0.5);
    CHECK(speaking() == 1);
    g_part.end();
    CHECK(!speaking());
    // Words that make no sense.
    anew();
    Word w = word(g_kale, 3, 500100, 500100);
    hears(kMate, w);
    w = word(g_kale, talklogic::kStart, 600100, 500101);
    hears(kMate, w);
    w = word(g_kale, talklogic::kStart, 500100, 500100);
    w.person = 0;
    hears(kMate, w);
    uint8_t shorter[29] = {};
    w = word(g_kale, talklogic::kStart, 500100, 500100);
    std::memcpy(shorter + 5, &w, sizeof(w));
    g_part.message(kMate, 42, shorter, sizeof(shorter) - 1);
    run(1);
    CHECK(g_voices.empty());
}

// A whole talk in one game, with pages turned early, then in a friend's game, 0.1 s later.
void test_whole() {
    anew();
    g_kale.script = Says{{500100, 600100, 700100}};
    const double began = g_now;
    for (int i = 0; i < 60 * 14; ++i) {
        if (i == 200 || i == 400) field<uint8_t>(g_talks_ptr, 0x92C0) = 1;
        frame();
    }
    const std::vector<Voice> voices = g_voices;
    const std::vector<Sent> sent = g_sent;
    CHECK(voices.size() == 6 && speaking() == 0);
    anew();
    const double begins = g_now;
    size_t next = 0;
    for (int i = 0; i < 60 * 14; ++i) {
        while (next < sent.size() && sent[next].at - began + 0.1 <= g_now - begins) hears(kMate, sent[next++].word);
        frame();
    }
    CHECK(next == sent.size() && g_voices.size() == voices.size() && g_sent.empty() && g_most == 1);
    for (size_t i = 0; i < std::min(voices.size(), g_voices.size()); ++i) {
        CHECK(g_voices[i].row == voices[i].row);
        CHECK(std::abs((g_voices[i].from - begins) - (voices[i].from - began) - 0.1) < 0.06);
        CHECK(std::abs((g_voices[i].to - begins) - (voices[i].to - began) - 0.1) < 0.06);
    }
}

void test_part() {
    // An invader takes no part: the session tells a part of none, and an invader's game nothing (sessionpart.h).
    CHECK(!g_part.invaders && g_part.first == 42 && g_part.last == 42);
    // One hook that does not go in: the game is as it was, and nothing is told or heard.
    static const char* const kSites[] = {"kTalkRow", "kLineText", "kTalkTextOpen", "kLineSpeaks", "kLineGone", "kLineTurn", "kLineStart",
                                         "kTalkGesture", "kTalkerTurn"};
    for (const char* const name : kSites) {
        g_hooks.clear();
        g_part_in = false;
        g_no_hook = name;
        const int errors = g_errors;
        CHECK(!talk::install() && !g_part_in && g_errors == errors + 1 && g_last_error_line.find(name) != std::string::npos);
    }
    g_no_hook = "";
}

void world() {
    g_vtable[0x508 / 8] = at(&is_dead);
    for (const auto& [row, p] : g_rows) {
        ParamRow& r = g_table[row];
        std::memset(r.bytes, 0, sizeof(r.bytes));
        std::memcpy(r.bytes + 0x3C, &p.gesture, 4);
    }
    make(g_me, 1, 0);
    make(g_mate, 2, 0);
    make(g_other, 3, 0);
    field<uintptr_t>(g_world_ptr, 0x1E508) = g_me.to_us();
    make_person(g_kale, 226006000, 100, 0);
    make_person(g_witch, 310006000, 101, 0);
    make_person(g_grace, 1000, 102, 0);
    addr::kWorldChrMan = site(&g_world_ptr);
    addr::kCSWorldTalkMan = site(&g_talks_ptr);
    addr::kCSFeMan = site(&g_fe_ptr);
    addr::kChrOfHandle = site(&of_handle);
    addr::kChrPosition = site(&position);
    addr::kChrInPlay = site(&in_play);
    addr::kTalkMenuOpen = site(&menu_open);
    g_menu_man[0x80 / 8] = at(g_menus);
    g_menus[0x10 / 8] = at(&g_dialog);
    addr::kCSMenuMan = site(&g_menu_man_ptr);
    addr::kPauseMenuVtable = site(&g_kinds[1]);
    addr::kMapMenuVtable = site(&g_kinds[2]);
    addr::kLineStop = site(&game_stop);
    addr::kTalkRow = site(&game_row, "kTalkRow");
    addr::kLineText = site(&game_text, "kLineText");
    addr::kTalkTextOpen = site(&game_open, "kTalkTextOpen");
    addr::kLineSpeaks = site(&game_speaks, "kLineSpeaks");
    addr::kLineGone = site(&game_gone, "kLineGone");
    addr::kLineTurn = site(&game_turn, "kLineTurn");
    addr::kLineStart = site(&game_start, "kLineStart");
    addr::kTalkGesture = site(&game_gesture, "kTalkGesture");
    addr::kTalkerTurn = site(&game_talker, "kTalkerTurn");
}

}  // namespace

int main() {
    world();
    CHECK(talk::install() && g_part_in);
    test_told();
    test_heard();
    test_not_the_person();
    test_ours_first();
    test_calls();
    test_stall();
    test_short_gap();
    test_two();
    test_ends();
    test_whole();
    test_log();
    anew();
    CHECK(g_errors == 0);
    test_part();
    std::printf(g_failed ? "%d FAILED\n" : "the voices: all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
