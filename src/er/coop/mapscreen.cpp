// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The world map in a session (mapscreen.h). Read from the game's code; er-port/map-ui.md 8 has the evidence.
#include "mapscreen.h"

#include "../addr.h"
#include "hook.h"

#include "fpsu_buildcfg.h"
#include "lang.h"
#include "log.h"
#include "peek.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>

namespace coop::mapscreen {

namespace {

// ---------------------------------------------------------------- the game's objects
constexpr uintptr_t kPopupMenu = 0x80;        // [CSMenuMan]: CSPopupMenu*
constexpr uintptr_t kPopupViewModel = 0x250;  // [CSPopupMenu]: CS::WorldMapViewModel*
constexpr uintptr_t kPopupOpenMap = 0x122;    // its byte: open the map in the next frame

constexpr uintptr_t kModelPins = 0x2D8;  // the view model's graces: a list object, its first pin at [+10h]
constexpr uintptr_t kPinSize = 0x350;
constexpr uintptr_t kPinVisible = 0x0C;  // u8: lit, and to be seen on the map
constexpr uintptr_t kPinGrace = 0x238;   // {int id, row*} of BonfireWarpParam
constexpr uintptr_t kRowFlag = 0x04;     // BonfireWarpParam: the grace's mark, an event flag
constexpr uintptr_t kRowEntity = 0x08;   // ... and its entity

constexpr uintptr_t kScreenModel = 0xA48;
constexpr uintptr_t kScreenCursor = 0x2DB0;
constexpr uintptr_t kScreenStart = 0x3ECC;  // int: the grace on which the list opens

constexpr uintptr_t kListMarks = 0xA50;   // the list's dialog: the player's marked graces
constexpr uintptr_t kListRows = 0x1360;   // ... and the rows, the list that hk_rows fills

constexpr uint8_t kAboveGround = 1, kUnderground = 2;  // kGraceLayers

struct Handle {  // a param's row, as the game passes it
    int id = -1;
    int pad = 0;
    uint8_t* row = nullptr;
};

// CS::WorldMapWarpData, a row of the list. Plain data but for the vtable.
struct Row {
    void* vtable;
    uint8_t* pin;  // null: a heading
    Handle part;
    Handle tab;
    uint8_t marked;
    uint8_t pad[3];
    int order;  // -1 in the full list; from 0 on the row shows its second text
};
static_assert(sizeof(Row) == 0x38 && offsetof(Row, order) == 0x34, "CS::WorldMapWarpData");

// Our rows are known by their order. (The game counts the player's marks there, and in the other list only.)
constexpr int kOurs = 0x50544300;
constexpr int kHeading = kOurs + 0xFF;
bool ours(const Row& r) { return (r.order & ~0xFF) == kOurs; }

struct alignas(16) Proxy {  // CS::SceneObjProxy, 58h bytes
    uint8_t bytes[0x80] = {};
    void* text() { return bytes + 8; }
    void* value() { return bytes + 0x28; }
};

struct GameString {  // the game's std::wstring, behind a pointer to a fixed text that goes first
    const wchar_t* fixed = nullptr;
    void* allocator = nullptr;
    union {
        wchar_t small_text[8];
        wchar_t* large_text;
    };
    size_t size = 0, capacity = 7;
    uint8_t more[0x20] = {};
    GameString() { small_text[0] = 0; }
};
static_assert(offsetof(GameString, small_text) == 0x10 && offsetof(GameString, capacity) == 0x28, "the game's string");

template <class F>
F* fn(const addr::Site& s) {
    return reinterpret_cast<F*>(coop::va(s));
}
template <class T>
T& field(void* p, uintptr_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(p) + offset);
}
template <class R, class... A>
R virt(void* object, int slot, A... args) {
    return (*reinterpret_cast<R (***)(void*, A...)>(object))[slot](object, args...);
}

// ---------------------------------------------------------------- what the session told, and the inventions (g_lock)
std::mutex g_lock;
std::vector<Mate> g_mates;
uint32_t g_offer = 0;

std::vector<Mate> g_test_mates;
uint32_t g_test_offer = 0;
ULONGLONG g_test_offer_end = 0;
std::atomic<bool> g_test_session{false};
std::atomic<bool> g_unmarked{false};  // we are a co-op player in a session: effect 4271 and the talk scripts
std::atomic<bool> g_held{false};      // ... in the fight with an invader: effect 4271 stays
std::atomic<int> g_job{0};            // for the game thread: 1 open the map, 2 list the graces

std::atomic<int> g_screens{0}, g_fills{0}, g_drawn{0};
std::atomic<uint32_t> g_opened_on{0};
std::atomic<int> g_effects_kept_off{0};

std::vector<Mate> mates() {
    std::lock_guard<std::mutex> lock(g_lock);
    std::vector<Mate> all = g_mates;
    all.insert(all.end(), g_test_mates.begin(), g_test_mates.end());
    return all;
}

uint32_t offer() {
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_test_offer && GetTickCount64() < g_test_offer_end) return g_test_offer;
    return g_offer;
}

// ---------------------------------------------------------------- the map's graces
template <class F>
void each_pin(void* model, F&& f) {
    void* const list = static_cast<uint8_t*>(model) + kModelPins;
    const int n = virt<int>(list, 1);
    uint8_t* pin = field<uint8_t*>(list, 0x10);
    for (int i = 0; pin && i < n; ++i, pin += kPinSize) {
        if (!f(pin)) return;
    }
}

uint32_t pin_grace(uint8_t* pin) {
    const uint8_t* const row = field<Handle>(pin, kPinGrace).row;
    return row ? *reinterpret_cast<const uint32_t*>(row + kRowEntity) : 0;
}

uint8_t* find_pin(void* model, uint32_t grace) {
    uint8_t* found = nullptr;
    if (grace && model) {
        each_pin(model, [&](uint8_t* pin) {
            if (pin_grace(pin) == grace) found = pin;
            return !found;
        });
    }
    return found;
}

std::wstring name_of(Handle* handle) {
    if (!handle->row) return {};
    GameString s;
    auto* const r = static_cast<GameString*>(fn<void*(void*, void*, int)>(addr::kGraceName)(handle, &s, 0));
    const wchar_t* const text = r->fixed ? r->fixed : r->capacity > 7 ? r->large_text : r->small_text;
    const std::wstring name = text ? text : L"";
    if (r->capacity > 7 && r->allocator) virt<void>(r->allocator, 13, static_cast<void*>(r->large_text));  // its free
    return name;
}

// The game's text fields read HTML.
std::wstring plain(const std::wstring& s) {
    std::wstring out;
    for (const wchar_t c : s) {
        if (c == L'<') out += L"&lt;";
        else if (c == L'>') out += L"&gt;";
        else if (c == L'&') out += L"&amp;";
        else if (c >= L' ') out += c;
    }
    return out;
}

// ---------------------------------------------------------------- the teammates' last graces on the map
// The game has a way to say that somebody is at a grace: a portrait on the grace's icon, and their name under the grace's
// when the cursor is on it. (It does so for merchants and the like: up to eight lines a grace, each with a flag of its
// own.) A teammate whose last grace it is gets the same: the portrait, and the next line that is free.
enum { kPinLineShown = 6, kPinLine = 7, kPinIcon = 12, kPinOpen = 13 };  // CS::WorldMapWarpPinData's slots
constexpr int kLines = 8;                                 // the first is the grace's own name

struct Mark {
    uint32_t grace;
    const wchar_t* name;
};
std::vector<Mark> g_marks;  // g_lock
std::atomic<int> g_icons_given{0}, g_lines_given{0};

// The label keeps the pointer to compare it with the next text: a name, once shown, is never freed.
const wchar_t* for_ever(const std::wstring& name) {
    static std::set<std::wstring> names;
    return names.insert(name).first->c_str();
}

// With g_lock.
void renew_marks() {
    g_marks.clear();
    for (const auto* const list : {&g_mates, &g_test_mates}) {
        for (const Mate& m : *list) {
            if (m.grace) g_marks.push_back({m.grace, for_ever(plain(m.name))});
        }
    }
}

// The name of the teammate number `n` whose last grace this is, or null.
const wchar_t* marked_by(uint8_t* pin, int n) {
    const uint32_t grace = pin_grace(pin);
    if (!grace) return nullptr;
    std::lock_guard<std::mutex> lock(g_lock);
    for (const Mark& m : g_marks) {
        if (m.grace == grace && n-- == 0) return m.name;
    }
    return nullptr;
}

using LineShownFn = bool(uint8_t*, int);
using LineFn = GameString*(uint8_t*, int);
using IconFn = const int*(uint8_t*);
LineShownFn* g_line_shown = nullptr;
LineFn* g_line = nullptr;
IconFn* g_icon = nullptr;

// What we write in this line: the teammates' names go into the lines the game leaves empty now, in their order.
const wchar_t* our_line(uint8_t* pin, int line) {
    if (line < 1 || line >= kLines || !marked_by(pin, 0) || g_line_shown(pin, line)) return nullptr;
    int n = 0;
    for (int i = 1; i < line; ++i) n += !g_line_shown(pin, i);
    return marked_by(pin, n);
}
bool hk_line_shown(uint8_t* pin, int line) { return g_line_shown(pin, line) || our_line(pin, line); }

GameString* hk_line(uint8_t* pin, int line) {
    GameString* const text = g_line(pin, line);  // made anew at each question
    if (const wchar_t* const name = our_line(pin, line)) {
        text->fixed = name;
        ++g_lines_given;
    }
    return text;
}

// The picture of a grace is a number: 1, or 2 where it cannot be travelled to; 101 and 102 are the same two with the
// portrait. A grace with a picture of its own (the Roundtable Hold) keeps it, and its line says enough.
const int* hk_icon(uint8_t* pin) {
    static constexpr int kPortrait[2][16] = {{101, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1},
                                             {102, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1}};
    const int* const icon = g_icon(pin);
    if ((*icon != 1 && *icon != 2) || !marked_by(pin, 0)) return icon;
    ++g_icons_given;
    return kPortrait[*icon - 1];
}

// ---------------------------------------------------------------- the graces of living bosses
// "Is it lit?" is asked of every pin in each of the map's updates, and a pin that is not is in no place of the map: not on it, not in
// the list, not under a tab. So a shut one (homegraces.h) says no.
using OpenFn = bool(uint8_t*);
OpenFn* g_open = nullptr;
bool (*g_shut)(uint32_t flag) = nullptr;
std::atomic<int> g_kept_shut{0};
bool hk_open(uint8_t* pin) {
    if (!g_open(pin)) return false;
    const uint8_t* const row = pin ? reinterpret_cast<Handle*>(pin + kPinGrace)->row : nullptr;
    const uint32_t flag = row ? *reinterpret_cast<const uint32_t*>(row + kRowFlag) : 0;
    if (!flag || !g_shut || !g_shut(flag)) return true;
    static std::set<uint32_t> told;  // (the map's updates: one thread)
    if (told.insert(flag).second) {
        LOG_INFO("[map] The grace %u (flag %u) is not on our map: the boss of its room lives in the host's world", pin_grace(pin), flag);
    }
    ++g_kept_shut;
    return false;
}

bool install_marks() {
    if (!addr::kGracePinVtable || !addr::kGracePinLineShown || !addr::kGracePinLine || !addr::kGracePinIcon) return false;
    g_line_shown = fn<LineShownFn>(addr::kGracePinLineShown);
    g_line = fn<LineFn>(addr::kGracePinLine);
    g_icon = fn<IconFn>(addr::kGracePinIcon);
    const auto take = [](int slot, const addr::Site& expected, const void* ours) {
        return coop::swap_pointer(addr::kGracePinVtable + slot * 8, expected, ours);
    };
    g_open = fn<OpenFn>(addr::kGracePinOpen);
    if (!addr::kGracePinOpen || !take(kPinOpen, addr::kGracePinOpen, reinterpret_cast<const void*>(&hk_open))) {
        LOG_ERROR("[map] HOOK NOT IN: the graces of living bosses stay on a guest's map (%s)", coop::last_error());
    }
    // A line's text goes in before the line is shown.
    return take(kPinLine, addr::kGracePinLine, reinterpret_cast<const void*>(&hk_line)) &&
           take(kPinLineShown, addr::kGracePinLineShown, reinterpret_cast<const void*>(&hk_line_shown)) &&
           take(kPinIcon, addr::kGracePinIcon, reinterpret_cast<const void*>(&hk_icon));
}

// ---------------------------------------------------------------- the map opens on a teammate's grace
// The map shows its underground layer only to a player who has been there (flag 82001, each player's own). For a teammate's
// grace below, the map would run to the edge of the surface. So while one of theirs is underground the layer can be
// shown, with the game's own key for it, and as dark as it is without the map pieces.
std::atomic<bool> g_underground{false};

bool mates_underground() {
    std::vector<Mate> all = mates();
    all.push_back({L"", offer()});
    for (const Mate& m : all) {
        if (!m.grace || !addr::kGraceByEntity) continue;
        Handle handle;
        const int entity = static_cast<int>(m.grace);
        fn<void*(void*, const int*)>(addr::kGraceByEntity)(&handle, &entity);
        if (!handle.row) continue;
        if ((fn<uint8_t(void*)>(addr::kGraceLayers)(&handle) & (kAboveGround | kUnderground)) == kUnderground) return true;
    }
    return false;
}

using UndergroundFn = bool(void*, int);
UndergroundFn* g_may_underground = nullptr;
bool hk_underground(void* screen, int map) { return g_may_underground(screen, map) || (map == 0 && g_underground); }

using ScreenFn = void*(void*, void*, uint64_t, uint64_t, void*, void*, void*);
ScreenFn* g_screen = nullptr;

void* hk_screen(void* screen, void* a2, uint64_t a3, uint64_t a4, void* model, void* a6, void* a7) {
    g_underground = mates_underground();  // the screen's own making asks it
    void* const made = g_screen(screen, a2, a3, a4, model, a6, a7);
    ++g_screens;
    g_opened_on = 0;
    const uint32_t grace = offer();
    if (!grace) return made;
    uint8_t* const pin = find_pin(field<void*>(screen, kScreenModel), grace);
    if (!pin) {
        LOG_INFO("[map] The grace %u of the travel to follow is not on the map", grace);
        return made;
    }
    // The way the list's cursor takes: the pin's layer, then the pin. The second call puts the cursor there without the
    // glide from our own place. A grace that is not lit in this world has no pin to rest on, only its place.
    const uint8_t layers = fn<uint8_t(void*)>(addr::kGraceLayers)(pin + kPinGrace);
    const bool visible = field<uint8_t>(pin, kPinVisible) != 0;
    float* const place = virt<float*>(pin, 4);
    void* const cursor = static_cast<uint8_t*>(screen) + kScreenCursor;
    if (visible) {
        fn<void(void*, void*, uint8_t)>(addr::kMapGoToPin)(screen, pin, layers);
    } else {
        fn<void(void*, float*, uint8_t)>(addr::kMapGoToPlace)(screen, place, layers);
    }
    fn<void(void*, float*)>(addr::kMapCursorPut)(cursor, place);
    if (visible) fn<void(void*, void*, uint8_t)>(addr::kMapCursorPin)(cursor, pin, 1);
    field<uint32_t>(screen, kScreenStart) = grace;
    g_opened_on = grace;
    LOG_INFO("[map] Opened on the grace %u of a teammate's travel (layers %u, %s)", grace, layers,
             visible ? "lit" : "not lit here");
    return made;
}

// ---------------------------------------------------------------- the teammates' last graces in the list
// All on the menus' thread: the hooks below run one after another.
std::vector<std::wstring> g_row_names;  // of the rows of the last fill, by order - kOurs
void* g_filled = nullptr;               // the list of the last fill
int g_first = 0;                        // ... and its first row that is the game's

using RowsFn = void(void*, void*, void*, int, int, uint8_t);
RowsFn* g_rows = nullptr;

void hk_rows(void* list, void* pins, void* marked, int tab, int layers, uint8_t all) {
    g_rows(list, pins, marked, tab, layers, all);
    g_filled = list;
    g_first = 0;
    // Only on, never off: the map that is open may show the layer now, and must find back from it.
    if (mates_underground()) g_underground = true;
    g_row_names.clear();
    std::vector<Row> rows;
    void* const model = static_cast<uint8_t*>(pins) - kModelPins;
    for (const Mate& m : mates()) {
        uint8_t* const pin = find_pin(model, m.grace);
        if (!pin || rows.size() >= 0xF0) continue;
        const bool mark = fn<void*(void*, int)>(addr::kGraceMarked)(marked, field<int>(pin, kPinGrace)) != nullptr;
        Row row;
        fn<void*(void*, void*, uint8_t, int)>(addr::kMapRowMake)(&row, pin, mark, kOurs + static_cast<int>(rows.size()));
        if (!row.part.row) continue;  // the game draws no such row
        rows.push_back(row);
        g_row_names.push_back(plain(m.name));
    }
    if (rows.empty()) return;
    Row heading = rows.front();
    heading.pin = nullptr;
    heading.order = kHeading;
    rows.insert(rows.begin(), heading);
    for (Row& row : rows) fn<void(void*, Row*)>(addr::kMapRowAdd)(static_cast<uint8_t*>(list) + 8, &row);
    Row* const begin = field<Row*>(list, 0x10);
    Row* const end = field<Row*>(list, 0x18);
    std::rotate(begin, end - rows.size(), end);
    g_first = static_cast<int>(rows.size());
    ++g_fills;
}

using ListStartFn = void(void*, void*, int, uint8_t);
ListStartFn* g_list_start = nullptr;

// Where the cursor stands in a list with new rows. Changing the tab shows the tab's own first grace, as it does without
// our rows, and a map that was not opened on a teammate's grace starts on the game's own row for it.
void hk_list_start(void* grid, void* list, int first, uint8_t a4) {
    const Row* const rows = field<Row*>(list, 0x10);
    const int n = static_cast<int>(field<Row*>(list, 0x18) - rows);
    // (The list of the marked graces may lie where ours was: our rows tell.)
    if (list == g_filled && g_first > 0 && n > g_first && ours(rows[0])) {
        if (first == 0) {
            first = g_first;
        } else if (first < g_first && !g_opened_on) {
            for (int i = g_first; i < n; ++i) {
                if (rows[i].pin == rows[first].pin) {
                    first = i;
                    break;
                }
            }
        }
    }
    g_list_start(grid, list, first, a4);
}

// Y marks the chosen row's grace, or takes the mark away. Which of the two, the game reads from the row, and it changes
// that row alone, as no grace stands twice in its own list. In ours one may: its other row would go on saying "not
// marked", and Y there would store the grace a second time. So each row of the same grace gets what is stored.
using MarkFn = void(void*);
MarkFn* g_mark = nullptr;
MarkFn* g_unmark = nullptr;

void same_marks(void* dialog) {
    void* const list = static_cast<uint8_t*>(dialog) + kListRows;
    if (list != g_filled || g_first <= 0) return;
    Row* const rows = field<Row*>(list, 0x10);
    const int n = static_cast<int>(field<Row*>(list, 0x18) - rows);
    if (n <= g_first || !ours(rows[0])) return;
    void* const marks = field<void*>(dialog, kListMarks);
    for (int i = 0; i < g_first; ++i) {
        if (!rows[i].pin) continue;
        const bool marked = fn<void*(void*, int)>(addr::kGraceMarked)(marks, field<int>(rows[i].pin, kPinGrace)) != nullptr;
        for (int k = 0; k < n; ++k) {
            if (rows[k].pin == rows[i].pin) rows[k].marked = marked ? 1 : 0;
        }
    }
}
void hk_mark(void* dialog) {
    g_mark(dialog);
    same_marks(dialog);
}
void hk_unmark(void* dialog) {
    g_unmark(dialog);
    same_marks(dialog);
}

using DrawFn = void*(Row*, void*);
DrawFn* g_draw = nullptr;

void* hk_draw(Row* row, void* proxy) {
    if (!ours(*row)) return g_draw(row, proxy);
    // The game draws the row and lets go of the object it got; the text it has no words for goes in through a second hold.
    Proxy hold, child;
    fn<void*(void*, void*)>(addr::kSceneCopy)(&hold, proxy);
    void* const drawn = g_draw(row, proxy);
    const bool heading = row->order == kHeading;
    const size_t i = static_cast<size_t>(row->order - kOurs);
    const std::wstring text = heading ? plain(tr(L"Players")) : i < g_row_names.size() ? g_row_names[i] : std::wstring();
    fn<void*(void*, void*, const char*)>(addr::kSceneChild)(&hold, &child, heading ? "State_1/Text_0" : "State_0/Text_1");
    fn<void(void*, const wchar_t*)>(addr::kSceneText)(child.text(), text.c_str());
    fn<void(void*)>(addr::kSceneFree)(child.value());
    fn<void(void*)>(addr::kSceneFree)(hold.value());
    ++g_drawn;
    return drawn;
}

// ---------------------------------------------------------------- effect 4271
// CS::PlayerIns gives a player in a multiplayer session one of three effects each frame: 4270, 4271 or 4272. rbx's low
// byte says 4271; the two others (a summoning is on its way, the tutorial) stay. Every way to travel by the map or at a grace
// asks for that effect (7A1820), so it is also how the game itself refuses who is in the fight with an invader.
void on_marks(Regs& r) {
    if (!g_unmarked || g_held || !(r.rbx & 0xFF)) return;
    r.rbx &= ~static_cast<uintptr_t>(0xFF);
    ++g_effects_kept_off;
}

// ---------------------------------------------------------------- the menu of a grace
// The talk scripts ask IsMultiplayerInProgress: the grace's own (t000001000) refuses to rest and to open its menu, travel
// included, and seven others turn the player away. In a session of ours nobody but an invader is turned away.
using TalkFn = bool(void*);
TalkFn* g_talk = nullptr;
std::atomic<int> g_talks_let_in{0};

bool hk_talk(void* env) {
    const bool multiplayer = g_talk(env);
    if (!multiplayer || !g_unmarked) return multiplayer;
    ++g_talks_let_in;
    return false;
}

// ---------------------------------------------------------------- the diagnostics' jobs, on the game thread
std::string utf8(const std::wstring& s) {
    std::string out(s.size() * 3 + 1, 0);
    out.resize(WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], static_cast<int>(out.size()),
                                   nullptr, nullptr));
    return out;
}
std::wstring wide(const std::string& s) {
    std::wstring out(s.size() + 1, 0);
    out.resize(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], static_cast<int>(out.size())));
    return out;
}

uint8_t* popup_menu() {
    uint8_t* const man = *coop::at<uint8_t*>(addr::kCSMenuMan);
    return man ? field<uint8_t*>(man, kPopupMenu) : nullptr;
}

void list_graces(void* model) {
    int n = 0, lit = 0;
    each_pin(model, [&](uint8_t* pin) {
        ++n;
        if (!field<uint8_t>(pin, kPinVisible)) return true;
        ++lit;
        Handle& handle = field<Handle>(pin, kPinGrace);
        const float* const place = virt<float*>(pin, 4);
        LOG_INFO("[map] grace %u, row %d, layers %u, at %.0f %.0f: %s", pin_grace(pin), handle.id,
                 fn<uint8_t(void*)>(addr::kGraceLayers)(&handle), place[0], place[1], utf8(name_of(&handle)).c_str());
        return true;
    });
    LOG_INFO("[map] %d graces on the map, %d lit", n, lit);
}

void run_job() {
    const int job = g_job.exchange(0);
    if (!job) return;
    uint8_t* const popup = popup_menu();
    void* const model = popup ? field<void*>(popup, kPopupViewModel) : nullptr;
    if (!model) {
        LOG_INFO("[map] No menus yet");
    } else if (job == 1) {
        field<uint8_t>(popup, kPopupOpenMap) = 1;
    } else {
        list_graces(model);
    }
}

}  // namespace

// ---------------------------------------------------------------- the module
bool install() {
    // The first position, the list and the effect stand alone: one that is not the expected code leaves the others.
    g_screen = reinterpret_cast<ScreenFn*>(addr::detour(addr::kMapScreen, reinterpret_cast<void*>(&hk_screen)));
    if (!g_screen) LOG_ERROR("[map] The map cannot open on a teammate's grace: not the expected game code");
    g_may_underground =
        reinterpret_cast<UndergroundFn*>(addr::detour(addr::kMapUnderground, reinterpret_cast<void*>(&hk_underground)));
    if (!g_may_underground) LOG_ERROR("[map] A teammate's grace underground is shown on the surface: not the expected game code");
    // The rows go in last: what draws, places and marks them stands by then.
    g_draw = reinterpret_cast<DrawFn*>(addr::detour(addr::kMapRowDraw, reinterpret_cast<void*>(&hk_draw)));
    g_list_start = reinterpret_cast<ListStartFn*>(addr::detour(addr::kMapListStart, reinterpret_cast<void*>(&hk_list_start)));
    g_mark = reinterpret_cast<MarkFn*>(addr::detour(addr::kMapMark, reinterpret_cast<void*>(&hk_mark)));
    g_unmark = reinterpret_cast<MarkFn*>(addr::detour(addr::kMapUnmark, reinterpret_cast<void*>(&hk_unmark)));
    if (g_draw && g_list_start && g_mark && g_unmark) {
        g_rows = reinterpret_cast<RowsFn*>(addr::detour(addr::kMapRows, reinterpret_cast<void*>(&hk_rows)));
    }
    if (!g_rows) LOG_ERROR("[map] No teammates in the list of graces: not the expected game code");
    const bool on_map = install_marks();
    if (!on_map) LOG_ERROR("[map] No teammates on the map's graces: not the expected game code");
    const bool marks = addr::mid_hook(addr::kMultiplayMarks, &on_marks);
    if (!marks) LOG_ERROR("[map] Travelling by map stays forbidden in a session: not the expected game code");
    g_talk = reinterpret_cast<TalkFn*>(addr::detour(addr::kTalkMultiplayer, reinterpret_cast<void*>(&hk_talk)));
    if (!g_talk) LOG_ERROR("[map] The menu of a grace stays shut in a session: not the expected game code");
    return g_screen && g_may_underground && g_rows && on_map && marks && g_talk;
}

void feed(bool session, bool held, const std::vector<Mate>& mates, uint32_t offer) {
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_mates = mates;
        g_offer = offer;
        renew_marks();
    }
    g_unmarked = session || g_test_session;
    if (g_held.exchange(session && held) != (session && held)) {
        LOG_INFO("[map] Travel is %s", g_held ? "shut: we are in the fight with an invader" : "open again");
    }
    if (FPSU_DIAGNOSTICS) run_job();
}

void set_shut(bool (*shut)(uint32_t flag)) { g_shut = shut; }

std::wstring grace_name(uint32_t grace) {
    if (!grace || !addr::kGraceByEntity) return {};
    // In the first moments of a start the game has neither its tables nor its texts, and panics when asked: a friend's world
    // that is open already has its last grace in the friend's words, which we read in our first tick. Asked again later.
    if (!peek::global(addr::kSoloParamRepository) || !peek::global(addr::kMsgRepository)) return {};
    Handle handle;
    const int entity = static_cast<int>(grace);
    fn<void*(void*, const int*)>(addr::kGraceByEntity)(&handle, &entity);
    return name_of(&handle);
}

uint32_t grace_area(uint32_t grace) {
    constexpr size_t kRowGroup = 0x14;  // BonfireWarpParam: bonfireSubCategoryId
    if (!grace || !addr::kGraceByEntity || !peek::global(addr::kSoloParamRepository)) return 0;
    Handle handle;
    const int entity = static_cast<int>(grace);
    fn<void*(void*, const int*)>(addr::kGraceByEntity)(&handle, &entity);
    return handle.row ? peek::value<uint32_t>(reinterpret_cast<uintptr_t>(handle.row) + kRowGroup, 0) : 0;
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "mapscreen", 9) != 0 || (line[9] && line[9] != ' ')) return false;
    const std::string what = line[9] ? line + 10 : "";
    const size_t space = what.find(' ');
    const std::string verb = what.substr(0, space), rest = space == std::string::npos ? "" : what.substr(space + 1);
    if (verb == "mate" && rest.rfind(' ') != std::string::npos) {
        const size_t at = rest.rfind(' ');
        std::lock_guard<std::mutex> lock(g_lock);
        g_test_mates.push_back({wide(rest.substr(0, at)), static_cast<uint32_t>(std::strtoul(rest.c_str() + at, nullptr, 10))});
        std::snprintf(reply, size, "mapscreen: %zu invented teammates", g_test_mates.size());
    } else if (verb == "offer" && !rest.empty()) {
        char* end = nullptr;
        const uint32_t grace = static_cast<uint32_t>(std::strtoul(rest.c_str(), &end, 10));
        const double seconds = end && *end ? std::atof(end) : 20.0;
        std::lock_guard<std::mutex> lock(g_lock);
        g_test_offer = grace;
        g_test_offer_end = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000);
        std::snprintf(reply, size, "mapscreen: the travel to %u can be followed for %.0f s", grace, seconds);
    } else if (verb == "session" && !rest.empty()) {
        g_test_session = std::atoi(rest.c_str()) != 0;
        std::snprintf(reply, size, "mapscreen: %s", g_test_session ? "as if in a session of ours" : "as it is");
    } else if (verb == "clear") {
        std::lock_guard<std::mutex> lock(g_lock);
        g_test_mates.clear();
        g_test_offer = 0;
        g_test_session = false;
        std::snprintf(reply, size, "mapscreen: no inventions");
    } else if (verb == "open" || verb == "graces") {
        g_job = verb == "open" ? 1 : 2;
        std::snprintf(reply, size, "mapscreen: %s in the next tick", verb.c_str());
    } else if (what.empty()) {
        std::snprintf(reply, size,
                      "mapscreen: %d maps opened, the last on the grace %u (0: as the game does); our rows went into %d "
                      "lists and were drawn %d times; effect 4271 kept off %d times, talk scripts let in %d times; %zu teammates, "
                      "travel to follow: %u; the underground: %s; on the map: %d portraits, %d names; a living boss's grace left out %d times",
                      g_screens.load(), g_opened_on.load(), g_fills.load(), g_drawn.load(), g_effects_kept_off.load(),
                      g_talks_let_in.load(), mates().size(), offer(), g_underground ? "shown for a teammate's grace" : "as the game has it",
                      g_icons_given.load(), g_lines_given.load(), g_kept_shut.load());
    } else {
        std::snprintf(reply, size, "mapscreen [mate NAME ENTITY | offer ENTITY [S] | session 0|1 | clear | open | graces]");
    }
    return true;
}

}  // namespace coop::mapscreen
