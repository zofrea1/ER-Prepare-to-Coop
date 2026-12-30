// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "homerules.h"

#include "flagtable.h"
#include "signway.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <utility>

namespace coop::homerules {
namespace {

constexpr double kSameDeed = 10.0;   // both games run the script of one deed: the later one within this time
constexpr double kTakenBack = 3.0;  // a script that puts a state on again does so in the same frame, or a few later
constexpr double kGivenFor = 60.0;   // from a payment to the last mark of that talk: a line or two are spoken in between
constexpr double kStaysAstray = 3.0;  // what a script writes can come in two messages; between them a story may look alike

struct Row {
    uint32_t flag, by;
    uint16_t first, count;
};
#include "homelinks.inc"
struct Paid {
    uint32_t flag, own;
};
struct Stay {
    uint32_t flag;
    uint8_t why;
};
#include "hometable.inc"
struct Bought {
    uint32_t flag, event;
};
struct StoryPay {
    uint32_t event, person;
};
#include "takes.inc"
struct Deeds {
    uint32_t flag, event;
    uint16_t first, count;
};
struct Asker {
    uint32_t flag;  // or the talk
    uint16_t first, count;
};
struct Shows {
    uint32_t flag;  // a person's first
    uint32_t shown;
    bool on;
};
struct Along {
    uint32_t flag, other;
};
struct Beside {
    uint32_t flag;  // a person's first
    uint32_t shown, lot;
};
struct Fights {
    uint32_t flag;  // a person's first
    uint32_t stands, step, gone;
};
struct Until {
    uint32_t flag;  // a person's first
    uint32_t until, unless;
};
struct Mark {
    uint32_t flag, person;
};
#include "homestory.inc"
struct Left {
    uint32_t flag;  // a person's first
    uint32_t lot;
};
#include "persongifts.inc"

// What only Melina gives, and she never comes again once the Erdtree burns: to rise in level; the way to the Roundtable and
// its grace; the whistle for Torrent; the medallion of Rold, without which the journey would be stuck.
constexpr uint32_t kMelinas[] = {4680, 4681, 105};
constexpr uint32_t kRoundtableGrace = 71190;
constexpr uint32_t kSheGoesWith[] = {kMelinaIsGone, 9116, 13000800};
// Leda's fight: the sign was touched; the image that begins it has spoken; common 4843 has taken everybody from their places;
// Thiollier is away from his (common 4849, which asks for his steps and ends with the victory); the sword.
constexpr uint32_t kBegun = 4928, kImageSpoke = 4902, kSettled = 4924, kThiollierAway = 4900, kThiolliers[] = {4466, 4467};
constexpr uint32_t kLedasSword = 10420, kLedaFell = 4448;
// The common scripts pay who fought. What a story's own script pays is told to everybody (gifts.h).
constexpr uint32_t kFirstCommonScript = 90000000;

template <class T, size_t N>
const T* row(const T (&rows)[N], uint32_t flag) {  // the first of them
    const T* const it = std::lower_bound(rows, rows + N, flag, [](const T& a, uint32_t f) { return a.flag < f; });
    return it != rows + N && it->flag == flag ? it : nullptr;
}
// All rows of that flag, one after the other.
template <class T, size_t N, class F>
void each(const T (&rows)[N], uint32_t flag, F&& work) {
    for (const T* r = row(rows, flag); r && r != rows + N && r->flag == flag; ++r) work(*r);
}
template <size_t N>
bool one_of(const uint32_t (&list)[N], uint32_t flag) {
    return std::binary_search(std::begin(list), std::end(list), flag);
}

std::string text(const char* format, uint32_t a, uint32_t b = 0) {
    char s[160];
    std::snprintf(s, sizeof(s), format, a, b);
    return s;
}

// A flag that may go home both ways (of those that stay: Radahn's festival). A boss's goes on alone: nobody loses a victory.
bool goes_home(uint32_t flag) {
    switch (flagtable::of(flag).group) {
        case flagtable::kWorldStays:
        case flagtable::kWorldNpcStep:
        case flagtable::kWorldDeed:
        case flagtable::kOwn:
        case flagtable::kTalk:
            return true;
        default:
            return false;
    }
}

// A boss, a named event, the burning, the sealing tree.
bool a_victory(uint32_t flag) {
    return (flagtable::of(flag).group == flagtable::kWorldWitnessed && !one_of(kStorySteps, flag)) || one_of(kMain, flag);
}

bool of_a_story(uint32_t flag, const Writer& writer) {
    if (one_of(kStorySteps, flag)) return true;
    if (!goes_home(flag)) return false;
    if (person_of(flag)) return true;
    size_t n = 0;
    const flagtable::Group group = flagtable::of(flag).group;
    if (writer.by == By::Talk) return group != flagtable::kOwn && group != flagtable::kWorldStays;
    return writer.by == By::Event && story_asks(flag, writer.id, &n);
}

bool a_map(uint32_t map) {
    const uint32_t area = map >> 24;
    return area >= 10 && area < 90;
}

}  // namespace

uint32_t person_of(uint32_t flag) {
    if ((flag >= 3100 && flag < 4640) || (flag >= 4700 && flag < 4720)) return flag - flag % 20;
    if (flag >= 4720 && flag < 4820) return flag - flag % 5;
    if (flag >= 4640 && flag < 5000 && flag != kReachedTheKeep) return flag;
    return 0;
}
uint32_t flags_of(uint32_t person) { return !person || person >= 4820 || (person >= 4640 && person < 4700) ? 1 : person >= 4720 ? 5 : 20; }
bool a_step(uint32_t flag) {
    const uint32_t person = person_of(flag);
    return person && (flags_of(person) != 20 || flag - person < 18);
}

uint32_t map_of(uint32_t flag) {
    if (flag >= 1000000000) {  // 1L XX YY C DDD: m60; 2L: m61. L, the size of the tile whose script it is, is left out:
                               // XX and YY are the small tile's in every case
        const uint32_t area = flag / 1000000000 == 1 ? 60 : flag / 1000000000 == 2 ? 61 : 0;
        return area ? area << 24 | flag / 1000000 % 100 << 16 | flag / 10000 % 100 << 8 : 0;
    }
    if (flag < 10000000 || flag >= 100000000) return 0;
    return flag / 1000000 << 24 | flag / 10000 % 100 << 16;
}

bool beside(uint32_t map, uint32_t players) {
    const uint32_t area = map >> 24;
    if (!a_map(map) || players >> 24 != area) return false;
    const auto part = [](uint32_t m, int shift) { return static_cast<int>(m >> shift & 0xFF); };
    if (area != 60 && area != 61) return part(map, 16) == part(players, 16);
    const int size = 1 << (part(map, 0) % 10 & 3);  // m60_XX_YY_01 is as large as two small tiles, _02 as four
    const auto near = [size](int large, int small) { return small >= large * size - 1 && small <= large * size + size; };
    return near(part(map, 16), part(players, 16)) && near(part(map, 8), part(players, 8));
}

// (4600 to 4639 are nobody's: they are the marks of the scripts that put the people on the map, common 4600 to 4627. A mark
// comes on when its script ends, and in a person's world all of them end at once: 4603 was a death in each fight with Ensha.)
bool a_death(uint32_t flag) {
    if (flag >= 4600 && flag < 4640) return false;
    const uint32_t person = person_of(flag);
    return person && ((flags_of(person) > 1 && flag == person + 3) || one_of(kEnds, flag));
}

const std::vector<uint32_t>& always() {
    static const std::vector<uint32_t> all = [] {
        std::vector<uint32_t> out(std::begin(kEnds), std::end(kEnds));
        for (uint32_t f = 3100; f < 4820; ++f) {
            if (a_death(f) && goes_home(f) && !one_of(kEnds, f)) out.push_back(f);  // (some of the numbers are nobody's)
        }
        size_t n = 0;
        const uint32_t* const seen = flagtable::witnessed(&n);
        std::copy_if(seen, seen + n, std::back_inserter(out), a_victory);
        out.insert(out.end(), std::begin(kMain), std::end(kMain));
        std::sort(out.begin(), out.end());
        return out;
    }();
    return all;
}

const uint32_t* asks(uint32_t flag, uint32_t by, size_t* count) {
    const auto it = std::lower_bound(std::begin(kRows), std::end(kRows), Row{flag, by, 0, 0}, [](const Row& a, const Row& b) {
        return a.flag != b.flag ? a.flag < b.flag : a.by < b.by;
    });
    *count = 0;
    if (it == std::end(kRows) || it->flag != flag || it->by != by) return nullptr;
    *count = it->count;
    return kAsked + it->first;
}

const uint32_t* story_asks(uint32_t flag, uint32_t event, size_t* count) {
    const uint32_t* what = nullptr;
    *count = 0;
    each(kDeeds, flag, [&](const Deeds& d) {
        if (d.event != event) return;
        what = kStoryAsks + d.first;
        *count = d.count;
    });
    return what;
}
const uint32_t* talk_asks(uint32_t talk, size_t* count) {
    const Asker* const t = row(kTalks, talk);
    *count = t ? t->count : 0;
    return t ? kStoryAsks + t->first : nullptr;
}
const uint32_t* waited_for_by(uint32_t flag, size_t* count) {
    const Asker* const w = row(kWaits, flag);
    *count = w ? w->count : 0;
    return w ? kStoryAsks + w->first : nullptr;
}

std::vector<uint32_t> gives(uint32_t person) {
    std::vector<uint32_t> lots;
    each(kLeft, person, [&lots](const Left& l) { lots.push_back(l.lot); });
    return lots;
}
std::vector<uint32_t> leaves(uint32_t flag) {
    std::vector<uint32_t> own;
    each(kPaid, flag, [&own](const Paid& p) { own.push_back(p.own); });
    return own;
}
std::vector<Fighter> ledas_people() {
    std::vector<Fighter> out;
    for (const Fights& f : kFights) out.push_back({f.flag, f.stands});
    return out;
}
uint32_t killed_by_mark(uint32_t mark) {
    const Mark* const m = row(kMarks, mark);
    return m ? m->person : 0;
}
bool shuts_a_way(uint32_t person, const std::function<bool(uint32_t)>& home) {
    bool waits = false, gone = false;
    each(kUntil, person, [&](const Until& u) {
        waits = true;
        gone = gone || (home(u.until) && !(u.unless && home(u.unless)));
    });
    return waits && !gone;
}
const char* stays(uint32_t flag) {
    static const char* const kWhy[] = {"?", "a lift's", "a door that asks for somebody's story", "no flag tells what was paid for it",
                                       "the Frenzied Flame is each player's own choice", "the dragon has only left this place"};
    if (one_of(kSmall, flag)) return "small talk";
    const Stay* const s = row(kStays, flag);
    return s ? kWhy[s->why < std::size(kWhy) ? s->why : 0] : nullptr;
}
bool bought(uint32_t flag, uint32_t event) {
    bool yes = false;
    each(kBought, flag, [&](const Bought& b) { yes = yes || b.event == event; });
    return yes;
}

void Rules::begin() {
    end();
    on_ = true;
}
void Rules::end() {
    if (on_) {
        finish();
        look_again();
        bury(true);
        for (const auto& [person, d] : dead_) {
            bool is_so = d.fell;
            if ((!d.fell && held(person)) || (!is_so && (!w_->here(d.flag, &is_so) || !is_so))) continue;
            const uint32_t dead = is_home(d.flag) ? d.flag : 0;
            each(kBeside, person, [this, dead, &d = d](const Beside& b) {
                bool lies = !b.shown || (d.fell && b.shown == d.flag);
                if (lies || (w_->here(b.shown, &lies) && lies)) w_->fell(b.lot, dead, "what the dead leave");
            });
        }
    }
    for (const auto& [flag, owed] : owed_) {
        ++c_.unpaid;
        w_->leave(flag, true, "what it leaves was never ours: at home it can still be had");
    }
    on_ = false;
    run_ = {};
    melina_ = leda_ = false;
    refused_.clear();
    given_ = {};
    dead_.clear();
    won_.clear();
    heard_.clear();
    turns_.clear();
    wrote_.clear();
    owed_.clear();
    trails_.clear();
    turn_ = 0;
}

bool Rules::heard(uint32_t flag, bool on) const {
    const auto it = heard_.find(flag);
    return it != heard_.end() && it->second.on == on && w_->now() - it->second.at <= kSameDeed;
}

bool Rules::taken_back(uint32_t flag, bool on) {
    const double now = w_->now();
    const auto it = turns_.find(flag);
    if (it == turns_.end() || now - it->second.at > kTakenBack) {
        if (turns_.size() > 4000) turns_.clear();  // a moment's memory: no visit fills it
        Turn t{now, !on, false, false, wrote_.count(flag) != 0, {}};
        t.known = w_->home(flag, &t.home);
        if (const auto owed = owed_.find(flag); owed != owed_.end()) t.owed = owed->second;
        turns_.insert_or_assign(flag, std::move(t));
        return false;
    }
    Turn& t = it->second;
    t.at = now;
    if (on != t.here) return false;
    ++c_.again;
    const auto same = [flag](const Change& c) { return c.flag == flag; };
    run_.changes.erase(std::remove_if(run_.changes.begin(), run_.changes.end(), same), run_.changes.end());
    if (const auto dead = dead_.find(person_of(flag)); !on && dead != dead_.end() && dead->second.flag == flag) dead_.erase(dead);
    if (t.owed) {
        owed_.insert_or_assign(flag, *t.owed);
    } else {
        owed_.erase(flag);
    }
    int written = 0;
    if (t.known) put(flag, t.home, &written, "as it was: the change was taken back at once");
    if (!t.wrote) wrote_.erase(flag);
    return true;
}

bool Rules::put(uint32_t flag, bool on, int* count, const std::string& why) {
    bool home = false;
    if (!w_->home(flag, &home)) {
        ++c_.unknown;
        w_->leave(flag, on, "our own world's value cannot be read");
        return false;
    }
    if (home == on) return false;
    ++*count;
    w_->write(flag, on, why);
    wrote_.insert(flag);
    follow(flag, home);
    return true;
}

// ---------------------------------------------------------------- the dead whose things are not had
void Rules::a_trail_begins(uint32_t dead) {
    if (leda_ && row(kFights, person_of(dead))) return;
    const auto it = std::find_if(trails_.begin(), trails_.end(), [dead](const Trail& t) { return t.dead == dead; });
    if (it == trails_.end() && !is_home(dead) && w_->things_wait(dead)) trails_.push_back({dead, {}});
}

// Not of a death that has not come home, or has been taken back for good; nor when all that they left is had.
void Rules::trails_that_stay() {
    trails_.erase(std::remove_if(trails_.begin(), trails_.end(), [this](const Trail& t) {
        return (!is_home(t.dead) && (!t.off || w_->now() - t.off > kTakenBack)) || !w_->things_wait(t.dead);
    }), trails_.end());
}

// This has just been written at home, and was `was` there.
void Rules::follow(uint32_t flag, bool was) {
    if (trails_.empty() || flagtable::of(flag).group == flagtable::kOwn) return;  // (what the player has is had in any case)
    ++turn_;
    size_t n = 0, m = 0;
    const uint32_t *asked = nullptr, *waiting = waited_for_by(flag, &m);
    if (now_ && now_->writer.by == By::Talk) asked = talk_asks(now_->writer.id, &n);
    if (now_ && now_->writer.by == By::Event) {
        asked = story_asks(flag, now_->writer.id, &n);
        if (!asked) asked = asks(flag, now_->writer.id, &n);
    }
    const bool paid = paid_ || (now_ && given(now_->writer));
    trails_.erase(std::remove_if(trails_.begin(), trails_.end(), [&](Trail& t) {
        if (flag == t.dead) t.off = was ? w_->now() : 0;
        const uint32_t person = person_of(t.dead);
        const auto known = [&t](uint32_t f) {
            return std::any_of(t.before.begin(), t.before.end(), [f](const Before& b) { return b.flag == f; });
        };
        const auto of_it = [&](uint32_t f) { return f == t.dead || (person && person_of(f) == person) || known(f); };
        bool its = of_it(flag);
        each(kShows, person, [&](const Shows& s) { its = its || s.shown == flag; });
        // The run in which they died, too.
        its = its || (now_ && std::any_of(now_->changes.begin(), now_->changes.end(), [&t](const Change& c) { return c.flag == t.dead; }));
        its = its || std::any_of(asked, asked + n, of_it) || std::any_of(waiting, waiting + m, of_it);
        if (!its) return false;
        if (paid) return true;  // what this player has paid for stays, and with it the death that it asks for
        if (!known(flag)) t.before.push_back({flag, was, turn_});
        return false;
    }), trails_.end());
}

std::vector<Change> Rules::not_in_save() {
    std::vector<Before> all;
    for (const Trail& t : trails_) {
        if (is_home(t.dead) && w_->things_wait(t.dead)) all.insert(all.end(), t.before.begin(), t.before.end());
    }
    std::sort(all.begin(), all.end(), [](const Before& a, const Before& b) { return a.turn < b.turn; });
    std::vector<Change> out;
    for (const Before& b : all) {
        if (std::none_of(out.begin(), out.end(), [&b](const Change& c) { return c.flag == b.flag; })) out.push_back({b.flag, b.on});
    }
    return out;
}

// The host's world stands again as it did when this player came, and our own, which was different, has gone along with nothing
// since: it stays different. A door that was open before we came is no deed of the visit because somebody's map shut it for a
// while and opened it again.
bool Rules::as_it_was(uint32_t flag, bool on) {
    bool home = false;
    return flagtable::shared(flag) && w_->at_first(flag) == on && !wrote_.count(flag) && w_->home(flag, &home) && home != on;
}

// The numbers that talks write (their command 147): so many flags each, the first the lowest bit. One of these flags alone says
// nothing, and "it was so before we came" would leave some of them out: 5 for 4, or 13. A number goes home whole or not at all.
struct Number {
    uint32_t first, flags;
};
constexpr Number kNumbers[] = {{14009220, 10}, {1041389470, 10}, {1051439230, 5}, {1051439235, 5}};
bool of_a_number(uint32_t flag) {
    return std::any_of(std::begin(kNumbers), std::end(kNumbers), [flag](const Number& n) { return flag - n.first < n.flags; });
}

void Rules::put_paid(uint32_t flag, int* count, const std::string& why) {
    for (const uint32_t own : leaves(flag)) {
        bool have = false;
        if (w_->home(own, &have) && have) continue;
        if (w_->home(flag, &have) && have) return;  // done at home long ago
        if (owed_.insert_or_assign(flag, Owed{count, why, now_ ? std::optional<Writer>(now_->writer) : std::nullopt}).second) {
            w_->leave(flag, true, text("for now: what it leaves (%u) is not ours yet", own));
        }
        return;
    }
    owed_.erase(flag);
    if (put(flag, true, count, why) && a_victory(flag)) {
        won_.push_back(flag);
        go_along();
    }
}

void Rules::look_again() {
    if (!on_) return;
    const std::map<uint32_t, Owed> all = owed_;
    for (const auto& [flag, owed] : all) {
        a_trail_begins(flag);
        Run its;
        if (owed.by) its.writer = *owed.by, now_ = &its;
        put_paid(flag, owed.count, owed.why);
        now_ = nullptr;
    }
    bury(false);
    trails_that_stay();
    go_along();
}

// ---------------------------------------------------------------- the stories
bool Rules::same(uint32_t flag) {
    bool home = false, here = false;
    return w_->home(flag, &home) && w_->here(flag, &here) && home == here;
}

// The person stands at the same point in both worlds, as before the first change of this run: a step takes one flag off and puts
// another on, and a death may come first. While our game is in a fight that began at a sign
// only the messages tell of the host's world: they do not have the numbers of theirs that no script knows.
bool Rules::alike(uint32_t person) {
    const auto known = run_.alike.find(person);
    if (known != run_.alike.end()) return known->second;
    bool all = true;
    for (uint32_t f = person; all && f < person + flags_of(person); ++f) {
        bool here = false;
        all = !a_step(f) || same(f) || (flagtable::of(f).group == flagtable::kUnknown && !w_->here(f, &here));
    }
    return run_.alike[person] = all;
}

std::string Rules::different(const uint32_t* what, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        const uint32_t person = person_of(what[i]);
        if (person && what[i] == person + 19) {
            if (!alike(person)) return text("the person of %u stands elsewhere at home", person);
        } else if (!same(what[i])) {
            return text("%u, which it asks for, is not the same at home", what[i]);
        }
    }
    return {};
}

bool Rules::given(const Writer& writer) const {
    return writer.by == By::Talk && given_.talk && given_.talk == writer.id && w_->now() - given_.at < kGivenFor;
}

std::string Rules::unlike(uint32_t flag, const Writer& writer) {
    if (given(writer)) return {};
    const double now = w_->now();
    refused_.erase(std::remove_if(refused_.begin(), refused_.end(), [now](const Refused& r) { return now - r.at >= kStaysAstray; }),
                   refused_.end());
    if (std::any_of(refused_.begin(), refused_.end(), [&writer](const Refused& r) { return r.writer == writer; })) {
        return "what it wrote a moment ago did not go home";
    }
    // (The way to the Hold begins this fight, not its script: so the script does not ask for the flag that sent Ensha. As with the
    // fights at a sign, signway::stays_out: a friend whose own journey has not come to it has it at home when it has.)
    if (flag == signway::kEnshaFell && !is_home(signway::kEnshaComes)) return "at home Ensha is not in the Hold";
    size_t n = 0;
    const uint32_t* const what = writer.by == By::Talk    ? talk_asks(writer.id, &n)
                                 : writer.by == By::Event ? story_asks(flag, writer.id, &n)
                                                          : nullptr;
    if (!what) {
        ++c_.unknown;
        return "it is not known to set it";
    }
    return different(what, n);
}

bool Rules::dead_at_home(uint32_t flag) {
    const uint32_t person = person_of(flag);
    if (is_home(flag)) return true;
    return flag != person + 3 && (is_home(person + 3) || std::any_of(std::begin(kEnds), std::end(kEnds), [&](uint32_t f) {
               return person_of(f) == person && is_home(f);
           }));
}
bool Rules::is_home(uint32_t flag) {
    bool on = false;
    return w_->home(flag, &on) && on;
}
bool Rules::is_here(uint32_t flag) {
    bool on = false;
    return w_->here(flag, &on) && on;
}

void Rules::story(uint32_t flag, bool on, const Writer& writer) {
    if (const char* const why = stays(flag)) {
        ++c_.stays;
        return w_->leave(flag, on, why);
    }
    if (!run_.open) {
        run_.open = true;
        run_.writer = writer;
        run_.no = unlike(flag, writer);
    }
    size_t n = 0;
    const uint32_t* const waiting = waited_for_by(flag, &n);
    const uint32_t person = person_of(flag);
    if (waiting) {
        for (size_t i = 0; i < n && run_.waiting.empty(); ++i) {
            if (!alike(waiting[i])) run_.waiting = text("the person of %u waits for it, and stands elsewhere at home", waiting[i]);
        }
    } else if (person) {
        run_.person = true;
        run_.steps = run_.steps || flags_of(person) > 1;
        if (!alike(person) && run_.no.empty() && !given(writer)) run_.no = text("the person of %u stands elsewhere at home", person);
    }
    if (on && a_death(flag) && run_.no.empty() && held(person)) {
        run_.no = text("the person of %u is dead by it, and that would shut a way at home", person);
    }
    if (on && a_death(flag) && !w_->at_first(flag) && (flag == person + 3 || !dead_.count(person))) {
        dead_.insert_or_assign(person, Dead{flag, w_->now(), dead_at_home(flag)});
    }
    run_.changes.push_back({flag, on});
}

void Rules::finish() {
    if (!run_.open) return;
    const Run run = std::exchange(run_, {});
    const bool talk = run.writer.by == By::Talk;
    const std::string no = !run.no.empty() || run.person || talk ? run.no : run.waiting;
    if (!no.empty()) refused_.push_back({run.writer, w_->now()});
    const std::string who = text(talk ? "talk %u" : "event %u", run.writer.id);
    for (const auto& [flag, on] : run.changes) {
        if (on) a_trail_begins(flag);
    }
    now_ = &run;
    for (const auto& [flag, on] : run.changes) {
        if (!no.empty()) {
            ++c_.astray;
            w_->leave(flag, on, who + ": " + no);
        } else if (!run.steps && !of_a_number(flag) && as_it_was(flag, on)) {
            // (who stands alike takes the next step too, and all that comes with it)
            ++c_.old;
            w_->leave(flag, on, "it was so before we came");
        } else if (on && !talk && run.writer.id >= kFirstCommonScript) {
            put_paid(flag, &c_.story, "a story's, alike in both worlds, " + who);
        } else {
            put(flag, on, &c_.story, "a story's, alike in both worlds, " + who);
        }
    }
    now_ = nullptr;
    trails_that_stay();
}

bool Rules::held(uint32_t person) {
    return shuts_a_way(person, [this](uint32_t f) { return is_home(f); });
}

// At home common 4843 settles the fight because of 7625: the last steps of all who stand there, and once (kSettled) everybody away
// from their places in the world, Ansbach and Thiollier too. So who fell here is dead there before it, whoever did not fight
// does not stand there any more, and it takes nobody away, unless the fight has begun at home: then it has done that already,
// and all of them have come to where it ends them.
void Rules::leda_is_beaten(bool paid) {
    if (!on_ || leda_) return;
    leda_ = true;
    finish();
    // (This ends the stories of all of them, also of one who has died before.)
    trails_.erase(std::remove_if(trails_.begin(), trails_.end(), [](const Trail& t) { return row(kFights, person_of(t.dead)); }), trails_.end());
    const bool won = is_home(kLedaIsBeaten), begun = is_home(kBegun);
    for (const Fights& f : kFights) {
        const bool dead = dead_at_home(f.step);
        if (f.flag == kLeda || is_here(f.stands)) {
            dead_.insert_or_assign(f.flag, Dead{f.step, w_->now(), dead, true});
            put(f.gone, true, &c_.deaths, text("the person of %u has fallen with Leda: away from their place", f.flag));
        } else if (!won && !dead && !is_home(f.gone)) {
            put(f.stands, false, &c_.deaths, text("the person of %u was not in Leda's fight", f.flag));
        }
    }
    bury(false);
    if (won) return;
    if (!begun) {
        put(kImageSpoke, true, &c_.deaths, "Leda's fight is over: nobody begins it");
        put(kSettled, true, &c_.deaths, "Leda's fight is over: the others stay where they are");
        if (is_home(kThiolliers[0]) || is_home(kThiolliers[1])) {
            put(kThiollierAway, false, &c_.deaths, "Leda's fight is over: nothing would bring Thiollier back");
        }
    }
    put(kLedaIsBeaten, true, &c_.victories, "Leda's people are beaten");
    if (!paid) w_->give(kLedasSword, "Leda's people are beaten");
}

void Rules::bury(bool at_once) {
    const auto due = [&](const Dead& d) { return d.fell || (is_here(d.flag) && (at_once || w_->now() - d.at >= kTakenBack)); };
    // Her last step comes from the victory alone: whoever was not in the fight hears of it so.
    if (const auto leda = dead_.find(kLeda); leda != dead_.end() && leda->second.flag == kLedaFell && due(leda->second)) {
        leda_is_beaten(false);
    }
    for (const auto& [person, d] : dead_) {
        if (d.before || !due(d) || (!d.fell && held(person))) continue;
        const std::string why = text("the person of %u has died", person);
        a_trail_begins(d.flag);
        if (!is_home(d.flag)) {
            const bool killed = d.flag == person + 3;
            const uint32_t from = killed ? person : person + 5, to = killed ? person + 5 : person + 18;
            for (uint32_t f = from; f < to; ++f) {
                if (f != d.flag) put(f, false, &c_.deaths, why);
            }
            put(d.flag, true, &c_.deaths, why);
        }
        if (flags_of(person) == 20) {
            uint32_t step_home = 0, step_here = 0;
            for (uint32_t f = person + 5; f < person + 18; ++f) {
                if (is_home(f)) step_home = f;
                if (is_here(f)) step_here = f;
            }
            if (step_here > step_home && a_death(step_here)) a_trail_begins(step_here);
            for (uint32_t f = person + 5; step_here > step_home && f < person + 18; ++f) {
                put(f, is_here(f), &c_.deaths, why + ": the last step");
            }
        }
        each(kShows, person, [&](const Shows& s) {
            if (!s.on || is_here(s.shown)) put(s.shown, s.on, &c_.deaths, why + ": what shows it");
        });
    }
}

bool Rules::may_pay(uint32_t event) {
    for (const StoryPay& s : kStoryPays) {
        if (s.event != event) continue;
        if (!on_) return false;
        finish();
        const auto deed = std::find_if(std::begin(kDeeds), std::end(kDeeds), [event](const Deeds& d) { return d.event == event; });
        const bool yes = deed != std::end(kDeeds) && different(kStoryAsks + deed->first, deed->count).empty() && alike(s.person);
        run_.alike.clear();
        return yes;
    }
    return true;
}

bool Rules::may_give(uint32_t talk) {
    if (!on_) return false;
    finish();
    given_ = {};  // (each time anew)
    size_t n = 0;
    const uint32_t* const what = talk_asks(talk, &n);
    bool yes = unlike(0, {By::Talk, talk}).empty();
    for (size_t i = 0; yes && i < n; ++i) yes = !person_of(what[i]) || alike(person_of(what[i]));
    run_.alike.clear();
    if (yes) given_ = {talk, w_->now()};
    return yes;
}

// ---------------------------------------------------------------- the victories
std::string Rules::follows(uint32_t flag) {
    size_t n = 0;
    const uint32_t* before = asks(flag, 0, &n);
    for (size_t i = 0; i < n; ++i) {
        bool home = false, here = false;
        if (!w_->home(before[i], &home) || !w_->here(before[i], &here)) {
            ++c_.unknown;
            return text("it follows from %u, which cannot be read", before[i]);
        }
        if (home == here) continue;
        ++c_.apart;
        return text("it follows from %u, which is not the same at home", before[i]);
    }
    return {};
}

void Rules::victory(uint32_t flag, const char* whose) {
    if (w_->at_first(flag)) {
        ++c_.old;
        return w_->leave(flag, true, "it was so before we came");
    }
    if (const char* const why = stays(flag)) {
        ++c_.stays;
        return w_->leave(flag, true, why);
    }
    if (const std::string no = follows(flag); !no.empty()) return w_->leave(flag, true, no);
    put_paid(flag, &c_.victories, whose);
}

// Asked again and again until the visit ends: some of it the host's game sets a while after.
void Rules::go_along() {
    for (const uint32_t flag : won_) {
        each(kAlong, flag, [&](const Along& a) {
            bool here = false;
            if (w_->here(a.other, &here) && here) put(a.other, true, &c_.victories, text("it goes along with %u", flag));
        });
        if (std::find(std::begin(kSheGoesWith), std::end(kSheGoesWith), flag) == std::end(kSheGoesWith)) continue;
        for (const uint32_t f : kMelinas) put(f, true, &c_.victories, "Melina is gone for good: what she gives");
        if (melina_) continue;
        melina_ = true;
        w_->light(kRoundtableGrace, "Melina is gone for good: the way to the Roundtable");
        for (const uint32_t lot : kMelinasLots) w_->give(lot, "Melina is gone for good: what she gives");
    }
}

// ---------------------------------------------------------------- all other deeds
void Rules::deed(const Deed& d) {
    const flagtable::Group group = flagtable::of(d.flag).group;
    const bool event = d.writer.by == By::Event, own = group == flagtable::kOwn;
    if (const char* const why = stays(d.flag)) {
        ++c_.stays;
        return w_->leave(d.flag, d.on, why);
    }
    // What the player is and has goes with the player; everything else is done where the player stands.
    if (!own) {
        const uint32_t map = event && a_map(d.writer.map) ? d.writer.map : map_of(d.flag);
        uint32_t here = 0;
        if (!map || !w_->place(&here)) {
            ++c_.unknown;
            return w_->leave(d.flag, d.on, "it is not known where that was");
        }
        if (!beside(map, here)) {
            ++c_.elsewhere;
            return w_->leave(d.flag, d.on, "the player stands elsewhere");
        }
    }
    if (event) {
        size_t n = 0;
        const uint32_t* const what = asks(d.flag, d.writer.id, &n);
        if (!what) {
            ++c_.unknown;
            return w_->leave(d.flag, d.on, text("event %u is not known to set it", d.writer.id));
        }
        for (size_t i = 0; i < n; ++i) {
            if (same(what[i])) continue;
            ++c_.apart;
            return w_->leave(d.flag, d.on, text("event %u asks for %u, which is not the same at home", d.writer.id, what[i]));
        }
    } else if (own ? d.writer.by != By::Talk : d.writer.by != By::Object || group != flagtable::kWorldDeed) {
        ++c_.unknown;
        return w_->leave(d.flag, d.on, "it is not known who did it");
    }
    int* const count = own ? &c_.own : &c_.deeds;
    const std::string why = std::string(own ? "the player's own" : "an own deed") +
                            (event ? text(", event %u", d.writer.id) : own ? text(", talk %u", d.writer.id) : ", an object");
    if (!d.on) owed_.erase(d.flag);  // it was taken back before we were paid
    if (as_it_was(d.flag, d.on)) {
        ++c_.old;
        return w_->leave(d.flag, d.on, "it was so before we came");
    }
    if (d.on) return put_paid(d.flag, count, why);
    put(d.flag, false, count, why);
}

void Rules::ours(const Deed& d) {
    if (run_.open && !(run_.writer == d.writer)) finish();
    if (d.writer.by == By::Event && bought(d.flag, d.writer.id)) {
        turns_.erase(d.flag);
        Run paid;
        paid.writer = d.writer;
        now_ = &paid, paid_ = true;
        put(d.flag, d.on, &c_.bought, text("this player paid for it, event %u", d.writer.id));
        now_ = nullptr, paid_ = false;
        return;
    }
    if (!on_ || !d.flag) return;
    const bool changes = d.on != d.was;
    if (changes && goes_home(d.flag) && taken_back(d.flag, d.on)) return;
    if (a_victory(d.flag)) {
        if (changes && d.on) victory(d.flag, "a victory");
        return;
    }
    if (of_a_story(d.flag, d.writer)) {
        if (changes && (!person_of(d.flag) || a_step(d.flag))) story(d.flag, d.on, d.writer);
        return;
    }
    switch (flagtable::of(d.flag).group) {
        case flagtable::kWorldDeed:
        case flagtable::kOwn:
        case flagtable::kTalk:
            if (changes || heard(d.flag, d.on)) {
                Run one;
                one.writer = d.writer;
                now_ = &one;
                deed(d);
                now_ = nullptr;
            }
            return;
        default:
            return;
    }
}

void Rules::others(uint32_t flag, bool on, bool was, const Writer& writer) {
    if (run_.open && !(run_.writer == writer)) finish();
    if (!on_ || on == was) return;
    if (goes_home(flag) && taken_back(flag, on)) return;
    if (a_victory(flag)) {
        if (on) victory(flag, "a victory, another player's");
        return;
    }
    if (of_a_story(flag, writer)) {
        if (!person_of(flag) || a_step(flag)) story(flag, on, writer);
    } else if (flagtable::of(flag).group == flagtable::kWorldDeed) {
        if (heard_.size() > 4000) heard_.clear();  // a moment's memory: no visit fills it
        heard_[flag] = {w_->now(), on};
    }
}

}  // namespace coop::homerules
