// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "takehome.h"

#include "deaths.h"
#include "flagtable.h"
#include "fpsu_buildcfg.h"
#include "game.h"
#include "gracelit.h"
#include "handout.h"
#include "homegraces.h"
#include "homerules.h"
#include "leavings.h"
#include "log.h"
#include "talkrules.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace coop::takehome {
namespace {

constexpr int kLinesAFlag = 5;      // of one flag that goes to and fro; the rest is counted
[[maybe_unused]] constexpr int kLeftLines = 400;  // a visit, diagnostics builds: what does not go home

struct Write {
    uint32_t flag;
    bool on;
    std::string why;
};

constexpr double kLookAgain = 1.0;  // seconds: whether this player has been paid by now

bool (*g_mirror)(uint32_t, bool*) = nullptr;
bool (*g_at_first)(uint32_t) = nullptr;
double g_looked = 0;
bool g_stood = false;               // our player stood in their own world when we looked last
bool g_no_writes = false;
std::atomic<bool> g_on{false};
std::atomic<bool> g_hosting{false};  // our own world is open to others
std::atomic<DWORD> g_thread{0};     // the main thread, from the session's calls
std::atomic<int> g_other_threads{0};
std::vector<Write> g_waiting;       // decided, not yet written
std::unordered_map<uint32_t, bool> g_not_written;  // TestNoHomeWrites: as if it had been
std::unordered_map<uint32_t, int> g_lines;
int g_written = 0, g_failed = 0;
std::string g_said_in_save;         // what the last save of this visit had otherwise than our game
void touched(uint32_t grace);
void write_all();
[[maybe_unused]] int g_left = 0;

class Game : public homerules::Worlds {
public:
    bool home(uint32_t flag, bool* on) override {
        for (auto it = g_waiting.rbegin(); it != g_waiting.rend(); ++it) {
            if (it->flag == flag) return *on = it->on, true;
        }
        if (const auto it = g_not_written.find(flag); it != g_not_written.end()) return *on = it->second, true;
        return flagstore::get_home(flag, on);
    }
    bool here(uint32_t flag, bool* on) override {
        return flagstore::get_visited(flag, on) || (g_mirror && g_mirror(flag, on));
    }
    bool at_first(uint32_t flag) override { return g_at_first && g_at_first(flag); }
    bool place(uint32_t* map) override {
        coop::game::Place at;
        if (coop::game::loading() || !coop::game::own_place(&at)) return false;
        *map = at.map;
        return true;
    }
    double now() override { return coop::game::now(); }
    void write(uint32_t flag, bool on, const std::string& why) override { g_waiting.push_back({flag, on, why}); }
    void leave(uint32_t flag, bool on, const std::string& why) override {
#if FPSU_DIAGNOSTICS
        if (++g_left <= kLeftLines) LOG_INFO("[home] %u %s stays here: %s", flag, on ? "on" : "off", why.c_str());
#else
        (void)flag, (void)on, (void)why;
#endif
    }
    // While that lock is held too: both only write it down.
    void give(uint32_t lot, const char* why) override {
        if (g_no_writes) {
            LOG_INFO("[home] Lot %u would be ours: %s", lot, why);
        } else {
            coop::handout::give(lot, why);
        }
    }
    void fell(uint32_t lot, uint32_t dead, const char* why) override { g_no_writes ? give(lot, why) : coop::leavings::fell(lot, dead, why); }
    bool things_wait(uint32_t dead) override { return coop::leavings::wait(dead); }
    void light(uint32_t grace, const char* why) override {
        LOG_INFO("[home] Grace %u is to be ours: %s", grace, why);
        touched(grace);
    }
} g_game;
homerules::Rules g_rules(&g_game);

// What fell while we loaded, on the way here or on a trip.
void catch_up() {
    if (flagstore::visiting() <= 0 || !g_at_first) return;
    for (int turn = 0; turn < homerules::kTurns; ++turn) {
        for (const uint32_t flag : homerules::always()) {
            bool here = false, home = false;
            if (!g_game.here(flag, &here) || !here || !g_game.home(flag, &home) || home || g_at_first(flag)) continue;
            g_rules.others(flag, true, false, {});
        }
        g_rules.boundary();
    }
    write_out();
}

homerules::Writer who(const flagsync::Writer& w) {
    using homerules::By;
    const By by = w.by == flagsync::By::Script   ? By::Event
                  : w.by == flagsync::By::Talk   ? By::Talk
                  : w.by == flagsync::By::Object ? By::Object
                                                 : By::Other;
    return {by, w.id, w.map, w.slot};
}

// ---------------------------------------------------------------- graces
std::mutex g_graces_lock;
std::vector<uint32_t> g_touched;  // to be lit in the next frame
std::vector<uint32_t> g_lit;      // lit in this visit: on now, and off before it
std::vector<uint32_t> g_had;      // on before it, and put off in it

void remember(uint32_t flag, bool on) {
    const std::lock_guard<std::mutex> hold(g_graces_lock);
    const auto move = [flag](std::vector<uint32_t>* from) {
        const auto at = std::find(from->begin(), from->end(), flag);
        if (at == from->end()) return false;
        from->erase(at);
        return true;
    };
    if (on) {
        if (!move(&g_had)) g_lit.push_back(flag);
    } else if (!move(&g_lit)) {
        g_had.push_back(flag);
    }
}
std::vector<uint32_t> take(std::vector<uint32_t>* from) {
    const std::lock_guard<std::mutex> hold(g_graces_lock);
    return std::exchange(*from, {});
}

void touched(uint32_t grace) {
    const std::lock_guard<std::mutex> hold(g_graces_lock);
    g_touched.push_back(grace);
}

void light() {
    for (const uint32_t flag : take(&g_touched)) {
        bool on = false;
        if (!g_game.home(flag, &on) || on) continue;
        const char* why_not = "";
        if (g_no_writes) {
            g_not_written[flag] = true;
            LOG_INFO("[home] Grace %u would be lit", flag);
        } else if (flagstore::set_grace(flag, true, &why_not)) {
            LOG_INFO("[home] Grace %u is lit for us, here and at home", flag);
            coop::gracelit::lit(flag);
        } else {
            LOG_ERROR("[home] Grace %u was NOT lit for us: %s", flag, why_not);
            continue;
        }
        remember(flag, true);
    }
}

// Melina comes to who has lit some of eight graces: common 960 counts each, in 955 to 957, when its mark goes on in the player's own
// world. One that a visit brought home is on already when the script begins, and would never count.
void what_melina_counts() {
    constexpr uint32_t kGraces[] = {76100, 76102, 76104, 76106, 76108, 76111, 76113, 76157}, kHasCome = 951, kCount = 955, kMost = 7;
    bool come = false;
    if (g_hosting || g_no_writes || !flagstore::get(kHasCome, &come) || come) return;
    uint32_t lit = 0, counted = 0;
    for (const uint32_t flag : kGraces) lit += flagstore::taken(flag);
    for (uint32_t bit = 0; bit < 3; ++bit) counted |= uint32_t{flagstore::taken(kCount + bit)} << bit;
    lit = std::min(lit, kMost);
    if (counted >= lit) return;
    for (uint32_t bit = 0; bit < 3; ++bit) flagstore::set_in_save(kCount + bit, lit >> bit & 1);
    LOG_INFO("[home] Melina's graces: %u are lit in our own world, and %u were counted: now all are", lit, counted);
}

// A journey does not go on without what only Melina gives. Asked whenever our player begins to stand in their own world, so at
// every start of the game too: the tree may have burned at home in a game that ended before they got it.
void what_melina_owes() {
    const bool stands = !g_on && flagstore::visiting() <= 0 && coop::handout::can_take();
    if (std::exchange(g_stood, stands) || !stands) return;
    what_melina_counts();
    bool gone = false;
    if (!flagstore::get(homerules::kMelinaIsGone, &gone) || !gone) return;
    for (const uint32_t lot : homerules::kMelinasLots) {
        if (!coop::handout::has(lot)) g_game.give(lot, "Melina is gone from our own world, and we have not got it");
    }
}

// The graces of this visit that would go off again in our own world as it is written now. A victory that still waits for its pay is
// not in a save, so it counts for nothing here.
std::vector<uint32_t> not_to_stay() {
    std::vector<uint32_t> off;
    const std::lock_guard<std::mutex> hold(g_graces_lock);
    for (const uint32_t flag : g_lit) {
        std::string why;
        if (homegraces::ask(flag, &flagstore::get_home, &why) != homegraces::Answer::GoesOff) continue;
        if (!coop::deaths::own_last_grace(homegraces::row(flag)->grace)) off.push_back(flag);
    }
    return off;
}

// The visit is over. What it brought home is written by now: a boss beaten in it is beaten at home.
void judge_graces() {
    for (const uint32_t flag : take(&g_lit)) {
        std::string why;
        const homegraces::Answer answer = homegraces::ask(flag, [](uint32_t f, bool* on) { return g_game.home(f, on); }, &why);
        if (answer == homegraces::Answer::Stays) continue;
        if (answer == homegraces::Answer::Unknown) {
            LOG_ERROR("[home] Grace %u stays lit: %s", flag, why.c_str());
            continue;
        }
        const char* why_not = "";
        if (coop::deaths::own_last_grace(homegraces::row(flag)->grace)) {
            LOG_INFO("[home] Grace %u stays lit: it is our last one, though %s", flag, why.c_str());
        } else if (g_no_writes) {
            LOG_INFO("[home] Grace %u would go off again: %s", flag, why.c_str());
        } else if (flagstore::set_grace(flag, false, &why_not)) {
            LOG_INFO("[home] Grace %u, lit in this visit, is off again: %s", flag, why.c_str());
        } else {
            LOG_ERROR("[home] Grace %u is still lit: %s (%s)", flag, why_not, why.c_str());
        }
    }
}

// ---------------------------------------------------------------- our own world, open to others
std::mutex g_dead_lock;
std::vector<uint32_t> g_dead;       // people who are dead here; those of before the session among them
std::vector<uint32_t> g_just_died;  // the tick tells

void tell_of_the_dead() {
    std::vector<uint32_t> died;
    {
        const std::lock_guard<std::mutex> hold(g_dead_lock);
        died.swap(g_just_died);
        // Whoever stood beside Leda has fallen with her. The scripts give a last step only to those who had come that far.
        if (std::count(died.begin(), died.end(), homerules::kLeda)) {
            for (const homerules::Fighter& f : homerules::ledas_people()) {
                bool stands = false;
                if (std::count(g_dead.begin(), g_dead.end(), f.person) || !flagstore::get(f.stands, &stands) || !stands) continue;
                g_dead.push_back(f.person);
                died.push_back(f.person);
            }
        }
    }
    constexpr uint32_t kMillicent = 4180, kGowry = 4160;
    for (const uint32_t person : died) {
        LOG_INFO("[home] The person of %u has died here: the others get what we have had from them", person);
        for (const uint32_t lot : homerules::gives(person)) {
            if (coop::handout::has(lot)) coop::handout::tell(lot, person);
        }
        for (const uint32_t mark : {7610u, 7611u}) {
            if ((person == kMillicent || person == kGowry) && flagstore::taken(mark)) coop::handout::tell_mark(mark, person);
        }
    }
}

void end_deeds() {
    g_rules.end();  // asks once more whether we have been paid
    write_all();
    g_on = false;
    for (const Write& w : g_waiting) LOG_ERROR("[home] %u %s did NOT go home: %s", w.flag, w.on ? "on" : "off", w.why.c_str());
    g_waiting.clear();
    const homerules::Counters& c = g_rules.counters();
    LOG_INFO("[home] The visit is over: %d written, %d not possible (victories %d, stories %d, deaths %d, deeds %d, the player's "
             "own %d, paid for %d); left: %d of stories that stand elsewhere at home, %d done elsewhere, %d with something not the "
             "same at home, %d not paid to us, %d that stay, %d from before we came, %d not known, %d of other threads; %d changes "
             "were taken back at once",
             g_written, g_failed, c.victories, c.story, c.deaths, c.deeds, c.own, c.bought, c.astray, c.elsewhere, c.apart, c.unpaid,
             c.stays, c.old, c.unknown, g_other_threads.load(), c.again);
    for (const auto& [flag, n] : g_lines) {
        if (n > kLinesAFlag) LOG_INFO("[home] %u went home %d times", flag, n);
    }
}

}  // namespace

void set_up(bool (*mirror)(uint32_t flag, bool* on), bool (*at_first)(uint32_t flag)) {
    g_mirror = mirror;
    g_at_first = at_first;
    coop::handout::on_given(&look_again);
}
void no_writes(bool yes) {
    g_no_writes = yes;
    coop::handout::only_say(yes);
    if (yes) LOG_INFO("[home] TestNoHomeWrites: nothing of a visit goes into our own world in this run; the log says what would");
}

void begin() {
    g_thread = GetCurrentThreadId();
    if (g_on) return catch_up();  // a trip within the visit
    g_rules = homerules::Rules(&g_game);
    g_rules.begin();
    g_waiting.clear();
    g_not_written.clear();
    g_said_in_save.clear();
    g_lines.clear();
    g_written = g_failed = g_left = 0;
    g_other_threads = 0;
    g_on = true;
    LOG_INFO("[home] From now on what we do and see in the host's world counts in our own%s", g_no_writes ? " (a test: nothing is written)" : "");
    catch_up();
}

void end() {
    if (g_on) {
        end_deeds();
        light();
        coop::handout::shut_other_sides();
    }
    take(&g_touched);
    take(&g_had);
    judge_graces();  // (once more at home: a script may have lit one on the way)
}

InSave::InSave() {
    if (g_no_writes || GetCurrentThreadId() != g_thread) return;
    std::vector<std::pair<uint32_t, bool>> want;
    for (const uint32_t flag : not_to_stay()) want.push_back({flag, false});
    const size_t graces = want.size();
    size_t dead = 0;
    if (g_on) {
        for (const homerules::Change& c : g_rules.not_in_save()) want.push_back({c.flag, c.on}), ++dead;
        for (const gifts::Shut& s : coop::handout::other_sides()) want.push_back({s.flag, s.on});
    }
    std::string said;
    for (const auto& [flag, on] : want) {
        const bool was = flagstore::taken(flag);
        if (was == on) continue;
        back_.push_back({flag, was});
        if (flagstore::set_in_save(flag, on)) said += (said.empty() ? "" : ", ") + std::to_string(flag) + (on ? " on" : " off");
    }
    // (The game saves often: a line when it is something else.)
    if (said != g_said_in_save && !said.empty()) {
        LOG_INFO("[home] Our save is as at the visit's end: %s (%zu graces that do not stay lit, %zu flags of the dead whose things we have "
                 "not got)", said.c_str(), graces, dead);
    }
    g_said_in_save = said;
}

InSave::~InSave() {
    for (auto at = back_.rbegin(); at != back_.rend(); ++at) {
        if (flagstore::taken(at->first) == at->second) continue;
        if (!flagstore::set_in_save(at->first, at->second)) {
            LOG_ERROR("[home] After the save %u is not %s again in our own world", at->first, at->second ? "on" : "off");
        }
    }
}

bool on() { return g_on; }

void ours(const flagstore::Setting& s, const flagsync::Writer& writer) {
    if (!g_on && !homerules::bought(s.flag, writer.id)) return;
    if (GetCurrentThreadId() != g_thread) {
        ++g_other_threads;
        return;
    }
    g_rules.ours({s.flag, s.on, s.was, who(writer)});
    write_out();
}

bool may_pay(uint32_t event) { return g_rules.may_pay(event); }

bool pays(uint32_t talk, uint32_t item) {
    using talkrules::Pay;
    uint32_t flag = 0;
    const Pay pay = talkrules::pays(talk, item, &flag);
    if (pay == Pay::Own) return true;
    // Nobody hears any more of what is paid on the way home.
    if (pay == Pay::Stays || !g_on || GetCurrentThreadId() != g_thread) return false;
    if (g_no_writes) {
        LOG_INFO("[home] Talk t%09u would take something for %s: a test, so it does not", talk, pay == Pay::Wares ? "wares" : "a story");
        return false;
    }
    if (pay == Pay::Story) return g_rules.may_give(talk);
    // At once, and not behind a gift that waits: from here on the thing is gone.
    bool on = false;
    const char* why_not = "it cannot be read there";
    if (g_game.home(flag, &on) && (on || flagstore::write_home(flag, true, &why_not))) {
        LOG_INFO("[home] %u on: this player handed in what opens these wares, talk t%09u", flag, talk);
        ++g_written;
        return true;
    }
    LOG_ERROR("[home] %u was NOT written into our own world: %s", flag, why_not);
    ++g_failed;
    return false;
}

void leda_is_beaten() {
    const char* const why = !g_on ? "the visit is over" : GetCurrentThreadId() != g_thread ? "it comes on another thread" : nullptr;
    if (why) return LOG_INFO("[home] Leda's people are beaten, and nothing of it goes home: %s", why);
    LOG_INFO("[home] Leda's people are beaten: at home too");
    g_rules.leda_is_beaten(true);
    write_out();
}

bool shuts_a_way(uint32_t mark) {
    const uint32_t person = homerules::killed_by_mark(mark);
    if (!person) return false;
    if (g_on && GetCurrentThreadId() == g_thread) return g_rules.held(person);
    return homerules::shuts_a_way(person, [](uint32_t f) {
        bool on = false;
        return flagstore::get_home(f, &on) && on;
    });
}

void hosting(bool yes) {
    const std::lock_guard<std::mutex> hold(g_dead_lock);
    g_dead.clear();
    g_just_died.clear();
    for (const uint32_t flag : homerules::always()) {
        bool on = false;
        if (yes && homerules::a_death(flag) && flagstore::get(flag, &on) && on) g_dead.push_back(homerules::person_of(flag));
    }
    g_hosting = yes;
}
void changed_in_ours(uint32_t flag, bool on) {
    if (!g_hosting || !on || !homerules::a_death(flag)) return;
    const uint32_t person = homerules::person_of(flag);
    const std::lock_guard<std::mutex> hold(g_dead_lock);
    if (std::count(g_dead.begin(), g_dead.end(), person)) return;
    g_dead.push_back(person);
    g_just_died.push_back(person);
}

void others(uint32_t flag, bool on, const flagsync::Writer& writer) {
    changed_in_ours(flag, on);
    if (!g_on) return;
    bool was = false;
    const bool known = g_game.here(flag, &was);
    if (known) g_rules.others(flag, on, was, who(writer));
}

void boundary() {
    if (!g_on) return;
    g_rules.boundary();
    write_out();
}

void look_again(uint32_t) {
    if (!g_on || GetCurrentThreadId() != g_thread) return;
    g_rules.look_again();
    write_out();
}

void grace(uint32_t flag) {
    if (g_on && homegraces::is_grace(flag)) touched(flag);
}

bool lit_by_another(uint32_t flag) {
    if ((!g_on && !g_hosting) || coop::game::loading() || flagstore::persons()) return false;
    bool on = false;
    if (!g_game.home(flag, &on)) return false;
    if (on) return true;
    const char* why_not = "";
    if (g_on && g_no_writes) {
        g_not_written[flag] = true;
    } else if (!flagstore::set_grace(flag, true, &why_not)) {
        return false;
    }
    LOG_INFO("[home] Grace %u, which another player lit, %s lit for us too%s", flag, g_on && g_no_writes ? "would be" : "is",
             g_on ? ", here and at home" : "");
    if (g_on) remember(flag, true);
    return true;
}

void own_changed(uint32_t flag, bool on) {
    if (homegraces::is_grace(flag)) remember(flag, on);
}

void tick() {
    tell_of_the_dead();
    if (g_on) light();
    if (coop::game::now() - g_looked < kLookAgain) return;
    g_looked = coop::game::now();
    what_melina_owes();
    if (!g_on) return;
    g_rules.look_again();
    write_out();
}

// First the gift, then the step of the story that it belongs to: if the game ends in between, the step is made once more at
// home, and a gift that never came is had from nobody again. The end of the visit waits for nothing.
void write_out() {
    if (!g_on || !coop::handout::waits()) write_all();
}
namespace {
void write_all() {
    if (g_waiting.empty()) return;
    if (g_no_writes) {
        for (const Write& w : g_waiting) {
            g_not_written[w.flag] = w.on;
            if (++g_lines[w.flag] <= kLinesAFlag) LOG_INFO("[home] %u %s would go home: %s", w.flag, w.on ? "on" : "off", w.why.c_str());
        }
        g_waiting.clear();
        return;
    }
    if (flagstore::visiting() <= 0 || flagstore::persons()) return;  // a load, a fight that began at a sign: after it
    std::vector<Write> now;
    now.swap(g_waiting);  // a write calls the game's function, and that our hook
    for (const Write& w : now) {
        const char* why_not = "";
        if (flagstore::write_home(w.flag, w.on, &why_not)) {
            ++g_written;
            if (++g_lines[w.flag] <= kLinesAFlag) LOG_INFO("[home] %u %s: %s", w.flag, w.on ? "on" : "off", w.why.c_str());
        } else if (++g_failed <= 50) {
            LOG_ERROR("[home] %u %s was NOT written into our own world: %s (%s)", w.flag, w.on ? "on" : "off", why_not, w.why.c_str());
        }
    }
}
}  // namespace
bool writes_nothing() { return g_no_writes; }

}  // namespace coop::takehome
