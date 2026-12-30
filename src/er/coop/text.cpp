// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The twin of src/ds3/coop/text.cpp (text.h). The notice is Dark Souls III's machine: CS::SummonMsgQueue holds four lines
// and drops a new one in a load or under a more important one (845410), and CS::FeSummonMessageView shows them (8C59D0).
// Other than there: a line is shown several times running, as on Dark Souls 1, the game asks one function whether a
// network notice is to be left out, and the text fields read HTML.
#include "text.h"

#include "../addr.h"
#include "game.h"
#include "hook.h"
#include "notices.h"
#include "rows.h"
#include "peek.h"
#include "rules.h"
#include "spirittext.h"

#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "fpsu_buildcfg.h"  // FPSU_DIAGNOSTICS

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>

namespace coop::text {

namespace {

// ---------------------------------------------------------------- the message repository
// The tables of an item's texts, as the game's getters ask them (D13430, D133B0, D13260): two of the game's, one for each
// download.
constexpr uint32_t kGoodsName[] = {0x6F, 0x0A, 0x13F, 0x1A3};
constexpr uint32_t kGoodsInfo[] = {0x6E, 0x14, 0x140, 0x1A4};
constexpr uint32_t kGoodsCaption[] = {0x64, 0x18, 0x141, 0x1A5};

std::atomic<const wchar_t* (*)(uint32_t, Fmg)> g_item_text{nullptr};
std::atomic<const wchar_t* (*)(uint32_t)> g_own_text{nullptr};
std::atomic<const wchar_t* (*)(uint32_t)> g_item_note{nullptr};
// GR_MenuText 331305, "YOU DIED": the banner of a death (FeTextEffectParam 5 and 50).
constexpr uint32_t kMenuText = 0xC8, kYouDied = 331305;
std::atomic<const wchar_t*> g_death_text{nullptr};
// GoodsDialog 20000070, "Return to your world?" (goods 103), in the tables its getter asks (D132E0).
constexpr uint32_t kGoodsDialog[] = {0x29, 0x14A, 0x1AE}, kLeaveQuestion = 20000070;
std::atomic<const wchar_t*> g_leave_question{nullptr};

using MessageFn = const wchar_t*(__fastcall*)(uintptr_t repository, uint32_t zero, uint32_t category, int32_t id);
MessageFn g_message = nullptr;

// The game's description of an item with our sentence in front, made once and kept: the game holds on to the address. (Made
// again if the game has another text for it; the first one stays, another thread may be reading it.)
struct Noted {
    const wchar_t* game;
    std::wstring text;
};
constexpr uint32_t kLowIds = 256, kHighIds[] = {2160, 2190};  // the items that can have one
std::atomic<const Noted*> g_noted[kLowIds + std::size(kHighIds)];
size_t place_of(uint32_t id) {
    return id < kLowIds ? id : kLowIds + (std::find(std::begin(kHighIds), std::end(kHighIds), id) - std::begin(kHighIds));
}

const wchar_t* with_note(uint32_t id, const wchar_t* game) {
    const auto fn = g_item_note.load(std::memory_order_acquire);
    const size_t at = place_of(id);
    const wchar_t* const note = fn && game && *game && at < std::size(g_noted) ? fn(id) : nullptr;
    if (!note) return game;
    const Noted* n = g_noted[at].load(std::memory_order_acquire);
    if (!n || n->game != game) {
        n = new Noted{game, std::wstring(note) + L"\n\n" + game};
        g_noted[at].store(n, std::memory_order_release);
    }
    return n->text.c_str();
}

// The three texts that say no spirit can be called in multiplayer: TutorialBody 301550, and the descriptions of goods 9111
// (the same text, to be read again later) and 8158 (the Spirit Calling Bell). Made once and kept, as above.
constexpr uint32_t kTutorialBody[] = {0xD0, 0x178, 0x1DC};
constexpr uint32_t kSpiritTutorial = 301550, kSpiritAbout = 9111, kSpiritBell = 8158;
std::atomic<bool> g_spirits{false};
std::atomic<const Noted*> g_spirit_text[3];

const wchar_t* with_spirits(int which, const wchar_t* game, const wchar_t* about) {
    if (!g_spirits.load(std::memory_order_relaxed) || !game || !*game || !about) return game;
    const Noted* n = g_spirit_text[which].load(std::memory_order_acquire);
    if (!n || n->game != game) {
        n = new Noted{game, which == 2 ? spirittext::bell(game, about) : spirittext::tutorial(game)};
        g_spirit_text[which].store(n, std::memory_order_release);
        LOG_INFO("[coop] Texts: that no spirit can be called in multiplayer (%s) is %s",
                 which == 0 ? "the tutorial" : which == 1 ? "goods 9111" : "the Spirit Calling Bell",
                 n->text.empty() ? "not said where it is expected: the game's text stays" : "left out");
    }
    return n->text.empty() ? game : n->text.c_str();
}

Fmg kind_of(uint32_t category) {
    auto in = [category](const uint32_t (&list)[4]) { return std::find(list, list + 4, category) != list + 4; };
    return in(kGoodsName) ? Fmg::GoodsName : in(kGoodsInfo) ? Fmg::GoodsInfo : in(kGoodsCaption) ? Fmg::GoodsCaption : Fmg::Other;
}

const wchar_t* __fastcall hk_message(uintptr_t repository, uint32_t zero, uint32_t category, int32_t id) {
    const uint32_t u = static_cast<uint32_t>(id);
    const wchar_t* ours = nullptr;
    if (u >= kOwnFirst && u <= kOwnLast) {
        if (const auto fn = g_own_text.load(std::memory_order_acquire)) ours = fn(u);
    } else if (u == kYouDied && category == kMenuText) {
        ours = g_death_text.load(std::memory_order_acquire);
    } else if (u == kLeaveQuestion &&
               std::find(std::begin(kGoodsDialog), std::end(kGoodsDialog), category) != std::end(kGoodsDialog)) {
        ours = g_leave_question.load(std::memory_order_acquire);
    } else if (const auto fn = g_item_text.load(std::memory_order_acquire)) {
        const Fmg kind = kind_of(category);
        if (kind != Fmg::Other) ours = fn(u, kind);
    }
    if (ours) return ours;
    const wchar_t* const game = g_message(repository, zero, category, id);
    if (u == kSpiritTutorial) {
        const bool body = std::find(std::begin(kTutorialBody), std::end(kTutorialBody), category) != std::end(kTutorialBody);
        return body ? with_spirits(0, game, game) : game;
    }
    if (kind_of(category) != Fmg::GoodsCaption) return game;
    if (u == kSpiritAbout) return with_spirits(1, game, game);
    if (u == kSpiritBell) return with_spirits(2, game, g_message(repository, zero, category, kSpiritAbout));
    return with_note(u, game);
}

// ---------------------------------------------------------------- the game's notices about co-operators
// Which are left out: notices.h.
notices::Who g_who;

using HiddenFn = uint64_t(__fastcall*)(uint16_t row, uint8_t type);
HiddenFn g_hidden = nullptr;

uint64_t __fastcall hk_hidden(uint16_t row, uint8_t type) {
    const notices::We we = g_who.now(GetTickCount64());
    const bool hide = notices::left_out(we, row, type);
    static std::atomic<int> told{0};
    if (we != notices::We::NoSession && told.fetch_add(1) < 60) {
        LOG_INFO("[coop] The game's notice %u for a character of type %u: %s", row, type, hide ? "not shown" : "as the game does");
    }
    return hide ? 1 : g_hidden(row, type);
}

// The game begins a join's load only when no line stands in that place on the screen, so that "You are being summoned" can be
// read to the end, three times running. Ours says enough, and a load may take it.
bool __fastcall hk_line_up() {
    return g_who.now(GetTickCount64()) == notices::We::NoSession && coop::at<bool __fastcall()>(addr::kSummonLineUp)();
}

// ---------------------------------------------------------------- our lines
// CS::SummonMsgQueue, in CSFeMan.
constexpr uintptr_t kQueue = 0x62B0;
constexpr uintptr_t kShown = 0x10;    // int16: the priority of the line on the screen, -1 none
constexpr uintptr_t kCount = 0x204;   // int32: lines that wait
constexpr uintptr_t kFirst = 0x208;   // the first of them; its priority: int16 at +8
constexpr uintptr_t kRepeat = 0x278;  // int32: how many times running a line is shown, 3
constexpr int16_t kOurs = 99;         // kNoticeShow's priority, the least important
// The menus: CSMenuMan's +8 (-> +5Eh: a load), +1Ch the menus that are open.
constexpr uintptr_t kLoad = 0x5E;
constexpr uintptr_t kMenusOpen = 0x1C;
constexpr uint32_t kMenusThatCount = 0xFFFFFFCB;

struct Line {
    std::wstring text;
    int times = 1;
    ULONGLONG at = 0;
    bool passing = false;
};
std::deque<Line> g_lines;  // not given to the game yet
constexpr size_t kMost = 16;
constexpr ULONGLONG kWaitMost = 120000;  // a line that could not be shown within two minutes is old news (it is in the log)
// The line the game has from us, until it has been on the screen for kSeen: a load or a notice of the game's can still
// take it. Then it waits here again, in front.
constexpr ULONGLONG kSeen = 1500;
Line g_given;
enum class Given { No, Waits, Up } g_state = Given::No;
ULONGLONG g_up_at = 0;
int32_t g_repeat = 0;     // the game's own number, while ours stands there
bool g_showing = false;   // the line on the screen is ours

uintptr_t object(const addr::Site& single) {
    uintptr_t p = 0;
    return read_ptr(coop::va(single), &p) && p > 0x10000 ? p : 0;
}
uintptr_t queue() {
    const uintptr_t man = object(addr::kCSFeMan);
    return man ? man + kQueue : 0;
}

struct Look {
    int16_t shown = -1;
    int32_t waiting = 0;
    int16_t first = -1;
};
bool look(uintptr_t q, Look* out) {
    if (!q || !read(q + kShown, &out->shown) || !read(q + kCount, &out->waiting)) return false;
    uintptr_t first = 0;
    if (out->waiting > 0 && (!read_ptr(q + kFirst, &first) || !first || !read(first + 8, &out->first))) return false;
    return true;
}

// Why the game would throw a line of ours away now; null: it would take it.
const char* must_wait(uintptr_t q, const Look& l) {
    if (!game::in_game()) return "no character";
    if (!q) return "no screen for it";
    if ((l.shown >= 0 && l.shown < kOurs) || (l.waiting > 0 && l.first < kOurs)) return "a notice of the game's";
    const uintptr_t menus = object(addr::kCSMenuMan), fade = object(addr::kCSFade);
    uintptr_t state = 0;
    uint8_t load = 0;
    if (!menus || !read_ptr(menus + 8, &state) || !state || !read(state + kLoad, &load) || !load) return nullptr;
    if (!fade) return "a load";
    __try {
        if (coop::at<int __fastcall(uintptr_t, int)>(addr::kFadeDone)(fade, 2)) return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return "a load";
}

// The queue copies the text's address, not its letters: they stay where they are, for more lines than it can hold.
const wchar_t* keep(const std::wstring& s) {
    static wchar_t kept[8][1024];
    static int next = 0;
    wchar_t* const to = kept[next++ % 8];
    wcsncpy_s(to, 1024, s.c_str(), _TRUNCATE);
    return to;
}
bool give(const wchar_t* text) {
    alignas(16) uint8_t string[0x38] = {};
    __try {
        coop::at<void* __fastcall(void*)>(addr::kNoticeText)(string);
        std::memcpy(string, &text, sizeof(text));
        return coop::at<bool __fastcall(void*, uint8_t)>(addr::kNoticeShow)(string, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LOG_ERROR("[coop] A line could not be shown: exception %08lX", GetExceptionCode());
        return false;
    }
}

// How many times running the line on the screen is shown: ours by its importance, the game's as ever.
void set_repeat(uintptr_t q, bool ours) {
    if (ours == g_showing) return;
    if (ours) {
        if (!read(q + kRepeat, &g_repeat)) return;
        write(q + kRepeat, &g_given.times, sizeof(int32_t));
    } else if (g_repeat > 0) {
        write(q + kRepeat, &g_repeat, sizeof(int32_t));
    }
    g_showing = ours;
}

// What became of the line the game has from us.
void watch(uintptr_t q, const Look& l) {
#if FPSU_DIAGNOSTICS
    static ULONGLONG stands_since = 0;  // how long a line of ours stands, for so many times
    static int stands_times = 0;
    if (l.shown == kOurs && !stands_since) {
        stands_since = GetTickCount64();
        stands_times = g_given.times;
    } else if (l.shown != kOurs && stands_since) {
        LOG_INFO("[diag] The line stood %.2f s, asked for %d time(s)", (GetTickCount64() - stands_since) / 1000.0, stands_times);
        stands_since = 0;
    }
#endif
    if (l.shown != kOurs) set_repeat(q, false);
    if (g_state == Given::No) return;
    const ULONGLONG t = GetTickCount64();
    if (l.shown == kOurs) {
        if (g_state == Given::Waits) {
            g_state = Given::Up;
            g_up_at = t;
            set_repeat(q, true);
            // (without its words: a Steam name may be in them, and the log goes to others)
            LOG_INFO("[coop] A line of ours is on the screen now: %zu letters, %d time(s)", g_given.text.size(), g_given.times);
        }
        if (t - g_up_at >= kSeen) g_state = Given::No;
        return;
    }
    if (g_state == Given::Waits && l.waiting > 0 && l.first == kOurs) return;
    if (g_state == Given::Up && l.shown < 0 && !must_wait(q, l)) {  // its time was over
        g_state = Given::No;
        return;
    }
    if (g_given.passing) {
        g_state = Given::No;
        return;
    }
    static int told = 0;
    if (told++ < 40) LOG_INFO("[coop] A line was taken away by a load or a notice of the game's: it is shown again");
    g_state = Given::No;
    g_lines.push_front(g_given);
}

void drop_passing() {
    g_lines.erase(std::remove_if(g_lines.begin(), g_lines.end(), [](const Line& l) { return l.passing; }), g_lines.end());
}

// One at a time: a more important notice of the game's empties the queue.
void hand_on() {
    const uintptr_t q = queue();
    Look l;
    if (q && !look(q, &l)) return;
    if (q) watch(q, l);
    const ULONGLONG t = GetTickCount64();
    while (!g_lines.empty() && t - g_lines.front().at > kWaitMost) {
        LOG_INFO("[coop] A line was not shown: it waited for two minutes");
        g_lines.pop_front();
    }
    if (g_lines.empty() || g_state != Given::No || l.shown >= 0 || l.waiting > 0) return;
    if (const char* why = must_wait(q, l)) {
        drop_passing();
        static const char* told = nullptr;
        if (why != told) LOG_INFO("[coop] Lines wait: %s", why);
        told = why;
        return;
    }
    g_given = std::move(g_lines.front());
    g_lines.pop_front();
    if (give(keep(g_given.text))) {
        g_state = Given::Waits;
    } else {
        LOG_INFO("[coop] A line was not taken by the game's notice");
    }
}

// A line stands about two seconds each time, whatever its length, and is fully lit for little more than one of them: a long
// one comes twice, or nobody can read it at ease. (Chinese, Japanese and Korean say it in half the letters.)
int times_to_read(const std::wstring& line) {
    int wide = 0;
    for (const wchar_t c : line) wide += c >= 0x2E80 ? 2 : 1;
    return wide > 50 ? 2 : 1;
}

// The game's text fields read HTML.
std::wstring plain(const std::wstring& s) {
    std::wstring out;
    for (const wchar_t c : s) {
        if (c == L'<') out += L"&lt;";
        else if (c == L'>') out += L"&gt;";
        else if (c == L'&') out += L"&amp;";
        else if (c >= L' ' || c == L'\n') out += c;
    }
    return out;
}

// The letters of the text's language against those rows.h reckons with (Japanese and its like: as they are).
double letters() {
    uint32_t language = 0;
    if (!read(coop::va(addr::kTextLanguage), &language)) return 1.0;
    return language == 0 || (language >= 6 && language <= 8) || language == 14 ? 1.0 : 0.85;
}

// ---------------------------------------------------------------- the test commands
std::mutex g_test_lock;
int g_test = 0;  // 1 a line, 2 a notice of the game's, 3 many lines, 4 the state
int g_test_a = 0, g_test_b = 0;
std::wstring g_test_line;

void raise(uint16_t row, uint8_t type) {
    __try {
        coop::at<void __fastcall(uint16_t, uint8_t, uint8_t)>(addr::kNoticeRow)(row, type, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LOG_ERROR("[coop] coopnotice row %u: exception %08lX", row, GetExceptionCode());
    }
}
void test_tick() {
    int what, a, b;
    std::wstring line;
    {
        std::lock_guard<std::mutex> lock(g_test_lock);
        what = g_test;
        a = g_test_a;
        b = g_test_b;
        line = g_test_line;
        g_test = 0;
    }
    if (what == 1) show(line, 1);
    if (what == 2) raise(static_cast<uint16_t>(a), static_cast<uint8_t>(b));
    if (what == 3) {
        for (int i = 1; i <= a; ++i) show(L"Test line " + std::to_wstring(i), i == 1 ? 3 : 1);
    }
    if (what == 4) {
        Look l;
        const bool there = look(queue(), &l);
        LOG_INFO("[diag] coopnotice state: queue %s, on the screen %d, waiting %d (first %d); ours: %zu wait, given %d; menu open %d; "
                 "notices left out: %d",
                 there ? "there" : "not there", l.shown, l.waiting, l.first, g_lines.size(), static_cast<int>(g_state),
                 menu_open(), static_cast<int>(g_who.now(GetTickCount64())));
    }
}

}  // namespace

bool install() {
    int failed = 0;
    g_message = reinterpret_cast<MessageFn>(addr::detour(addr::kMessageGet, reinterpret_cast<void*>(&hk_message)));
    if (!g_message) {
        LOG_ERROR("[coop] Texts: %s was not hooked: %s; our items and questions have no texts", addr::kMessageGet.name, last_error());
        ++failed;
    }
    g_hidden = reinterpret_cast<HiddenFn>(addr::detour(addr::kNoticeHidden, reinterpret_cast<void*>(&hk_hidden)));
    if (!g_hidden) {
        LOG_ERROR("[coop] Texts: %s was not hooked: %s; the game's notices about co-operators stay in our session",
                  addr::kNoticeHidden.name, last_error());
        ++failed;
    }
    if (!coop::rules::redirect(addr::kSummonWait, addr::kSummonLineUp, reinterpret_cast<const void*>(&hk_line_up))) {
        LOG_ERROR("[coop] Texts: a join waits until no line is on the screen");  // (nothing worse: not counted)
    }
    return failed == 0;
}

void set_item_text(const wchar_t* (*fn)(uint32_t, Fmg)) { g_item_text.store(fn, std::memory_order_release); }
void set_item_note(const wchar_t* (*fn)(uint32_t)) { g_item_note.store(fn, std::memory_order_release); }
bool gives_texts() { return g_message != nullptr; }
void set_dialog_text(const wchar_t* (*fn)(uint32_t)) { g_own_text.store(fn, std::memory_order_release); }
void set_spirits_allowed(bool allowed) { g_spirits.store(allowed, std::memory_order_relaxed); }
void set_death_text(const wchar_t* text) { g_death_text.store(text, std::memory_order_release); }
void set_leave_question(const wchar_t* text) { g_leave_question.store(text, std::memory_order_release); }

void show(const std::wstring& line, int times, bool passing) {
    if (line.empty()) return;
    if (passing) drop_passing();
    times = std::max(times, times_to_read(line));
    if (g_lines.size() >= kMost) {
        LOG_INFO("[coop] A line was not shown: %zu wait", g_lines.size());
        g_lines.pop_front();
    }
    g_lines.push_back({plain(rows::notice_rows(line, letters())), std::clamp(times, 1, 3), GetTickCount64(), passing});
    hand_on();
}

bool line_up() {
    Look l;
    return !g_lines.empty() || (look(queue(), &l) && (l.shown >= 0 || l.waiting > 0));
}

std::wstring widen(const std::string& utf8) {
    const int size = static_cast<int>(utf8.size());
    const int n = size ? MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0) : 0;
    std::wstring out(static_cast<size_t>(n), L' ');
    if (n) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, &out[0], n);
    return out;
}

void set_seamless_active(bool active, bool invader) {
    g_who.set(active, invader, GetTickCount64());
}

std::wstring npc_name(int id) {
    using NameFn = const wchar_t*(__fastcall*)(uintptr_t repository, int32_t id);
    const uintptr_t repository = peek::global(addr::kMsgRepository);
    if (id <= 0 || !repository || !addr::kNpcName) return {};
    const wchar_t* const name = reinterpret_cast<NameFn>(coop::va(addr::kNpcName))(repository, id);
    return name && *name && *name != L'?' ? name : L"";  // ("?NpcName?")
}

void tick() {
    test_tick();
    hand_on();
}

bool menu_open() {
    const uintptr_t menus = object(addr::kCSMenuMan);
    uint32_t open = 0;
    return menus && read(menus + kMenusOpen, &open) && (open & kMenusThatCount) != 0;
}

bool remote(const char* line, char* reply, size_t size) {
    if (std::strncmp(line, "coopnotice", 10) != 0 || (line[10] && line[10] != ' ')) return false;
    const char* const rest = line[10] ? line + 11 : "";
    int a = 0, b = notices::kCoOperator, what = 1;
    if (sscanf_s(rest, "row %d %d", &a, &b) >= 1) {
        what = 2;
    } else if (sscanf_s(rest, "burst %d", &a) == 1) {
        what = 3;
        a = std::clamp(a, 1, 20);
    } else if (std::strcmp(rest, "state") == 0) {
        what = 4;
    } else if (!*rest) {
        std::snprintf(reply, size, "coopnotice TEXT | row N [TYPE] | burst N | state");
        return true;
    }
    std::lock_guard<std::mutex> lock(g_test_lock);
    g_test = what;
    g_test_a = a;
    g_test_b = b;
    g_test_line = widen(rest);
    std::snprintf(reply, size, "coopnotice: in the next frame");
    return true;
}

}  // namespace coop::text
