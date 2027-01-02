// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of src/er/coop/teamlogic.cpp: deaths, boss fights, rests and joins of two to five players over links with
// delay, first as named scenes with a known end, then at random with rules that must hold at every moment. No game.
// The scenes and the random runs are shared out over several processes side by side (kParts), each to one of them.
//   er_team_test [RUNS] [SEED]      er_team_test scene NAME [SEED]      er_team_test seed SEED     (the last two: with the log)
#include "../src/er/coop/bossmusic.h"
#include "../src/er/coop/bossrooms.h"
#include "../src/er/coop/doors.h"
#include "../src/er/coop/scalelogic.h"
#include "../src/er/coop/storyfoes.h"
#include "../src/er/coop/teamlogic.h"
#include "er_blockowners_test.h"
#include "er_blossoms_test.h"
#include "er_jolly_test.h"
#include "er_blocks_test.h"
#include "er_bodies_test.h"
#include "er_drops_test.h"
#include "er_fallensave_test.h"
#include "er_fightend_test.h"
#include "er_graces_test.h"
#include "er_graceplaces_test.h"
#include "er_home_test.h"
#include "er_invaderfall_test.h"
#include "er_killpay_test.h"
#include "er_arrival_test.h"
#include "er_arrivals_test.h"
#include "er_aimemory_test.h"
#include "er_leaving_test.h"
#include "er_box_test.h"
#include "er_load_test.h"
#include "er_graceitem_test.h"
#include "er_knell_test.h"
#include "er_resetfollow_test.h"
#include "er_type_test.h"
#include "er_frames_test.h"
#include "er_late_test.h"
#include "er_runners_test.h"
#include "er_dice_test.h"
#include "er_parries_test.h"
#include "er_players_test.h"
#include "er_mount_test.h"
#include "er_notices_test.h"
#include "er_othermods_test.h"
#include "er_guestshare_test.h"
#include "er_multiuse_test.h"
#include "er_summonlist_test.h"
#include "er_horse_test.h"
#include "er_signs_test.h"
#include "er_netrate_test.h"
#include "er_sendrate_test.h"
#include "er_startfault_test.h"
#include "er_steamguard_test.h"
#include "er_unread_test.h"
#include "er_unreadstore_test.h"
#include "../src/er/coop/sendroom.h"
#include "er_update_test.h"
#include "er_vicinity_test.h"
#include "er_visible_test.h"
#include "er_waypoint_test.h"
#include "er_worldkeep_test.h"
#include "er_deadbook_test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace coop::teamlogic;

namespace {

int g_failed = 0;
bool g_log = false;
constexpr int kParts = 8;
int g_part = 0, g_parts = 1;  // this process has every scene and seed whose number leaves g_part when divided by g_parts
constexpr char kPlayed[] = "random sessions of this part: ", kScenesPlayed[] = "scenes of this part: ";
long g_memories = 0;  // how often the Memory of Grace was used at random
long g_kneels = 0, g_alone_in = 0;  // stones of Evergaols pressed at random, and those that went on without a reset
long g_signs = 0, g_sign_won = 0, g_sign_lost = 0, g_sign_waits = 0;  // fights at a sign, their ends, who lay there and waited
long g_raids = 0, g_raid_waits = 0, g_raid_ends[2] = {};  // invasions, who waited in one, and how they went on: won, lost
std::string g_scene;

struct World;

// How a guest's part in the session ends (deaths.cpp, end_our_part): by its own wish, with the host gone, by Quit Game.
enum class Out { Leaves, Lost, Title };

struct Node : Game {
    World* w = nullptr;
    Id id = 0;
    bool host = false, here = false;
    Team team{*this};
    // the game
    bool loaded = true, alive = true;
    int fight = 0;              // the boss this player stands in front of, 0 none
    int near_to_him = 0;        // a boss of the open world (World::field) who fights nobody now, and this player stands beside him
    double near_from = 0;       // ... since when
    int fight_was = 0;
    double fight_from = 0;      // ... since when
    double has_fought() const;  // ... and for how long
    int beaten_here = 0;        // a boss that it has beaten since its last load: that one does not come back
    std::set<int> runs;         // the bosses whose fight runs in this game, whoever is in it (World::near_to)
    int fell_in = 0;            // the boss it fell to
    bool won = false;           // ... which has been beaten since
    int fight_said = 0;
    double load_ends = 0, reset_ends = 0, door_at = 0;
    bool at_door = false;
    // The death as the game runs it: its start is asked for in every frame until it has run (`started`, the game's own
    // guard, is set by the start itself), its reload once, or in every frame too when the world is `nagging`.
    coop::deaths::Doors doors;
    uintptr_t body = 1;         // another character after every load, at another address or (same_place) at this one
    bool started = false;
    uint32_t died = 0;          // how often it really has, in this visit
    bool counted = false;       // ... this death too
    // A load that is asked for begins about a second later; the world stands on until then.
    bool asked = false, recovers = false;
    double leaves_at = 0;
    // the way home
    bool going = false, title = false, home_load = false;
    double going_at = 0, home_at = 0;
    int homes = 0, titles = 0;
    std::map<Id, uint32_t> heard;   // "X has died" on this player's screen
    std::deque<double> sent;        // when its last messages went out
    // what happened
    int resets = 0, watched = 0, keeps = 0, overs = 0, refusals = 0, lost_heard = 0;
    Why reset_why = Why::Rest;
    Reload last_reload = Reload::None;
    double fell_at = -1, went_at = -1, watch_from = -1, alone_from = -1, ready_from = -1;
    std::vector<Release> releases;
    Id camera = 0;              // whom it shows, 0: this player's own body
    int shows = 0;              // how often it went to somebody
    std::set<Id> unseen;        // players on ground that is not loaded here
    coop::invasion::View view;  // the host's last word on the invasion, as it has come here
    double no_boss_since = 0;
    uint32_t epoch = 0;         // the reset whose world this game shows: what its packets are about
    // A fight at a sign (signfight.cpp): on the way in or in there; its scripts have said that it is won; when the load back
    // comes: after a victory, or after the host's death (the host's own way, and at a friend the event it sends).
    uint32_t sign = 0;
    bool in_there = false, sign_won = false, had_mark = false;
    double sees_dead_at = 0, sign_ends_at = 0, fetched_at = 0, hostless = -1;
    bool sign_unpaid = false;  // the game has counted the fight as lost by its own player's fall: the foe's end pays nothing
    uint32_t sign_number() const { return sign && !(in_there && (asked || !loaded)) ? sign : 0; }
    void sign_step();
    void leave_sign();

    double now() override;
    void send(Id to, const Message& m) override;
    bool in_world() override { return loaded && !asked; }
    bool resetting() override { return reset_ends > now(); }
    void reset_world() override;
    bool mark(uint32_t n) override;
    void death_goes_on(Release why) override;
    bool can_show(Id who) override;
    void show(Id who) override;
    void nobody_to_show() override {}
    void camera_is_ours(const char* what);
    void reload_goes(Reload how) override;
    void fight_lost(const Fight& f) override;
    bool beside(const Fight& f) override { return loaded && alive && near_to_him && near_to_him == f.boss[0].name - 900000; }
    bool fight_runs(const Fight& f) override { return loaded && runs.count(f.boss[0].name - 900000) != 0; }
    bool bosses_dead(const Fight& f) override;
    void refused(Id) override { ++refusals; }
    // The stone of an Evergaol: this player kneels until all scripts begin anew, or the ring's alone.
    double kneels = -1;
    int alone_in = 0;  // how often it was the ring's alone
    void kneel() {
        kneels = now();
        team.want_reset_for_scene();
    }
    void scene_goes_on() override;
    void teammate_died(Id who) override { ++heard[who]; }
    std::vector<std::pair<Id, int>> begun;  // "X is fighting a boss" on this player's screen
    void fight_begun(Id who, const Fight& f) override { begun.push_back({who, f.boss[0].name - 900000}); }
    void rested(Id, Why why, uint32_t) override;
    void log(const std::string& line) override {
        if (g_log) std::printf("%8.2f  %s: %s\n", now(), name(id).c_str(), line.c_str());
    }
    std::string name(Id i) override { return i ? "P" + std::to_string(i) : "nobody"; }

    void ask_load();
    void remembers();
    Reload memory = Reload::None;  // what the load of its last Memory of Grace did with the world
    void start_load(Reload how);
    void load_done();
    void die();
    bool ours() const { return here && !going; }
    uintptr_t chr() const { return loaded ? body : 0; }
    void game_death();
    void game_reload();
    void doors_tick();
    void to_door();
    Fight bars() const;
};

struct Packet {
    double at;
    Id from, to;
    bool game;       // the game's own packet, about the world of `epoch`
    bool marker;
    uint32_t epoch;
    Message m;
};

// An invader. Nothing of the team's runs in their game.
struct Raider {
    Id id = 0;
    bool here = true, alive = true;
    double came = 0, goes_at = -1;
    std::set<Id> reach;  // the players within 250 metres
};

struct World {
    double t = 0;
    std::mt19937 rng;
    std::vector<std::unique_ptr<Node>> nodes;
    std::deque<Packet> wire;
    std::map<std::pair<Id, Id>, double> last_at;  // our own channel keeps its order
    Id mute = 0;                                  // whose messages of ours do not arrive any more
    std::map<std::pair<Id, Id>, double> last_game_;
    std::map<int, std::set<Id>> near_to;          // boss -> who has it loaded, also without fighting it
    std::map<int, bool> dead;                     // boss -> its characters are dead (in every game that has them)
    std::set<int> field;                          // the bosses of the open world, whose bars go by their own fighting:
    std::map<int, std::pair<double, double>> idle;  // boss -> from when to when he fights nobody
    std::map<int, double> left_alone;             // boss -> when the last one of its fight left the session
    double fought = 0;                            // when somebody last fought, or watched
    bool nagging = false;                         // the game calls the reload's step again and again, too
    bool same_place = false;                      // the next character is made where the last one was
    double lag_min = 0.01, lag_max = 0.12;
    double dying = 0;                             // from health 0, which everybody hears of, to the game's question about the death (not at a sign)
    double turns = -1;                            // a boss of the open world turns to the next one after so long; below 0: any time
    double turns_after() { return turns >= 0 ? turns : rnd(0, 16); }
    int stale_dropped = 0, checked = 0;

    explicit World(unsigned seed) : rng(seed) {}
    double rnd(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }
    bool chance(double per_second, double dt) { return rnd(0, 1) < per_second * dt; }
    Node* node(Id id) {
        for (auto& n : nodes) {
            if (n->id == id) return n.get();
        }
        return nullptr;
    }
    // ---- the fight at a sign: whoever goes along with the host is loaded into it, and comes out of it, at a time of their own
    uint32_t signs = 0;
    double foes_died = -1, sign_lost = -1, sign_over = -1, last_words = 0;
    double all_loaded = 0;  // (on the way in the loads wait for each other: signway.h)
    void sign_begins(std::vector<Node*> who) {
        ++signs;
        ++g_signs;
        foes_died = sign_lost = sign_over = -1;
        all_loaded = t + rnd(4, 17);
        last_words = rnd(6, 30);  // (six seconds, Leda's sixteen; in the Land of Shadow the opponents speak first)
        for (Node* n : who) {
            n->ask_load();
            n->sign = signs;
            n->in_there = n->sign_won = n->sign_unpaid = false;
            n->sees_dead_at = n->sign_ends_at = n->fetched_at = 0;
            n->hostless = -1;
        }
    }
    void foes_die() {
        if (foes_died >= 0) return;
        foes_died = t;
        for (auto& n : nodes) n->sees_dead_at = t + rnd(lag_min, lag_max);
    }
    // Somebody in there stands, or is on the way in.
    bool sign_stands(const Node* but) const {
        return std::any_of(nodes.begin(), nodes.end(), [&](const auto& n) {
            return n.get() != but && n->here && n->sign && n->sign == signs && (n->in_there ? n->alive && n->loaded && !n->asked : true);
        });
    }
    // ---- invasions: the host's count, from what the others' games tell it
    std::vector<Raider> raiders;
    coop::invasion::Host count;
    std::map<Id, coop::invasion::Someone> known;    // what the host knows of each player
    struct Info {
        double at;
        coop::invasion::Someone s;
    };
    std::deque<Info> infos;
    struct Word {
        double at;
        Id to;
        coop::invasion::View v;
    };
    std::deque<Word> words;
    std::map<Id, double> last_word_, last_info_;
    double said_at = -1;
    int invasions = 0;

    Raider& raid(std::set<Id> players) {
        raiders.push_back({});
        Raider& r = raiders.back();
        r.id = 100 + raiders.size();
        r.came = t;
        r.reach = std::move(players);
        return r;
    }
    bool raided() const {
        return std::any_of(raiders.begin(), raiders.end(), [](const Raider& r) { return r.here; });
    }
    void raider_dies(Raider& r) {
        r.alive = false;
        r.goes_at = t + 8;  // (the game's own way home)
    }
    void send_raiders_home() {
        for (Raider& r : raiders) {
            if (r.here && r.goes_at < 0) r.goes_at = t + rnd(0.1, 1);
        }
    }
    void invasion_step() {
        const Node* const host = nodes[0].get();
        for (auto& n : nodes) {
            if (!n->here) {
                known.erase(n->id);
                continue;
            }
            const coop::invasion::Someone s{n->id, false, n->loaded && n->alive, !n->alive, n->team.with_boss() || n->sign != 0};
            coop::invasion::Someone& was = known[n->id];
            const auto same = [&](const coop::invasion::Someone& o) { return o.stands == s.stands && o.down == s.down && o.boss == s.boss; };
            if (n.get() == host) {
                was = s;
                continue;
            }
            const auto last = std::find_if(infos.rbegin(), infos.rend(), [&](const Info& i) { return i.s.id == n->id; });
            if (last != infos.rend() ? same(last->s) : was.id && same(was)) continue;
            was.id = n->id;
            double& at = last_info_[n->id];
            at = std::max(at + 1e-4, t + rnd(lag_min, lag_max));
            infos.push_back({at, s});
        }
        for (auto i = infos.begin(); i != infos.end();) {
            if (i->at > t) {
                ++i;
                continue;
            }
            if (known.count(i->s.id)) known[i->s.id] = i->s;
            i = infos.erase(i);
        }
        std::vector<coop::invasion::Someone> here;
        for (const auto& k : known) here.push_back(k.second);
        for (Raider& r : raiders) {
            if (r.here && r.goes_at >= 0 && t >= r.goes_at) r.here = false;
            if (r.here) here.push_back({r.id, true, r.alive, !r.alive, false});
        }
        const auto metres = [this](Id player, Id raider) { return raiders[static_cast<size_t>(raider) - 101].reach.count(player) ? 9.0f : 900.0f; };
        const coop::invasion::View before = count.view();
        const bool changed = count.tick(t, here, metres);
        const coop::invasion::View& v = count.view();
        invasions += v.on && !before.on;
        if (v.outcome != before.outcome && v.outcome == coop::invasion::Outcome::Won) {
            for (Raider& r : raiders) {
                if (r.here && r.goes_at < 0) r.goes_at = t + coop::invasion::kHomeAfterWin;
            }
        }
        if (changed || (v.on && t - said_at >= 1)) {
            said_at = t;
            for (auto& n : nodes) {
                if (!n->here) continue;
                double& at = last_word_[n->id];
                at = n.get() == host ? t : std::max(at + 1e-4, t + rnd(lag_min, lag_max));
                words.push_back({at, n->id, v});
            }
        }
        for (auto w = words.begin(); w != words.end();) {
            if (w->at > t) {
                ++w;
                continue;
            }
            Node* const n = node(w->to);
            if (n->here) n->view = std::move(w->v);
            w = words.erase(w);
        }
    }

    // The game's end of a boss fight: its script runs in every game that has the place loaded.
    void beaten(int boss) {
        dead[boss] = true;
        left_alone.erase(boss);
        for (auto& n : nodes) {
            n->runs.erase(boss);
            if (n->loaded && (n->alive ? n->fight == boss : n->fell_in == boss)) {
                n->team.boss_beaten();
                n->beaten_here = boss;
            }
            if (n->loaded && !n->alive && n->fell_in == boss) n->won = true;
            if (n->fight == boss) n->fight = 0;
            if (n->near_to_him == boss) n->near_to_him = 0;
        }
    }
    // He has struck somebody down: a second later he fights nobody, until he turns to whoever still stands near him.
    void field_step(Node& n) {
        if (!n.here || !n.loaded || !n.alive || n.asked || n.resetting()) {
            n.near_to_him = 0;
            return;
        }
        if (n.fight) n.near_to_him = 0;
        const int boss = n.fight ? n.fight : n.near_to_him;
        if (!boss || !field.count(boss)) return;
        const auto i = idle.find(boss);
        const bool idles = i != idle.end() && t >= i->second.first && t < i->second.second;
        if (idles && n.fight) {
            n.near_to_him = boss;
            n.near_from = t;
            n.fight = 0;
        } else if (!idles && !n.fight) {
            n.fight = boss;
            n.near_to_him = 0;
        }
    }
    void fail(const std::string& what) {
        if (++g_failed <= 20) std::printf("FAILED [%s] at %.2f: %s\n", g_scene.c_str(), t, what.c_str());
    }

    Node* add(bool host) {
        nodes.push_back(std::make_unique<Node>());
        Node* n = nodes.back().get();
        n->w = this;
        n->id = nodes.size();
        n->host = host;
        if (host) {
            n->here = true;
            n->team.begin(true, n->id);
        }
        return n;
    }
    void join(Node* n) {
        n->here = true;
        n->died = 0;
        n->heard.clear();
        for (auto& o : nodes) o->heard.erase(n->id);
        n->view = {};
        n->team.begin(false, n->id);
        for (auto& o : nodes) {
            if (o.get() == n || !o->here) continue;
            n->team.joined(o->id, o->host);
            o->team.joined(n->id, false);
        }
        n->fight = 0;
        n->start_load(Reload::None);
    }
    // A guest's way out. The logic hears of the end only when the player stands at home (or the title is there).
    void leave(Node* n, Out how = Out::Lost) {
        const size_t releases = n->releases.size();
        const Fight& theirs = n->team.own().fight;
        const auto in_it = [&theirs](const Status& s) { return s.phase != Phase::Loading && s.fight.shares(theirs); };
        const bool last = in_it(n->team.own()) && std::all_of(nodes.begin(), nodes.end(), [&](const auto& o) {
            const Status* s = o->team.status(n->id);
            return o.get() == n || !o->here || (s && in_it(*s) && !in_it(o->team.own()));
        });
        if (last && theirs.with_boss()) left_alone[theirs.boss[0].name - 900000] = t;
        n->here = false;
        n->sign = 0;
        n->in_there = false;
        n->going = true;
        n->title = how == Out::Title;
        n->home_load = false;
        n->going_at = t;
        n->home_at = t + (n->title ? 3 : 5);  // (5A0FF0)
        n->fight = 0;
        n->team.going_home();
        n->camera_is_ours("goes home");
        n->doors.session_over(n->title);
        n->team.tick();
        n->doors_tick();
        n->camera_is_ours("is on the way home");
        n->recovers = !n->alive;  // (deaths.cpp, end_our_part)
        if (n->releases.size() != releases) fail("a death goes on by the logic's word while its player goes home");
        for (auto& o : nodes) {
            if (o.get() == n || !o->here) continue;
            o->team.left(n->id);
            if (o->camera == n->id) fail("the camera of " + o->name(o->id) + " stays with somebody who has left");
        }
        wire.erase(std::remove_if(wire.begin(), wire.end(), [n](const Packet& p) { return p.from == n->id || p.to == n->id; }),
                   wire.end());
    }

    // The game's own way: in order too, apart from ours, and slow at times (a lost frame is sent again).
    void game_packet(Id from, Id to, bool marker, uint32_t epoch) {
        double& last = last_game_[{from, to}];
        last = std::max(last + 1e-4, t + rnd(lag_min, lag_max) + (rnd(0, 1) < 0.02 ? rnd(0.2, 1.5) : 0));
        wire.push_back({last, from, to, true, marker, epoch, {}});
    }
    void step(double dt) {
        t += dt;
        // the links: what is due, in the order of its arrival
        std::vector<Packet> due;
        for (const Packet& p : wire) {
            if (p.at <= t) due.push_back(p);
        }
        wire.erase(std::remove_if(wire.begin(), wire.end(), [this](const Packet& p) { return p.at <= t; }), wire.end());
        std::stable_sort(due.begin(), due.end(), [](const Packet& a, const Packet& b) { return a.at < b.at; });
        for (const Packet& p : due) {
            Node* to = node(p.to);
            if (!to || !to->here) continue;
            if (!p.game) {
                to->team.message(p.from, p.m);
                continue;
            }
            // A packet about an enemy: one of a world before the reset this game has done must be dropped.
            if (p.marker) {
                to->team.marker(p.from, p.epoch);
                continue;
            }
            if (!to->loaded) continue;
            if (to->team.stale(p.from)) {
                ++stale_dropped;
            } else {
                ++checked;
                if (p.epoch < to->epoch) {
                    fail("a packet of " + to->name(p.from) + " about world " + std::to_string(p.epoch) + " was taken by " +
                         to->name(to->id) + " in world " + std::to_string(to->epoch));
                }
            }
        }
        invasion_step();
        for (auto& n : nodes) {
            if (!n->here && !n->going) continue;
            if (!n->loaded && t >= n->load_ends) n->load_done();
            if (n->asked && t >= n->leaves_at && !n->title) n->start_load(Reload::None);
            if (n->going && n->loaded && t >= n->home_at) {
                if (n->title) {
                    n->loaded = false;  // the title: nobody is there
                    n->doors_tick();
                    n->load_done();
                } else if (n->alive && !n->asked) {  // (59E490, which does nothing for the dead)
                    n->asked = true;
                    n->leaves_at = t + rnd(0.3, 1.8);
                }
            }
            n->sign_step();
            const bool game_first = rnd(0, 1) < 0.5;  // (nobody has seen yet which of the two comes first in a frame)
            if (game_first) n->game_death();
            field_step(*n);
            if (n->fight != n->fight_was) n->fight_from = t;
            n->fight_was = n->fight;
            // A fight that somebody is in runs in every game that has the boss loaded; the scripts tell each other.
            for (auto& o : nodes) {
                if (!n->fight || !n->loaded || !n->alive || !o->here || !o->loaded || o->resetting()) continue;
                if (o.get() == n.get() || near_to[n->fight].count(o->id)) o->runs.insert(n->fight);
            }
            n->team.set_invasion(n->in_there ? coop::invasion::View{} : n->view);
            n->team.set_fight(n->bars());
            n->team.set_sign(n->sign_number(), n->sign_won);
            if (g_log && n->fight != n->fight_said) {
                n->log("(the truth: fights boss " + std::to_string(n->fight) + ")");
                n->fight_said = n->fight;
            }
            n->team.tick();
            n->doors_tick();
            if (!game_first) n->game_death();
            n->game_reload();
            n->epoch = std::max(n->epoch, n->team.own().reset);
        }
        // each game tells the others about the enemies it runs
        for (auto& n : nodes) {
            if (!n->here || !n->loaded || rnd(0, 1) > 0.2) continue;
            for (auto& o : nodes) {
                if (o.get() == n.get() || !o->here) continue;
                game_packet(n->id, o->id, false, n->epoch);
            }
        }
        rules();
    }

    // What must hold at every moment, seen from outside.
    void rules() {
        const bool sign_on = std::any_of(nodes.begin(), nodes.end(), [](const auto& n) { return n->here && n->sign != 0; });
        if (!sign_on || (foes_died < 0 && sign_lost < 0)) sign_over = -1;
        else if (sign_over < 0) sign_over = t;
        if (sign_over >= 0 && t - sign_over > 85) {
            fail("the fight at the sign is over, and somebody is still in there");
            sign_over = 1e9;
        }
        for (auto& n : nodes) {
            if (!n->here || !((n->alive && n->loaded && n->fight) || n->team.own().phase == Phase::Watching)) continue;
            fought = t;
            left_alone.erase(n->fight);
        }
        for (auto& l : left_alone) {
            if (t - std::max(l.second, fought) < Team::kFightOff + 3 * lag_max + 1 + dying) continue;
            for (auto& n : nodes) {
                // (who is at a sign's fight puts the world back when they are in it again)
                if (!n->here || !n->loaded || !n->alive || n->asked || n->sign || n->resetting() || !n->runs.count(l.first)) continue;
                fail("boss " + std::to_string(l.first) + " stays awake for " + n->name(n->id) + ", and the last one of its fight has left");
                l.second = 1e9;
            }
        }
        for (auto& n : nodes) {
            if (n->going && t - n->going_at > 45) {
                fail(n->name(n->id) + " never comes home");
                n->going_at = 1e9;
            }
            if (n->going) n->camera_is_ours("is on the way home");
            if (!n->here) continue;
            if (n->team.own().falls != n->died) {
                fail(n->name(n->id) + " has died " + std::to_string(n->died) + " time(s), and " +
                     std::to_string(n->team.own().falls) + " are counted");
                n->died = n->team.own().falls;
            }
            for (const auto& h : n->heard) {
                const Node* o = node(h.first);
                if (o->here && h.second > o->died) fail("a death is told more than once");
            }
            if (n->sent.size() > 40) {
                fail(n->name(n->id) + " sends more than 40 messages in a second");
                n->sent.clear();
            }
            const Phase p = n->team.own().phase;
            // Who fights a boss is safe from the invaders, and from nobody else is it said.
            if (n->bars().on() || (n->fight_was && n->fight) || (!n->alive && n->fell_in > 0)) n->no_boss_since = t;
            if (n->loaded && n->alive && !n->asked && n->has_fought() > 0.05 && !n->team.with_boss()) fail(n->name(n->id) + " fights a boss, and nobody says so");
            if (n->team.with_boss() && t - n->no_boss_since > Team::kNextForm + Team::kFightOff + 0.1) {
                fail(n->name(n->id) + " has fought no boss for a minute, and is said to");
            }
            if (n->team.own().fight.with_boss() && n->team.own().fight.invasion) fail("somebody is in both fights");
            if (n->team.own().fight.sign && (n->team.own().fight.with_boss() || n->team.own().fight.invasion)) fail("a sign's fight, and another one");
            if (p == Phase::Watching && n->team.own().fight.sign) {
                n->fell_in = 0;
                const bool over = !sign_stands(nullptr) && foes_died < 0 && n->host;
                if (!over) n->alone_from = -1;
                else if (n->alone_from < 0) n->alone_from = t;
                if (n->alone_from >= 0 && t - n->alone_from > Team::kFightOff + 2 * lag_max + 0.2) {
                    fail(n->name(n->id) + " still lies there, and nobody stands in the fight at the sign");
                    n->alone_from = 1e9;
                }
            } else if (p == Phase::Watching && n->team.own().fight.invasion) {
                n->fell_in = 0;
                const coop::invasion::View& v = count.view();
                const coop::invasion::Fighter* const f = v.find(n->id);
                if (v.undecided() && v.number == n->team.own().fight.invasion && f && f->fights) n->alone_from = -1;
                else if (n->alone_from < 0) n->alone_from = t;
                if (n->alone_from >= 0 && t - n->alone_from > lag_max + 0.1) {
                    fail(n->name(n->id) + " still waits, and the invasion is decided");
                    n->alone_from = 1e9;
                }
            } else if (p == Phase::Watching) {
                n->fell_in = n->team.own().fight.boss[0].name - 900000;  // it follows the boss's next form
                const bool stands = std::any_of(nodes.begin(), nodes.end(), [&](const auto& o) {
                    if (!o->here || !o->alive || !o->loaded) return false;
                    // (dead and not beaten: its next form is awaited)
                    if (o->near_to_him == n->fell_in && t - o->near_from < Team::kTurnsTo) return true;
                    return o->fight == n->fell_in || (dead[n->fell_in] && o->team.own().fight.shares(n->team.own().fight));
                });
                if (stands) n->alone_from = -1;
                else if (n->alone_from < 0) n->alone_from = t;
                if (n->alone_from >= 0 && t - n->alone_from > (n->won ? Team::kPaidWait : Team::kFightOff) + 2 * lag_max + 0.2 + dying) {
                    fail(n->name(n->id) + " still watches, and nobody stands in the fight");
                    n->alone_from = 1e9;
                }
            } else {
                n->alone_from = -1;
            }
            if (n->camera) {
                const Status* s = n->team.status(n->camera);
                if (p != Phase::Watching) fail("the camera of " + n->name(n->id) + " is away, and nothing is watched");
                if (n->camera != n->team.shown()) fail("the camera and the logic differ");
                if (!s || s->phase != Phase::Standing || !n->can_show(n->camera)) {
                    fail("the camera of " + n->name(n->id) + " shows somebody who does not stand here");
                }
            } else if (p == Phase::Watching && n->loaded && t - n->fell_at - dying > Team::kShowAfter + 0.1) {
                for (auto& o : nodes) {
                    const Status* s = o.get() != n.get() && o->here ? n->team.status(o->id) : nullptr;
                    if (s && s->phase == Phase::Standing && s->fight.shares(n->team.own().fight) && n->can_show(o->id)) {
                        fail(n->name(n->id) + " sees nothing, and " + n->name(o->id) + " fights before their eyes");
                    }
                }
            }
            if (p == Phase::Ready && t - n->ready_from > Team::kDoorLimit + 0.5) {
                fail(n->name(n->id) + " waits at the door for ever");
                n->ready_from = 1e9;
            }
            if (n->alive && n->loaded && down(p)) fail(n->name(n->id) + " stands and counts as down");
            if (n->alive && n->kneels >= 0 && t - n->kneels > Team::kSceneWait + 0.05) {
                fail(n->name(n->id) + " kneels at a stone, and nothing comes of it");
                n->kneels = 1e9;
            }
        }
    }
    void run(double seconds) {
        for (const double end = t + seconds; t < end;) step(1.0 / 60);
    }
    void quiet_end() {
        for (auto& n : nodes) n->fight = n->near_to_him = 0;
        send_raiders_home();
        foes_die();
        for (int i = 0; i < 4 && std::any_of(nodes.begin(), nodes.end(), [](const auto& n) { return n->here && n->sign; }); ++i) run(30);
        run(60);
        const Node* h = nodes[0].get();
        for (auto& n : nodes) {
            if (n->going) fail(n->name(n->id) + " is still on the way home at the end");
            if (!n->here) continue;
            const Status& s = n->team.own();
            if (s.phase != Phase::Standing || !n->alive || !n->loaded) fail(n->name(n->id) + " does not stand at the end");
            if (s.reset != h->team.own().ordered) {
                fail(n->name(n->id) + " has done reset " + std::to_string(s.reset) + " of " +
                     std::to_string(h->team.own().ordered));
            }
            if (!n->team.may_rest()) fail(n->name(n->id) + " may not rest at the end");
            for (auto& o : nodes) {
                if (o->here && o.get() != n.get() && n->team.stale(o->id)) fail("somebody's packets are dropped for ever");
            }
        }
    }
};

double Node::now() { return w->t; }
void Node::scene_goes_on() {
    if (kneels < 0 && alive) w->fail("a scene goes on that nobody waits for");
    if (!loaded || asked) w->fail("a scene goes on, and " + name(id) + " is on the way elsewhere");
    kneels = -1;
    ++alone_in;
}
void Node::fight_lost(const Fight& f) {
    ++lost_heard;
    if (!f.with_boss() || f.invasion) w->fail("the fight with an invader is lost, and a boss is told");
}
double Node::has_fought() const { return fight && fight == fight_was && fight != beaten_here ? w->t - fight_from : 0; }
void Node::send(Id to, const Message& m) {
    sent.push_back(w->t);
    while (sent.front() < w->t - 1) sent.pop_front();
    for (auto& o : w->nodes) {
        if (o.get() == this || !o->here || (to && o->id != to) || w->mute == id) continue;
        double& last = w->last_at[{id, o->id}];
        last = std::max(last + 1e-4, w->t + w->rnd(w->lag_min, w->lag_max));
        w->wire.push_back({last, id, o->id, false, false, 0, m});
    }
}
bool Node::mark(uint32_t n) {
    if (!loaded) return false;
    for (auto& o : w->nodes) {
        if (o.get() != this && o->here) w->game_packet(id, o->id, true, n);
    }
    return true;
}
void Node::camera_is_ours(const char* what) {
    if (camera) w->fail(name(id) + " " + what + ", and the camera is with " + name(camera));
}
bool Node::can_show(Id who) {
    const Node* o = w->node(who);
    return o && o->here && !unseen.count(who);
}
void Node::show(Id who) {
    if (who == camera) w->fail(who ? "the camera goes twice to the same" : "the watching ends twice");
    if (who && (alive || !loaded || team.own().phase != Phase::Watching)) w->fail(name(id) + " does not watch, and the camera leaves");
    if (who && !can_show(who)) w->fail("the camera goes to somebody who cannot be shown");
    camera = who;
    shows += who != 0;
}
// Nobody may lose a fight of theirs to a reset for a lost one. (Whoever has walked in just now, with the word still under way,
// is not known to the host; for them the fight begins anew.)
void Node::rested(Id, Why why, uint32_t) {
    reset_why = why;
    if (host && why != Why::Lost && view.rest_ends_it()) w->send_raiders_home();  // (session::rest_begins)
    if (!host || why != Why::Lost) return;
    for (const auto& o : w->nodes) {
        if (o->here && o->loaded && o->alive && !o->asked && o->has_fought() > w->lag_max + 0.05) {
            w->fail("the world is put back for a lost fight while " + name(o->id) + " fights");
        }
    }
}
void Node::reset_world() {
    ++resets;
    if (reset_why == Why::Lost && alive && has_fought() > 2 * w->lag_max + 0.1) {
        w->fail("a reset for a lost fight takes " + name(id) + " out of theirs");
    }
    runs.clear();
    kneels = -1;
    if (resetting()) w->fail(name(id) + " starts a reset in the middle of one");
    if (!loaded) w->fail(name(id) + " starts a reset in a load");
    reset_ends = w->t + w->rnd(0.15, 0.6);
}
Fight Node::bars() const {
    Fight f;
    if (fight && loaded) f.boss[0] = {900000 + fight, 0x20000000u + static_cast<uint32_t>(fight), 0x0A000000};
    return f;
}
void Node::die() {
    if (!alive || !loaded) return;
    alive = won = started = counted = false;
    fell_at = w->t;
    if (w->field.count(fight)) w->idle[fight] = {w->t + 1.1, w->t + 1.1 + w->turns_after()};
    const bool waits = team.sign_fall_waits();  // (the game's list of the summoned may look before the death is asked about)
    game_death();
    if (in_there && ours() && !asked && waits != (team.own().phase == Phase::Watching)) w->fail(name(id) + "'s fall at a sign: it was said otherwise");
}
// The game's condition "our character is dead", asked in every frame, and the start it calls.
void Node::game_death() {
    using Start = coop::deaths::Doors::Start;
    if (alive || !loaded || started) return;
    if (!in_there && w->t < fell_at + w->dying) {
        recovers = recovers || (asked && !title);  // (deaths.cpp, see_the_end: dead as a load begins)
        return;
    }
    if (ours() && !asked && !counted) {
        counted = true;
        ++died;
        team.set_fight(bars());
    }
    const bool held = doors.holds_death();
    if (in_there && !held && ours() && !asked) ++g_sign_waits;
    const Start start = doors.death(team, chr(), ours(), asked && !title);
    if (start == Start::Never) {
        recovers = true;
        return;
    }
    const bool waits = start == Start::Held;
    // (its bar may have gone down a moment before: the fight it counts for is the logic's to say)
    if (!held && ours()) fell_in = std::max(0, team.own().fight.boss[0].name - 900000);
    if (waits && !held) {
        ++watched;
        g_raid_waits += team.own().fight.invasion != 0;
    }
    if (!waits) to_door();
}
void Node::to_door() {
    started = true;
    door_at = w->t + w->rnd(6, 9);
    if (!in_there) return;
    door_at = 0;  // (another road: the host's death and the event 4140 that it sends)
    fetched_at = w->t + w->rnd(7, 10);
    if (!host) return w->fail(name(id) + "'s own death takes them out of a fight at a sign");
    if (w->sign_stands(this)) w->fail("the host's death ends a fight at a sign, and somebody stands in it");
    if (w->foes_died >= 0 && w->t - w->foes_died > w->lag_max + 0.05) w->fail("the host's death ends a fight at a sign that is won");
    w->sign_lost = w->t;
    ++g_sign_lost;
    for (auto& o : w->nodes) {  // (it does not reach one who loads, and one whose scripts have ended it does not listen)
        if (o.get() == this || !o->here || !o->in_there || !o->loaded || o->started || o->sign != sign) continue;
        if (!o->sign_won || w->t < o->sign_ends_at - 6) o->fetched_at = w->t + w->rnd(w->lag_min, w->lag_max) + w->rnd(3, 6);
    }
}
// One frame of the game in there.
void Node::sign_step() {
    if (!in_there || !loaded || !here) return;
    const bool foe_stands = !(sees_dead_at > 0 && w->t >= sees_dead_at);
    if (foe_stands && !alive && ours() && !team.sign_fall_waits()) sign_unpaid = true;  // (9FD460, signfight.cpp)
    if (!foe_stands && !sign_won && !had_mark) {
        if (sign_unpaid && w->sign_lost < 0) w->fail(name(id) + " fell in a fight at a sign that is won, and gets nothing for it");
        sign_won = true;
        sign_ends_at = std::max(w->t, w->foes_died) + w->last_words;
        ++g_sign_won;
    }
    const Node* const h = w->nodes[0].get();
    if (host || (h->in_there && h->sign == sign)) hostless = -1;
    else if (hostless < 0) hostless = w->t;
    if (asked) return;
    if ((sign_ends_at > 0 && w->t >= sign_ends_at) || (fetched_at > 0 && w->t >= fetched_at) || (hostless >= 0 && w->t - hostless > 10)) {
        leave_sign();
    }
}
void Node::leave_sign() {
    asked = true;
    leaves_at = w->t + w->rnd(0.1, 1);
    team.loading();
    recovers = !alive;  // (deaths.cpp, see_the_end)
}
void Node::game_reload() {
    if (alive || !loaded) return;
    if (door_at > 0 && w->t >= door_at) {
        door_at = 0;
        if (title) return;  // (nobody has held it: the game's own business)
        at_door = true;
        ready_from = w->t;
    } else if (!at_door || !w->nagging) {
        return;
    }
    const Reload how = doors.reload(team, chr(), ours());
    if (how != Reload::Wait) start_load(how == Reload::None ? Reload::Over : how);
}
void Node::doors_tick() {
    using Next = coop::deaths::Doors::Next;
    if (doors.next_death(chr()) == Next::Go) to_door();
    Reload how = Reload::None;
    if (doors.next_reload(chr(), &how) == Next::Go) start_load(how);
}
void Node::death_goes_on(Release why) {
    camera_is_ours("dies on");
    releases.push_back(why);
    if (team.own().fight.sign && why != Release::Lost) w->fail("a fight at a sign has no end: " + std::string(release_name(why)));
    if (team.own().fight.invasion && (why == Release::Won || why == Release::Lost)) ++g_raid_ends[why == Release::Lost];
    doors.death_goes();
}
void Node::reload_goes(Reload how) { doors.reload_goes(how); }
void Node::load_done() {
    if (!alive && last_reload == Reload::None && !recovers && !title) w->fail(name(id) + " arrives dead");
    loaded = alive = true;
    started = recovers = false;
    if (sign && in_there) {
        sign = 0;
        in_there = sign_won = false;
    } else if (sign) {
        in_there = true;
        if (sees_dead_at > 0) sees_dead_at = w->t;
    }
    beaten_here = 0;
    if (!w->same_place) ++body;
    fell_in = 0;
    at_door = false;
    door_at = 0;
    if (going && (title || home_load)) {
        ++(title ? titles : homes);
        going = title = false;
        team.end();
        return;
    }
    if (going) {
        home_at = w->t + 5;
        return;
    }
    team.set_invasion(in_there ? coop::invasion::View{} : view);
    team.set_fight(bars());
    team.set_sign(sign_number(), false);
    team.load_ended();
}
void Node::ask_load() {
    if (asked || !loaded) return;
    asked = true;
    leaves_at = w->t + w->rnd(0.3, 1.8);
    kneels = -1;
    team.loading();
}
// The Memory of Grace (graceitem.cpp): its effect asks for the load at once, and the invaders go home.
void Node::remembers() {
    if (asked || !loaded || !alive) return;
    const int boss = fight;
    const bool others = std::any_of(w->nodes.begin(), w->nodes.end(), [&](const auto& o) {
        return o.get() != this && o->here && o->loaded && (o->alive ? o->fight == boss : o->fell_in == boss);
    });
    if (boss && !others && team.own().fight.on()) w->left_alone[boss] = w->t;
    memory = team.leaves_by_item();
    asked = true;
    leaves_at = w->t + w->rnd(0.3, 1.8);
    for (const Raider& r : w->raiders) {
        if (memory == Reload::Over && r.here && w->t - r.came > w->lag_max + 0.05) w->fail("the Memory of Grace starts an invader's world over");
    }
    w->send_raiders_home();  // (session::memory_used)
}
void Node::start_load(Reload how) {
    asked = false;
    if (title) w->fail(name(id) + " loads a world on the way to the title");
    if (!loaded) w->fail(name(id) + " loads in a load");
    home_load = going;
    if (how == Reload::Keep) ++keeps;
    if (how == Reload::Over) ++overs;
    // (whoever has lost a fight while the invader is on the way out, or in, may not know of them)
    for (const Raider& r : w->raiders) {
        if (how == Reload::Over && ours() && r.here && w->t - r.came > w->lag_max + 0.05) w->fail("the world starts over with an invader in it");
    }
    last_reload = how;
    went_at = w->t;
    at_door = false;
    door_at = 0;
    if (!going) team.loading();
    camera_is_ours("loads");
    loaded = false;
    kneels = -1;
    runs.clear();
    fight = 0;
    reset_ends = 0;
    load_ends = w->t + w->rnd(2, 15);
    if (sign && !in_there) load_ends = std::max(w->t + 1, w->all_loaded) + w->rnd(0, 0.5);
}
bool Node::bosses_dead(const Fight& f) { return loaded && w->dead[f.boss[0].name - 900000]; }

// ---------------------------------------------------------------- scenes
#define CHECK(cond) \
    if (!(cond)) w.fail(#cond)

struct Scene {
    const char* name;
    void (*run)(World& w, Node& a, Node& b, Node& c);  // a hosts; b and c are its guests and stand in the world
};
const Scene kScenes[] = {
    {"a boss fight elsewhere is told once", [](World& w, Node& a, Node& b, Node& c) {
         b.fight = 7;
         w.run(1);
         CHECK(a.begun.empty() && c.begun.empty());
         w.run(20);
         CHECK(a.begun.size() == 1 && a.begun[0] == std::make_pair(b.id, 7) && c.begun.size() == 1 && b.begun.empty());
         c.fight = 7;  // somebody joins it: no news
         w.run(20);
         b.fight = c.fight = 0;  // out of there, and back soon after
         w.run(30);
         b.fight = 7;
         w.run(20);
         CHECK(a.begun.size() == 1 && b.begun.empty() && c.begun.size() == 1);
         b.fight = 0;
         w.run(90);
         b.fight = 7;  // much later it is news again
         w.run(10);
         CHECK(a.begun.size() == 2 && c.begun.size() == 2);
     }},
    {"a boss fight begun together is no news", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = c.fight = 3;
         w.run(30);
         CHECK(a.begun.empty() && b.begun.empty() && c.begun.empty());
     }},
    {"two boss fights at once", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = 1;
         w.run(10);
         b.fight = 2;
         w.run(10);
         CHECK(c.begun.size() == 2 && a.begun.empty());  // who fights is not disturbed
         CHECK(b.begun.size() == 1 && b.begun[0] == std::make_pair(a.id, 1));
         a.fight = 0;
         w.run(5);
         CHECK(a.begun.size() == 1 && a.begun[0].second == 2);  // out of it, and told of the other
     }},
    {"one death in the open", [](World& w, Node& a, Node& b, Node& c) {
         b.die();
         w.run(30);
         CHECK(b.watched == 0 && b.keeps == 1 && b.overs == 0);
         CHECK(a.keeps + a.overs + c.keeps + c.overs == 0 && a.resets + b.resets + c.resets == 0);
     }},
    {"the host dies in the open", [](World& w, Node& a, Node& b, Node&) {
         a.die();
         w.run(30);
         CHECK(a.keeps == 1 && a.overs == 0 && b.keeps + b.overs == 0);
     }},
    {"alone after all have left", [](World& w, Node& a, Node& b, Node& c) {
         w.leave(&b);
         w.leave(&c);
         a.die();
         w.run(30);
         CHECK(a.overs == 1 && a.keeps == 0);
     }},
    {"a boss fight won with one down", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(60);
         CHECK(b.watched == 1 && b.team.own().phase == Phase::Watching);
         CHECK(!a.team.may_rest() && !c.team.may_rest());
         w.beaten(1);
         w.run(6);
         CHECK(b.releases.empty());  // its runes are still to come
         b.team.boss_paid();
         w.run(0.5);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won);
         w.run(30);
         CHECK(b.keeps == 1 && a.lost_heard == 0);
     }},
    {"a boss with a second form", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(10);
         w.dead[1] = true;  // its first form: dead, no bar, a cutscene
         a.fight = 0;
         w.run(30);
         CHECK(b.team.own().phase == Phase::Watching && !c.team.may_rest());
         a.fight = 2;
         w.run(10);
         CHECK(b.team.own().phase == Phase::Watching && b.team.own().fight.boss[0].name == 900002);
         w.beaten(2);
         w.run(Team::kPaidWait + 1);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won && c.team.may_rest());
     }},
    {"a dead boss that neither rises nor counts as beaten", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = 1;
         w.run(5);
         w.dead[1] = true;
         a.fight = 0;
         w.run(30);
         CHECK(!b.team.may_rest() && !c.team.may_rest());
         w.run(35);
         CHECK(b.team.may_rest() && c.team.may_rest());
     }},
    {"a boss fight lost by all", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(10);
         a.die();
         w.run(10);
         CHECK(a.watched == 1 && b.watched == 1);
         c.die();
         w.run(1);
         CHECK(a.releases.size() == 1 && a.releases[0] == Release::Lost && b.releases.size() == 1 && c.watched == 0);
         w.run(12);
         CHECK(a.overs == 1 && b.overs == 1 && c.overs == 1);
         const double first = std::min({a.went_at, b.went_at, c.went_at}), last = std::max({a.went_at, b.went_at, c.went_at});
         CHECK(last - first < 0.2);
     }},
    {"a boss fight lost, one player elsewhere", [](World& w, Node& a, Node& b, Node& c) {
         b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         CHECK(b.watched == 1);
         c.die();
         w.run(12);
         CHECK(b.keeps == 1 && c.keeps == 1 && a.keeps + a.overs == 0);
         const double apart = b.went_at - c.went_at;
         CHECK(apart < 0.2 && apart > -0.2);
         CHECK(a.lost_heard == 1 && a.resets == 0);
     }},
    {"a lost fight that still runs for a third player", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         CHECK(a.runs.count(1) && a.resets == 0);
         c.die();
         w.run(40);
         CHECK(a.runs.empty() && a.keeps + a.overs == 0);
         CHECK(a.resets == 1 && b.resets == 1 && c.resets == 1);
     }},
    {"a lost fight that still runs for two others", [](World& w, Node& a, Node& b, Node& c) {
         Node* d = w.add(false);
         w.join(d);
         w.run(20);
         w.near_to[1] = {a.id, b.id, d->id};
         c.fight = 1;
         w.run(5);
         c.die();
         w.run(40);
         CHECK(a.runs.empty() && b.runs.empty() && d->runs.empty());
         CHECK(a.resets == 1 && b.resets == 1 && c.resets == 1 && d->resets == 1);
     }},
    {"a lost fight while another boss is fought", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         c.fight = 2;
         w.run(5);
         b.die();
         w.run(40);
         CHECK(a.runs.count(1) && a.resets + b.resets + c.resets == 0);
         c.fight = 0;  // (its next form)
         w.run(1);
         c.fight = 2;
         w.run(5);
         CHECK(a.resets + b.resets + c.resets == 0);
         w.beaten(2);
         w.run(5);
         CHECK(a.runs.empty() && a.resets == 1 && b.resets == 1 && c.resets == 1);
     }},
    {"a lost fight and a teammate who watches another", [](World& w, Node& a, Node& b, Node& c) {
         Node* d = w.add(false);
         w.join(d);
         w.run(20);
         w.near_to[1] = {a.id};
         b.fight = 1;
         c.fight = d->fight = 2;
         w.run(5);
         c.die();
         b.die();
         w.run(30);
         CHECK(c.team.own().phase == Phase::Watching && a.resets == 0);
         w.beaten(2);
         w.run(5);
         CHECK(c.team.own().phase == Phase::Watching && a.resets == 0);  // the runes are still to come
         c.team.boss_paid();
         w.run(40);
         CHECK(a.resets == 1 && a.runs.empty() && c.releases.size() == 1 && c.releases[0] == Release::Won);
     }},
    {"a lost fight that is taken up again", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         c.fight = 2;
         w.run(5);
         b.die();
         w.run(40);
         b.fight = 1;
         w.run(3);
         w.beaten(2);
         w.run(20);
         CHECK(a.runs.count(1) && a.resets == 0);
         b.die();
         w.run(40);
         CHECK(a.runs.empty() && a.resets == 1 && b.resets == 1 && c.resets == 1);
     }},
    {"a lost fight that is taken up again and won", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         c.fight = 2;
         w.run(5);
         b.die();
         w.run(40);
         b.fight = 1;
         w.run(3);
         w.beaten(2);
         w.run(5);
         w.beaten(1);
         w.run(20);
         CHECK(a.runs.empty() && a.resets + b.resets + c.resets == 0);
     }},
    {"a lost fight, and somebody rests first", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         c.fight = 2;
         b.fight = 1;
         w.run(5);
         b.die();
         w.run(40);
         c.fight = 0;
         w.run(0.5);
         b.team.want_reset(Why::Rest);
         w.run(20);
         CHECK(a.runs.empty() && a.resets == 1 && b.resets == 1 && c.resets == 1);
     }},
    {"somebody walks in as the world is put back", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id, c.id};
         b.fight = 1;
         w.run(5);
         b.die();
         while (w.t < 60 && b.went_at < b.fell_at) w.step(1.0 / 60);
         w.run(w.rnd(0, 0.4));
         c.fight = 1;
         w.run(40);
         CHECK(a.resets <= 1 && a.resets == c.resets && a.resets == b.resets);
         CHECK(a.runs.count(1) && c.runs.count(1));  // it runs, or runs anew
     }},
    {"the only fighter leaves the session", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         w.run(5);
         CHECK(a.runs.count(1));
         w.leave(&b, Out::Leaves);
         w.run(1.3);
         CHECK(a.resets == 0);
         w.run(5);
         CHECK(a.runs.empty() && a.resets == 1 && c.resets == 1 && a.keeps + a.overs == 0);
         CHECK(a.lost_heard == 1 && c.lost_heard == 1);
     }},
    {"the only fighter leaves, a guest stood outside", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {c.id};
         b.fight = 1;
         w.run(5);
         w.leave(&b, Out::Title);
         w.run(20);
         CHECK(c.runs.empty() && a.resets == 1 && c.resets == 1);
         w.join(&b);  // and comes back
         w.run(40);
         CHECK(a.resets == 1 && c.resets == 1 && b.resets == 0);
     }},
    {"the only fighter leaves while another boss is fought", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         c.fight = 2;
         w.run(5);
         w.leave(&b);
         w.run(30);
         CHECK(a.runs.count(1) && a.resets + c.resets == 0);
         w.beaten(2);
         w.run(5);
         CHECK(a.runs.empty() && a.resets == 1 && c.resets == 1);
     }},
    {"one of two fighters leaves", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = c.fight = 1;
         w.run(5);
         w.leave(&b);
         w.run(30);
         CHECK(a.runs.count(1) && a.resets + c.resets == 0 && a.lost_heard + c.lost_heard == 0);
         w.leave(&c);
         w.run(5);
         CHECK(a.runs.empty() && a.resets == 1);
     }},
    {"the last fighter leaves, and another one watched", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         w.leave(&c);
         w.run(3);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Lost && a.resets == 0);  // their fall comes first
         w.run(40);
         CHECK(a.runs.empty() && a.resets == 1 && b.resets == 1 && b.keeps == 1);
     }},
    {"the only fighter falls, and leaves before the load", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         w.run(5);
         b.die();
         w.run(2);
         w.leave(&b, Out::Title);
         w.run(5);
         CHECK(a.runs.empty() && a.resets == 1 && c.resets == 1);
     }},
    {"the host closes the world by the menu, a guest fights a boss", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         w.run(5);
         CHECK(a.runs.count(1));
         b.fight = 0;
         b.here = c.here = false;
         a.team.end();
         w.run(20);
         CHECK(a.runs.empty() && a.resets == 1);
         a.here = false;
     }},
    {"the host's session goes, a guest fights a boss", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         w.run(5);
         CHECK(a.runs.count(1));
         w.leave(&b);
         w.leave(&c);
         a.team.end();
         w.run(20);
         CHECK(a.runs.empty() && a.resets == 1);
         a.here = false;
     }},
    {"the host closes the world, nobody fights", [](World& w, Node& a, Node& b, Node& c) {
         w.leave(&b);
         w.leave(&c);
         a.team.end();
         w.run(20);
         CHECK(a.resets == 0);
         a.here = false;
     }},
    {"the fighter wins, and leaves", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         b.fight = 1;
         w.run(5);
         w.beaten(1);
         w.leave(&b);
         w.run(20);
         CHECK(a.resets + c.resets == 0);
     }},
    // ---- the fight with an invader
    {"an invader, and one of two falls", [](World& w, Node& a, Node& b, Node& c) {
         Raider& r = w.raid({a.id, b.id});
         w.run(5);
         CHECK(a.team.own().fight.invasion == 1 && b.team.own().fight.invasion == 1 && !c.team.own().fight.on());
         CHECK(!a.team.with_boss() && a.team.may_rest() && a.view.holds(a.id) && !c.view.holds(c.id));
         b.die();
         w.run(20);
         CHECK(b.watched == 1 && b.camera == a.id && b.releases.empty());
         CHECK(!b.team.own().fight.with_boss());
         w.raider_dies(r);
         w.run(0.5);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won);
         w.run(12);
         CHECK(b.keeps == 1 && a.keeps + a.overs + c.keeps + c.overs == 0 && a.resets + b.resets + c.resets == 0);
         CHECK(a.lost_heard + b.lost_heard + c.lost_heard == 0);
     }},
    {"an invader, and the host counts a death before the game asks about it", [](World& w, Node& a, Node& b, Node& c) {
         w.dying = 2.7;
         Raider& r = w.raid({a.id, b.id});
         w.run(5);
         b.die();
         w.run(2);
         CHECK(b.view.find(b.id)->fell && b.watched == 0 && b.team.own().fight.invasion == 1);
         w.run(18);
         CHECK(b.watched == 1 && b.camera == a.id && b.releases.empty());
         w.raider_dies(r);
         w.run(0.5);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won);
         w.run(30);
         CHECK(b.keeps == 1 && a.keeps + a.overs + c.keeps + c.overs == 0);
         w.raid({a.id, b.id});
         w.run(5);
         a.die();  // the host's own count is the quickest
         w.run(12);
         CHECK(a.watched == 1 && a.camera == b.id);
         b.die();
         w.run(1);
         CHECK(a.releases.size() == 1 && a.releases[0] == Release::Lost);  // (all have fallen: nobody waits for the second body)
         w.run(14);
         CHECK(a.keeps == 1 && b.keeps == 2 && b.watched == 1 && c.keeps + c.overs == 0);
     }},
    {"an invader, and who has risen in the middle of it is out of it", [](World& w, Node& a, Node& b, Node& c) {
         w.dying = 2.7;
         w.raid({a.id, b.id});
         w.run(5);
         b.die();
         w.run(6);
         CHECK(b.watched == 1);
         b.ask_load();
         w.run(30);
         CHECK(b.alive && b.loaded && w.count.view().undecided() && !b.team.own().fight.on() && !b.view.holds(b.id));
         b.die();
         w.run(4);
         CHECK(b.watched == 1 && b.team.own().phase != Phase::Watching);
         w.run(12);
         CHECK(b.keeps == 1 && b.watched == 1 && a.keeps + c.keeps == 0);
     }},
    {"an invader wins, and a third player stands elsewhere", [](World& w, Node& a, Node& b, Node& c) {
         w.raid({a.id, b.id});
         w.run(5);
         b.die();
         w.run(8);
         CHECK(b.watched == 1);
         a.die();
         w.run(0.5);
         CHECK(a.watched == 0 && b.releases.size() == 1 && b.releases[0] == Release::Lost);
         CHECK(w.count.view().outcome == coop::invasion::Outcome::Won && w.count.view().units == 2);
         w.run(12);
         CHECK(a.keeps == 1 && b.keeps == 1 && c.keeps + c.overs == 0 && a.resets == 0);
         CHECK(!a.team.all_fell() && !b.team.all_fell());  // (one stood)
         CHECK(std::abs(a.went_at - b.went_at) < 0.2);  // they rise together
         CHECK(a.lost_heard + b.lost_heard + c.lost_heard == 0);
     }},
    {"an invader, and everybody falls", [](World& w, Node& a, Node& b, Node& c) {
         w.raid({a.id, b.id, c.id});
         w.run(5);
         c.die();
         a.die();
         w.run(6);
         CHECK(a.watched == 1 && c.watched == 1);
         b.die();
         w.run(12);
         CHECK(a.keeps == 1 && b.keeps == 1 && c.keeps == 1 && a.overs + b.overs + c.overs == 0);
         CHECK(std::max({a.went_at, b.went_at, c.went_at}) - std::min({a.went_at, b.went_at, c.went_at}) < 0.2);
         CHECK(a.team.all_fell() && b.team.all_fell() && c.team.all_fell());  // (for the Blossoms: they wither)
         w.run(20);  // (until all three stand again)
         c.die();
         w.run(0.1);
         CHECK(!c.team.all_fell());
         w.run(20);
         CHECK(c.keeps == 2 && !c.team.all_fell() && a.team.all_fell());
     }},
    {"an invader about, and two fall one after the other", [](World& w, Node& a, Node& b, Node& c) {
         w.raid({});
         w.run(5);
         a.die();
         w.run(4);
         b.die();
         w.run(20);
         CHECK(a.keeps == 1 && b.keeps == 1 && a.went_at < b.went_at && c.keeps + c.overs == 0);
         CHECK(!a.team.all_fell() && !b.team.all_fell());  // the first one's reload goes while the second lies there: one stands
     }},
    {"an invader and a lone host", [](World& w, Node& a, Node& b, Node& c) {
         w.leave(&b);
         w.leave(&c);
         w.raid({a.id});
         w.run(5);
         a.die();
         w.run(1);
         CHECK(a.watched == 0 && w.count.view().outcome == coop::invasion::Outcome::Won);
         w.run(12);
         CHECK(a.keeps == 1 && a.overs == 0 && a.team.all_fell());
     }},
    {"a lone host falls far from the invader", [](World& w, Node& a, Node& b, Node& c) {
         w.leave(&b);
         w.leave(&c);
         w.raid({});
         w.run(5);
         CHECK(!a.team.own().fight.on());
         a.die();
         w.run(12);
         CHECK(a.keeps == 1 && a.overs == 0 && w.count.view().undecided());
     }},
    {"the invader leaves, and somebody waits", [](World& w, Node& a, Node& b, Node&) {
         Raider& r = w.raid({a.id, b.id});
         w.run(5);
         b.die();
         w.run(5);
         r.goes_at = w.t;
         w.run(0.5);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::FightOff);
         w.run(12);
         CHECK(b.keeps == 1);
     }},
    {"out of the invader's reach, and a fall", [](World& w, Node& a, Node& b, Node&) {
         Raider& r = w.raid({a.id, b.id});
         w.run(5);
         r.reach = {a.id};
         w.run(9);
         CHECK(b.team.own().fight.invasion == 1);  // for ten seconds
         w.run(2);
         CHECK(!b.team.own().fight.on() && a.team.own().fight.invasion == 1);
         b.die();
         w.run(12);
         CHECK(b.watched == 0 && b.keeps == 1);
     }},
    {"a boss fight beside an invader", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = 1;
         Raider& r = w.raid({a.id, b.id, c.id});
         w.run(5);
         CHECK(a.team.with_boss() && a.team.own().fight.with_boss() && !a.team.own().fight.invasion && c.team.own().fight.invasion == 1);
         CHECK(!c.team.may_rest());  // (a boss is fought)
         b.die();
         w.run(5);
         CHECK(b.watched == 1 && b.team.with_boss() && b.camera == a.id);
         w.raider_dies(r);  // the invasion is decided, the boss's fight is not
         w.run(20);
         CHECK(b.releases.empty() && b.team.own().phase == Phase::Watching);
         w.beaten(1);
         b.team.boss_paid();
         w.run(5);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won);
     }},
    {"the last one before the invader goes into a boss fight", [](World& w, Node& a, Node& b, Node&) {
         w.raid({a.id, b.id});
         w.run(5);
         b.die();
         w.run(6);
         CHECK(b.watched == 1);
         a.fight = 1;  // safe there, and out of the other fight: all who are in it are down
         w.run(1);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Lost && a.team.own().fight.with_boss());
         w.run(12);
         CHECK(b.keeps == 1 && a.lost_heard == 0 && a.keeps + a.overs == 0);
     }},
    {"a lone host falls to a boss with an invader about", [](World& w, Node& a, Node& b, Node& c) {
         w.leave(&b);
         w.leave(&c);
         w.raid({a.id});
         a.fight = 1;
         w.run(5);
         a.die();
         w.run(12);
         CHECK(a.keeps == 1 && a.overs == 0 && a.lost_heard == 1);  // the boss begins anew all the same
         CHECK(w.count.view().undecided());
     }},
    {"a rest elsewhere during an invasion", [](World& w, Node& a, Node& b, Node& c) {
         w.raid({a.id, b.id});
         w.run(5);
         b.die();
         w.run(5);
         CHECK(b.watched == 1 && c.team.may_rest());
         c.team.want_reset(Why::Rest);
         w.run(3);
         CHECK(a.resets == 1 && b.resets == 1 && c.resets == 1 && w.raided());
         CHECK(b.releases.empty() && b.team.own().phase == Phase::Watching && b.camera == a.id);  // it goes on
         w.run(180);
         c.team.want_reset(Why::Rest);  // after three minutes it sends the invader home
         w.run(3);
         CHECK(!w.raided() && b.releases.size() == 1 && b.releases[0] == Release::FightOff);
         w.run(12);
         CHECK(a.resets == 2 && b.keeps == 1);
     }},
    {"the next invasion is another fight", [](World& w, Node& a, Node& b, Node&) {
         w.raider_dies(w.raid({a.id, b.id}));
         w.run(12);
         CHECK(!w.raided() && !a.team.own().fight.on());
         w.raid({a.id, b.id});
         w.run(3);
         CHECK(a.team.own().fight.invasion == 2);
         Fight first;
         first.invasion = 1;
         CHECK(!first.shares(a.team.own().fight) && b.team.own().fight.shares(a.team.own().fight));
         b.die();
         w.run(5);
         CHECK(b.watched == 1);
     }},
    {"who has fallen to an invader is loaded elsewhere", [](World& w, Node& a, Node& b, Node&) {
         w.raid({a.id, b.id});
         w.run(5);
         b.die();
         w.run(5);
         CHECK(b.watched == 1);
         b.ask_load();
         w.run(30);
         CHECK(b.alive && b.loaded && b.team.own().phase == Phase::Standing && b.view.undecided());
         CHECK(!b.team.own().fight.on() && !b.view.holds(b.id));  // they are out of it, and free to travel and to rest
         CHECK(a.team.own().fight.invasion == 1 && a.view.holds(a.id));
     }},
    {"a boss fight is lost while others fight an invader", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {a.id};
         w.raid({a.id, c.id});
         b.fight = 1;
         w.run(5);
         c.die();
         b.die();
         w.run(20);
         CHECK(c.team.own().phase == Phase::Watching && b.keeps == 1);
         CHECK(a.runs.empty() && a.resets == 1);  // nobody fights a boss: the world is put back for that one
     }},
    {"nobody near a lost fight", [](World& w, Node& a, Node& b, Node& c) {
         b.fight = 1;
         w.run(5);
         b.die();
         w.run(40);
         CHECK(a.resets + b.resets + c.resets == 0 && a.lost_heard == 1 && c.lost_heard == 1);
     }},
    {"the camera goes from one to the next", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(2.5);
         CHECK(b.camera == 0);
         w.run(1);
         CHECK(b.camera == a.id && b.shows == 1);
         b.team.show_next(1);
         CHECK(b.camera == c.id);
         b.team.show_next(1);
         CHECK(b.camera == a.id);
         b.team.show_next(-1);
         CHECK(b.camera == c.id);
         c.die();
         w.run(1);
         CHECK(b.camera == a.id);
         b.team.show_next(1);
         CHECK(b.camera == a.id);
         w.run(3);
         CHECK(c.camera == a.id);
         w.beaten(1);
         b.team.boss_paid();
         w.run(4);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won && b.camera == 0);
     }},
    {"the one who is watched leaves, loads or is out of sight", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(4);
         b.unseen.insert(a.id);
         w.run(0.1);
         CHECK(b.camera == c.id);
         w.leave(&c);
         CHECK(b.camera == 0);
         w.run(1);
         CHECK(b.camera == 0 && b.releases.empty() && b.team.own().phase == Phase::Watching);
         b.unseen.clear();
         w.run(0.1);
         CHECK(b.camera == a.id);
         a.start_load(Reload::None);
         w.run(0.5);
         CHECK(b.camera == 0);
     }},
    {"the Memory of Grace in the open, and of a host whom everybody has left", [](World& w, Node& a, Node& b, Node& c) {
         b.remembers();
         w.run(20);
         CHECK(b.memory == Reload::Keep && b.alive && b.team.own().phase == Phase::Standing && b.team.own().falls == 0);
         CHECK(a.resets + c.resets + a.keeps + c.keeps == 0 && b.lost_heard == 0);
         w.leave(&b);
         w.leave(&c);
         w.run(20);
         a.remembers();
         w.run(20);
         CHECK(a.memory == Reload::Over && a.team.own().phase == Phase::Standing);
     }},
    {"the Memory of Grace, and a teammate fights on", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = c.fight = 1;
         w.run(5);
         c.die();
         w.run(4);
         a.remembers();
         w.run(20);
         CHECK(a.memory == Reload::Keep && a.lost_heard + b.lost_heard + c.lost_heard == 0);
         CHECK(b.fight == 1 && b.resets == 0 && c.releases.empty() && c.camera == b.id);
     }},
    {"the Memory of Grace of the last one who stood: the fight is lost", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = 1;
         w.near_to[1] = {c.id};
         w.run(5);
         b.die();
         w.run(4);
         a.remembers();
         w.run(4);
         CHECK(b.releases.size() == 1 && b.releases[0] != Release::Won && b.camera == 0);
         w.run(40);
         CHECK(a.memory == Reload::Keep && a.lost_heard >= 1 && b.lost_heard >= 1 && c.lost_heard >= 1);
         CHECK(b.keeps == 1 && b.overs == 0 && c.resets == 1 && c.reset_why == Why::Lost);
     }},
    {"the Memory of Grace of a boss's only fighter", [](World& w, Node& a, Node& b, Node& c) {
         b.fight = 1;
         w.near_to[1] = {a.id};
         w.run(5);
         b.remembers();
         w.run(30);
         CHECK(b.memory == Reload::Keep && b.lost_heard == 1 && a.lost_heard == 1 && c.lost_heard == 1 && a.resets == 1);
     }},
    {"the Memory of Grace beside a boss that is dead", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = 1;
         w.run(5);
         w.dead[1] = true;
         a.remembers();
         w.run(1);
         CHECK(a.lost_heard + b.lost_heard + c.lost_heard == 0);
         w.beaten(1);
         w.run(5);
     }},
    {"the Memory of Grace sends the invaders home", [](World& w, Node& a, Node& b, Node& c) {
         w.raid({a.id, b.id, c.id});
         w.run(5);
         CHECK(b.team.own().fight.invasion != 0);
         c.die();
         w.run(1);
         CHECK(c.team.own().phase == Phase::Watching);
         b.remembers();
         w.run(4);
         CHECK(b.memory == Reload::Keep && !w.raided() && b.lost_heard == 0);
         CHECK(c.releases.size() == 1 && c.releases[0] == Release::FightOff);
         w.run(30);
         CHECK(c.keeps == 1 && c.overs == 0 && w.count.view().outcome == coop::invasion::Outcome::None);
     }},
    {"one leaves the fight, another one fights on", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(4);
         a.fight = 0;
         w.run(0.5);
         CHECK(b.camera == a.id);
         a.fight = 1;
         w.run(3);
         CHECK(b.camera == a.id && b.shows == 1);
         a.fight = 0;
         w.run(3);
         CHECK(b.camera == c.id && b.shows == 2);
     }},
    {"a death between a load's request and the load", [](World& w, Node& a, Node& b, Node& c) {
         if (w.rnd(0, 1) < 0.5) b.fight = c.fight = 1;
         w.run(2);
         b.ask_load();
         w.run(0.1);
         b.die();
         w.run(30);
         CHECK(b.alive && b.loaded && b.team.own().phase == Phase::Standing && b.last_reload == Reload::None);
         CHECK(b.team.own().falls == 0 && a.heard[b.id] == 0 && c.heard[b.id] == 0 && b.watched == 0 && b.releases.empty());
         b.die();  // the next one is one
         w.run(1);
         CHECK(b.team.own().falls == 1);
     }},
    {"a load takes away who lies dead and waits", [](World& w, Node& a, Node& b, Node&) {
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         CHECK(b.watched == 1);
         b.ask_load();
         w.run(30);
         CHECK(b.alive && b.loaded && b.team.own().phase == Phase::Standing && b.team.own().falls == 1);
         a.fight = 0;
     }},
    {"a death before a load that never comes", [](World& w, Node& a, Node& b, Node&) {
         b.ask_load();
         b.leaves_at = 1e9;
         w.run(0.1);
         b.die();
         w.run(5);
         CHECK(b.team.own().falls == 0 && !b.started);
         b.asked = false;  // (game.cpp gives the trip up after five seconds: we stand where we were)
         b.team.load_ended();
         w.run(30);
         CHECK(b.team.own().falls == 1 && a.heard[b.id] == 1 && b.alive && b.keeps == 1);
     }},
    {"who waits is not taken away after all", [](World& w, Node& a, Node& b, Node&) {
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         b.ask_load();
         b.leaves_at = 1e9;
         w.run(5);
         b.asked = false;
         b.team.load_ended();
         b.counted = false, b.fell_at = w.t;  // (nobody knows it for the same death any more)
         w.run(5);
         CHECK(b.watched == 2 && b.team.own().phase == Phase::Watching);
         a.fight = 0;
         w.run(30);
         CHECK(b.alive && b.keeps == 1);
     }},
    {"a death between the way home's request and its load", [](World& w, Node& a, Node& b, Node&) {
         w.leave(&b, Out::Leaves);
         while (!b.asked) w.step(1.0 / 60);
         w.step(1.0 / 60);
         b.die();
         w.run(30);
         CHECK(b.homes == 1 && b.alive && !b.started && b.overs == 0 && a.heard[b.id] == 0);
     }},
    {"the session ends between a load's request and the load", [](World& w, Node& a, Node& b, Node&) {
         b.ask_load();
         w.run(0.1);
         if (w.rnd(0, 1) < 0.5) b.die();
         w.leave(&b, Out::Lost);
         w.run(40);
         CHECK(b.homes == 1 && b.alive && a.heard[b.id] == 0);
     }},
    {"a waiting death is asked for in every frame", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(0.5);
         const size_t before = b.sent.size();
         w.run(10.5);
         CHECK(b.camera == a.id && b.shows == 1 && b.team.own().falls == 1);
         CHECK(a.heard[b.id] == 1 && c.heard[b.id] == 1);
         CHECK(before <= 5 && b.sent.size() <= 2);
         w.beaten(1);
         w.run(2);
         CHECK(b.releases.empty());
         b.team.boss_paid();
         w.run(0.5);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won);
     }},
    {"a player goes home while it watches", [](World& w, Node& a, Node& b, Node&) {
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         CHECK(b.camera == a.id);
         w.leave(&b, Out::Leaves);
         CHECK(b.releases.empty() && !b.doors.holds_death());
         w.run(30);
         CHECK(b.homes == 1 && b.alive && b.overs == 1 && a.heard[b.id] == 1);
         a.fight = 0;
     }},
    {"the session ends at the door of the reload", [](World& w, Node& a, Node& b, Node& c) {
         b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         c.die();
         while (!b.doors.holds_reload() && b.loaded) w.run(0.05);
         if (!b.loaded) return;  // (the other one was there first)
         const Out how = static_cast<Out>(static_cast<int>(w.rnd(0, 2.999)));
         const bool title = how == Out::Title;
         w.same_place = w.rnd(0, 1) < 0.5;
         w.leave(&b, how);
         CHECK(!b.doors.holds_reload() && b.loaded == title && b.overs == (title ? 0 : 1));
         w.run(20);
         CHECK(b.homes == (title ? 0 : 1) && b.titles == (title ? 1 : 0) && b.alive);
         CHECK(c.keeps == 1 && a.keeps + a.overs == 0);
         // The next death, alone: nothing of the last one may hold it.
         b.die();
         for (int i = 0; i < 60 * 12 && b.loaded; ++i) {
             w.t += 1.0 / 60;
             b.game_death();
             b.game_reload();
             b.doors_tick();
         }
         CHECK(!b.loaded && b.last_reload == Reload::Over);
         b.load_done();
     }},
    {"the host's session closes while the host waits", [](World& w, Node& a, Node& b, Node& c) {
         a.fight = b.fight = 1;
         w.run(5);
         a.die();
         w.run(5);
         CHECK(a.camera == b.id);
         w.leave(&b);
         w.leave(&c);
         w.step(1.0 / 60);
         a.team.end();
         a.camera_is_ours("has closed its world");
         CHECK(a.releases.size() == 1);
         w.run(12);
         CHECK(a.overs == 1 && a.keeps == 0);
         w.run(20);
         a.here = false;
     }},
    {"the last one in the fight leaves the session", [](World& w, Node& a, Node& b, Node& c) {
         b.fight = c.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         w.leave(&c);
         w.run(1);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Lost);
         w.run(12);
         CHECK(b.keeps == 1 && a.lost_heard == 1);
     }},
    {"the host is gone with a guest watching", [](World& w, Node& a, Node& b, Node&) {
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         w.leave(&b, Out::Lost);
         CHECK(b.camera == 0 && b.releases.empty());
         w.run(30);
         CHECK(b.homes == 1 && b.alive);
         a.fight = 0;
     }},
    // ---- a boss of the open world: his bar goes out a second after he has struck somebody down
    {"in the open: he turns to the other one", [](World& w, Node& a, Node& b, Node& c) {
         w.field = {1};
         w.turns = 7;
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(4);
         CHECK(a.fight == 0 && b.releases.empty() && b.team.own().phase == Phase::Watching && b.camera == a.id);
         CHECK(a.team.with_boss() && c.begun.size() == 1);
         w.run(6);
         CHECK(a.fight == 1 && b.releases.empty() && b.camera == a.id && c.begun.size() == 1);
         w.beaten(1);
         w.run(Team::kPaidWait + 2);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Won && a.resets + b.resets + c.resets == 0);
     }},
    {"in the open: he turns to the other one, who falls too", [](World& w, Node& a, Node& b, Node&) {
         w.field = {1};
         w.turns = 7;
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(12);
         CHECK(b.releases.empty());
         a.die();
         w.run(1);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::Lost);
     }},
    {"in the open: he turns to nobody", [](World& w, Node& a, Node& b, Node& c) {
         w.field = {1};
         w.turns = 60;
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(10.5);
         CHECK(b.releases.empty() && b.camera == a.id);
         w.run(3);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::FightOff && !a.team.with_boss());
         w.run(40);
         CHECK(b.keeps == 1 && b.alive && a.alive && a.resets == 1 && b.resets == 1 && c.resets == 1);
     }},
    {"in the open: everybody goes away from him", [](World& w, Node& a, Node& b, Node&) {
         w.field = {1};
         w.turns = 60;
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(4);
         CHECK(b.releases.empty());
         a.near_to_him = 0;  // out of his ground
         w.run(2);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::FightOff);
         w.run(40);
         CHECK(b.alive && a.alive && a.resets == 1);
     }},
    {"in the open: they go to a site of grace beside him", [](World& w, Node& a, Node& b, Node&) {
         w.field = {1};
         w.turns = 60;
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(4);
         CHECK(b.releases.empty() && a.team.may_rest());
         a.team.want_reset(Why::Rest);
         w.run(1);
         CHECK(a.refusals == 0 && b.releases.size() == 1 && b.releases[0] == Release::Rested);
     }},
    {"in the open: nobody has fallen, and nothing is held", [](World& w, Node& a, Node& b, Node&) {
         a.fight = b.fight = 1;
         w.run(5);
         a.fight = b.fight = 0;
         a.near_to_him = b.near_to_him = 1;
         w.run(1.7);
         CHECK(!a.team.with_boss() && !b.team.with_boss() && !a.team.own().fight.on());
     }},
    {"a bar that flickers", [](World& w, Node& a, Node& b, Node&) {
         a.fight = b.fight = 1;
         w.run(5);
         b.die();
         w.run(5);
         a.fight = 0;
         w.run(1);
         a.fight = 1;
         w.run(5);
         CHECK(b.releases.empty() && b.team.own().phase == Phase::Watching);
         a.fight = 0;
         w.run(3);
         CHECK(b.releases.size() == 1 && b.releases[0] == Release::FightOff);
     }},
    // ---- the fights at a sign
    {"a sign's fight won, the host down", [](World& w, Node& a, Node& b, Node& c) {
         w.sign_begins({&a, &b});
         w.run(20);
         CHECK(a.in_there && b.in_there && !c.in_there);
         a.die();
         w.run(1000);  // (no limit while somebody stands)
         CHECK(a.team.own().phase == Phase::Watching && a.camera == b.id && a.team.sign_goes_on());
         w.foes_die();
         w.run(1);
         CHECK(a.sign_won && b.sign_won);
         w.run(50);
         CHECK(!a.sign && !b.sign && a.alive && a.releases.empty() && w.sign_lost < 0);
         CHECK(a.keeps + a.overs + b.keeps + b.overs + c.keeps + c.overs == 0);
     }},
    {"a sign's fight won, a friend down", [](World& w, Node& a, Node& b, Node& c) {
         w.sign_begins({&a, &b, &c});
         w.run(20);
         b.die();
         w.run(5);
         c.die();
         w.run(60);
         CHECK(b.camera == a.id && c.camera == a.id);
         w.foes_die();
         w.run(1);
         CHECK(a.sign_won && b.sign_won && c.sign_won);
         w.run(50);
         CHECK(!a.sign && !b.sign && !c.sign && b.releases.empty() && c.releases.empty() && w.sign_lost < 0);
     }},
    {"a sign's fight lost by all", [](World& w, Node& a, Node& b, Node& c) {
         w.sign_begins({&a, &b});
         w.run(20);
         a.die();
         w.run(10);
         b.die();
         w.run(1);
         CHECK(a.releases.empty() && w.sign_lost < 0);
         w.run(2);
         CHECK(a.releases.size() == 1 && a.releases[0] == Release::Lost && b.releases.empty());
         w.run(35);
         CHECK(!a.sign && !b.sign && a.alive && b.alive);
         CHECK(c.keeps + c.overs + c.resets + a.overs + a.keeps + b.overs + b.keeps == 0);
         w.sign_begins({&a, &b});  // the next try
         w.run(20);
         CHECK(a.in_there && b.in_there && a.team.own().phase == Phase::Standing);
     }},
    {"a sign's fight, both fall in the same moment", [](World& w, Node& a, Node& b, Node&) {
         w.sign_begins({&a, &b});
         w.run(20);
         a.die();
         b.die();
         w.run(3);
         CHECK(a.releases.size() == 1 && b.releases.empty() && w.sign_lost > 0);
         w.run(35);
         CHECK(!a.sign && !b.sign);
     }},
    {"a sign's fight, the last one falls with the last foe", [](World& w, Node& a, Node& b, Node&) {
         w.sign_begins({&a, &b});
         w.run(20);
         a.die();
         w.run(5);
         b.die();
         w.run(1);
         w.foes_die();
         w.run(60);
         CHECK(w.sign_lost < 0 && a.releases.empty() && b.releases.empty() && !a.sign && !b.sign);
     }},
    {"a sign's fight, a fall after the victory", [](World& w, Node& a, Node& b, Node& c) {
         w.last_words = 0;
         w.sign_begins({&a, &b, &c});
         w.run(20);
         b.die();
         w.foes_die();
         w.run(2);
         a.die();
         c.die();
         w.run(60);
         CHECK(w.sign_lost < 0 && a.releases.empty() && !a.sign && !b.sign && !c.sign && a.alive && b.alive && c.alive);
     }},
    {"a sign's fight, the host falls and a friend still loads", [](World& w, Node& a, Node& b, Node&) {
         w.sign_begins({&a, &b});
         w.run(2);
         a.load_ends = w.t + 1;
         b.load_ends = w.t + 12;
         w.run(4);
         CHECK(a.in_there && !b.in_there);
         a.die();
         w.run(4);
         CHECK(a.releases.empty() && a.team.own().phase == Phase::Watching && a.camera == 0);
         w.run(10);
         CHECK(b.in_there && a.camera == b.id);
         w.foes_die();
         w.run(60);
         CHECK(w.sign_lost < 0 && !a.sign && !b.sign);
     }},
    {"a sign's fight, the last one who stands is gone", [](World& w, Node& a, Node& b, Node& c) {
         w.sign_begins({&a, &b, &c});
         w.run(20);
         a.die();
         c.die();
         w.run(5);
         w.leave(&b, Out::Lost);
         w.run(3);
         CHECK(a.releases.size() == 1 && w.sign_lost > 0);
         w.run(35);
         CHECK(!a.sign && !c.sign && b.homes == 1 && b.alive);
     }},
    {"a sign's fight, the host is gone and friends watch", [](World& w, Node& a, Node& b, Node& c) {
         w.sign_begins({&a, &b, &c});
         w.run(20);
         a.die();
         b.die();
         w.run(5);
         w.leave(&b, Out::Lost);
         w.leave(&c, Out::Lost);
         a.here = false;
         w.run(40);
         CHECK(b.homes == 1 && c.homes == 1 && b.alive && c.alive && b.releases.empty());
     }},
    {"a sign's fight, the host alone in it", [](World& w, Node& a, Node& b, Node&) {
         w.sign_begins({&a});
         w.run(20);
         a.die();
         CHECK(a.started && w.sign_lost > 0);  // (at once: the game's own way)
         w.run(35);
         CHECK(!a.sign && a.alive && b.keeps + b.overs + b.resets == 0);
     }},
    {"a sign's fight, a rest outside meanwhile", [](World& w, Node& a, Node& b, Node& c) {
         w.sign_begins({&a, &b});
         w.run(20);
         a.die();
         w.run(5);
         CHECK(c.team.may_rest());
         c.team.want_reset(Why::Rest);
         w.run(10);
         CHECK(c.resets == 1 && a.resets + b.resets == 0 && a.releases.empty() && a.team.own().phase == Phase::Watching);
         w.foes_die();
         w.run(60);
         CHECK(a.resets == 1 && b.resets == 1 && c.resets == 1);
     }},
    {"a sign's fight, a death outside meanwhile", [](World& w, Node& a, Node& b, Node& c) {
         w.sign_begins({&a, &b});
         w.run(20);
         a.die();
         w.run(2);
         c.die();
         w.run(30);
         CHECK(c.keeps == 1 && c.overs == 0 && a.releases.empty());
         b.die();
         c.die();
         w.run(40);
         CHECK(c.keeps == 2 && c.overs == 0 && !a.sign && !b.sign);
     }},
    {"a sign's fight, the friend who won it is out first", [](World& w, Node& a, Node& b, Node&) {
         w.sign_begins({&a, &b});
         w.run(20);
         w.last_words = 6;
         a.die();
         w.run(5);
         w.foes_die();
         a.sees_dead_at = w.t + 9;
         w.run(8.5);
         CHECK(!b.sign_number() && a.in_there && !a.sign_won && a.releases.empty());
         w.run(50);
         CHECK(w.sign_lost < 0 && a.releases.empty() && !a.sign && a.alive);
     }},
    {"a sign's fight, a friend who has won it before", [](World& w, Node& a, Node& b, Node&) {
         b.had_mark = true;
         w.sign_begins({&a, &b});
         w.run(20);
         b.die();
         w.run(5);
         w.foes_die();
         w.run(85);
         CHECK(!a.sign && !b.sign && b.alive && b.releases.empty());
     }},
    {"rests", [](World& w, Node& a, Node& b, Node& c) {
         b.team.want_reset(Why::Rest);
         w.run(3);
         CHECK(a.resets == 1 && b.resets == 1 && c.resets == 1);
         a.team.want_reset(Why::Time);
         w.run(3);
         CHECK(a.resets == 2 && b.resets == 2 && c.resets == 2);
         b.team.want_reset(Why::Rest);
         c.team.want_reset(Why::Rest);
         w.run(5);
         CHECK(a.team.own().ordered == 4 && a.resets >= 3 && a.resets <= 4);
     }},
    {"a rest while a teammate fights", [](World& w, Node& a, Node& b, Node& c) {
         c.fight = 1;
         w.run(2);
         CHECK(!b.team.may_rest() && !a.team.may_rest() && c.team.may_rest());
         b.team.want_reset(Why::Rest);
         a.team.want_reset(Why::Rest);
         w.run(3);
         CHECK(a.refusals == 1 && b.refusals == 1 && a.resets + b.resets + c.resets == 0);
         b.team.set_seated(true);
         CHECK(b.team.may_rest());
         b.team.set_seated(false);
     }},
    {"into an Evergaol while a teammate fights a boss", [](World& w, Node& a, Node& b, Node& c) {
         c.fight = 1;
         w.run(2);
         b.kneel();
         CHECK(b.kneels >= 0);
         w.run(1);
         CHECK(b.kneels < 0 && b.alone_in == 1);
         a.kneel();
         CHECK(a.kneels < 0 && a.alone_in == 1);  // (the host asks nobody)
         w.run(1);
         CHECK(a.resets + b.resets + c.resets == 0 && a.refusals + b.refusals + c.refusals == 0);
         b.fight = 1;  // they are in it now, and it is one fight: whoever falls watches the other
         w.run(2);
         c.die();
         w.run(10);
         CHECK(c.watched == 1 && c.releases.empty());
         a.team.want_reset(Why::Rest);  // a rest is refused as ever, and says so
         w.run(1);
         CHECK(a.refusals == 1 && a.alone_in == 1 && a.resets + b.resets == 0);
     }},
    {"into an Evergaol, and nobody fights", [](World& w, Node& a, Node& b, Node& c) {
         b.kneel();
         w.run(2);
         CHECK(a.resets == 1 && b.resets == 1 && c.resets == 1 && b.alone_in == 0 && b.kneels < 0);
         a.kneel();
         w.run(2);
         CHECK(a.resets == 2 && b.resets == 2 && c.resets == 2 && a.alone_in == 0 && a.kneels < 0);
     }},
    {"two into an Evergaol, one right after the other", [](World& w, Node& a, Node& b, Node& c) {
         b.kneel();
         w.run(0.05);
         c.kneel();
         w.run(5);
         CHECK(b.kneels < 0 && c.kneels < 0 && b.alone_in + c.alone_in == 0 && b.resets <= 2 && b.resets == c.resets);
         const int before = b.resets;
         b.fight = 1;  // the first one is in there, and the host after them
         w.run(1);
         a.kneel();
         c.kneel();
         w.run(1);
         CHECK(a.alone_in == 1 && c.alone_in == 1 && b.resets == before && a.refusals + c.refusals == 0);
     }},
    {"into an Evergaol, and the answer is late", [](World& w, Node&, Node& b, Node& c) {
         w.lag_min = w.lag_max = 2;
         c.fight = 1;
         w.run(3);
         b.kneel();
         w.run(2.9);
         CHECK(b.kneels >= 0 && b.alone_in == 0);
         w.run(0.2);
         CHECK(b.kneels < 0 && b.alone_in == 1);
         b.team.want_reset(Why::Rest);  // (the answer to the scene is still to come, and is not the one to this)
         w.run(1.5);
         CHECK(b.refusals == 0);
         w.run(3);
         CHECK(b.refusals == 1 && b.alone_in == 1 && b.resets == 0);
         c.fight = 0;
         w.run(3);
         b.kneel();
         w.run(3.1);
         CHECK(b.alone_in == 2 && b.resets == 0);
         w.run(1.5);
         CHECK(b.alone_in == 2 && b.resets == 1);  // it was granted after all
         b.kneel();
         w.run(4);
         c.fight = 1;
         w.run(4);
         b.team.want_reset(Why::Rest);
         w.run(5);
         CHECK(b.refusals == 2 && b.alone_in == 3);
     }},
    {"into an Evergaol, and other questions are on the way", [](World& w, Node& a, Node& b, Node& c) {
         w.lag_min = w.lag_max = 1;
         w.run(2);
         c.team.want_reset(Why::Rest);
         w.run(0.2);
         b.team.want_reset(Why::Rest);  // these two are granted
         w.run(0.2);
         b.kneel();                     // ... and this is not, but by then the friend's rest has set them free
         w.run(0.9);
         a.fight = 1;
         w.run(4);
         CHECK(b.kneels < 0 && b.resets >= 1 && b.alone_in == 0 && b.refusals == 0);
         Fight lost;
         lost.boss[0] = {900002, 0x20000002, 0x0A000000};
         b.team.want_reset(Why::Lost, lost);  // the host has no answer to this
         w.run(0.1);
         b.kneel();
         w.run(2.3);
         CHECK(b.kneels < 0 && b.alone_in == 1 && b.refusals == 0);
     }},
    {"into an Evergaol, and no answer comes", [](World& w, Node& a, Node& b, Node& c) {
         c.fight = 1;
         w.run(2);
         w.mute = a.id;
         b.kneel();
         w.run(2.9);
         CHECK(b.kneels >= 0);
         w.run(0.2);
         CHECK(b.kneels < 0 && b.alone_in == 1 && b.resets == 0);
         w.mute = 0;
     }},
    {"into an Evergaol, and the host is gone", [](World& w, Node& a, Node& b, Node& c) {
         c.fight = 1;
         w.run(2);
         w.mute = a.id;
         b.kneel();
         w.run(0.5);
         b.team.end();
         CHECK(b.kneels < 0 && b.alone_in == 1);
         const int before = b.resets;
         b.kneel();  // alone now
         CHECK(b.resets == before + 1 && b.kneels < 0 && b.alone_in == 1);
         b.here = false;
         w.mute = 0;
         a.team.left(b.id);
         c.team.left(b.id);
     }},
    {"into an Evergaol before the host has said a word", [](World& w, Node&, Node&, Node&) {
         w.lag_min = w.lag_max = 25;
         Node* const d = w.add(false);
         w.join(d);
         w.run(16);
         CHECK(d->loaded && d->alone_in == 0);
         d->kneel();
         CHECK(d->kneels < 0 && d->alone_in == 1);
         w.lag_min = 0.01, w.lag_max = 0.12;
         w.run(30);
     }},
    {"into an Evergaol, and a load comes first", [](World& w, Node&, Node& b, Node& c) {
         c.fight = 1;
         w.run(2);
         b.kneel();
         b.ask_load();
         w.run(20);
         CHECK(b.alone_in == 0 && b.refusals == 0 && b.keeps + b.overs == 0);
     }},
    {"into an Evergaol while the fight in it is lost", [](World& w, Node& a, Node& b, Node& c) {
         w.near_to[1] = {b.id};
         c.fight = 1;
         w.run(3);
         c.die();
         b.kneel();
         w.run(12);
         CHECK(b.kneels < 0 && b.resets >= 1 && a.resets == b.resets);
     }},
    {"a rest while one loads and one joins", [](World& w, Node& a, Node& b, Node& c) {
         c.start_load(Reload::None);
         Node* d = w.add(false);
         w.join(d);
         w.run(1);
         b.team.want_reset(Why::Rest);
         w.run(0.7);
         CHECK(a.resets == 1 && b.resets == 1 && c.resets == 0 && d->resets == 0);
         w.run(30);
         CHECK(c.resets == 1 && d->resets == 1);
         Node* e = w.add(false);
         w.join(e);
         w.run(30);
         CHECK(e->resets == 0);
     }},
};

int scene(const Scene& s, unsigned first = 1, unsigned last = 200) {
    const int before = g_failed;
    for (unsigned seed = first; seed <= last; ++seed) {
        g_scene = std::string(s.name) + ", seed " + std::to_string(seed);
        World w(seed);
        w.nagging = seed % 2 == 0;
        w.same_place = seed % 4 < 2;
        Node* a = w.add(true);
        Node* b = w.add(false);
        Node* c = w.add(false);
        w.join(b);
        w.join(c);
        w.run(20);
        s.run(w, *a, *b, *c);
        if (a->here) w.quiet_end();
    }
    return g_failed - before;
}

// ---------------------------------------------------------------- at random
void random_run(unsigned seed, long* deaths, long* resets, long* watched, long* dropped, long* overs, long* shows) {
    g_scene = "random, seed " + std::to_string(seed);
    World w(seed);
    w.lag_max = w.rnd(0.03, 0.2);
    w.nagging = seed % 2 == 0;
    w.same_place = seed % 4 < 2;
    if (seed % 8 > 3) w.dying = w.rnd(0.5, 3.5);
    w.add(true);
    const int guests = 1 + static_cast<int>(w.rnd(0, 4));
    for (int i = 0; i < guests; ++i) w.join(w.add(false));
    for (int boss = 1; boss <= 2; ++boss) {
        for (auto& n : w.nodes) {
            if (w.rnd(0, 1) < 0.5) w.near_to[boss].insert(n->id);
        }
    }
    if (seed % 5 < 2) w.field = {2};
    const double end = w.rnd(60, 240), dt = 1.0 / 60;
    const bool raids = seed % 3 != 0;
    for (auto& n : w.nodes) n->had_mark = !n->host && w.rnd(0, 1) < 0.1;
    const auto free = [](Node& n) {
        return n.here && n.loaded && n.alive && !n.asked && !n.sign && !n.fight && !n.team.own().fight.on() && !n.resetting() && n.kneels < 0;
    };
    while (w.t < end) {
        if (free(*w.nodes[0]) && !w.raided() && w.chance(0.03, dt)) {
            std::vector<Node*> who{w.nodes[0].get()};
            for (auto& n : w.nodes) {
                if (!n->host && free(*n) && w.rnd(0, 1) < 0.7) who.push_back(n.get());
            }
            w.sign_begins(who);
        }
        if (w.signs && w.foes_died < 0 && w.nodes[0]->in_there && w.chance(0.04, dt)) w.foes_die();
        if (raids && w.count.view().undecided() == w.raided() && w.chance(w.raided() ? 0.02 : 0.05, dt)) w.raid({});
        for (Raider& r : w.raiders) {
            if (!r.here || r.goes_at >= 0) continue;
            if (w.chance(1, dt)) {
                const Id who = 1 + static_cast<Id>(w.rnd(0, 0.999) * static_cast<double>(w.nodes.size()));
                if (!r.reach.erase(who)) r.reach.insert(who);
            }
            if (w.chance(0.03, dt)) w.raider_dies(r);
            else if (w.chance(0.01, dt)) r.goes_at = w.t;
        }
        for (auto& n : w.nodes) {
            if (!n->here) {
                if (n->going && n->loaded && n->alive && !n->title && w.chance(n->asked ? 0.5 : 0.05, dt)) n->die();
                if (!n->going && w.chance(0.05, dt)) w.join(n.get());
                continue;
            }
            // (more often in a death: the ways out of one are what goes wrong)
            if (!n->host && w.chance(n->doors.waits() ? 0.05 : 0.004, dt)) {
                w.leave(n.get(), static_cast<Out>(static_cast<int>(w.rnd(0, 2.999))));
                continue;
            }
            if (w.chance(0.1, dt)) {  // somebody's place is not loaded here any more, or is again
                const Id who = 1 + static_cast<Id>(w.rnd(0, 1) * static_cast<double>(w.nodes.size() - 1) + 0.5);
                if (!n->unseen.erase(who)) n->unseen.insert(who);
            }
            if (w.chance(0.2, dt)) n->team.show_next(w.rnd(0, 1) < 0.5 ? 1 : -1);
            // The game loads by itself while its player waits (a warp of its scripts): that death is history.
            if (n->loaded && !n->sign && n->team.own().phase == Phase::Watching && w.chance(0.01, dt)) {
                n->ask_load();
                continue;
            }
            if (!n->loaded || !n->alive) continue;
            if (n->asked) {
                if (w.chance(0.5, dt)) n->die();
                continue;
            }
            if (n->sign) {
                if (w.chance(0.05, dt)) n->die();
                continue;
            }
            if (w.chance(0.03, dt)) n->fight = 1 + static_cast<int>(w.rnd(0, 2));
            if (n->fight && w.chance(0.01, dt)) n->fight = 0;
            if (n->near_to_him && w.chance(0.03, dt)) n->near_to_him = 0;
            if (w.chance(n->fight || n->team.own().fight.invasion ? 0.05 : 0.01, dt)) n->die();
            if (n->kneels >= 0) continue;
            if (n->alive && !n->fight && !n->resetting() && w.chance(0.03, dt)) {
                n->kneel();
                ++g_kneels;
                continue;
            }
            if (n->alive && w.chance(0.005, dt)) {
                n->remembers();
                ++g_memories;
                continue;
            }
            const bool held = n->view.holds(n->id);  // (session::no_travel, no_rest)
            if (n->alive && !n->fight && n->team.may_rest() && (!held || n->view.rest_ends_it()) && w.chance(0.03, dt)) n->team.want_reset(Why::Rest);
            if (n->alive && !n->fight && !held && w.chance(0.01, dt)) n->ask_load();
        }
        if (w.chance(0.02, dt)) {  // a boss dies
            const int boss = 1 + static_cast<int>(w.rnd(0, 2));
            w.beaten(boss);
            w.dead[boss] = false;  // (another one, for this test)
        }
        w.step(dt);
    }
    w.quiet_end();
    for (auto& n : w.nodes) {
        *deaths += n->team.own().falls;
        *resets += n->resets;
        g_alone_in += n->alone_in;
        *watched += n->watched;
        *overs += n->overs;
        *shows += n->shows;
    }
    *dropped += w.stale_dropped;
    g_raids += w.invasions;
}

}  // namespace

// ---------------------------------------------------------------- which bosses we fight (bossrooms.cpp)
namespace {
struct Watcher : coop::bossrooms::Eyes {
    std::set<uint32_t> in;
    float metres = -1;
    int asked = 0, lines = 0;
    bool stands_in(uint32_t region) override {
        ++asked;
        return in.count(region) != 0;
    }
    float metres_to(const Boss&) override { return metres; }
    uint32_t here = 0;                       // our play region
    std::set<uint32_t> halls;                // those without invaders
    std::set<std::pair<int32_t, uint32_t>> fighters;  // who stands in whose fight, and in which region
    uint32_t region() override { return here; }
    bool is_hall(uint32_t r) override { return halls.count(r) != 0; }
    bool fought_beside(const Boss& b, uint32_t r) override { return fighters.count({b.name, r}) != 0; }
    uint32_t map = 0;
    float pos[3] = {};
    std::set<uint32_t> told;  // the rooms that we have been set down in
    uint32_t ground() override { return coop::bossrooms::ground_at(here, map, pos); }
    void set_down_in(uint32_t r) override { told.insert(r); }
    void log(const char* what, const Boss& b) override {
        ++lines;
        if (g_log) std::printf("     boss %d: %s\n", b.name, what);
    }
};
Fight up(int32_t name, uint32_t block, int32_t second = -1) {
    Fight f;
    f.boss[0] = {name, 7, block};
    if (second != -1) f.boss[1] = {second, 8, block};
    return f;
}
#define ROOM(x) \
    ((x) ? void() : (void)(++g_failed, std::printf("FAILED (rooms, line %d): %s\n", __LINE__, #x)))
void rooms_test() {
    using coop::bossrooms::Rooms;
    constexpr uint32_t kCapital = 0x0B050000, kLeyndell = 0x0B000000, kStormveil = 0x0A000000, kField = 0x3C2A2400, kRiver = 0x0C020000,
                       kGroveside = 0x1F030000;
    {   // a second form's bar, and we stand outside; then we walk in, and a scene carries us on
        Watcher w;
        Rooms r(w);
        const Fight bar = up(904720001, kCapital);
        for (int i = 0; i < 5; ++i) ROOM(!r.ours(bar, kCapital).on());
        ROOM(w.lines == 1);
        w.in = {11052800};
        ROOM(r.ours(bar, kCapital).on());
        w.in.clear();
        ROOM(r.ours(bar, kCapital).on());
        ROOM(w.lines == 2);
        r.load_begins(true);  // the scene, with a load
        ROOM(r.ours(bar, kCapital).on());
        r.load_begins(false);  // our death
        ROOM(!r.ours(bar, kCapital).on());
    }
    {   // the Grafted Scion: his script carries the beaten player off alive, by a load, and leaves the bar up
        constexpr uint32_t kChapel = 0x0A010000, kGraveyard = 0x12000000;
        const Fight scion = up(904690000, kChapel);
        Watcher w;
        Rooms r(w);
        w.in = {10012800};
        w.metres = 8;
        ROOM(r.ours(scion, kChapel, 100).on());
        r.load_begins(true);
        w.in.clear();
        w.metres = -1;
        ROOM(r.ours(scion, kGraveyard, 130).on());  // (his place may still be loading)
        ROOM(r.ours(scion, kGraveyard, 139).on());
        ROOM(!r.ours(scion, kGraveyard, 140.1).on());
        ROOM(!r.ours(scion, kGraveyard, 500).on());
        r.load_begins(false);  // (so the next load is one without a fight)
        ROOM(!r.ours(scion, kGraveyard, 510).on());
        // Another load in the middle: counted anew, and over all the same.
        w.in = {10012800};
        w.metres = 8;
        ROOM(r.ours(scion, kChapel, 600).on());
        r.load_begins(true);
        w.metres = -1;
        w.in.clear();
        ROOM(r.ours(scion, kGraveyard, 620).on());
        r.load_begins(true);
        ROOM(r.ours(scion, kGraveyard, 640).on() && !r.ours(scion, kGraveyard, 651).on());
        // A fight that does go on behind a load: its boss is there, now or a moment later.
        w.in = {10012800};
        w.metres = 8;
        ROOM(r.ours(scion, kChapel, 700).on());
        r.load_begins(true);
        w.metres = -1;
        ROOM(r.ours(scion, kChapel, 710).on());
        w.metres = 20;
        ROOM(r.ours(scion, kChapel, 715).on());
        w.metres = -1;
        ROOM(r.ours(scion, kChapel, 760).on());
    }
    {   // beside a boss of the open world
        Watcher w;
        const Fight sentinel = up(903251600, 0x3C2A2400);
        for (const float m : {0.0f, 20.0f, 64.0f, 119.0f}) {
            w.metres = m;
            ROOM(coop::bossrooms::beside(sentinel, w));
        }
        for (const float m : {-1.0f, 121.0f}) {
            w.metres = m;
            ROOM(!coop::bossrooms::beside(sentinel, w));
        }
        w.metres = 5;
        ROOM(!coop::bossrooms::beside(up(904690000, 0x0A010000), w) && !coop::bossrooms::beside(up(904760000, 0x3C343500), w));  // (a door)
        ROOM(!coop::bossrooms::beside(Fight{}, w));
        ROOM(coop::bossrooms::beside(up(904650600, 0x0C020000), w));  // under the ground
    }
    {   // the door, long before the second form
        Watcher w;
        Rooms r(w);
        w.in = {11002800};
        ROOM(!r.ours(Fight{}, kLeyndell).on());
        w.in.clear();
        ROOM(r.ours(up(902130003, kLeyndell), kLeyndell).on());
        ROOM(w.lines == 0);
    }
    {   // the fog door of Groveside Cave: the bar is up, the boss comes to the door, and we stand 3 metres outside
        Watcher w;
        Rooms r(w);
        const Fight bar = up(903970310, kGroveside);
        w.metres = 3;
        for (int i = 0; i < 5; ++i) ROOM(!r.ours(bar, kGroveside).on());
        w.in = {31032800};
        ROOM(r.ours(bar, kGroveside).on());
    }
    {   // the bar alone never says it, whoever it is and however near
        size_t n = 0;
        const coop::bossrooms::Room* const rows = coop::bossrooms::rooms(&n);
        ROOM(n > 130);
        for (size_t i = 0; i < n; ++i) {
            if (rows[i].metres > 0) continue;
            const uint32_t region = rows[i].region[0];
            const uint32_t block = region < 1000000000u
                                       ? (region / 1000000) << 24 | (region / 10000 % 100) << 16
                                       : (region / 1000000000 + 59) << 24 | (region / 1000000 % 100) << 16 | (region / 10000 % 100) << 8;
            Watcher w;
            Rooms r(w);
            w.metres = 1;
            ROOM(!r.ours(up(rows[i].name, block), block).on());
            for (const uint32_t one : rows[i].region) {
                if (!one) continue;
                w.in = {one};
                Rooms again(w);
                ROOM(again.ours(up(rows[i].name, block), block).on());
            }
        }
    }
    {   // set down in the hall by a load or the Death Knell: Leyndell of ashes, its hall 11050000 and the land before it 11050001
        constexpr uint32_t kHall = 11050000, kLand = 11050001;
        constexpr int32_t kGodfrey = 904720000, kHoarah = 904720001;
        struct Lands {
            Watcher w;
            Rooms r{w};
            double t = 100;
            Lands() { w.halls = {kHall}; }
            bool stay(double seconds, int32_t boss = 904720000, uint32_t map = 0x0B050000) {
                bool in = false;
                for (const double end = t + seconds; t < end; t += 0.02) in = r.ours(up(boss, map), map, t).on();
                return in;
            }
        };
        {
            Lands l;
            l.r.load_begins(false);
            l.w.here = kHall;
            ROOM(!l.stay(5));                       // two of them, and nobody is in
            l.w.fighters = {{kGodfrey, kHall}};     // ... until one comes through the fog
            ROOM(l.w.told.empty() && l.stay(0.1));
            ROOM((l.w.told == std::set<uint32_t>{11052800, 11052801}));  // (whose scenes are ours too)
            l.w.fighters.clear();                   // that one falls, and we fight on
            ROOM(l.stay(5) && l.stay(5, kHoarah));  // in the second form too
            ROOM(l.r.came_in(11052805));            // and we hear the music
            l.r.load_begins(true);
            ROOM(l.stay(1));
            l.r.load_begins(false);  // our death, and the grace
            l.w.here = kLand;
            l.w.fighters = {{kGodfrey, kHall}};
            ROOM(!l.stay(5));
        }
        {   // the Knell's trip without a load, and the region of before for a moment
            Lands l;
            l.w.fighters = {{kGodfrey, kHall}};
            l.w.here = kLand;
            ROOM(!l.stay(3));
            l.r.set_down();
            ROOM(!l.stay(0.5));
            l.w.here = kHall;
            ROOM(!l.stay(0.5) && l.stay(1));
        }
        {   // walked there from outside; and set down in it, gone out of it and back
            Lands l;
            l.r.load_begins(false);
            l.w.here = kLand;
            l.w.fighters = {{kGodfrey, kHall}};
            ROOM(!l.stay(3));
            l.w.here = kHall;
            ROOM(!l.stay(5));
            Lands m;
            m.r.load_begins(false);
            m.w.here = kHall;
            ROOM(!m.stay(3));
            m.w.here = kLand;
            ROOM(!m.stay(1));
            m.w.here = kHall;
            m.w.fighters = {{kGodfrey, kHall}};
            ROOM(!m.stay(5));
        }
        {   // who stands elsewhere, who fights another one, a region that is not known, land where invaders come
            for (int i = 0; i < 4; ++i) {
                Lands l;
                l.r.load_begins(false);
                l.w.here = i == 2 ? 0 : i == 3 ? kLand : kHall;
                l.w.halls.insert(0);
                l.w.fighters = {{i == 1 ? 902130003 : kGodfrey, i == 0 ? kLand : l.w.here}};
                ROOM(!l.stay(5));
            }
        }
        {   // the Fire Giant, 200 m from his door: set down on his ground before his fight begins, and by nobody's side
            constexpr uint32_t kGround = 6502010, kTile = 0x3C343500, kHis = 0x3C343400, kDoor = 1052532800;
            constexpr int32_t kGiant = 904760000;
            const struct {
                float x, z;  // metres of the whole open world
                bool in;
            } places[] = {{13391, 13383, true}, {13350, 13470, true}, {13346, 13540, true}, {13309, 13474, true}, {13484, 13338, true},
                          {13262, 13441, false}, {13288, 13476, false}, {13328, 13555, false}, {13234, 13485, false}};
            for (const auto& p : places) {
                for (const uint32_t tile : {kTile, kHis}) {
                    const auto put = [&](Lands* l, uint32_t region) {
                        l->w.halls.clear();
                        l->w.here = region;
                        l->w.map = tile;
                        l->w.pos[0] = p.x - (tile >> 16 & 0xFF) * 256.0f;
                        l->w.pos[2] = p.z - (tile >> 8 & 0xFF) * 256.0f;
                    };
                    Lands l;
                    l.r.load_begins(false);
                    put(&l, kGround);
                    ROOM(l.stay(3, kGiant, tile) == p.in);
                    ROOM((l.w.told == (p.in ? std::set<uint32_t>{kDoor} : std::set<uint32_t>{})));
                    l.r.load_begins(false);  // our death, and the grace before his ground
                    put(&l, 6502000);
                    l.w.told.clear();
                    ROOM(!l.stay(3, kGiant, tile) && l.w.told.empty());
                    Lands m;  // on foot past both walls, by whatever way: nobody has set us down there
                    m.r.load_begins(false);
                    put(&m, 6502000);
                    ROOM(!m.stay(3, kGiant, tile));
                    put(&m, kGround);
                    ROOM(!m.stay(3, kGiant, tile) && m.w.told.empty());
                }
            }
        }
        {   // a boss that counts by the distance is not asked about
            Lands l;
            l.r.load_begins(false);
            l.w.here = kHall;
            l.w.metres = 500;
            l.w.fighters = {{904510000, kHall}};
            ROOM(!l.stay(5, 904510000, 0x0C030000));
        }
        coop::teamlogic::Status s;
        s.fight = up(kGodfrey, kCapital);
        const Boss boss = s.fight.boss[0], other = up(kGodfrey, kLeyndell).boss[0];
        for (const Phase p : {Phase::Standing, Phase::Fallen, Phase::Watching, Phase::Loading}) {
            s.phase = p;
            ROOM(coop::bossrooms::stands_in_fight(s, boss) == (p == Phase::Standing) && !coop::bossrooms::stands_in_fight(s, other));
        }
    }
    {   // whose fight goes on without anybody: a script has begun it
        const auto boss = [](int32_t name, uint32_t block) { return up(name, block).boss[0]; };
        using coop::bossrooms::by_script;
        ROOM(by_script(boss(903970310, 0x1F030000)) && by_script(boss(903050500, 0x3C333900)));
        ROOM(by_script(boss(904730000, 0x3C342600)) && by_script(boss(904510000, 0x0C030000)));  // Radahn, Fortissax
        ROOM(!by_script(boss(904510600, 0x3C293400)) && !by_script(boss(904650600, 0x0C020000)));  // Lansseax, a dragonkin
        ROOM(by_script(boss(777, 0x1F030000)) && !by_script(boss(777, 0x3C333900)));  // a mod's
    }
    {   // the open world: before a castle's door, behind it, and on the next tile; far off nobody asks
        Watcher w;
        Rooms r(w);
        const Fight bar = up(903050500, 0x3C333900);  // Commander Niall, m60_51_57
        w.metres = 30;
        ROOM(!r.ours(bar, 0x3C333900).on() && w.asked == 2);
        w.in = {1051572800};
        ROOM(!r.ours(bar, 0x3C353900).on() && !r.ours(bar, 0x3D333900).on() && w.asked == 2);
        ROOM(r.ours(bar, 0x3C343800).on());
    }
    {   // one name in two catacombs, and a boss with four regions
        Watcher w;
        w.in = {30022800};
        ROOM(Rooms(w).ours(up(904260301, 0x1E020000), 0x1E020000).on());
        ROOM(!Rooms(w).ours(up(904260301, 0x1E010000), 0x1E010000).on());
        for (const uint32_t region : {13002850u, 13002851u, 13002852u, 13002853u}) {
            w.in = {region};
            ROOM(Rooms(w).ours(up(903575000, 0x0D000000), 0x0D000000).on());
        }
    }
    {   // a mod's boss, whose name the game does not have: where the map's own bosses are fought
        Watcher w;
        Rooms r(w);
        const Fight bar = up(77, kGroveside);
        w.metres = 3;
        ROOM(!r.ours(bar, kGroveside).on());
        w.in = {31042800};
        r.ours(Fight{}, 0x1F040000);  // (another cave's room, and from there to this one on foot)
        ROOM(!r.ours(bar, kGroveside).on());
        w.in = {31032800};
        ROOM(r.ours(bar, kGroveside).on());
    }
    {   // only our own map's regions are asked for, each once, and no more after we have stood there
        Watcher w;
        Rooms r(w);
        r.ours(Fight{}, kStormveil);
        ROOM(w.asked == 2);  // Godrick's, Margit's
        r.ours(Fight{}, 0x0C030000);
        ROOM(w.asked == 3);  // Fia's champions: five rows, one region
        w.in = {10002850};
        r.ours(Fight{}, kStormveil);
        ROOM(w.asked == 5);
        r.ours(Fight{}, kStormveil);
        ROOM(w.asked == 6);
        r.ours(Fight{}, 0x1D000000);
        ROOM(w.asked == 6);
    }
    for (const Fight& bar : {up(904650600, kRiver), up(1, kField)}) {  // field bosses: 70 metres in, 120 out
        Watcher w;
        Rooms r(w);
        const struct {
            float metres;
            bool in;
        } way[] = {{200, false}, {71, false}, {70, true}, {119, true}, {-1, true}, {121, false}, {90, false}, {-1, false}, {10, true}};
        for (const auto& step : way) {
            w.metres = step.metres;
            ROOM(r.ours(bar, bar.boss[0].block).on() == step.in);
        }
        r.ours(Fight{}, bar.boss[0].block);  // the bar goes, and comes again
        w.metres = 90;
        ROOM(!r.ours(bar, bar.boss[0].block).on());
    }
    {   // two bars: only the one we fight
        Watcher w;
        Rooms r(w);
        w.in = {10002800};
        const Fight f = r.ours(up(904750000, kStormveil, 902130000), kStormveil);
        ROOM(f.boss[0].name == 904750000 && f.boss[1].name == -1);
    }
}

// ---------------------------------------------------------------- a boss's music (bossmusic.h)
// The script is played as it was read (common event 9005822): it starts the music when the fight's flag is on, whoever set
// it, ends it when the boss is dead, and begins again after a load or a rest. "In combat" is: the music plays.
void music_test() {
    constexpr uint32_t kCave = 0x1F030000, kFight = 31032805, kMusic = 931000;
    struct Player {
        Watcher eyes;
        coop::bossrooms::Rooms rooms{eyes};
        coop::bossmusic::Held held;
        bool started = false, playing = false;
        int starts = 0;
        void now(int32_t state) {
            playing = state >= 0;
            starts += state == 0;
        }
        void order(int32_t state) {
            if (held.order(kFight, kMusic, state, rooms.came_in(kFight))) now(state);
        }
        void frame(bool fight, bool dead) {
            if (fight && !dead && !started) {
                started = true;
                order(0);
            }
            if (dead && started) {
                started = false;
                order(-2);
            }
            rooms.ours(Fight{}, kCave);
            held.tick([&](uint32_t f) { return rooms.came_in(f); },
                      [&](uint32_t f, uint32_t music, int32_t state) {
                          ROOM(f == kFight && music == kMusic);
                          now(state);
                      });
        }
        void load() {
            rooms.load_begins(false);
            held.clear();
            started = playing = false;
        }
    };
    {   // one goes in, falls and loads; the other one stands outside all the time, and goes in with the next try
        Player in, out;
        in.eyes.in = {31032800};
        for (int i = 0; i < 9; ++i) in.frame(true, false), out.frame(true, false);
        ROOM(in.playing && !out.playing && in.starts == 1);
        in.eyes.in.clear();
        in.load();  // the fight is lost. In the game of the other one the script has heard nothing of it
        for (int i = 0; i < 9; ++i) in.frame(false, false), out.frame(true, false);
        ROOM(!in.playing && !out.playing);
        in.eyes.in = out.eyes.in = {31032800};
        for (int i = 0; i < 9; ++i) in.frame(true, false), out.frame(true, false);
        ROOM(in.playing && out.playing && out.starts == 1);
        in.frame(true, true), out.frame(true, true);
        ROOM(!in.playing && !out.playing);
    }
    {   // the boss dies while one is outside: nothing is heard there, and nothing is left for later
        Player out;
        out.frame(true, false);
        out.frame(true, true);
        ROOM(out.held.empty());
        out.eyes.in = {31032800};
        out.frame(true, true);
        ROOM(!out.playing && out.starts == 0);
    }
    {   // the second part of the music, ordered while we are outside, is what we hear when we come in
        Player out;
        out.frame(true, false);
        out.order(1);
        int32_t heard = -9;
        out.held.tick([](uint32_t) { return true; }, [&](uint32_t, uint32_t, int32_t state) { heard = state; });
        ROOM(heard == 1 && out.held.empty());
    }
    {   // a rest puts the world back while the music waits: the script begins again, and so do we
        Player out;
        out.frame(true, false);
        out.held.clear();
        out.eyes.in = {31032800};
        out.frame(false, false);
        ROOM(!out.playing);
    }
    {   // a room that the table does not know: as the game has it
        Watcher w;
        coop::bossrooms::Rooms r(w);
        ROOM(r.came_in(12032860) && r.came_in(1052382805) && !r.came_in(kFight) && !r.came_in(30152805));
        // ... and those whose flag does not begin with the room's number
        const struct {
            uint32_t fight, region, map;
        } odd[] = {{12090805, 12092800, 0x0C090000}, {19002805, 19002130, 0x13000000}, {31002855, 31002800, 0x1F000000},
                   {1043302805, 1043302850, 0x3C2B1E00}, {1252522805, 1052532800, 0x3C343500}, {1252522805, 1052532801, 0x3C343400}};
        for (const auto& o : odd) {
            Watcher eyes;
            coop::bossrooms::Rooms one(eyes);
            ROOM(!one.came_in(o.fight));
            eyes.in = {o.region};
            one.ours(Fight{}, o.map);
            ROOM(one.came_in(o.fight));
        }
    }
}

// ---------------------------------------------------------------- how strong the enemies are (scalelogic.h)
bool near_to(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// An enemy as two games have it: each changes its most health when the word of another number of players reaches it, and
// the owner's number travels as the game does it (packet 70): when it differs from the last one said, taken as it is, cut
// to the most the other game knows.
struct Copy {
    int health, most;
    void follow(int now) {
        health = coop::scalelogic::share(health, most, now);
        most = now;
    }
};
void share_between_games(int health, bool owner_first) {
    Copy owner{health, 1000}, guest{health, 1000};
    int said = health;
    const auto report = [&](bool again) {
        if (owner.health == said && !again) return;
        said = owner.health;
        guest.health = std::min(said, guest.most);
    };
    if (owner_first) {
        owner.follow(2400);
        report(false);
        guest.follow(2400);
    } else {
        guest.follow(2400);
        report(false);
        owner.follow(2400);
        report(false);
    }
    report(true);  // the owner says it again a little later
    ROOM(owner.health == guest.health && owner.most == guest.most);
    ROOM(std::fabs(owner.health - health * 2.4) <= 0.5);
}

void scaling_test() {
    using namespace coop::scalelogic;
    const Settings s;  // the INI's defaults: 80 / 0 / 40, bosses 140 / 0 / 40
    ROOM(near_to(rates(s.enemy, 0).health, 1) && near_to(rates(s.enemy, 0).damage, 1) && near_to(rates(s.enemy, 0).poise, 1));
    ROOM(near_to(rates(s.enemy, 1).health, 1.8f) && near_to(rates(s.boss, 1).health, 2.4f));
    ROOM(near_to(rates(s.boss, 5).health, 8) && near_to(rates(s.boss, 5).damage, 1));
    ROOM(near_to(rates(s.boss, 2).poise, 1 / 1.8f));
    ROOM(near_to(rates(Keys{0, 25, 0}, 4).damage, 2) && near_to(rates(Keys{1000, 1000, 1000}, 5).health, 51));
    ROOM(share(1000, 1000, 2400) == 2400 && share(500, 1000, 2400) == 1200 && share(1200, 2400, 1000) == 500);
    ROOM(share(1, 100000, 1000) == 1 && share(0, 1000, 2400) == 0 && share(-5, 1000, 2400) == -5);
    ROOM(share(50, 0, 700) == 700 && share(1200, 1000, 2400) == 2400);
    // Half way between the two: 110 % health for each further player, by any settings.
    namespace sl = coop::scalelogic;
    ROOM(near_to(rates(s, sl::Person, 0).health, 1) && near_to(rates(s, sl::Person, 1).health, 2.1f));
    ROOM(near_to(rates(s, sl::Person, 5).health, 6.5f) && near_to(rates(s, sl::Person, 5).damage, 1));
    ROOM(near_to(rates(s, sl::Person, 2).poise, 1 / 1.8f));
    const Settings odd{{75, 10, 20}, {150, 45, 61}};
    ROOM(near_to(rates(odd, sl::Person, 1).health, 2.125f) && near_to(rates(odd, sl::Person, 2).damage, 1.55f));
    ROOM(near_to(rates(odd, sl::Person, 2).poise, 1 / 1.81f));
    for (int level = 0; level < kLevels; ++level) {
        ROOM(rates(s, sl::Enemy, level).health == rates(s.enemy, level).health);
        ROOM(rates(s, sl::Boss, level).poise == rates(s.boss, level).poise);
    }
    // Henricus, Vyke who invades, Istvan, a White Mask, Hornsent in the Shadow Keep, Ensha, Thiollier in the Fissure, Leda and Dane in
    // Enir-Ilim; not Margit, not a soldier, not Vyke in his Evergaol, not Thiollier and Ansbach who help against Leda, and no row.
    for (const int row : {543690010, 523040020, 523450010, 523770068, 524140198, 543390079, 544190087, 524180189, 524250189}) {
        ROOM(coop::storyfoes::is_one(row));
    }
    for (const int row : {21300014, 43113010, 523040050, 524190189, 524160189, 0, -1}) ROOM(!coop::storyfoes::is_one(row));
    {   // the game counts to 524,287: a boss with more is held below, and takes as much less
        ROOM(held_least(104714) == kMostHealth - 1 && held_least(1000) == kMostHealth - 525);
        Rates r = rates(s.boss, 5);
        ROOM(!held(&r, 65500) && near_to(r.health, 8) && near_to(r.taken, 1));
        ROOM(held(&r, 104714) && near_to(r.taken, 524000.0f / (104714 * 8.0f)));
        const Keys all[] = {s.enemy, s.boss, {110, 0, 40}, {1000, 0, 0}};
        for (const Keys& k : all) {
            for (float own = 1000.97f; own < 300000; own += 37.03f) {
                for (int level = 0; level < kLevels; ++level) {
                    Rates one = rates(k, level);
                    const double wanted = static_cast<double>(own) * one.health;
                    const bool h = held(&one, static_cast<int>(own));
                    const int most = static_cast<int>(one.health * own);  // as the game counts it (437FA0)
                    ROOM(most <= kMostHealth + kRounding && (!h || most >= held_least(static_cast<int>(own))));
                    ROOM(std::fabs(most / static_cast<double>(one.taken) - wanted) <= (rate_at(level, k.health) + 1) * 2);
                }
            }
        }
    }
    for (int h = 1; h <= 1000; ++h) {  // up and down again: nothing is won or lost
        ROOM(share(share(h, 1000, 2400), 2400, 1000) == h);
        share_between_games(h, true);
        share_between_games(h, false);
    }
}
}  // namespace

int number_after(const std::string& text, const char* words) {
    const size_t at = text.rfind(words);
    return at == std::string::npos ? 0 : std::atoi(text.c_str() + at + std::strlen(words));
}

// All parts side by side. The first one's output is shown whole, of the others the lines that no part before had. A part that
// crashes, or a scene or a seed that nobody has played, is a failure.
int all_parts(const char* exe, int runs, unsigned seed) {
    std::vector<std::string> said(kParts);
    std::vector<int> code(kParts, -1);
    std::vector<std::thread> threads;
    for (int k = 0; k < kParts; ++k) {
        threads.emplace_back([&, k] {
            const std::string line = "\"\"" + std::string(exe) + "\" part " + std::to_string(k) + " " + std::to_string(kParts) + " " +
                                     std::to_string(runs) + " " + std::to_string(seed) + "\"";
            FILE* const out = _popen(line.c_str(), "r");
            if (!out) return;
            char text[512];
            while (std::fgets(text, sizeof text, out)) said[k] += text;
            code[k] = _pclose(out);
        });
    }
    for (std::thread& t : threads) t.join();
    int played = 0, scenes = 0, failed = 0;
    std::set<std::string> shown;
    for (int k = 0; k < kParts; ++k) {
        played += number_after(said[k], kPlayed);
        scenes += number_after(said[k], kScenesPlayed);
        failed += code[k] != 0;
        std::printf("---- part %d of %d, exit code %d\n", k + 1, kParts, code[k]);
        for (size_t from = 0, to; from < said[k].size(); from = to + 1) {
            to = std::min(said[k].find('\n', from), said[k].size());
            const std::string line = said[k].substr(from, to - from);
            if (shown.insert(line).second || line.find("FAILED") != std::string::npos) std::printf("%s\n", line.c_str());
        }
    }
    const int all = static_cast<int>(std::size(kScenes));
    std::printf("---- %d parts side by side, %d of them failed; %d of %d scenes, %d of %d random sessions played\n", kParts, failed,
                scenes, all, played, runs);
    const bool good = !failed && scenes == all && played == runs;
    std::printf("%s\n", good ? "all passed" : "FAILED");
    return !good;
}

int main(int argc, char** argv) {
    if (argc > 2 && !std::strcmp(argv[1], "scene")) {
        g_log = true;
        for (const Scene& s : kScenes) {
            if (std::strstr(s.name, argv[2])) {
                std::printf("---- %s\n", s.name);
                const unsigned seed = argc > 3 ? static_cast<unsigned>(std::atoi(argv[3])) : 1;
                scene(s, seed, seed);
            }
        }
        return g_failed != 0;
    }
    if (argc > 2 && !std::strcmp(argv[1], "seed")) {
        g_log = true;
        long n[6] = {};
        random_run(static_cast<unsigned>(std::atoi(argv[2])), &n[0], &n[1], &n[2], &n[3], &n[4], &n[5]);
        return g_failed != 0;
    }
    const bool part = argc > 3 && !std::strcmp(argv[1], "part");
    if (part) {
        g_part = std::atoi(argv[2]);
        g_parts = std::atoi(argv[3]);
        if (g_part < 0 || g_part >= g_parts) return 2;
        argc -= 3;
        argv += 3;
    }
    const int runs = argc > 1 ? std::atoi(argv[1]) : 300;
    const unsigned seed = argc > 2 ? static_cast<unsigned>(std::atoi(argv[2])) : 1;
    if (!part) return all_parts(argv[0], runs, seed);
    const int first = g_failed;
    rooms_test();
    std::printf("%-55s %s\n", "which bosses we fight", g_failed == first ? "ok" : "FAILED");
    const int music = g_failed;
    music_test();
    std::printf("%-55s %s\n", "a boss's music, inside and outside", g_failed == music ? "ok" : "FAILED");
    const int second = g_failed;
    scaling_test();
    std::printf("%-55s %s\n", "how strong the enemies are", g_failed == second ? "ok" : "FAILED");
    {
        int failed = vicinity_test::rule_test();
        long numbers = 0, changes = 0, handovers = 0, hits = 0;
        for (int i = g_part; i < runs; i += g_parts) {
            vicinity_test::Run run(seed + static_cast<unsigned>(i), i % 8 != 0);
            run.play();
            if (run.failed) std::printf("  (seed %u: %d)\n", seed + static_cast<unsigned>(i), run.failed);
            failed += run.failed;
            numbers += run.numbers;
            changes += run.changes;
            handovers += run.handovers;
            hits += run.hits;
        }
        g_failed += failed;
        std::printf("%-55s %s (%ld numbers taken, %ld changes of a level, %ld blocks with a new owner, %ld hits)\n",
                    "enemies scaled for the players near them", failed ? "FAILED" : "ok", numbers, changes, handovers, hits);
    }
    {
        const int failed = waypoint_test::run();
        g_failed += failed;
        std::printf("%-55s %s\n", "the beacons that all share", failed ? "FAILED" : "ok");
    }
    {
        const int failed = graceplaces_test::run();
        g_failed += failed;
        std::printf("%-55s %s\n", "the nearest site of grace", failed ? "FAILED" : "ok");
    }
    {
        long loads = 0;
        const int failed = type_test::run(runs, seed, &loads);
        g_failed += failed;
        std::printf("%-55s %s (%ld loads)\n", "a guest's type through deaths and trips", failed ? "FAILED" : "ok", loads);
    }
    {
        long loads = 0, laid = 0;
        const int failed = worldkeep_test::run(runs, seed, &loads, &laid);
        g_failed += failed;
        std::printf("%-55s %s (%ld loads, %ld dead found in them)\n", "the dead stay dead when the host travels", failed ? "FAILED" : "ok", loads, laid);
    }
    {
        const int failed = deadbook_test::run();
        g_failed += failed;
        std::printf("%-55s %s\n", "the host's book of the dead", failed ? "FAILED" : "ok");
    }
    {
        const int before = g_failed;
        long ends[4] = {};
        for (int i = g_part; i < runs * 4; i += g_parts) g_failed += graces_test::run(seed + static_cast<unsigned>(i), ends);
        std::printf("%-55s %s (%ld times home, %ld to the title, %ld saves, %ld rests on the way home)\n",
                    "a guest's own last grace", g_failed == before ? "ok" : "FAILED", ends[0], ends[1], ends[2], ends[3]);
    }
    {
        const auto said = [](const char* name, int failed) {
            g_failed += failed;
            std::printf("%-55s %s", name, failed ? "FAILED" : "ok");
        };
        for (const blocks_test::Scene& s : blocks_test::kScenes) {
            said(s.name, blocks_test::scene(s));
            std::printf("\n");
        }
        said("six players far apart, and every block has its owner", blockowners_test::run());
        std::printf("\n");
        said("64 players: horses and spirits have places of their own", players_test::places());
        said("... the players' numbers", players_test::numbers());
        said("... the tags are the nearest six's", players_test::tags());
        said("... the party record's places in the game", players_test::party_sites());
        said("... the hand-out of the enemies", players_test::share_out());
        said("... an enemy's level in the report of its health", players_test::levels());
        std::printf("\n");
        said("two who make the same gesture side by side", jolly_test::run());
        std::printf("\n");
        said("the price of a death", blossoms_test::run());
        std::printf("\n");
        said("a load as the host's session ends goes home", home_test::run());
        std::printf("\n");
        said("who leaves right after a boss is on the way home at once", fightend_test::run());
        std::printf("\n");
        said("a fallen invader, and others of their side", invaderfall_test::run());
        std::printf("\n");
        long resets = 0, old = 0;
        const int followed = resetfollow_test::run(runs, seed, &resets, &old);
        said("the world is put back around an invader", followed);
        std::printf(" (%ld resets followed, %ld packets about the old world dropped)\n", resets, old);
        std::printf("\n");
        said("what a load waits for, and the reports of loaded blocks", load_test::run());
        std::printf("\n");
        said("the choice between a stake and the last grace, while the others go on", leaving_test::run());
        std::printf("\n");
        said("... and of several who have lost a boss fight, one chooses later", box_test::run());
        said("the game's own crash at a start (strtok past a text)", startfault_test::run());
        said("how often the others are told where everybody is", sendrate_test::run());
        std::printf("\n");
        said("how the others' characters walk from place to place", netrate_test::run());
        std::printf("\n");
        said("whether and how the Death Knell goes", knell_test::run());
        std::printf("\n");
        said("the Death Knell's view, ended in every way", knell_test::view());
        std::printf("\n");
        said("the Death Knell's question to the other game, and the launch", knell_test::ask());
        said("held in the Death Knell's ring", knell_test::hold());
        std::printf("\n");
        said("the summon signs: who knows of which", signs_test::telling(std::min(runs, 200)));
        std::printf("\n");
        said("the summon signs: the pictures on the ground", signs_test::pictures(std::min(runs, 300)));
        std::printf("\n");
        said("the summon signs: whom they are for, and where", signs_test::places());
        std::printf("\n");
        said("the summon signs: leaving one, and the Knell's view", signs_test::leaving());
        std::printf("\n");
        said("the Death Knell's arrival and its price", arrival_test::run());
        std::printf("\n");
        said("the Memory of Grace of somebody who falls", graceitem_test::run());
        std::printf("\n");
        said("a teammate dies and rises, seen by another", bodies_test::run());
        std::printf("\n");
        said("what an enemy's AI remembers goes with it", aimemory_test::run());
        said("Torrent, seen by a teammate", mount_test::run());
        said("a friend and their horse on the way", late_test::run());
        said("an enemy waits for somebody to run it", runners_test::run());
        said("a parry counts for whoever makes it", parries_test::run());
        said("the Snail goes on when he has vanished", dice_test::run());
        std::printf("\n");
        said("an arrival without a motion, and its light", arrivals_test::run());
        std::printf("\n");
        said("what the game counts in frames", er_frames_test::run());
        said("where a teammate's horse is seen", horse_test::run());
        std::printf("\n");
        said("a teammate where nothing is loaded here", visible_test::run());
        std::printf("\n");
        said("one-time rewards and the bosses' runes", drops_test::run());
        std::printf("\n");
        said("a kill pays everybody once, also who loads", killpay_test::run());
        std::printf("\n");
        said("a Steam client that pauses", steamguard_test::run());
        std::printf("\n");
        said("an answer about the latest release", update_test::run());
        std::printf("\n");
        said("the save of a host who lies dead and waits", fallensave_test::run());
        std::printf("\n");
        said("the game's notices that ours replace", notices_test::run());
        std::printf("\n");
        said("the game's own summoned characters in a friend's list", summonlist_test::run());
        std::printf("\n");
        said("a guest's flasks, charges and pay", guestshare_test::run());
        std::printf("\n");
        said("another mod in the game is named in the log", othermods_test::run());
        std::printf("\n");
        said("the items that need the others away", multiuse_test::run());
        std::printf("\n");
        said("a friend plays on while our world stands still", unread_test::run());
        std::printf("\n");
        said("... and what they tell in that time is kept for later, and nothing lies in the library", unreadstore_test::run());
        {
            uint32_t all = 5 * 256, each = 256, odd_all = 1300, odd = 256, other_all = 5 * 256, other = 300;
            bool ok = coop::sendroom::widen(&all, &each) && all == 5 * 1024 && each == 1024;
            ok = ok && !coop::sendroom::widen(&all, &each) && all == 5 * 1024;  // (not twice)
            ok = ok && !coop::sendroom::widen(&odd_all, &odd) && odd_all == 1300 && !coop::sendroom::widen(&other_all, &other) && other == 300;
            // The end of a shared load and the packets of every third second in one moment: too much for the game's room.
            ok = ok && 229 + 77 > 256 && 229 + 77 <= static_cast<int>(each) && each <= 2048;
            uint32_t many = 63 * 256, many_each = 256;
            ok = ok && coop::sendroom::widen(&many, &many_each) && many == 63 * 1024 && many_each == 1024;
            said("what waits to be sent has room when a load's end and the regular packets meet", ok ? 0 : 1);
        }
        std::printf("\n");
        long cut = 0, whole = 0, asked = 0, anew = 0;
        int failed = blocks_test::nonsense() + blocks_test::single_packets();
        for (int i = g_part; i < runs; i += g_parts) failed += blocks_test::random_run(seed + static_cast<unsigned>(i), &cut, &whole, &asked, &anew);
        said("what a player is told about a block", failed);
        std::printf(" (%ld answers of older worlds, %ld blocks complete at once, %ld owners asked again, %ld begun anew for two loads)\n", cut, whole,
                    asked, anew);
    }
    int scenes = 0;
    for (size_t i = static_cast<size_t>(g_part); i < std::size(kScenes); i += static_cast<size_t>(g_parts), ++scenes) {
        std::printf("%-55s %s\n", kScenes[i].name, scene(kScenes[i]) ? "FAILED" : "ok");
    }
    long deaths = 0, resets = 0, watched = 0, dropped = 0, overs = 0, shows = 0;
    const int before = g_failed;
    g_raid_waits = g_raid_ends[0] = g_raid_ends[1] = 0;  // (the scenes')
    g_signs = g_sign_waits = g_sign_won = g_sign_lost = 0;
    int played = 0;
    for (int i = g_part; i < runs; i += g_parts, ++played) {
        random_run(seed + static_cast<unsigned>(i), &deaths, &resets, &watched, &dropped, &overs, &shows);
    }
    std::printf("%-55s %s (%ld deaths in the last visits, %ld waited, the camera went %ld times to somebody, %ld worlds "
                "started over, %ld resets, %ld stale packets dropped)\n", (std::to_string(played) + " random sessions").c_str(),
                g_failed == before ? "ok" : "FAILED", deaths, watched, shows, overs, resets, dropped);
    std::printf("%-55s %ld invasions, %ld waited, %ld of them until the invaders were down and %ld until all of us were\n", "  ... with invaders in two of three", g_raids,
                g_raid_waits, g_raid_ends[0], g_raid_ends[1]);
    std::printf("%-55s %ld\n", "  ... the Memory of Grace was used", g_memories);
    std::printf("%-55s %ld, %ld of them without the world put back\n", "  ... the stone of an Evergaol was pressed", g_kneels, g_alone_in);
    std::printf("%-55s %ld, %ld waited there; won by %ld players, lost %ld times\n", "  ... fights at a sign", g_signs, g_sign_waits,
                g_sign_won, g_sign_lost);
    std::printf("%s%d\n%s%d\n", kScenesPlayed, scenes, kPlayed, played);
    std::printf("%s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
