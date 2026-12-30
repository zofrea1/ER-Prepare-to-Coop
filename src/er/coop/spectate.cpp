// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: the camera on a teammate (spectate.h). Read in the game's code of 2.7.2.0.
//
// The camera's update (3B11D0) knows two characters: the player's own, and the one it follows. They are the same, except
// for a rider, whose camera follows the mount. We change the second one alone. Everything the game writes there goes to the
// first: "it aims", with the camera's place for the arrows (+1C5h, +120h), and the direction that the character runs by
// (3B1EA0). So our own body gets that, as at any time, and the other player's copy gets nothing. It also reads our own
// body's state, not theirs: when a teammate draws a bow, our camera does not go to the bow's view.
//
// The game's own switch for the camera's character (509040's, ChrDebug+B8h) would be one value, but some forty places ask
// it, and the prompts at objects, the talk scripts and the world's origin would go to the teammate with the camera.
//
// A place without a character: the camera follows our own body, and what it takes for that body's place is the other one. The
// game asks for it in one function (3B8440), twice: how the character is turned and where it stands, and the place of the point
// of its model that the camera's settings name, for the height. Both answers are moved by the same way. Nothing else reads them.
#include "spectate.h"

#include "../playerinput.h"
#include "fpsu_buildcfg.h"

#include "chrname.h"
#include "deaths.h"
#include "game.h"
#include "ground.h"
#include "lang.h"
#include "log.h"
#include "peek.h"
#include "rules.h"
#include "session.h"
#include "team.h"
#include "text.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <mutex>

namespace coop::spectate {

namespace {

bool g_in = false;        // all three places are changed
std::atomic<uint64_t> g_who{0};   // the player to show, 0 none
std::atomic<uint64_t> g_test{0};  // diagnostics: a character's handle, 0 none
uintptr_t g_followed = 0;         // whom the camera's last update followed in our name, 0: the game's own choice (compared only)
bool g_places_in = false;         // ... and the two places for a point without a character
std::mutex g_place_lock;
coop::game::Place g_place;        // the place to show
uint32_t g_place_number = 0;      // each one shown has another; 0: none
uint32_t g_places = 0;
float g_shift[3] = {};            // from our body to it, in this update of the camera

// What the camera reads of a character (3B11D0 and below it): its place and its angle.
bool whole(uintptr_t chr) { return chr && peek::ptr_at(chr + 0x58) && peek::ptr_at(peek::ptr_at(chr + 0x190) + 0x68); }

// The character to show, at this moment. 0: none.
uintptr_t character() {
    const uint64_t who = g_who, test = g_test;
    if (!g_in || (!who && !test)) return 0;
    uintptr_t chr = 0;
    if (who) {
        chr = coop::game::player_of(who);
    } else if (const uintptr_t man = peek::global(addr::kWorldChrMan)) {
        chr = coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &test);
    }
    return whole(chr) ? chr : 0;
}

// The place to show, in this world now, and its number; 0: none.
uint32_t place_shown(float at[4]) {
    coop::game::Place p;
    uint32_t number;
    {
        std::lock_guard<std::mutex> lock(g_place_lock);
        number = g_places_in ? g_place_number : 0;
        p = g_place;
    }
    return number && coop::ground::loaded(p.map) && coop::ground::in_world(p, at) ? number : 0;
}
void no_place() {
    std::lock_guard<std::mutex> lock(g_place_lock);
    g_place_number = 0;
}

// ---------------------------------------------------------------- the three places
// 1. In the camera's update, where it has settled whom it follows.
//    What the game writes through that character afterwards: nothing. It reads its place, its angle, its speed and the
//    point of its model that the camera's settings name, and it keeps the pointer only in the mode for a deadly fall (2.).
void follow(coop::Regs& r) {
    const uintptr_t camera = r.rdi, chr = character();
    alignas(16) float at[4];
    const uint32_t place = chr ? 0 : place_shown(at);
    const uintptr_t shown = place ? static_cast<uintptr_t>(place) * 2 + 1 : chr;  // (no character stands at an odd address)
    if (shown != g_followed) {
        g_followed = shown;
        // The camera begins anew behind the character, as the game has it after a load (+78h). The mode for a deadly fall
        // (+7Ch = 7: it stays where it is and looks after the character at +1128h) has no end of its own. If our own body
        // fell like that we take the camera out of it; back on our own body the game goes into it again by itself.
        const uint8_t anew = 1;
        const int mode = peek::value<int>(camera + 0x7C, 0), follows = 0;
        const uintptr_t nobody = 0;
        coop::write(camera + 0x78, &anew, sizeof(anew));
        if (mode == 7) {
            coop::write(camera + 0x7C, &follows, sizeof(follows));
            coop::write(camera + 0x1128, &nobody, sizeof(nobody));
        }
        LOG_INFO("[coop] Spectating: the camera is %s (it was in mode %d)", chr ? "with the other character" : place ? "at a place" : "ours again", mode);
    }
    if (chr) r.r14 = chr;
}
// 2. "Does the one it follows fall to its death?" (the same update, a moment later). Not for a teammate: the camera would
//    stay in that mode for good, with a pointer to a character that is gone after their reload.
//    What the game writes through the character: nothing, the question reads one bit.
bool __fastcall falls(uintptr_t chr) { return !g_followed && coop::at<bool __fastcall(uintptr_t)>(addr::kFellAway)(chr); }
// ... and the two for a place: see above.
float* __fastcall stands_at(uintptr_t chr, float* out) {
    float* const m = coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrMatrix)(chr, out);
    alignas(16) float at[4];
    const bool moved = !character() && place_shown(at) != 0;
    for (int i = 0; i < 3; ++i) {
        g_shift[i] = moved ? at[i] - m[12 + i] : 0.0f;
        if (moved) m[12 + i] = at[i];
    }
    return m;
}
float* __fastcall point_at(uintptr_t chr, float* out, const int* point) {
    float* const at = coop::at<float* __fastcall(uintptr_t, float*, const int*)>(addr::kChrDummy)(chr, out, point);
    for (int i = 0; i < 3; ++i) at[i] += g_shift[i];
    return at;
}
// 3. The floor whose light and fog are drawn.
//    What the game writes through the character: nothing. It takes the floor under it (3EFC20), and that floor's settings go
//    to the drawing (ABB820). Over no floor it leaves the light as it is.
uintptr_t __fastcall light_of(uintptr_t man) {
    const uintptr_t chr = character();
    return chr ? chr : coop::at<uintptr_t __fastcall(uintptr_t)>(addr::kCameraCharacter)(man);
}

// ---------------------------------------------------------------- the lock-on of the fallen
// The game has one lock-on, our own character's (LockTgtMan, its update 717560). It asks where that character stands, looks
// for foes around it, and what it finds goes to the camera, the mark on the screen and that character. For the fallen who
// watch only the answer to "where" is another. All the game writes goes to our own body, nothing to the other player's copy;
// and the body does not get "it has locked on", by which the living turn and walk.
// The button is asked in the camera's update (B01800), which takes the lock-on off again while the character's animation
// says so (kLockEnds).
bool g_lock_in = false;               // all four places are changed
std::atomic<bool> g_lock_ours{false};  // the lock-on is the one of a player who watches

// Whom the fallen watch. 0: the game's own lock-on (we live: also in the Death Knell's view, where our character stands).
uintptr_t looks_from() {
    const uintptr_t own = g_lock_in ? peek::player() : 0;
    return own && peek::health(own, 1) <= 0 ? character() : 0;
}
float* __fastcall lock_point(uintptr_t chr, float* out) {
    const uintptr_t from = looks_from();
    return coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrLockPoint)(from ? from : chr, out);
}
float* __fastcall lock_at(uintptr_t chr, float* out) {
    const uintptr_t from = looks_from();
    return coop::at<float* __fastcall(uintptr_t, float*)>(addr::kChrStandsAt)(from ? from : chr, out);
}
void __fastcall sets_locks_on(uintptr_t chr, bool on) {
    coop::at<void __fastcall(uintptr_t, bool)>(addr::kSetLocksOn)(chr, on && !looks_from());
}
bool __fastcall lock_ends(uintptr_t chr) {
    if (looks_from()) {
        g_lock_ours = true;
        return false;
    }
    // (the watching is over: what was locked on for it does not stay so for the character that stands up)
    return g_lock_ours.exchange(false) || coop::at<bool __fastcall(uintptr_t)>(addr::kLockEnds)(chr);
}
void lock_tick() {
    static bool was = false, was_down = false;
    static int lines = 0;
    const uintptr_t man = looks_from() ? peek::global(addr::kLockTgtMan) : 0;
    const bool on = man && peek::value<uint8_t>(man + 0x2830, 0);
    const bool down = man && (player_input::pad_buttons() & 0x80);  // (the right stick, the button's place unless it was moved)
    if (man && lines < 60 && (on != was || (down && !was_down))) {
        ++lines;
        LOG_INFO("[coop] Spectating: %s", on != was ? (on ? "we have locked on" : "the lock-on is off") : on ? "the right stick is pressed, a foe is locked on" : "the right stick is pressed, no foe is locked on");
    }
    was = on;
    was_down = down;
}

// ---------------------------------------------------------------- left and right
int step() {
    static bool was_left = true, was_right = true;  // (whoever holds it already has not pressed it for this)
    if (!g_who || coop::text::menu_open()) {
        was_left = was_right = true;
        return 0;
    }
    constexpr uint16_t kPadLeft = 4, kPadRight = 8;
    const uint16_t pad = player_input::pad_buttons();  // (nothing while our page is open or another window is in front)
    const bool left = (pad & kPadLeft) || player_input::key(VK_LEFT);
    const bool right = (pad & kPadRight) || player_input::key(VK_RIGHT);
    const int way = left && !was_left ? -1 : right && !was_right ? 1 : 0;
    was_left = left;
    was_right = right;
    return way;
}

}  // namespace

bool can_show(uint64_t id) {
    if (!g_in) return false;
    for (const coop::session::PeerInfo& p : coop::session::peers()) {
        if (p.id != id) continue;
        return p.arrived && !p.loading && coop::ground::loaded(static_cast<uint32_t>(p.map)) && whole(coop::game::player_of(id));
    }
    return false;
}

bool can_show(const coop::game::Place& at) {
    alignas(16) float to[4];
    return g_in && g_places_in && coop::ground::loaded(at.map) && coop::ground::in_world(at, to);
}

void look_at(uint64_t id) {
    no_place();
    g_test = 0;
    g_who = id;
}
void look_at_place(const coop::game::Place& at) {
    g_test = g_who = 0;
    std::lock_guard<std::mutex> lock(g_place_lock);
    g_place = at;
    g_place_number = ++g_places;
}

void tick() {
    lock_tick();
    const int way = step();
    if (!way) return;
    if (coop::session::invader()) coop::deaths::invader_shows(way);
    else coop::team::logic().show_next(way);
}

bool install() {
    const addr::Site* const places[] = {&addr::kCameraFollows, &addr::kAskCameraFall, &addr::kAskLightOf};
    for (const addr::Site* p : places) {
        if (addr::matches(*p)) continue;
        LOG_ERROR("[coop] Spectating is not available: the game's code at %s is not the expected one", p->name);
        return false;
    }
    // (Until g_in is set all three give what the game gives.)
    g_in = coop::rules::redirect(addr::kAskCameraFall, addr::kFellAway, reinterpret_cast<const void*>(&falls)) &&
           coop::rules::redirect(addr::kAskLightOf, addr::kCameraCharacter, reinterpret_cast<const void*>(&light_of)) &&
           coop::rules::mid_hook(addr::kCameraFollows, &follow);
    g_places_in = g_in && coop::rules::redirect(addr::kAskCameraAt, addr::kChrMatrix, reinterpret_cast<const void*>(&stands_at)) &&
                  coop::rules::redirect(addr::kAskCameraPoint, addr::kChrDummy, reinterpret_cast<const void*>(&point_at));
    g_lock_in = g_in && coop::rules::redirect(addr::kAskLockPoint, addr::kChrLockPoint, reinterpret_cast<const void*>(&lock_point)) &&
                coop::rules::redirect(addr::kAskLockAt, addr::kChrStandsAt, reinterpret_cast<const void*>(&lock_at)) &&
                coop::rules::redirect(addr::kMarkLockOn, addr::kSetLocksOn, reinterpret_cast<const void*>(&sets_locks_on)) &&
                coop::rules::redirect(addr::kAskLockEnds, addr::kLockEnds, reinterpret_cast<const void*>(&lock_ends));
    if (g_in && !g_lock_in) LOG_ERROR("[coop] Spectating: the fallen cannot lock on");
    if (g_in && !g_places_in) LOG_ERROR("[coop] Spectating: the Death Knell cannot show where a summon sign lies");
    if (g_in) LOG_INFO("[coop] Spectating: the fallen of a boss fight see those who still stand in it");
    else LOG_ERROR("[coop] Spectating is not available: the fallen of a boss fight see their own body");
    return g_in;
}

// ---------------------------------------------------------------- diagnostics
#if FPSU_DIAGNOSTICS
namespace {
// The living characters around us but ourselves, the nearest first (as testcmd.cpp's `chrs` finds them).
struct Near {
    float metres;
    uintptr_t chr;
    uint64_t handle;
};
std::vector<Near> around() {
    std::vector<Near> all;
    const uintptr_t man = peek::global(addr::kWorldChrMan), me = peek::player();
    const int sets = me ? std::min(peek::value<int>(man + 0x1CC58, 0), 0x200) : 0;
    for (int i = 0; i < sets; ++i) {
        const uintptr_t set = peek::ptr_at(man + 0x1CC60 + static_cast<uintptr_t>(i) * 0x18);
        const uintptr_t entries = set ? peek::ptr_at(set + 0x18) : 0;
        const int room = entries ? std::min(peek::value<int>(set + 0x10, 0), 0x2000) : 0;
        for (int n = 0; n < room; ++n) {
            const uintptr_t chr = peek::ptr_at(entries + static_cast<uintptr_t>(n) * 0x10);
            if (!chr || chr == me || !whole(chr) || peek::health(chr, 0) <= 0) continue;
            const float metres = peek::metres_between(me, chr);
            const uint64_t handle = peek::value<uint64_t>(chr + chrname::kAt, 0);
            const bool twice = std::any_of(all.begin(), all.end(), [chr](const Near& o) { return o.chr == chr; });
            if (metres >= 0 && handle && !twice) all.push_back({metres, chr, handle});
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Near& a, const Near& b) { return a.metres < b.metres; });
    return all;
}
}  // namespace

std::vector<uint64_t> nearest(size_t most) {
    std::vector<uint64_t> handles;
    for (const Near& n : around()) {
        if (handles.size() < most) handles.push_back(n.handle);
    }
    return handles;
}
void look_at_character(uint64_t handle) {
    no_place();
    g_who = 0;
    g_test = handle;
}

bool command(const std::vector<std::string>& w) {
    const std::string what = w.size() > 1 ? w[1] : "";
    if (what.empty()) {
        const uintptr_t chr = character(), me = peek::player();
        LOG_INFO("[cmd] spectate: %s; to be shown: %s; the camera %s", g_in ? "available" : "NOT available",
                 g_who ? coop::team::name(g_who).c_str() : g_test ? "a character of the test" : "nobody",
                 !chr ? "is on us" : g_followed == chr ? "is there" : "has not been updated yet");
        if (chr) {
            LOG_INFO("[cmd] spectate: they are %.1f m from us, their health is %d, their bits %02X", peek::metres_between(me, chr),
                     peek::health(chr, -1), peek::value<uint8_t>(chr + 0x1C5, 0));
        }
        for (const coop::session::PeerInfo& p : coop::session::peers()) {
            LOG_INFO("[cmd] spectate: %s in %s: %s", coop::team::name(p.id).c_str(),
                     coop::game::map_name(static_cast<uint32_t>(p.map)).c_str(), can_show(p.id) ? "can be shown" : "cannot be shown");
        }
        return true;
    }
    if (what == "nearest") {
        const std::vector<Near> all = around();
        const size_t n = w.size() > 2 ? static_cast<size_t>(std::max(1, std::atoi(w[2].c_str()))) : 1;
        if (g_who) {
            LOG_INFO("[cmd] spectate: we watch a teammate now");
        } else if (n > all.size()) {
            LOG_INFO("[cmd] spectate: only %zu characters are here", all.size());
        } else {
            g_test = all[n - 1].handle;
            LOG_INFO("[cmd] spectate: number %zu of %zu, %.1f m away, bits %02X", n, all.size(), all[n - 1].metres,
                     peek::value<uint8_t>(all[n - 1].chr + 0x1C5, 0));
        }
        return true;
    }
    if (what == "off") {
        if (g_who) LOG_INFO("[cmd] spectate: we watch a teammate; that ends with the wait (`team go`)");
        g_test = 0;
        return true;
    }
    if (what == "next" || what == "last") {
        coop::team::logic().show_next(what == "next" ? 1 : -1);
        return true;
    }
    return false;
}
#else
std::vector<uint64_t> nearest(size_t) { return {}; }
void look_at_character(uint64_t) {}
bool command(const std::vector<std::string>&) { return false; }
#endif

}  // namespace coop::spectate
