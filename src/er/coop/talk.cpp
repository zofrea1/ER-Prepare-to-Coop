// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "talk.h"

#include "../addr.h"
#include "../protocol.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "peek.h"
#include "sessionpart.h"
#include "talklogic.h"
#include "team.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <map>
#include <type_traits>
#include <vector>

namespace coop::talk {
namespace {

namespace proto = coop::protocol;
using namespace coop::talklogic;

#pragma pack(push, 1)
struct TalkMsg {
    proto::Header h;
    Word word;
};
#pragma pack(pop)

// The game's talker, and its line (kLineStart).
constexpr uintptr_t kLineOf = 0x28, kTalkerOn = 0x38;
constexpr uintptr_t kTalk = 0x00, kFirst = 0x04, kPageNow = 0x08, kPause = 0x14, kWhy = 0x18, kPaused = 0x1C, kPausedSize = 0x10,
                    kSaid = 0x2D, kBegun = 0x2E, kBody = 0x38, kPerson = 0x40;
// The manager's: who speaks to our player (E9CE20 writes 92C8, 92D0, 92D8 and 92E0), and for how long it holds them after that.
constexpr uintptr_t kSpeaking = 0x92C8, kSpeakingSize = 0x1C, kSpeaker = 0x92D0, kHolds = 0x92EC;
// A character's: its handle, the one in every game, its modules; the talk module: it moves its mouth, whom it looks at.
constexpr uintptr_t kHandle = 0x08, kTeam = 0x6C, kNetHandle = 0x70, kModules = 0x190, kTalkModule = 0x50, kMouth = 0x18, kLooksAt = 0x28;
constexpr uintptr_t kMenus = 0x80, kDialog = 0x10;  // the menu manager's: the menus, and of them the open one
constexpr uintptr_t kDeadSlot = 0x508;     // ChrIns' virtual the talker asks first: it lies dead
constexpr uintptr_t kRowGesture = 0x3C;    // TalkParam talkAnimationId
constexpr uint64_t kNobody = ~0ull;
constexpr int kLogLines = 60;              // in a minute

struct Row {  // kTalkRow's
    uintptr_t at = 0;
    uint32_t id = ~0u;
    uint16_t version = 1;
    uint8_t body = 1;
};
struct News {
    Word word;
    double at = 0;
};

using TalkerFn = void __fastcall(uintptr_t talker, float seconds);
using StartFn = void __fastcall(uintptr_t line, int row, int seconds, int flag, uint8_t leaves_free, uint8_t caption);
using TurnFn = void __fastcall(uintptr_t line, const float* seconds);
using LineFn = void __fastcall(uintptr_t line);
using TextFn = void __fastcall(int text, uint8_t body, uint8_t leaves_free, uint8_t always, uint8_t caption);
using OpenFn = uint64_t __fastcall(uintptr_t fe);
using RowFn = void __fastcall(Row* out, int row, uint8_t body);
using GestureFn = int __fastcall(uintptr_t module);
TalkerFn* g_talker = nullptr;
StartFn* g_start = nullptr;
TurnFn* g_turn = nullptr;
LineFn *g_speaks = nullptr, *g_gone = nullptr;
TextFn* g_text = nullptr;
OpenFn* g_open = nullptr;
RowFn* g_row = nullptr;
GestureFn* g_gesture = nullptr;

// Everything here is on the game's main thread, but for what the behaviour script asks (hk_gesture).
bool g_session = false, g_test = false;
std::map<uint64_t, News> g_news;  // by the teammates: a line, or a page of one, that has just begun in their game
std::vector<Word> g_out;
Own g_own;
uintptr_t g_own_line = 0;
Ours g_ours;
Ear g_ear;
uintptr_t g_line = 0;       // where a teammate's line is said
int g_first = -1;           // ... the row it began with here
uint32_t g_why = 0;         // ... and what that field was before
Turn g_their_turn;
bool g_turned = false;      // the line has had its turn in this turn of its person
bool g_their_text = false;  // the last text that was put up was a teammate's line's
std::atomic<uint64_t> g_mouth{kNobody};
std::atomic<int> g_gestures{-1};
thread_local bool t_theirs = false;
thread_local int t_body = -1;
int g_logged = 0;           // in this minute
double g_log_minute = 0;

bool on() { return g_session || g_test; }
double now() { return coop::game::now(); }
bool log_more() { return ++g_logged <= kLogLines; }
void log_new_minute() {
    if (g_logged > kLogLines) LOG_INFO("[coop] Voices: %d more lines of the last minute are not in this log", g_logged - kLogLines);
    g_logged = 0;
    g_log_minute = now();
}

bool said(uintptr_t line) { return peek::value<uint8_t>(line + kSaid, 0) != 0; }
uintptr_t person_of(uintptr_t line) {
    const uintptr_t man = peek::global(addr::kWorldChrMan);
    const uint64_t handle = peek::value<uint64_t>(line + kPerson, kNobody);
    return man && static_cast<uint32_t>(handle) != 0xFFFFFFFF
               ? coop::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrOfHandle)(man, &handle)
               : 0;
}
uintptr_t talk_module(uintptr_t chr) { return peek::ptr_at(peek::ptr_at(chr ? chr + kModules : 0) + kTalkModule); }
// As the game asks before it gives a person their turn, but for how far away they are.
bool there(uintptr_t chr) {
    if (!chr) return false;
    const auto dead = reinterpret_cast<bool(__fastcall*)(uintptr_t)>(peek::ptr_at(peek::ptr_at(chr) + kDeadSlot));
    return dead && !dead(chr) && coop::at<bool __fastcall(uintptr_t)>(addr::kChrInPlay)(chr);
}
uintptr_t mate_of(uint64_t who) { return who ? coop::game::player_of(who) : peek::player(); }

// A list, a shop or a box, of a person or a grace. The start menu and the map are no talk of ours: they may be open while a
// person speaks to us in passing too.
bool talk_menu() {
    if (!coop::at<bool __fastcall()>(addr::kTalkMenuOpen)()) return false;
    const uintptr_t menus = peek::ptr_at(peek::global(addr::kCSMenuMan) + kMenus);
    const uintptr_t kind = peek::ptr_at(menus ? peek::ptr_at(menus + kDialog) : 0);
    return !kind || (kind != coop::va(addr::kPauseMenuVtable) && kind != coop::va(addr::kMapMenuVtable));
}
bool our_talk() {
    const uintptr_t man = peek::global(addr::kCSWorldTalkMan), fe = peek::global(addr::kCSFeMan);
    return man && (peek::value<uint32_t>(man + kSpeaker, ~0u) != ~0u || peek::value<float>(man + kHolds, 0) > 0 || talk_menu() ||
                   (fe && !g_their_text && (g_open(fe) & 0xFF)));
}
Around around(uint64_t who, const Word& w, uintptr_t person) {
    Around a;
    a.ours = our_talk();
    a.person = there(person);
    a.alike = !w.person || peek::value<uint8_t>(person + kTeam, 0) == w.team;  // (none: the test command's)
    const uintptr_t mate = mate_of(who);
    a.mate = peek::metres_between(mate, peek::player());
    a.mate_person = peek::metres_between(mate, person);
    return a;
}

void tell(const Word& w) {
    g_out.push_back(w);
    if (log_more()) {
        LOG_INFO("[coop] Voices: t%09u %s line %d here, row %d: told", w.talk, w.kind == kEnd ? "ends" : w.kind == kPage ? "goes on with" : "says",
                 w.line, w.row);
    }
}

// ---------------------------------------------------------------- a teammate's line
void show_gesture() {
    Row row;
    const Word& w = g_ear.word();
    g_row(&row, w.row, w.body);
    g_gestures = row.version > 2 ? peek::value<int>(row.at + kRowGesture, -1) : -1;
}
void forget(bool left) {
    g_line = 0;
    g_mouth = kNobody;
    g_ear.over(left, now());
}
void close_mouth(uintptr_t line) {
    const uint8_t no = 0;
    if (const uintptr_t module = talk_module(person_of(line))) coop::write(module + kMouth, &no, 1);
}
void hush(const char* why, bool left) {
    if (!g_line) return;
    const uintptr_t line = g_line;
    if (log_more()) {
        LOG_INFO("[coop] Voices: %s's line %d of t%09u is silent here: %s", team::name(g_ear.who()).c_str(), g_ear.word().line,
                 g_ear.word().talk, why);
    }
    forget(left);
    coop::at<LineFn>(addr::kLineStop)(line);
    coop::write(line + kWhy, &g_why, 4);  // (what our game has asked of it in the meantime was not asked of a line of ours)
    close_mouth(line);
}

// The game's own start, and then everything of ours it has touched is as it was.
bool say(uintptr_t line, const Word& w, uintptr_t person, uintptr_t mate) {
    const uintptr_t man = peek::global(addr::kCSWorldTalkMan);
    uint8_t speaking[kSpeakingSize], paused[kPausedSize];
    if (!man || !coop::read(man + kSpeaking, speaking, sizeof(speaking)) || !coop::read(line + kPaused, paused, sizeof(paused))) return false;
    g_why = peek::value<uint32_t>(line + kWhy, 0);
    const int none = -1;
    coop::write(line + kPaused, &none, 4);  // (a line of ours that was broken off at this row: the start would go on with that)
    t_body = w.body;
    g_start(line, w.row, -1, -1, 1, w.caption);
    t_body = -1;
    coop::write(man + kSpeaking, speaking, sizeof(speaking));
    coop::write(line + kPaused, paused, sizeof(paused));
    if (!said(line)) return false;
    const uint8_t no = 0;
    coop::write(line + kBegun, &no, 1);  // (the game's play log is our own player's)
    const uint64_t eyes = peek::value<uint64_t>(mate + kHandle, kNobody);
    if (const uintptr_t module = talk_module(person)) coop::write(module + kLooksAt, &eyes, 8);
    g_mouth = peek::value<uint64_t>(person + kHandle, kNobody);
    return true;
}

// Many people call out by themselves when a player comes near. A teammate was there first, and their line is being said here: now our
// script begins the same one. It is not begun anew: it goes on, and is ours from here, as if our game had begun it.
bool is_theirs_already(uintptr_t line, int row, bool leaves_free) {
    return line && line == g_line && leaves_free && g_ear.word().line == row &&
           peek::value<int>(line + kPaused, -1) != row;  // (one of ours that was broken off goes on from its own page)
}
void make_it_ours(uintptr_t line) {
    if (log_more()) LOG_INFO("[coop] Voices: %s's line %d of t%09u is ours from here", team::name(g_ear.who()).c_str(), g_ear.word().line, g_ear.word().talk);
    forget(false);
    const uint8_t yes = 1;
    coop::write(line + kBegun, &yes, 1);
    const uint64_t eyes = peek::value<uint64_t>(peek::player() + kHandle, kNobody);
    if (const uintptr_t module = talk_module(person_of(line))) coop::write(module + kLooksAt, &eyes, 8);
    g_speaks(line);
}

// One of the people has their turn, and a teammate has just been told something by them.
void hear(uintptr_t line, uintptr_t person, uint64_t who, const Word& w) {
    const double t = now();
    Around a = around(who, w, person);
    a.ours = a.ours || g_ours.open(t) || (line != g_line && said(line));
    const Why why = g_ear.asks(who, w, a, t);
    if (why == Why::Hear) {
        hush("the next one", false);
        if (say(line, w, person, mate_of(who))) {
            g_line = line;
            g_first = w.row;
            g_their_turn.had(t);
            g_ear.begins(who, w);
            show_gesture();
        }
    }
    if (why != Why::Known && log_more()) {
        LOG_INFO("[coop] Voices: t%09u says line %d to %s, row %d: %s (%.0f m)", w.talk, w.line, team::name(who).c_str(), w.row,
                 why == Why::Hear && !g_line ? "there is no such row here" : text(why), a.mate);
    }
}
void hear_news(uintptr_t line) {
    const uint32_t talk = peek::value<uint32_t>(line + kTalk, 0);
    for (auto it = g_news.begin(); it != g_news.end();) {
        const Word& w = it->second.word;
        const uintptr_t person = w.talk == talk ? person_of(line) : 0;
        if (!person || (w.person && peek::value<uint64_t>(person + kNetHandle, 0) != w.person)) {
            ++it;
            continue;
        }
        const uint64_t who = it->first;
        const Word word = w;
        it = g_news.erase(it);
        hear(line, person, who, word);
    }
}

void their_turn(uintptr_t line, const float* seconds) {
    g_turned = true;
    if (peek::value<uint8_t>(line + kPause, 0)) return hush("our game breaks it off", false);
    t_theirs = true;
    t_body = g_ear.word().body;
    g_turn(line, seconds);
    t_theirs = false;
    t_body = -1;
}
void after_their_turn(uintptr_t talker, uintptr_t line, float seconds) {
    if (!g_turned) {  // too far away for the game, or somebody who is not there
        if (!peek::value<uint8_t>(talker + kTalkerOn, 0) || !there(person_of(line))) return hush("the person is not there", true);
        their_turn(line, &seconds);
        if (g_line != line) return;
        const uint8_t speaks = said(line) ? 1 : 0;
        if (const uintptr_t module = talk_module(person_of(line))) coop::write(module + kMouth, &speaks, 1);
    }
    if (!said(line)) {
        forget(false);
        close_mouth(line);
        return;
    }
    if (peek::value<int>(line + kFirst, -1) != g_first) return hush("our game has put it away", false);
    const int row = g_first + peek::value<int>(line + kPageNow, 0);
    if (row > g_ear.word().row) {
        g_ear.page(row);
        show_gesture();
    }
    g_their_turn.had(now());
}

// ---------------------------------------------------------------- the hooks
void __fastcall hk_talker(uintptr_t talker, float seconds) {
    const uintptr_t line = on() ? peek::ptr_at(talker + kLineOf) : 0;
    if (!line) return g_talker(talker, seconds);
    if (line == g_line) {
        const Why why = g_ear.goes_on(around(g_ear.who(), g_ear.word(), person_of(line)));
        if (why != Why::Hear) hush(text(why), why != Why::OurTalk);
    }
    if (!g_news.empty() && peek::value<uint8_t>(talker + kTalkerOn, 0)) hear_news(line);
    g_turned = false;
    g_talker(talker, seconds);
    if (line == g_line) after_their_turn(talker, line, seconds);
    Word w;
    if (line == g_own_line) {
        const int row = peek::value<int>(line + kFirst, -1) + peek::value<int>(line + kPageNow, 0);
        if ((g_turned || !said(line)) && g_own.turn(said(line), row, now(), &w)) tell(w);
        if (!g_own.on()) g_own_line = 0;
    }
}

void __fastcall hk_start(uintptr_t line, int row, int seconds, int flag, uint8_t leaves_free, uint8_t caption) {
    if (is_theirs_already(line, row, leaves_free != 0)) {
        make_it_ours(line);
    } else {
        hush("one of ours begins", false);
        g_start(line, row, seconds, flag, leaves_free, caption);
    }
    if (!on() || !said(line)) return;
    Word w;
    w.talk = peek::value<uint32_t>(line + kTalk, 0);
    if (ones_own(w.talk)) return;
    w.body = peek::value<uint8_t>(line + kBody, 1);
    w.caption = caption;
    const uintptr_t person = person_of(line);
    w.person = peek::value<uint64_t>(person + kNetHandle, 0);
    w.team = peek::value<uint8_t>(person + kTeam, 0);
    w.line = peek::value<int>(line + kFirst, -1);
    w.row = w.line + peek::value<int>(line + kPageNow, 0);
    if (!w.person || w.line < 0) return;
    g_own_line = line;
    if (g_own.begins(w, now(), &w)) tell(w);
}

void __fastcall hk_turn(uintptr_t line, const float* seconds) {
    if (line && line == g_line) return their_turn(line, seconds);
    g_turned = true;
    g_turn(line, seconds);
}

void __fastcall hk_speaks(uintptr_t line) {
    if (line && line == g_line) return;
    g_speaks(line);
}

void __fastcall hk_gone(uintptr_t line) {
    if (line && line == g_line) forget(true);
    if (line && line == g_own_line) {
        Word w;
        if (g_own.turn(false, 0, now(), &w)) tell(w);
        g_own_line = 0;
    }
    g_gone(line);
}

void __fastcall hk_text(int text, uint8_t body, uint8_t leaves_free, uint8_t always, uint8_t caption) {
    g_their_text = t_theirs;
    g_text(text, body, leaves_free, always, caption);
}

// "Is a talk's text up": the scripts wait for it to go before they say more. Not for a teammate's.
uint64_t __fastcall hk_open(uintptr_t fe) { return g_their_text ? 0 : g_open(fe); }

void __fastcall hk_row(Row* out, int row, uint8_t body) { g_row(out, row, t_body >= 0 ? static_cast<uint8_t>(t_body) : body); }

int __fastcall hk_gesture(uintptr_t module) {
    const int own = g_gesture(module);
    const uint64_t speaks = g_mouth.load(std::memory_order_relaxed);
    if (own != -1 || speaks == kNobody || !module) return own;
    return peek::value<uint64_t>(peek::ptr_at(module + 8) + kHandle, kNobody) == speaks ? g_gestures.load(std::memory_order_relaxed) : own;
}

// ---------------------------------------------------------------- the session
void clear() {
    hush("the session is over", true);
    g_news.clear();
    g_out.clear();
    g_own.clear();
    g_own_line = 0;
    g_ours.clear();
    g_ear.clear();
}
void part_begin(coop::session::Role, uint32_t) {
    clear();
    g_session = true;
}
void part_message(uint64_t from, uint8_t, const uint8_t* data, uint32_t size) {
    TalkMsg m;
    if (size < sizeof(m)) return;
    std::memcpy(&m, data, sizeof(m));
    const Word& w = m.word;
    if (w.kind >= kKinds || ones_own(w.talk) || !w.person || w.line < 0 || w.row < w.line) return;
    if (w.kind == kEnd) {
        const auto it = g_news.find(from);
        if (it != g_news.end() && same_line(it->second.word, w)) g_news.erase(it);
        if (g_ear.ends(from, w)) hush("it is over in their game", false);
        return;
    }
    if (w.kind == kStart && g_ear.on() && g_ear.who() == from) hush("they hear another one", false);
    if (coop::game::loading() || !coop::game::in_game()) return;
    g_news[from] = {w, now()};
}
void part_trip() { hush("we travel", true); }
void part_left(uint64_t id) {
    g_news.erase(id);
    if (g_ear.on() && g_ear.who() == id) hush("they are gone", true);
}
void part_end() {
    clear();
    log_new_minute();
    g_session = false;
}

void* put_in(const addr::Site& site, void* hook, const char** missing) {
    void* const original = *missing ? nullptr : addr::detour(site, hook);
    if (!original && !*missing) *missing = site.name;
    return original;
}

}  // namespace

bool install() {
    const char* missing = nullptr;
    const auto in = [&missing](const addr::Site& site, auto*& original, auto* hook) {
        original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(put_in(site, reinterpret_cast<void*>(hook), &missing));
    };
    // First those that change nothing alone; the part, and with it every line of ours that is told and of theirs that is heard,
    // comes only when all are in.
    in(addr::kTalkRow, g_row, &hk_row);
    in(addr::kLineText, g_text, &hk_text);
    in(addr::kTalkTextOpen, g_open, &hk_open);
    in(addr::kLineSpeaks, g_speaks, &hk_speaks);
    in(addr::kLineGone, g_gone, &hk_gone);
    in(addr::kLineTurn, g_turn, &hk_turn);
    in(addr::kLineStart, g_start, &hk_start);
    in(addr::kTalkGesture, g_gesture, &hk_gesture);
    in(addr::kTalkerTurn, g_talker, &hk_talker);
    if (missing) {
        LOG_ERROR("[coop] HOOK NOT IN: the voices (%s): what the people say is heard by the player they speak to alone: %s", missing,
                  coop::last_error());
        return false;
    }
    coop::session::Part part;
    part.name = "the voices";
    part.first = part.last = proto::kTalk;
    part.begin = &part_begin;
    part.message = &part_message;
    part.before_trip = &part_trip;
    part.left = &part_left;
    part.end = &part_end;
    coop::session::add_part(part);
    LOG_INFO("[coop] Voices: what the people say to one of us is heard by all who stand by: in");
    return true;
}

void tick() {
    if (!on() || !g_talker) return;
    const double t = now();
    if (t - g_log_minute >= 60) log_new_minute();
    g_ours.look(our_talk(), t);
    Word w;
    if (g_own_line && g_own.left(t, &w)) tell(w);
    if (g_line && g_their_turn.missed(t)) hush("the person has no turn here", true);
    for (auto it = g_news.begin(); it != g_news.end();) {
        if (t - it->second.at <= kWaits) {
            ++it;
            continue;
        }
        if (log_more()) {
            LOG_INFO("[coop] Voices: t%09u says line %d to %s: they are not here", it->second.word.talk, it->second.word.line,
                     team::name(it->first).c_str());
        }
        it = g_news.erase(it);
    }
    for (const Word& word : g_out) {
        const TalkMsg m = {{proto::kMagic, proto::kTalk}, word};
        if (g_session) coop::session::send(0, &m, sizeof(m));
    }
    g_out.clear();
}

bool command(const std::vector<std::string>& words) {
    if (words.size() == 2 && words[1] == "state") {
        const uintptr_t man = peek::global(addr::kCSWorldTalkMan);
        const Word &o = g_own.word(), &e = g_ear.word();
        LOG_INFO("[cmd] talk: %s; speaks to us %08X, a talk of ours %s; ours told: %s t%09u row %d; theirs here: %s t%09u row %d",
                 g_session ? "a session" : g_test ? "a test" : "off", man ? peek::value<uint32_t>(man + kSpeaker, ~0u) : ~0u,
                 g_talker && our_talk() ? "is open" : "is not open", g_own.on() ? "yes" : "no", o.talk, o.row, g_line ? "yes" : "no", e.talk, e.row);
        return true;
    }
    if (words.size() != 4 || words[1] != "hear" || !g_talker) return false;
    g_test = true;
    Word w;
    w.kind = kStart;
    w.body = 1;
    w.talk = std::strtoul(words[2].c_str(), nullptr, 10);
    w.line = w.row = std::atoi(words[3].c_str());
    g_news[0] = {w, now()};
    LOG_INFO("[cmd] talk: t%09u is to say row %d here, as if to a teammate where we stand", w.talk, w.row);
    return true;
}

}  // namespace coop::talk
