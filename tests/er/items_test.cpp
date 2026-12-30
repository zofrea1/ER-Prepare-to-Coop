// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the Elden Ring edition's own items (src/er/coop/itemrows.h, itempics.h, itemuse.h): the bytes of their rows,
// that a row can do no harm, their numbers, texts and pictures, when they can be used, that one use does one thing once,
// and what a site of grace gives; and whose colour and title the co-op changes (look.h). `items_test.exe rows` prints the
// rows instead, one line each, to be held against the
// game's paramdef and its own rows (er-port/ui-research/rowcheck.py; no data of the game's is in this repository).
// build_er_items_test.bat runs it.
#include "coop/itempics.h"
#include "coop/itemrows.h"
#include "coop/itemuse.h"
#include "coop/look.h"
#include "coop/nameplate.h"
#include "coop/people.h"
#include "coop/tome.h"
#include "spirit_texts.h"

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <set>
#include <vector>

using namespace coop;
using namespace coop::itemrows;

namespace {

int g_checks = 0, g_failed = 0;
void check(bool ok, const char* what, int line, int id) {
    ++g_checks;
    if (ok) return;
    if (++g_failed <= 20) std::printf("FAILED line %d, item %d: %s\n", line, id, what);
}
#define CHECK(x) check((x), #x, __LINE__, id)

int32_t i32(const uint8_t* r, size_t at) {
    int32_t v;
    std::memcpy(&v, r + at, 4);
    return v;
}
int16_t i16(const uint8_t* r, size_t at) {
    int16_t v;
    std::memcpy(&v, r + at, 2);
    return v;
}
bool bit(const uint8_t* r, size_t at, int n) { return (r[at] >> n & 1) != 0; }

void rows() {
    std::set<int32_t> ids, sorts, icons;
    for (const Def& d : kDefs) {
        const int id = d.id;
        uint8_t r[kRowSize], off[kRowSize];
        std::memset(r, 0xCC, sizeof(r));
        build(d, true, r);
        build(d, false, off);

        // The save keeps an item as its number in 24 bits; bit 23 would make it something else.
        CHECK(id >= 389000 && id <= 389011 && id < 0x800000);
        CHECK(ids.insert(id).second && sorts.insert(d.sort).second);
        CHECK(icons.insert(d.icon).second == (id != items::kBloody));  // (the Blossom has the Bloody Mary's picture)
        CHECK(index_of(id) == static_cast<int>(&d - kDefs));

        CHECK(i32(r, 0x04) == -1);       // no effect of the game's
        CHECK(i32(r, 0xA4) == 0);        // no event flag when it is got
        CHECK(i32(r, 0x14) == -1);       // not sold
        CHECK(i32(r, 0x28) == -1 && r[0x43] == 0);  // no question, no menu
        CHECK(r[0x3E] == 0);             // a tool, never a key item
        CHECK(!bit(r, 0x48, 5));         // not disable_offline: the game would ask GameMan+BC8
        CHECK(bit(r, 0x48, 7) == (d.most > 1));  // the mark that shows a number on the tile: only on what counts, which nobody can use
        CHECK(d.most == 1 || !d.given);
        CHECK(!bit(r, 0x49, 3) && !bit(r, 0x49, 4) && !bit(r, 0x6F, 0));  // kept: not used up, not
                                                                                             // thrown away, stored or dropped
        CHECK(bit(r, 0x48, 6));          // goes on the quick bar
        CHECK(!bit(r, 0x6F, 7) && bit(r, 0x6F, 6));  // on Torrent
        CHECK(bit(r, 0x6C, 3) && !bit(r, 0x6C, 2) && !bit(r, 0x6C, 6));
        CHECK(bit(r, 0x4A, 3) && bit(r, 0x73, 0));
        CHECK(i32(r, 0x20) > 300 && i32(r, 0x20) < 500 && r[0x72] == 10 && r[0x78] == 3);  // behind the flasks, at the top
        CHECK(i16(r, 0x30) >= 9900 && i16(r, 0x30) <= 9911);
        CHECK(i16(r, 0x3A) == d.most && (d.most == 1) == bit(r, 0x49, 2));
        CHECK(!d.given || d.most == 1);
        CHECK(r[0x42] == d.anim);

        // Usable by every kind of character and with others here, or by none; nothing else differs.
        CHECK((r[0x48] & 0x1F) == 0x1F && (off[0x48] & 0x1F) == 0);
        off[0x48] |= 0x1F;
        CHECK(std::memcmp(r, off, sizeof(r)) == 0);

        for (const wchar_t* s : {d.name, d.info, d.caption}) {
            CHECK(s && *s && !std::wcspbrk(s, L"<>&"));  // the game's text fields read HTML
        }
        CHECK(std::wcslen(d.name) < 24 && std::wcslen(d.info) < 48 && !std::wcschr(d.info, L'\n'));
    }
    for (const int id : {0, -1, 100, 388999, 389005, 389006, 389008, 389012}) CHECK(index_of(id) < 0);
    int given = 0;
    for (const Def& d : kDefs) given += d.given;
    const int id = 0;
    CHECK(given == 7);
}

void notes() {
    int n = 0;
    for (uint32_t u = 0; u < 1000; ++u) {
        const int id = static_cast<int>(u);
        if (!note_for(u)) continue;
        ++n;
        CHECK(u < 256 && index_of(id) < 0);  // text.cpp keeps 256 of them, and the two below
        // (the Taunter's Tongue is the host's taunt here)
        CHECK(std::wcsncmp(note_for(u), is_tongue(id) ? L"In Prepare to Co-op the host" : L"Not used in Prepare to Co-op", 28) == 0);
    }
    int id = 0;
    CHECK(n == 27);
    for (id = 103; id <= 181; id += id == 103 ? 12 : 66) CHECK(!note_for(static_cast<uint32_t>(id)));  // 103, 115, 181 work
    for (uint32_t u = 1000; u < 10000; ++u) CHECK((note_for(u) != nullptr) == (u == 2160 || u == 2190));
}

// src/er/item_icons.bin, read as the DLL and then the game read it: each item has a texture file with its two names, both
// textures BC7 with one level, of the sizes the menus have.
uint32_t u32(const std::vector<uint8_t>& f, size_t at) {
    uint32_t v = 0;
    if (at + 4 <= f.size()) std::memcpy(&v, f.data() + at, 4);
    return v;
}
void pictures() {
    int id = 0;
    std::vector<uint8_t> all;
    FILE* in = nullptr;
    if (fopen_s(&in, "src/er/item_icons.bin", "rb") == 0 && in) {
        std::vector<uint8_t> part(1 << 20);
        for (size_t n; (n = std::fread(part.data(), 1, part.size(), in)) > 0;) all.insert(all.end(), part.begin(), part.begin() + n);
        std::fclose(in);
    }
    const int n = itempics::pictures(all.data(), all.size());
    CHECK(n == kCount - 1);
    std::set<uint32_t> numbers;
    for (int i = 0; i < n; ++i) {
        const itempics::Picture p = itempics::picture(all.data(), i);
        id = static_cast<int>(p.number);
        CHECK(numbers.insert(p.number).second);
        const std::vector<uint8_t> f(all.begin() + p.at, all.begin() + p.at + p.size);
        CHECK(u32(f, 8) == 2 && f[12] == 0 && f[14] == 1);  // for the PC, names in UTF-16
        size_t end = 0;
        for (int k = 0; k < 2; ++k) {
            const size_t e = 16 + 20 * static_cast<size_t>(k), at = u32(f, e), size = u32(f, e + 4), name = u32(f, e + 12);
            wchar_t want[32], has[32] = {};
            swprintf_s(want, k ? L"MENU_Knowledge_%05u" : L"MENU_ItemIcon_%05u", p.number);
            for (size_t c = 0; c < 31 && name + 2 * c + 2 <= f.size(); ++c) {
                std::memcpy(&has[c], f.data() + name + 2 * c, 2);
                if (!has[c]) break;
            }
            CHECK(std::wcscmp(want, has) == 0);
            const uint32_t side = k ? 512 : 160;
            CHECK(at + size <= f.size() && size == 148 + side * side);
            CHECK(u32(f, at) == 0x20534444 && u32(f, at + 12) == side && u32(f, at + 16) == side && u32(f, at + 28) == 1);
            CHECK(u32(f, at + 84) == 0x30315844 && u32(f, at + 128) == 98);
            end = at + size;
        }
        CHECK(end == f.size());
    }
    for (const Def& d : kDefs) {
        id = d.id;
        CHECK(numbers.count(d.icon) == 1);
    }
    // What is damaged is not given to the game at all.
    id = 0;
    CHECK(itempics::pictures(nullptr, 0) == 0 && itempics::pictures(all.data(), 11) == 0);
    CHECK(itempics::pictures(all.data(), all.size() - 1) == 0);
    std::vector<uint8_t> bad(all);
    bad[4] = 2;
    CHECK(itempics::pictures(bad.data(), bad.size()) == 0);
}

// The Taunter's Tongue: the game's row without what would keep it from us.
void tongue() {
    const int id = 108;
    uint8_t games[itemrows::kRowSize], r[itemrows::kRowSize];
    for (size_t i = 0; i < sizeof(games); ++i) games[i] = static_cast<uint8_t>(i * 7 + 3);
    games[0x48] = 0x33;  // as in 2.7.2.0: disable_offline
    itemrows::tongue(games, r);
    int32_t effect = 0;
    std::memcpy(&effect, r + 4, 4);
    CHECK(effect == -1 && r[0x43] == 0 && r[0x48] == 0x1F);
    int others = 0;
    for (size_t i = 0; i < sizeof(r); ++i) others += r[i] != games[i] && !(i >= 4 && i < 8) && i != 0x43 && i != 0x48;
    CHECK(others == 0);
    CHECK(itemrows::is_tongue(108) && itemrows::is_tongue(178) && !itemrows::is_tongue(101) && itemrows::index_of(108) < 0);
}

// Who may harm whom, by the Ominous Tome.
void tome_rules() {
    using namespace tome;
    const int id = 389004;
    const Ally host{true, false}, guest{false, false}, up{false, true}, host_up{true, true};
    Law l;
    CHECK(!l.any() && between(l, host, guest) == Between::Friends && between(l, up, host_up) == Between::Friends);
    l.rule = next(l.rule);
    CHECK(l.any() && between(l, host, guest) == Between::Harm && between(l, guest, guest) == Between::Harm);
    l.rule = next(l.rule);
    CHECK(between(l, host, guest) == Between::Foes && between(l, guest, host) == Between::Foes && between(l, guest, up) == Between::Friends);
    l.rule = next(l.rule);
    CHECK(between(l, host, guest) == Between::Foes && between(l, guest, guest) == Between::Foes);
    l.rule = next(l.rule);
    CHECK(l.rule == Rule::Peace);
    l.free = true;
    CHECK(!l.any());
    l.hand = true;
    CHECK(l.any() && between(l, up, host_up) == Between::Foes && between(l, up, guest) == Between::Friends && between(l, host, guest) == Between::Friends);
    l.rule = Rule::All;  // (free play has no pages)
    CHECK(between(l, up, guest) == Between::Friends);
}

// Which item can be used when.
void rules() {
    using items::Id;
    for (int bits = 0; bits < 32; ++bits) {
        const itemuse::Now now{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 16) != 0, (bits & 8) != 0};
        int id = bits;
        CHECK(itemuse::usable(Id::kHost, now) == !now.active && itemuse::usable(Id::kJoin, now) == !now.active);
        CHECK(itemuse::usable(Id::kLeave, now) == now.active);
        CHECK(itemuse::usable(Id::kKnell, now) == now.knell && itemuse::usable(Id::kVigil, now) == now.sign);
        CHECK(itemuse::usable(Id::kTome, now) == now.tome);
        CHECK(itemuse::usable(Id::kInvade, now) == (!now.active || now.hunt));
        CHECK(!itemuse::usable(Id::kBlossom, now) && !itemuse::usable(Id::kBloody, now));
        CHECK(!itemuse::usable(103, now) && !itemuse::usable(0, now));
        itemuse::Uses uses;
        for (const Def& d : kDefs) CHECK(!uses.can(index_of(d.id)));  // before the first tick: none
        uses.feed(now);
        for (const Def& d : kDefs) {
            id = d.id;
            CHECK(uses.can(index_of(d.id)) == itemuse::usable(d.id, now));
        }
    }
}

// A game in small: the player presses, the game asks and plays the animation, its event comes (for `lasts` frames), and each
// frame ends with our tick. The co-op's session begins with the request, or not (no Steam, no password).
struct Play {
    itemuse::Uses uses;
    bool active = false, accepts = true, hunt = false;
    int acts = 0, ended = 0, refused = 0;
    int item = -1, frame = 0;
    static constexpr int kEvent = 30, kEnd = 60;

    itemuse::Now now() const { return {active, false, false, false, hunt}; }
    void tick() {
        const int used = uses.take();
        if (used >= 0 && itemuse::usable(kDefs[used].id, now())) {
            ++acts;
            if (accepts) active = kDefs[used].id != items::kLeave;
        }
        uses.feed(now());
    }
    void press(int id) {
        if (item >= 0) return;  // an animation runs
        if (uses.can(index_of(id))) {
            item = index_of(id);
            frame = 0;
        } else {
            ++refused;
        }
    }
    void step(int lasts) {
        if (item >= 0) {
            const int at = frame++ - kEvent;
            if (at >= 0 && at < lasts && (at > 0 || uses.can(item))) ended += uses.event(item, at == 0);
            if (frame > kEnd) item = -1;
        }
        tick();
    }
};
void uses() {
    int id = 0;
    for (int lasts : {1, 2, 20}) {
        id = lasts;
        Play p;
        p.tick();
        // One press: one session, one end of the use, however long the event lasts.
        p.press(items::kHost);
        for (int i = 0; i < 100; ++i) p.step(lasts);
        CHECK(p.acts == 1 && p.ended == 1 && p.active);
        // Pressed again in every frame while the request runs: nothing.
        for (int i = 0; i < 200; ++i) {
            p.press(items::kHost);
            p.press(items::kJoin);
            p.step(lasts);
        }
        CHECK(p.acts == 1 && p.ended == 1 && p.refused == 400);
        // The crystal ends it, once.
        for (int i = 0; i < 200; ++i) {
            p.press(items::kLeave);
            p.step(lasts);
        }
        CHECK(p.acts == 2 && p.ended == 2 && !p.active);
    }
    // The page opens a world while the bell is being rung: the bell does nothing more, and the game is not told of a use.
    {
        Play p;
        p.tick();
        p.press(items::kHost);
        for (int i = 0; i < 100; ++i) {
            if (i == 10) p.active = true;
            p.step(1);
        }
        CHECK(p.acts == 0 && p.ended == 0);
    }
    // ... and in the very frame of the use: the use is ended, and the request is not made twice.
    {
        Play p;
        p.tick();
        CHECK(p.uses.event(index_of(items::kHost), true));
        p.active = true;
        p.tick();
        CHECK(p.acts == 0 && p.uses.take() == -1);
    }
    // Two events before a tick: the first one counts.
    {
        Play p;
        p.tick();
        CHECK(p.uses.event(index_of(items::kJoin), true) && p.uses.event(index_of(items::kHost), true));
        CHECK(p.uses.take() == index_of(items::kJoin) && p.uses.take() == -1);
    }
    // The co-op cannot begin (it says why): one use, one try, also with an event that lasts; and the next use is another.
    {
        Play p;
        p.accepts = false;
        p.tick();
        p.press(items::kJoin);
        for (int i = 0; i < 100; ++i) p.step(20);
        CHECK(p.acts == 1 && p.ended == 1);
        p.press(items::kJoin);
        for (int i = 0; i < 100; ++i) p.step(20);
        CHECK(p.acts == 2 && p.ended == 2);
    }
    // The Orb: from the own world once; in the invaded one only while another player can be hunted, once for each press.
    {
        Play p;
        p.tick();
        p.press(items::kInvade);
        for (int i = 0; i < 100; ++i) p.step(20);
        CHECK(p.acts == 1 && p.ended == 1 && p.active);
        p.press(items::kInvade);
        CHECK(p.refused == 1);
        p.hunt = true;
        p.tick();
        p.press(items::kInvade);
        for (int i = 0; i < 100; ++i) p.step(20);
        CHECK(p.acts == 2 && p.ended == 2 && p.active);
    }
    // The two that do nothing yet, and the Knell and the Soapstone while the answer is no: never.
    {
        Play p;
        p.tick();
        for (int x : {items::kBlossom, items::kBloody, items::kKnell, items::kVigil, items::kLeave}) {
            CHECK(!p.uses.event(index_of(x), true));
        }
        CHECK(p.uses.take() == -1);
    }
}

// What a site of grace gives, and when.
void giving() {
    int id = 0, n = 0;
    for (const Def& d : kDefs) {
        id = d.id;
        const bool now = d.id == items::kHost || d.id == items::kJoin || d.id == items::kLeave || d.id == items::kInvade ||
                         d.id == items::kKnell || d.id == items::kVigil || d.id == items::kTome;
        CHECK(itemuse::gives(d, true, 0, 0) == now);
        CHECK(!itemuse::gives(d, true, 1, 0) && !itemuse::gives(d, true, 0, 1) && !itemuse::gives(d, false, 0, 0));
        n += now;
        CHECK(!itemuse::left_over(d.id, false));  // never one of ours, row or not
    }
    CHECK(n == 7);
    // What it takes out: the numbers of another co-op mod, and those only while the game has no row for them.
    for (id = 8380000; id <= 8380099; ++id) CHECK(itemuse::left_over(id, false) && !itemuse::left_over(id, true));
    for (int32_t other : {-1, 0, 103, 8379999, 8380100}) CHECK(!itemuse::left_over(id = other, false));
    itemuse::Giving g;
    id = 1;
    CHECK(!g.now(false, true, false) && !g.now(false, false, false));
    // However long one sits, and whatever the world does meanwhile: nothing. On the feet again: once.
    for (int i = 0; i < 100; ++i) CHECK(!g.now(true, i % 7 != 0, false));
    CHECK(g.now(false, true, false));
    for (int i = 0; i < 100; ++i) CHECK(!g.now(false, i % 7 != 0, false));
    // Down and up again: once more. Up before the world is back, or away by a load from the grace's map: when that is over.
    CHECK(!g.now(true, true, false) && g.now(false, true, false) && !g.now(false, true, false));
    CHECK(!g.now(true, true, false) && !g.now(false, false, false) && !g.now(false, false, false) && g.now(false, true, false));
    // To the title from there: the next character has not rested.
    CHECK(!g.now(true, true, false) && !g.now(true, true, true) && !g.now(false, false, true) && !g.now(false, true, false));

    // The game's boxes: each new item's stays until the player closes it, and the screen shows them but under the grace's menu,
    // which comes a second after one sits down. The player closes one a second. Each run of frames with boxes on the screen
    // is one appearance.
    id = 2;
    int waiting = 0, appeared = 0, given = 0;
    bool on_screen = false;
    itemuse::Giving again;
    for (int frame = 0; frame < 60 * 30; ++frame) {
        const bool seated = frame >= 60 && frame < 60 * 10, menu = frame >= 60 * 2 && frame < 60 * 10;
        if (again.now(seated, !(seated && frame < 80), false)) waiting += 5, given += 5;
        const bool shown = waiting > 0 && !menu;
        appeared += shown && !on_screen;
        on_screen = shown;
        if (shown && !seated && frame % 60 == 0) --waiting;
    }
    CHECK(given == 5 && waiting == 0 && appeared == 1);
}

// Whose look changes: the co-operators', in every covenant, and nobody else's.
void looks() {
    for (int type = 0; type <= 0x17; ++type) {
        for (int covenant = 0; covenant <= 9; ++covenant) {
            const int id = covenant * 10000 + type;
            CHECK(look::cooperator_row(id) == (type == 1));
        }
        const int id = type;
        CHECK(look::no_title(type) == (type <= 1));  // an invader, a duelist, a hunter keep theirs
    }
    const int id = 0;
    CHECK(!look::cooperator_row(-1) && !look::no_title(-1));
    CHECK(!look::cooperator_row(1000001) && !look::cooperator_row(1000000001));  // a password's sign, a pretended invasion
}

// Whose side a player's character is on: a co-op guest's is the host's, and nobody else's changes.
void sides() {
    const int id = 0;
    for (int type = -1; type <= 0x17; ++type) {
        for (int team = 0; team < 79; ++team) {
            const uint8_t t = static_cast<uint8_t>(team);
            CHECK(people::team_for(type, t, false) == (type == 1 && team == 2 ? 1 : team));
            CHECK(people::team_for(type, t, true) == team);  // in the world of one of the story's people: the game's
        }
    }
}

// What stands beside a player's name, and how far behind its packets a character is drawn.
void names() {
    constexpr int id = 0;
    const auto is = [](int id, bool level, bool deaths, bool ping, bool lerp) {
        const nameplate::Parts p = nameplate::parts_of(id);
        CHECK(p.level == level && p.deaths == deaths && p.ping == ping && p.lerp == lerp);
    };
    is(0, false, false, false, false);
    is(1, false, false, true, false);
    is(2, true, false, false, false);
    is(3, false, true, false, false);
    is(4, true, false, true, false);
    is(5, true, false, true, true);
    // One set of name and bar over a head.
    CHECK(!nameplate::tag_stands(true, true, true));   // a foe who is locked on: the game's bar alone
    CHECK(nameplate::tag_stands(true, true, false));   // no longer: the tag again
    CHECK(nameplate::tag_stands(true, false, true));   // a friend keeps the tag
    CHECK(!nameplate::tag_stands(false, false, false));  // and where the game has none, there is none

    // As the game counts: at a frame with a new packet from 0, then the frame's time on top.
    struct Walk {
        nameplate::Behind b;
        uint32_t packet = 0;
        float since = 0;
        void run(int frames, int every, float frame, uintptr_t walker, float share, bool numbered) {
            for (int i = 0; i < frames; ++i) {
                if (i % every == 0) {
                    since = 0;
                    if (numbered) ++packet;
                }
                since += frame;
                b.frame(walker, packet, since, share);
            }
        }
    };
    const float f = 1.0f / 60;
    Walk w;
    CHECK(w.b.ms() == -1);
    w.run(1, 4, f, 0x1000, 1.05f, true);
    CHECK(w.b.ms() == -1);  // the time before the first packet is none
    w.run(120, 4, f, 0x1000, 1.05f, true);
    CHECK(w.b.ms() == 70);  // 4 frames at 60 a second, and 5%
    w.run(400, 1, f, 0x1000, 1.05f, true);
    CHECK(w.b.ms() == 18);  // a packet in every frame: only its number tells
    w.run(12, 100, 0.25f, 0x1000, 1.05f, true);
    CHECK(w.b.ms() == -1);  // none for 3 s
    w.run(1, 4, f, 0x2000, 1.1f, false);
    CHECK(w.b.ms() == -1);  // on the horse: another one's packets, without a number
    w.run(120, 4, f, 0x2000, 1.1f, false);
    CHECK(w.b.ms() == 73);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "spirits") == 0) return spirit_texts::show(argv[2]);
    if (argc > 1 && std::strcmp(argv[1], "rows") == 0) {
        for (const Def& d : kDefs) {
            uint8_t r[kRowSize];
            build(d, true, r);
            std::printf("%d ", d.id);
            for (const uint8_t b : r) std::printf("%02X", b);
            std::printf("\n");
        }
        return 0;
    }
    rows();
    notes();
    pictures();
    rules();
    tongue();
    tome_rules();
    uses();
    giving();
    looks();
    sides();
    names();
    const int id = 8158;
    CHECK(spirit_texts::run() == 0);
    std::printf("items: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
