// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "teamlogic.h"

#include "invasion.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace coop::teamlogic {

namespace {
std::string text(const char* fmt, ...) {
    char s[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(s, sizeof(s), fmt, args);
    va_end(args);
    return s;
}
}  // namespace

bool Fight::with_boss() const {
    return std::any_of(std::begin(boss), std::end(boss), [](const Boss& b) { return b.name != -1; });
}
bool Fight::shares(const Fight& o) const {
    for (const Boss& a : boss) {
        for (const Boss& b : o.boss) {
            if (a.same(b)) return true;
        }
    }
    return (invasion && invasion == o.invasion) || (sign && sign == o.sign);
}
bool Fight::equal(const Fight& o) const {
    for (int i = 0; i < kBars; ++i) {
        if (boss[i].name != o.boss[i].name || boss[i].selector != o.boss[i].selector || boss[i].block != o.boss[i].block) {
            return false;
        }
    }
    return invasion == o.invasion && sign == o.sign;
}
std::string fight_name(const Fight& f) {
    if (f.with_boss()) return text("the fight with boss %d", f.boss[0].name);
    if (f.sign) return text("the fight %u at a sign", f.sign);
    return f.invasion ? text("the fight with the invader (invasion %u)", f.invasion) : "no fight";
}

const char* phase_name(Phase p) {
    switch (p) {
        case Phase::Standing: return "standing";
        case Phase::Fallen: return "fallen";
        case Phase::Watching: return "watching the fight";
        case Phase::Ready: return "ready to reload";
        case Phase::Loading: return "loading";
    }
    return "?";
}
const char* why_name(Why w) {
    switch (w) {
        case Why::Rest: return "a rest";
        case Why::Time: return "time passed at a grace";
        case Why::Lost: return "a lost boss fight";
    }
    return "?";
}
const char* release_name(Release r) {
    switch (r) {
        case Release::Lost: return "nobody stands in the fight any more";
        case Release::Won: return "the fight is won";
        case Release::FightOff: return "the fight is over";
        case Release::Rested: return "somebody rested";
        case Release::TooLong: return "it waited ten minutes";
        case Release::SessionOver: return "the session is over";
    }
    return "?";
}

// ---------------------------------------------------------------- the session
void Team::begin(bool host, Id self) {
    show(0, "a session begins");
    active_ = true;
    host_ = host;
    self_ = self;
    host_id_ = host ? self : 0;
    synced_ = host;
    anew_ = false;
    peers_.clear();
    const Status was = own_;
    own_ = Status{};
    own_.phase = host ? Phase::Standing : Phase::Loading;
    own_.respawn = was.respawn;
    own_.respawn_flag = was.respawn_flag;
    own_.seated = was.seated;
    invasion_ = Invasion{};
    sign_ = 0;
    sign_won_ = false;
    if (host) own_.fight = bars_;
    fighters_.clear();
    begun_.clear();
    beaten_ = untold_ = Fight{};
    others_went_over_ = lost_told_ = with_all_ = all_fell_ = false;
    off_since_ = -1;
    wanted_ = started_ = marked_ = 0;
    lost_.clear();
    fought_at_ = -1e9;
    scene_since_ = -1;
    asked_.clear();
    dirty_ = true;
}

void Team::joined(Id id, bool is_host) {
    if (!active_ || !id || id == self_) return;
    peers_[id] = Peer{};
    peers_[id].here_at = g_.now();
    if (is_host) host_id_ = id;
    // The newcomer needs our state before anything else of ours; a host's holds the count of the resets.
    if (synced_) send_state(id);
}

void Team::left(Id id) {
    if (id == shown_) show(0, "they have left");
    const auto it = peers_.find(id);
    if (!active_ || it == peers_.end()) return;
    if (untold_.with_boss()) {
        const Fight f = untold_;
        untold_ = Fight{};
        tell_lost(f);
    }
    const Fight theirs = it->second.known && it->second.s.phase != Phase::Loading ? it->second.s.fight : Fight{};
    peers_.erase(it);
    g_.log(text("%s is gone; %d other player(s) here", g_.name(id).c_str(), static_cast<int>(peers_.size())));
    // The last one of a boss fight: it is lost, and nobody is left to say so. (Who is still down in it says it: LostFight.)
    const auto in_it = [&theirs](const Status& s) { return s.phase != Phase::Loading && s.fight.shares(theirs); };
    if (!theirs.with_boss() || in_it(own_) || std::any_of(peers_.begin(), peers_.end(), [&](const auto& p) {
            return p.second.known && in_it(p.second.s);
        })) {
        return;
    }
    g_.log(text("nobody is left in the fight with boss %d", theirs.boss[0].name));
    lost_here(theirs);
}

// A fight is lost that we are not in. A game that still runs it (its player stood outside) would hand it to the next one as it
// is now, the boss awake. (With a reset on its way here the boss is new in a moment anyway.)
void Team::lost_here(const Fight& f) {
    g_.fight_lost(f);
    if (own_.phase != Phase::Standing) anew_ = true;
    if (own_.phase == Phase::Standing && !bars_.shares(f) && wanted_ <= own_.reset && g_.fight_runs(f)) want_reset(Why::Lost, f);
}

void Team::end() {
    if (!active_) return;
    active_ = false;
    // The host closes the world while others fight a boss without them: those fights are lost here and now, and the boss
    // must not wait for the host awake (lost_here needs a session that lives on).
    std::vector<Fight> open = host_ ? lost_ : std::vector<Fight>{};
    for (const auto& p : peers_) {
        const Status& s = p.second.s;
        if (host_ && p.second.known && s.phase != Phase::Loading && s.fight.on()) open.push_back(s.fight);
    }
    peers_.clear();
    wanted_ = started_ = marked_ = 0;
    lost_.clear();
    asked_.clear();
    // Whatever still waited goes on: the game must not hang in a death, nor a player kneel for ever.
    scene_without("the session is over");
    if (own_.phase == Phase::Watching) release(Release::SessionOver);
    if (own_.phase == Phase::Ready) {
        go(Reload::Over);
        g_.reload_goes(Reload::Over);
    }
    bool runs = false;
    for (const Fight& f : open) {
        if (bars_.shares(f) || !g_.fight_runs(f)) continue;
        g_.fight_lost(f);
        runs = true;
    }
    if (runs && g_.in_world() && own_.phase == Phase::Standing && !own_.fight.on()) g_.reset_world();
}

void Team::send_state(Id to) {
    Message m;
    m.kind = Message::State;
    m.status = own_;
    g_.send(to, m);
    if (!to) {
        dirty_ = false;
        sent_at_ = g_.now();
    }
}

void Team::set_phase(Phase p) {
    if (p != Phase::Watching) show(0, phase_name(p));  // (the last net: whoever ends the watching has mostly said why)
    if (own_.phase == p) return;
    own_.phase = p;
    state_changed();
}

const Status* Team::host_status() const {
    if (!active_ || host_) return nullptr;
    const auto p = peers_.find(host_id_);
    return p != peers_.end() && p->second.known ? &p->second.s : nullptr;
}

void Team::message(Id from, const Message& m) {
    if (!active_ || from == self_) return;
    const auto it = peers_.find(from);
    if (it == peers_.end()) return;  // not (or no longer) one of us
    Peer& p = it->second;
    switch (m.kind) {
        case Message::State: {
            const Status was = p.s;
            const bool knew = p.known, all = everybody_down();
            p.s = m.status;
            p.known = true;
            // (a game that loads sends no marker: the wait for it begins when the player stands again)
            if (was.reset != p.s.reset || was.phase == Phase::Loading) p.reset_at = g_.now();
            if (!knew) p.first = p.marked = p.s.reset;  // a newcomer's world is as new as its first word says
            if (!knew || was.phase != p.s.phase) {
                std::string line = g_.name(from) + ": " + phase_name(p.s.phase);
                if (p.s.phase == Phase::Loading && p.s.went != Reload::None && knew && down(was.phase)) {
                    line += p.s.went == Reload::Over ? " (their world starts over)" : " (the world stays)";
                }
                if (p.s.fight.on()) line += ", " + fight_name(p.s.fight);
                g_.log(line);
            }
            if (knew && p.s.falls > was.falls) g_.teammate_died(from);
            // Somebody who was down with us has started the world over: ours starts over too.
            if (knew && down(was.phase) && p.s.phase == Phase::Loading && p.s.went == Reload::Over && down(own_.phase)) {
                others_went_over_ = true;
            }
            if (all && p.s.phase == Phase::Loading && p.s.went != Reload::None) with_all_ = true;
            // The first word of a host: a world that is loaded from here on is newer than every reset it has asked for.
            if (!synced_ && from == host_id_) {
                synced_ = true;
                own_.reset = started_ = wanted_ = marked_ = p.s.ordered;
                send_state(0);
            }
            break;
        }
        case Message::Ask:
            if (host_) ask(from, m.why, m.fight);
            break;
        case Message::Order:
            if (!host_ && from == host_id_) {
                if (m.who == self_ && m.why != Why::Lost) answered();
                take_order(m.number, m.why, m.who);
            }
            break;
        case Message::Refuse:
            if (!host_ && from == host_id_) {
                g_.log(text("our reset of the world is refused: %s fights a boss", g_.name(m.who).c_str()));
                if (answered()) scene_without("it is refused");
                else g_.refused(m.who);
            }
            break;
        case Message::LostFight:
            g_.log(text("%s: the fight with boss %d is lost", g_.name(from).c_str(), m.fight.boss[0].name));
            if (down(own_.phase) && own_.fight.shares(m.fight)) lost_told_ = true;
            if (untold_.shares(m.fight)) untold_ = Fight{};
            lost_here(m.fight);
            break;
    }
}

// ---------------------------------------------------------------- our game
// A teammate has fallen in this fight, and their death waits for its end.
bool Team::someone_waits(const Fight& f) const {
    return active_ && std::any_of(peers_.begin(), peers_.end(), [&](const auto& p) {
        return p.second.known && p.second.s.phase == Phase::Watching && p.second.s.fight.shares(f);
    });
}
void Team::set_fight(const Fight& bars) {
    const double now = g_.now();
    const bool was_held = held_;
    held_ = false;
    if (bars.on() && !bars.shares(beaten_)) {
        bars_ = last_bars_ = bars;
        bars_at_ = now;
    } else if (!bars.on() && last_bars_.on() && now - bars_at_ < kNextForm && g_.bosses_dead(last_bars_)) {
        bars_ = last_bars_;  // dead, and the game has not said that it is beaten: a cutscene, and then its next form
    } else if (!bars.on() && own_.phase == Phase::Standing && last_bars_.on() && now - bars_at_ < kTurnsTo &&
               someone_waits(last_bars_) && g_.beside(last_bars_)) {
        bars_ = last_bars_;
        held_ = true;
        if (!was_held) g_.log(text("boss %d fights nobody now: for the fallen we stand in the fight still", bars_.boss[0].name));
    } else {
        bars_ = Fight{};
        if (was_held && own_.phase == Phase::Standing) {
            g_.log(text("boss %d has turned to nobody, %.1f s: the fight is over for us", last_bars_.boss[0].name, now - bars_at_));
        }
    }
    if (bars_.on()) fight_at_ = now;
    fight_changed();
}
// One of them at most: who is at a sign's fight is in another world than the bosses and the invader, and who fights a boss is
// not in the fight with an invader. (On the way in we are in it too: whoever has fallen in there meanwhile waits for us.)
void Team::fight_changed() {
    if (down(own_.phase)) return;
    Fight f = own_.phase == Phase::Loading ? own_.fight : sign_ ? Fight{} : bars_;
    f.sign = sign_;
    if (!f.on() && own_.phase == Phase::Standing && in_invasion(own_.falls + 1)) f.invasion = invasion_.number;
    if (own_.fight.equal(f)) return;
    own_.fight = f;
    state_changed();
}
void Team::set_sign(uint32_t fight, bool won) {
    if (own_.won != (fight && won)) {
        own_.won = fight && won;
        state_changed();
        if (own_.won) g_.log(text("the fight %u at a sign is won", fight));
    }
    if (fight && fight != sign_) sign_won_ = false;
    sign_ = fight;
    fight_changed();
    hear_won();
}
void Team::set_invasion(const invasion::View& v) {
    Invasion i;
    const invasion::Fighter* const us = v.find(self_);
    i.number = v.number;
    i.on = v.on;
    i.repelled = v.outcome == invasion::Outcome::Repelled;
    i.won = v.outcome == invasion::Outcome::Won;
    i.ours = active_ && v.undecided() && us && us->fights;
    i.fell = us && us->fell;
    // The game asks about our death only when we have sunk to the ground, near three seconds after our health is out, and by
    // then the host has counted it: it is the death to come. Who has risen since is out of the fight for good.
    if (i.fell) i.fall = invasion_.fell && invasion_.number == i.number ? invasion_.fall : own_.falls + (own_.phase == Phase::Standing);
    for (const invasion::Fighter& f : v.who) {
        if (f.id != self_ && !f.invader && f.fights && !f.fell && !i.teammate) i.teammate = f.id;
    }
    invasion_ = i;
    fight_changed();
}
bool Team::with_boss() const {
    if (active_ && own_.phase != Phase::Standing) return down(own_.phase) && own_.fight.with_boss();
    return g_.now() - fight_at_ <= kFightOff;  // (a bar goes out for a moment between two forms)
}
void Team::boss_paid() { paid_ = true; }
void Team::boss_beaten() {
    paid_ = false;
    if (down(own_.phase) && own_.fight.with_boss() && g_.bosses_dead(own_.fight)) {
        if (!boss_down_) g_.log(text("boss %d is beaten while we are down", own_.fight.boss[0].name));
        boss_down_ = true;
    }
    if (last_bars_.on() && g_.bosses_dead(last_bars_)) {
        beaten_ = last_bars_;
        last_bars_ = Fight{};
        set_fight(Fight{});
    }
}
void Team::set_seated(bool seated) {
    if (own_.seated == seated) return;
    own_.seated = seated;
    state_changed();
}
void Team::set_choosing(bool on) {
    if (own_.chooses == on) return;
    own_.chooses = on;
    state_changed();
}
void Team::set_respawn(int32_t id, uint8_t flag) {
    if (own_.respawn == id && own_.respawn_flag == flag) return;
    own_.respawn = id;
    own_.respawn_flag = flag;
    state_changed();
}

// The first standing teammate who fights one of these.
Id Team::fighter(const Fight& f) const {
    for (const auto& p : peers_) {
        if (p.second.known && p.second.s.phase == Phase::Standing && p.second.s.fight.shares(f)) return p.first;
    }
    return 0;
}
Id Team::fighter_but(Id asker) const {
    if (asker != self_ && own_.phase == Phase::Standing && bars_.on()) return self_;
    for (const auto& p : peers_) {
        if (p.first != asker && p.second.known && p.second.s.phase == Phase::Standing && p.second.s.fight.with_boss()) {
            return p.first;
        }
    }
    return 0;
}
bool Team::may_rest() const { return !active_ || own_.seated || fighter_but(self_) == 0; }

bool Team::stale(Id from) const {
    if (uncounted()) return own_.phase != Phase::Loading;
    if (!active_ || !started_) return false;
    const auto it = peers_.find(from);
    if (it == peers_.end()) return false;
    const Peer& p = it->second;
    // Somebody whose first word is still under way: of which world they speak nobody knows. (One who came while the others
    // rested took a death of the old world into the new one, out of the packets that had waited for their load.)
    if (!p.known) return true;
    return p.marked < started_ && (p.s.reset < started_ || !no_marker_comes(p));
}

rests::Worlds Team::worlds() const {
    rests::Worlds w;
    w.active = active_;
    w.uncounted = uncounted();
    w.loading = own_.phase == Phase::Loading;
    w.away = sign_ != 0;
    w.begun = started_;
    w.done = own_.reset;
    for (const auto& p : peers_) {
        const Peer& o = p.second;
        // (On their way in to us nothing is told of that world yet, and what they told before may still come.)
        const bool loads = o.s.phase == Phase::Loading, apart = o.s.fight.sign != sign_ || loads;
        w.others.push_back({p.first, o.known, o.first, o.s.reset, o.marked < o.s.reset && no_marker_comes(o), apart,
                            g_.now() - o.here_at >= kFirstWord, loads, false});
    }
    return w;
}

// The marker is overdue. While we load, our game reads neither it nor the packets it stands behind: they wait for us.
bool Team::no_marker_comes(const Peer& p) const {
    return own_.phase != Phase::Loading && g_.now() - std::max(p.reset_at, stood_at_) >= kMarkerWait;
}

void Team::marker(Id from, uint32_t n) {
    const auto it = peers_.find(from);
    if (it != peers_.end() && n > it->second.marked) it->second.marked = n;
}

bool Team::somebody_chooses() const {
    return active_ && std::any_of(peers_.begin(), peers_.end(), [](const auto& p) {
        return p.second.known && p.second.s.phase == Phase::Loading && p.second.s.chooses;
    });
}

bool Team::everybody_down() const {
    return down(own_.phase) && std::all_of(peers_.begin(), peers_.end(), [this](const auto& p) {
        return p.second.known && down(p.second.s.phase) && !apart(p.second.s);
    });
}

// ---------------------------------------------------------------- deaths
bool Team::fell() {
    if (!active_) return false;
    if (own_.phase == Phase::Watching) return true;
    ++own_.falls;
    own_.went = Reload::None;
    own_.seated = false;
    own_.fight = g_.now() - fight_at_ <= kFightOff ? last_bars_ : Fight{};
    if (!own_.fight.on() && in_invasion(own_.falls)) own_.fight.invasion = invasion_.number;
    if (sign_) own_.fight = Fight{}, own_.fight.sign = sign_;
    boss_down_ = others_went_over_ = lost_told_ = with_all_ = all_fell_ = false;
    fighters_.clear();
    shown_last_ = 0;
    nobody_said_ = false;
    off_since_ = sign_over_ = -1;
    const Id stands = own_.fight.invasion ? invasion_.teammate : own_.fight.on() ? fighter(own_.fight) : 0;
    if (sign_fall_waits()) {  // (else: alone in there, the game's own way at once)
        watch_since_ = g_.now();
        g_.log(text("our death %u waits for the end of %s: %s", own_.falls, fight_name(own_.fight).c_str(),
                    sign_won_ ? "it is won" : stands ? (g_.name(stands) + " stands in it").c_str() : "the host says how it ends"));
        set_phase(Phase::Watching);
        send_state(0);
        return true;
    }
    if (stands) {
        watch_since_ = g_.now();
        fighters_.push_back(stands);
        g_.log(text("our death %u waits: %s stands in %s", own_.falls, g_.name(stands).c_str(), fight_name(own_.fight).c_str()));
    } else {
        g_.log(text("our death %u goes on: %s", own_.falls,
                    peers_.empty()     ? "nobody else is here"
                    : !own_.fight.on() ? "no fight"
                                       : ("no teammate stands in " + fight_name(own_.fight)).c_str()));
    }
    set_phase(stands ? Phase::Watching : Phase::Fallen);
    send_state(0);
    return stands != 0;
}

// First of all the camera is ours again: what follows (the banner, the fade, the load) is about our own body.
void Team::release(Release why) {
    show(0, release_name(why));
    g_.log(text("our death %u goes on: %s", own_.falls, release_name(why)));
    set_phase(Phase::Fallen);
    if (active_) send_state(0);
    g_.death_goes_on(why);
}

// The host counts, and its word ends it: we do not judge by who stands.
void Team::watch_invasion() {
    const bool ours = invasion_.number == own_.fight.invasion;
    if (ours && invasion_.repelled) return release(Release::Won);
    if (ours && invasion_.won) return release(Release::Lost);
    if (!ours || !invasion_.ours) return release(Release::FightOff);  // the invader has gone, or we were not in it after all
    if (g_.now() - watch_since_ > kWatchLimit) return release(Release::TooLong);
    choose();
}

void Team::hear_won() {
    if (!own_.fight.sign || sign_won_) return;
    sign_won_ = own_.won || std::any_of(peers_.begin(), peers_.end(), [this](const auto& p) {
        return p.second.known && p.second.s.won && p.second.s.fight.shares(own_.fight);
    });
}
bool Team::sign_company() const {
    return active_ && own_.fight.sign && std::any_of(peers_.begin(), peers_.end(), [this](const auto& p) {
        return p.second.known && p.second.s.fight.shares(own_.fight);
    });
}
bool Team::sign_fall_waits() const {
    return active_ && own_.fight.sign && (own_.phase == Phase::Watching || (own_.phase == Phase::Standing && (!host_ || sign_company() || sign_won_)));
}
bool Team::sign_goes_on() const {
    return active_ && own_.fight.sign && std::any_of(peers_.begin(), peers_.end(), [this](const auto& p) {
        return p.second.known && !down(p.second.s.phase) && p.second.s.fight.shares(own_.fight);
    });
}
// The game's own ends take us out of there, by a load: after a victory its scripts, in each game by itself; after a loss the
// host's death, and at a friend the event that it sends. So only the host's death goes on, and nobody waits for a limit while
// a friend stands. The limit is for an end that does not come.
void Team::watch_sign() {
    const double now = g_.now();
    const Status* const host = host_status();
    const bool won = sign_won_, hostless = !host_ && (!host || !host->fight.shares(own_.fight));
    if (!won && !hostless) sign_over_ = -1;
    else if (sign_over_ < 0) sign_over_ = now;
    if (sign_over_ >= 0 && now - sign_over_ > kSignEnds) return release(won ? Release::Won : Release::FightOff);
    if (!host_ || won || sign_goes_on()) {
        off_since_ = -1;
        return choose();
    }
    if (off_since_ < 0) off_since_ = now;
    if (now - off_since_ < kFightOff) return choose();
    release(Release::Lost);
}

void Team::watch() {
    if (own_.fight.sign) return watch_sign();
    if (own_.fight.invasion) return watch_invasion();
    const double now = g_.now();
    bool stands = false;
    for (const auto& p : peers_) {
        if (!p.second.known || p.second.s.phase != Phase::Standing || !p.second.s.fight.shares(own_.fight)) continue;
        stands = true;
        if (std::find(fighters_.begin(), fighters_.end(), p.first) == fighters_.end()) fighters_.push_back(p.first);
    }
    // One of them fights another boss without a pause: the next form of ours. It is our fight still.
    for (size_t i = 0; !stands && i < fighters_.size(); ++i) {
        const auto p = peers_.find(fighters_[i]);
        if (p == peers_.end() || p->second.s.phase != Phase::Standing || !p->second.s.fight.with_boss()) continue;
        stands = true;
        own_.fight = p->second.s.fight;
        state_changed();
        g_.log(text("the fight goes on with boss %d", own_.fight.boss[0].name));
    }
    if (now - watch_since_ > kWatchLimit) return release(Release::TooLong);
    if (stands) {
        off_since_ = -1;
        return choose();
    }
    // Everybody who stood in it has fallen or left: that is certain, nothing to wait for.
    const bool all_fell = std::all_of(fighters_.begin(), fighters_.end(), [this](Id id) {
        const auto p = peers_.find(id);
        return p == peers_.end() || down(p->second.s.phase);
    });
    if (all_fell && !boss_down_) return release(Release::Lost);
    if (off_since_ < 0) off_since_ = now;
    if (now - off_since_ < kFightOff || (boss_down_ && !paid_ && now - off_since_ < kPaidWait)) return choose();
    release(boss_down_ ? Release::Won : Release::FightOff);
}

// ---------------------------------------------------------------- the camera while we watch
bool Team::fights(Id who) const {
    const auto p = peers_.find(who);
    return p != peers_.end() && p->second.known && p->second.s.phase == Phase::Standing && p->second.s.fight.shares(own_.fight);
}

// Each tick while we watch: whoever is shown stays shown as long as they stand and can be shown. Only somebody who has been
// out of the fight for a while makes room for one who is in it (a bar goes out for a moment between two forms).
void Team::choose() {
    const double now = g_.now();
    if (now - watch_since_ < kShowAfter) return;
    if (!g_.in_world()) return show(0, "our own world is not loaded");
    if (shown_) {
        const auto p = peers_.find(shown_);
        const Phase phase = p != peers_.end() ? p->second.s.phase : Phase::Loading;
        if (phase != Phase::Standing) {
            show(0, phase_name(phase));
        } else if (!g_.can_show(shown_)) {
            show(0, "they do not stand on ground that is loaded here");
        } else if (fights(shown_)) {
            shown_off_ = -1;
            return;
        } else if (shown_off_ < 0) {
            shown_off_ = now;
        }
        if (shown_ && now - shown_off_ < kFightOff) return;
    }
    show_next(shown_ ? 1 : 0);
}

std::vector<Id> Team::choices() const {
    std::vector<Id> can;
    if (!active_ || own_.phase != Phase::Watching) return can;
    for (const auto& p : peers_) {
        if (p.first == shown_ || (fights(p.first) && g_.can_show(p.first))) can.push_back(p.first);
    }
    return can;
}

// Step 0: whoever comes after the one shown last.
void Team::show_next(int step) {
    if (!active_ || own_.phase != Phase::Watching || g_.now() - watch_since_ < kShowAfter || !g_.in_world()) return;
    std::vector<Id> can = choices();
    can.erase(std::remove(can.begin(), can.end(), shown_), can.end());
    if (can.empty()) {
        if (shown_ || nobody_said_) return;
        nobody_said_ = true;
        g_.log("nobody of this fight can be shown: the camera stays with us");
        g_.nobody_to_show();
        return;
    }
    const Id from = shown_ ? shown_ : shown_last_;
    const auto after = std::upper_bound(can.begin(), can.end(), from);
    const Id next = step < 0 ? (after == can.begin() ? can.back() : *(after - 1)) : (after == can.end() ? can.front() : *after);
    show(next, step ? "another one is chosen" : "");
}

// The one way to the camera. Everything that ends the watching comes through here first.
void Team::show(Id who, const char* why) {
    if (shown_ == who) return;
    if (shown_) g_.log(text("the camera leaves %s: %s", g_.name(shown_).c_str(), why));
    if (shown_) shown_last_ = shown_;
    shown_ = who;
    shown_off_ = -1;
    nobody_said_ = false;
    g_.show(who);
    if (who) g_.log(text("we watch %s", g_.name(who).c_str()));
}

// An invader is in the world, or was a moment ago: it does not start over, for their game would not do it with ours.
bool Team::invaded() const {
    return invasion_.on || own_.fight.invasion || std::any_of(peers_.begin(), peers_.end(), [](const auto& p) {
        return down(p.second.s.phase) && p.second.s.fight.invasion;
    });
}

// The answer at the door of the reload, from what is known now.
Reload Team::door() const {
    const bool invaded = this->invaded();
    if (!active_ || others_went_over_ || (peers_.empty() && !invaded)) return Reload::Over;
    const bool patient = g_.now() - ready_since_ < kDoorLimit;
    const bool all_down = everybody_down();
    if (all_down || (own_.fight.on() && !boss_down_)) {
        for (const auto& p : peers_) {
            const bool with_us = all_down || (p.second.known && down(p.second.s.phase) && p.second.s.fight.shares(own_.fight));
            if (with_us && p.second.s.phase != Phase::Ready && patient) return Reload::Wait;
        }
    }
    return all_down && !invaded ? Reload::Over : Reload::Keep;
}

Reload Team::reload_door() {
    if (!active_) return Reload::Over;
    const bool again = own_.phase == Phase::Ready;
    if (!again) {
        ready_since_ = g_.now();
        set_phase(Phase::Ready);
        send_state(0);
    }
    const Reload how = door();
    if (how == Reload::Wait) {
        if (!again) g_.log("our reload waits for the others who are down with us");
        return how;
    }
    go(how);
    return how;
}

void Team::go(Reload how) {
    g_.log(text("our reload goes: %s", how == Reload::Over ? "the world starts over" : "the world stays as it is"));
    if (how == Reload::Over) anew_ = true;
    all_fell_ = active_ && (with_all_ || everybody_down());
    if (active_ && how == Reload::Keep && own_.fight.with_boss() && !boss_down_ && !fighter(own_.fight)) {
        g_.fight_lost(own_.fight);
        anew_ = true;
        // Lost, with a teammate alive elsewhere: one of those who are down says so (the lowest id, the same in every game).
        const bool ours = !lost_told_ && std::none_of(peers_.begin(), peers_.end(), [this](const auto& p) {
            return p.first < self_ && p.second.known && p.second.s.phase == Phase::Ready && p.second.s.fight.shares(own_.fight);
        });
        if (ours) {
            tell_lost(own_.fight);
        } else if (!lost_told_) {
            untold_ = own_.fight;
        }
    }
    own_.went = how;
    set_phase(Phase::Loading);
    if (active_) send_state(0);
}
void Team::tell_lost(const Fight& f) {
    Message m;
    m.kind = Message::LostFight;
    m.fight = f;
    g_.send(0, m);
    g_.log(text("the fight with boss %d is lost", f.boss[0].name));
}

// Nobody waits, and nobody is waited for: whoever watches us sees that we stand in the fight no longer. If we were its last,
// it is lost for everybody, as if we had fallen.
Reload Team::leaves_by_item() {
    if (!active_) return Reload::Over;
    const Fight f = own_.phase == Phase::Standing ? own_.fight : Fight{};
    const bool lost = f.with_boss() && !g_.bosses_dead(f) && !fighter(f);
    const Reload how = peers_.empty() && !invaded() ? Reload::Over : Reload::Keep;
    g_.log(text("the Memory of Grace takes us away: %s", how == Reload::Over ? "the world starts over" : "the world stays as it is"));
    loading();
    if (lost) {
        g_.fight_lost(f);
        tell_lost(f);
    }
    return how;
}

void Team::going_home() {
    show(0, "we go home");
    if (down(own_.phase)) set_phase(Phase::Fallen);
}

void Team::loading() {
    if (down(own_.phase)) g_.log(text("a load begins while we are %s", phase_name(own_.phase)));
    scene_since_ = -1;  // (it takes us out of there)
    set_phase(Phase::Loading);
    own_.fight = bars_ = last_bars_ = Fight{};
    sign_won_ = false;
    if (own_.seated) own_.seated = false;
    // (Not before the host's first word: a count of the resets that is not ours yet would be taken for our world's.)
    if (active_ && synced_ && dirty_) send_state(0);
}

void Team::load_ended() {
    boss_down_ = others_went_over_ = lost_told_ = anew_ = own_.chooses = false;
    beaten_ = untold_ = Fight{};
    own_.fight = bars_;
    stood_at_ = g_.now();
    set_phase(Phase::Standing);
    fight_changed();
    if (!active_) return;
    if (synced_) send_state(0);
    run_reset();
}

// ---------------------------------------------------------------- rests
void Team::want_reset(Why why, const Fight& lost) {
    if (!active_) {
        g_.reset_world();
        return;
    }
    if (host_) return ask(self_, why, lost);
    if (!synced_) {
        g_.log(text("no reset of the world (%s): the host has not answered yet", why_name(why)));
        return;
    }
    g_.log(text("we ask the host to put the world back: %s", why_name(why)));
    Message m;
    m.kind = Message::Ask;
    m.why = why;
    m.fight = lost;
    if (why != Why::Lost) asked_.push_back(scene_since_ >= 0);  // (for a lost fight the host has no answer to whoever asked)
    g_.send(host_id_, m);
}

void Team::want_reset_for_scene() {
    if (!active_) return g_.reset_world();
    scene_since_ = g_.now();
    want_reset(Why::Rest);
    if (!host_ && !synced_) scene_without("the host cannot be asked yet");
}
// The host has answered our oldest question: was it a scene's?
bool Team::answered() {
    if (asked_.empty()) return false;
    const bool scene = asked_.front();
    asked_.pop_front();
    return scene;
}
void Team::scene_without(const char* why) {
    if (scene_since_ < 0) return;
    scene_since_ = -1;
    g_.log(text("our scene goes on without a reset of the world: %s", why));
    g_.scene_goes_on();
}

// Host.
void Team::ask(Id who, Why why, const Fight& lost) {
    if (why == Why::Lost) {
        // Several may have stood outside, and each of their games asks. An order that this one has not carried out yet puts
        // its world back too.
        const auto p = peers_.find(who);
        const uint32_t done = who == self_ ? own_.reset : p != peers_.end() ? p->second.s.reset : 0;
        const bool known = std::any_of(lost_.begin(), lost_.end(), [&](const Fight& f) { return f.shares(lost); });
        if (done < own_.ordered || known) return;
        g_.log(text("the lost fight with boss %d still runs in the game of %s", lost.boss[0].name, g_.name(who).c_str()));
        lost_.push_back(lost);
        lost_by_ = who;
        return;  // (settle_lost)
    }
    const Id fights = fighter_but(who);
    if (!fights) return order(who, why);
    g_.log(text("%s: %s is refused, %s fights a boss", g_.name(who).c_str(), why_name(why), g_.name(fights).c_str()));
    if (who == self_) {
        if (scene_since_ >= 0) return scene_without("it is refused");
        return g_.refused(fights);
    }
    Message m;
    m.kind = Message::Refuse;
    m.why = why;
    m.who = fights;
    g_.send(who, m);
}

// Host, each tick: the world is put back for a lost fight once nobody stands in a boss fight, this one or another. (A bar goes
// out for a moment between two forms.) Whoever takes the lost fight up again has it as it is, and its end is news of its own.
void Team::settle_lost() {
    const double now = g_.now();
    const auto watches = [](const Status& s) { return s.phase == Phase::Watching && s.fight.with_boss(); };
    const bool watched = watches(own_) || std::any_of(peers_.begin(), peers_.end(), [&](const auto& p) {
        return p.second.known && watches(p.second.s);
    });
    if (watched || fighter_but(0)) fought_at_ = now;
    lost_.erase(std::remove_if(lost_.begin(), lost_.end(), [this](const Fight& f) {
        const bool again = fighter(f) || (own_.phase == Phase::Standing && bars_.shares(f));
        if (again) g_.log(text("the lost fight with boss %d is taken up again", f.boss[0].name));
        return again;
    }), lost_.end());
    if (!lost_.empty() && now - fought_at_ >= kFightOff) order(lost_by_, Why::Lost);
}

void Team::order(Id who, Why why) {
    lost_.clear();  // (this one does it for them too)
    Message m;
    m.kind = Message::Order;
    m.number = ++own_.ordered;
    m.why = why;
    m.who = who;
    g_.send(0, m);
    take_order(m.number, why, who);
}

void Team::take_order(uint32_t n, Why why, Id who) {
    if (n <= wanted_) return;
    wanted_ = n;
    wanted_why_ = why;
    g_.log(text("reset %u of the world, for %s of %s%s", n, why_name(why), g_.name(who).c_str(),
                own_.phase == Phase::Loading ? ": after our load" : ""));
    g_.rested(who, why, n);
    // (Others may rest during the fight with an invader. Whoever has fallen in that waits for its end.)
    if (own_.phase == Phase::Watching && why != Why::Lost && !own_.fight.invasion && !own_.fight.sign) release(Release::Rested);
    run_reset();
}

void Team::run_reset() {
    if (started_ > own_.reset && !g_.resetting() && g_.in_world()) {
        own_.reset = started_;
        g_.log(text("reset %u is done here", started_));
        send_state(0);
    }
    if (wanted_ > started_ && own_.phase != Phase::Loading && g_.in_world() && !g_.resetting() && !own_.fight.sign && !sign_ &&
        !g_.reset_waits()) {
        started_ = wanted_;
        scene_since_ = -1;  // whoever it was for: all scripts begin anew
        g_.log(text("reset %u starts here (%s)", started_, why_name(wanted_why_)));
        g_.reset_world();
    }
}

// ---------------------------------------------------------------- each frame
// Somebody of us has begun a boss fight: whoever is not in it is told once, wherever they are.
void Team::hear_begun() {
    const double now = g_.now();
    for (const auto& p : peers_) {
        const Status& s = p.second.s;
        if (!p.second.known || s.phase != Phase::Standing || !s.fight.with_boss()) continue;
        auto it = std::find_if(begun_.begin(), begun_.end(), [&](const Begun& b) { return b.fight.shares(s.fight); });
        if (it == begun_.end()) it = begun_.insert(it, Begun{s.fight, p.first, now, -1, false});
        if (it->seen < now) it->who = p.first;
        it->fight = s.fight;
        it->seen = now;
    }
    for (Begun& b : begun_) {
        if (b.told || b.seen < now) continue;
        if (own_.fight.shares(b.fight)) b.told = true;  // ours too
        if (b.told || now - b.since < kBegunFor || own_.phase != Phase::Standing || own_.fight.with_boss()) continue;
        b.told = true;
        g_.fight_begun(b.who, b.fight);
    }
    begun_.erase(std::remove_if(begun_.begin(), begun_.end(), [&](const Begun& b) { return now - b.seen > kBegunOver; }), begun_.end());
}

void Team::tick() {
    if (!active_) return;
    if (host_) settle_lost();
    run_reset();
    if (scene_since_ >= 0 && g_.now() - scene_since_ > kSceneWait) scene_without("no answer has come");
    hear_won();
    hear_begun();
    if (own_.phase == Phase::Watching) watch();
    if (own_.phase == Phase::Ready) {
        const Reload how = door();
        if (how != Reload::Wait) {
            go(how);
            g_.reload_goes(how);
        }
    }
    if (own_.reset > marked_ && g_.mark(own_.reset)) marked_ = own_.reset;
    for (auto& p : peers_) {
        Peer& peer = p.second;
        if (peer.no_marker || !peer.known || peer.marked >= started_ || peer.s.reset < started_) continue;
        if (!no_marker_comes(peer)) continue;
        peer.no_marker = true;
        g_.log(text("no marker has come from %s after reset %u: their packets are taken again on their word",
                    g_.name(p.first).c_str(), started_));
    }
    if (synced_ && !peers_.empty() && (dirty_ || g_.now() - sent_at_ >= kStateEvery)) send_state(0);
}

std::vector<std::string> Team::report() const {
    std::vector<std::string> out;
    const auto line = [&](const std::string& who, const Status& s, bool known) {
        std::string l = who + ": ";
        if (!known) return l + "nothing heard yet";
        l += phase_name(s.phase);
        if (s.seated) l += ", at a grace";
        if (s.chooses) l += ", chooses where to rise";
        l += text(", deaths %u, resets done %u, last grace %d (%u)", s.falls, s.reset, s.respawn, s.respawn_flag);
        for (const Boss& b : s.fight.boss) {
            if (b.name != -1) l += text(", boss %d (%08X %08X)", b.name, b.selector, b.block);
        }
        if (s.fight.invasion || s.fight.sign) l += ", " + fight_name(s.fight) + (s.won ? ", won" : "");
        return l;
    };
    if (!active_) return {"no session"};
    out.push_back(text("%s, resets asked for %u, begun here %u", host_ ? "host" : "guest", wanted_, started_));
    out.push_back(line("me", own_, true));
    for (const auto& p : peers_) out.push_back(line(g_.name(p.first), p.second.s, p.second.known));
    return out;
}

}  // namespace coop::teamlogic
