// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Offline test of the Elden Ring session (src/er/coop/session.cpp): up to six copies of it (session_player.dll) play with
// each other in a world of stand-ins, in simulated time. What it shows is that the session's own steps fit together, also
// when joins fail, links break and games crash. It shows nothing about the game or Steam: how they answer is written here
// as it was read in the game's code, not as it was seen.
//
//   session_test.exe [-v] [a scene's name | scenes | soak SEEDS [FIRST]]     nothing: all of it, 200 seeds
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "session_world.h"
#include "../../src/er/coop/freeplan.h"
#include "../../src/er/coop/notices.h"
#include "../../src/er/coop/openworlds.h"
#include "../../src/er/protocol.h"
#include "../../src/shared/joinproof.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <set>

namespace {

using coop::game::TripEnd;
constexpr int kMost = coop::players::kMaxPlayers;
constexpr double kFrame = 0.05, kLatency = 0.06, kLoad = 5.0;
// The games' session library, as it was read and seen. A leave waits for the word of every other member (kWord) and does
// without it after its limit (30 s; game.cpp makes it kLeaveMost); a member of whom nothing comes is dropped after kSilence.
// Then the game waits kHomeAfter before its own world loads. On the way to the title the library is shut down sooner.
constexpr double kSilence = 25.0, kWord = 0.3, kLeaveMost = 5.0, kQuitMost = 2.4, kHomeAfter = 5.0;
constexpr double kFilterMost = 8.0;  // session.cpp: a player who is out passes the filter for so long at most
enum { kNone = 0, kCreating, kCreateFailed, kHost, kJoining, kJoinFailed, kGuest, kLeaving };

bool g_verbose = false;
int g_failed = 0, g_checks = 0;
struct {
    int visits = 0, trips = 0, homes = 0, failed_joins = 0, crashes = 0, messages = 0;
    int invasions = 0, won = 0, repelled = 0, moves = 0, deaths = 0;
} g_seen;  // what the runs were made of

struct Lobby {
    std::vector<int> members;  // the owner first
    std::map<std::string, std::string> data;
};
struct Mail {
    double at;
    bool reliable;
    std::vector<uint8_t> data;
};
struct Seat {
    HMODULE dll = nullptr;
    const Player* api = nullptr;
    int life = 0;  // goes up with every start of this player's game
    // Steam
    bool online = true;
    int searches = 0;  // for a world, not aside (steam.h)
    std::set<uint64_t> admitted;
    std::function<bool(uint64_t)> accept;
    std::function<void(uint64_t, uint64_t, const uint8_t*, uint32_t)> on_word;
    bool old_words = false;  // an older game: it hears no words in a lobby
    std::set<int> open, waiting;
    // the game
    bool character = true, load = false, quit = false, trip = false;
    int world = -1, load_into = -1, state = 0, protocol = 0, max = 6, host = -1, trip_result = 0;
    double timer = 0, load_until = 0, trip_since = 0, quit_until = 0;
    uint64_t serial = 0;
    std::map<int, double> members;  // of the game's session, without us: since when unreachable, 0 not
    std::map<int, int> place;       // as host: each member's place, from 1 on; it stays theirs
    std::map<int, double> word;     // in a leave: since when each of them can confirm it
    std::set<int> kicked;           // as host: told to go
    double leaving_since = 0, leave_until = 0, home_at = 0;
    bool leads_home = false;
    std::map<uint64_t, double> peer_at;  // when the session last had this player
    uint32_t grace = 0;
    coop::game::Rules rules;
    // where they are, and how
    float pos[2] = {}, load_pos[2] = {};  // in metres, on one plane for all worlds: the field, in tiles of 256 metres ...
    int cave = 0, load_cave = 0;          // ... or one of the caves, 0 none, each with a plane of its own
    bool moves = false;                   // the load ends at load_pos
    bool down = false;
    bool travels = false;  // what our arrivals.cpp says of a load, all the time
    double down_at = 0;
    // what the test sets
    int level = 0;
    int room = 6;  // for so many players the game was started
    bool boss = false, combat = false, closed = false, deaths_wait = true;  // (the last: rules.cpp keeps to fallen_waits)
    int storys = 0;           // the story's invaders in this world
    bool sign = false, persons = false;  // on the way into a fight at a sign; in there
    int spots = 1;            // the game's for invaders: 0 none, 1, 2 only when the bosses do not matter ...
    float spot_off = 40;      // ... and how far off
    uint32_t regulation = 1;
    int maps = 100, fail_create = 0, fail_join = 0, sign_in = 0;
    bool allow = true, ready = true, may_leave = true, talks = true;
    bool old_info = false;
    bool hangs = false;  // the game does not carry out a leave
    bool stays = false;  // the game does not begin its way home (2026-12-23), until it is asked for that load
    bool counts = false; // ... its timer is there and stands still; else there is none (2026-12-24)
    int deaf_asks = 0;   // ... and does not take so many of these
    bool stayed = false; // it is in that state now
    bool dead = false;
    bool frozen = false;  // the game hangs: no frame of it runs, but its threads keep the game's own session alive
    double scene_until = 0;  // a cutscene plays: the game's own way home waits for its end
    // Free play's hold (freeplay.cpp).
    bool vault_there = true, vault_fails = false, deaf_title = false;
    int arming = 0;           // freeplay::Arming
    double arm_at = 0, arm_takes = 1.5, put_away_at = 0, put_away_takes = 0;
    unsigned titles = 1;
    bool free_memory = false;  // what is in the game's memory is free play's: since a world of it took us, until the title
    int armed_times = 0;
    bool takes_nothing = false;  // the game does not take a Rune Arc now
    // what the test sees
    std::vector<std::wstring> shown;
    std::shared_ptr<coop::notices::Who> who = std::make_shared<coop::notices::Who>();
    bool invades = false;  // in another's world, or on the way: as an invader ...
    bool reads_why = false;  // ... who has read a line of ours about the way home
    bool begun = false, plain_begun = false;
    int begins = 0, messages = 0, arcs = 0;
    std::set<uint64_t> plain_joined;
    std::set<uint64_t> joined, arrived;
    std::map<uint64_t, uint32_t> heard;
    std::vector<std::string> calls;
    double not_admitted_since = 0, busy_since = 0, decided_since = 0, told_since = 0;
    int asks = 0;  // for the load home
};

struct Sim final : World {
    double t = 1000;
    int count;
    Seat seat[kMost];
    std::map<uint64_t, Lobby> lobbies;
    uint64_t next_number = 100;
    std::map<std::pair<int, int>, std::deque<Mail>> mail;
    std::set<std::pair<int, int>> cut;  // both ways, the smaller number first
    std::map<std::pair<int, int>, double> cut_since;
    std::set<std::pair<int, int>> mute;  // our channel alone is dead between these two
    std::set<std::pair<int, int>> friends;     // (a, b): b is on a's Steam friends list
    std::set<std::pair<int, int>> blocked;     // (a, b): a has blocked b
    std::map<std::pair<uint64_t, uint32_t>, coop::invasion::Outcome> outcomes;  // of a session's invasions
    std::map<std::pair<int, int>, int> wrote;  // how many of our messages one has sent the other
    std::vector<std::pair<int, int>> invitations;  // (to, from), as the session handed them on
    struct Block {
        int owner;
        std::vector<int> has;  // who has it loaded, the owner too
    };
    std::map<uint32_t, Block> blocks;  // of the host's world; a scene fills it
    struct Later {
        double at;
        int who, life;
        std::function<void()> what;
    };
    std::vector<Later> later;
    std::vector<std::string> lines;
    std::string name;
    int failed = 0;
    bool long_loads = false;
    bool deaf_filter = false;  // as it was: who is out is out of the filter in the same frame
    double leave_most = kLeaveMost;
    int ghosts = 0;  // players without a game of their own, numbered after the others: a scene writes their messages

    Sim(std::string title, int players) : count(players), name(std::move(title)) {
        for (int i = 0; i < count; ++i) {
            seat[i].world = i;
            seat[i].level = 10 + i;
            start(i);
        }
    }
    ~Sim() {
        for (int i = 0; i < count; ++i) stop(i);
        g_failed += failed;
        if (g_verbose) {
            for (const std::string& l : lines) std::printf("    %s\n", l.c_str());
        }
        if (failed || g_verbose || name.rfind("soak", 0) != 0) std::printf("%s  %s\n", failed ? "FAILED" : "ok    ", name.c_str());
    }

    void note(int who, const std::string& line) {
        char b[48];
        std::snprintf(b, sizeof(b), "%8.2f  %d  ", t - 1000, who);
        lines.push_back(b + line);
    }
    void check(bool good, const std::string& what) {
        ++g_checks;
        if (good) return;
        ++failed;
        note(-1, "CHECK FAILED: " + what);
        if (failed > 5) return;
        std::printf("%s: at %.2f: %s\n", name.c_str(), t - 1000, what.c_str());
        for (size_t i = lines.size() < 30 ? 0 : lines.size() - 30; i < lines.size(); ++i) std::printf("    %s\n", lines[i].c_str());
    }

    void start(int i) {
        const std::wstring path = L"player" + std::to_wstring(i) + L".dll";
        Seat& s = seat[i];
        ++s.life;
        s.dll = LoadLibraryW(path.c_str());
        const auto get = s.dll ? reinterpret_cast<GetPlayer>(GetProcAddress(s.dll, "get_player")) : nullptr;
        if (!get) {
            std::printf("%ls does not load (%lu)\n", path.c_str(), GetLastError());
            std::exit(2);
        }
        s.api = get(this, i);
        s.api->configure("secret", s.room, false, 0);
    }
    // The games are started with this MaxPlayers.
    void rooms(int first, int last, int most) {
        for (int i = first; i <= last; ++i) {
            seat[i].room = most;
            seat[i].api->configure("secret", most, false, 0);
        }
    }
    void stop(int i) {
        Seat& s = seat[i];
        if (!s.dll) return;
        later.erase(std::remove_if(later.begin(), later.end(), [i](const Later& l) { return l.who == i; }), later.end());
        s.accept = nullptr;
        s.on_word = nullptr;
        s.rules = {};
        s.api = nullptr;
        FreeLibrary(s.dll);
        s.dll = nullptr;
    }
    bool running(int i) const { return i >= 0 && i < count && seat[i].api; }
    // The game is gone without a word.
    void crash(int i) {
        note(i, "=== crashes");
        ++g_seen.crashes;
        stop(i);
        Seat& s = seat[i];
        const int life = s.life;
        const uint32_t regulation = s.regulation;
        const int level = s.level, room = s.room;
        s = Seat{};
        s.room = room;
        s.life = life;
        s.regulation = regulation;
        s.level = level;
        s.character = false;
        std::vector<uint64_t> in;
        for (auto& l : lobbies) in.push_back(l.first);
        for (uint64_t l : in) leave_lobby(i, l);
        for (auto& m : mail) {
            if (m.first.first == i || m.first.second == i) m.second.clear();
        }
        for (int k = 0; k < count; ++k) {
            seat[k].open.erase(i);
            seat[k].heard.erase(id_of(i));  // the next life counts from 1
        }
    }
    void restart(int i) {
        note(i, "=== starts again");
        start(i);
        enter(i);
    }

    // ------------------------------------------------------------ what the DLLs ask
    double now() override { return t; }
    void log(int me, const char* level, const char* line) override {
        note(me, std::string(std::strcmp(level, "error") == 0 ? "ERROR " : "") + line);
    }
    void shown(int me, const std::wstring& line) override {
        seat[me].shown.push_back(line);
        if (line.find(L"Returning to your world") != std::wstring::npos) seat[me].reads_why = true;
    }
    void session_of_ours(int me, bool active, bool invader) override {
        seat[me].who->set(active, invader, static_cast<uint64_t>(t * 1000));
    }
    // The game has a notice for a visitor whose session ends, whatever ends it: "A connection error occurred. Returning to
    // your world." It must not be seen (seen in the game in round 8: an invader read it).
    void connection_error(int me) {
        const Seat& s = seat[me];
        check(coop::notices::left_out(s.who->now(static_cast<uint64_t>(t * 1000)), 271, s.invades ? 15 : 1),
              s.invades ? "an invader reads the game's connection error" : "a guest reads the game's connection error");
    }
    void part(int me, const char* what, uint64_t id, uint32_t number) override {
        Seat& s = seat[me];
        const std::string w = what;
        if (w == "message") {
            check(s.begun, "a message for a part without a session");
            // (by what this game knows: a message of their last visit as a guest may come late, after a link that was out)
            const auto here = peers(me);
            check(std::none_of(here.begin(), here.end(), [&](const PeerView& p) { return p.id == id && p.invader; }), "a part hears an invader");
            check(s.joined.count(id) == 1, "a message of somebody who is out");
            check(!s.heard.count(id) || s.heard[id] < number, "messages out of order, or twice");
            s.heard[id] = number;
            ++s.messages;
            ++g_seen.messages;
            return;
        }
        s.calls.push_back(w);
        if (w == "arrived" && !s.api->hosting() && s.arrived.empty()) ++g_seen.visits;
        if (w == "before_trip") ++g_seen.trips;
        if (w == "going_home") ++g_seen.homes;
        if (g_verbose) note(me, "part: " + w + (id > 100 ? " " + std::to_string(player_of_id(id)) : ""));
        if (w == "begin") {
            check(!s.begun, "begin twice");
            s.begun = true;
            ++s.begins;
            s.joined.clear();
            s.arrived.clear();
        } else {
            check(s.begun, w + " without begin");
        }
        if (w == "joined") check(s.joined.insert(id).second, "joined twice");
        if (w == "arrived") {
            check(s.joined.count(id) == 1, "arrived without joined");
            check(s.arrived.insert(id).second, "arrived twice");
        }
        if (w == "left") {
            check(s.joined.erase(id) == 1, "left without joined");
            s.arrived.erase(id);
        }
        if (w == "end") s.begun = false;
    }
    // What a part sees that has never heard of invaders: there are none, and an invader's own game has no session for it.
    void plain_part(int me, const char* what, uint64_t id) override {
        Seat& s = seat[me];
        const std::string w = what;
        check(!s.api->invader(), "the plain part: " + w + " in an invader's game");
        if (w == "begin") {
            check(!s.plain_begun, "the plain part: begin twice");
            s.plain_begun = true;
            s.plain_joined.clear();
        } else {
            check(s.plain_begun, "the plain part: " + w + " without begin");
        }
        if (w == "joined") check(s.plain_joined.insert(id).second, "the plain part: joined twice");
        if (w == "arrived") check(s.plain_joined.count(id) == 1, "the plain part: arrived without joined");
        if (w == "left") check(s.plain_joined.erase(id) == 1, "the plain part: left without joined");
        if (w == "end") s.plain_begun = false;
    }
    bool part_ready(int me) override { return seat[me].ready; }
    bool part_may_leave(int me) override { return seat[me].may_leave; }
    bool part_talks(int me) override { return seat[me].talks; }

    bool online(int me) override { return seat[me].online; }
    void admit(int me, uint64_t id, bool in) override {
        if (in) {
            seat[me].admitted.insert(id);
            seat[me].peer_at[id] = t;  // (in and out again in one frame)
        } else {
            seat[me].admitted.erase(id);
        }
    }
    void after(int me, double seconds, std::function<void()> what) { later.push_back({t + seconds, me, seat[me].life, std::move(what)}); }
    // As freeplay.cpp does it: armed a moment after it was asked for, put away at the title.
    bool vault_there(int me) override { return seat[me].vault_there; }
    void arm(int me) override {
        Seat& s = seat[me];
        if (s.arming == 1 || s.arming == 2) return;
        check(view(me).standing && s.world == me && s.state == kNone, "the vault is armed at home, without a session");
        check(!s.free_memory, "the vault is armed before the first moment of free play");
        s.arming = 1;
        s.arm_at = t + s.arm_takes;
    }
    int arming(int me) override { return seat[me].arming; }
    void give_up(int me) override {
        check(seat[me].arming != 2, "an armed vault is not given up");
        seat[me].arming = 0;
    }
    unsigned title_entries(int me) override { return seat[me].titles; }
    bool request_title(int me) override {
        if (!seat[me].character || view(me).loading) return false;
        if (!seat[me].deaf_title) after(me, 0.1, [this, me] { quit_to_title(me); });
        return true;
    }
    // Before a session of the game's that is a free play world's the vault is armed; and before any other it is not.
    void free_or_not(int me, const char* what) {
        Seat& s = seat[me];
        const bool free = s.api->free_world();
        check(free == (s.arming == 2), std::string(what) + (free ? " of a free play world with the vault away" : " of an ordinary world with the vault armed"));
        check(free == s.api->lists_aside(), std::string(what) + ": what is owed is put by in free play, and only there");
        s.free_memory = s.free_memory || free;
    }
    void create_lobby(int me, int, std::function<void(bool, uint64_t)> done) override {
        after(me, 0.4, [this, me, done] {
            if (!seat[me].online || lobbies_refused) return done(false, 0);
            const uint64_t id = ++next_number;
            lobbies[id].members.push_back(me);
            done(true, id);
        });
    }
    void find_lobbies(int me, std::vector<std::pair<std::string, std::string>> equal,
                      std::function<void(bool, std::vector<uint64_t>)> done, bool aside) override {
        if (!aside) ++seat[me].searches;
        const int number = seat[me].searches;
        after(me, 0.4, [this, me, equal, done, aside, number] {
            if (aside && number != seat[me].searches) return;  // (steam.h: dropped)
            std::vector<uint64_t> found;
            for (auto& l : lobbies) {
                bool fits = !unseen.count(l.first);
                for (const auto& e : equal) fits = fits && l.second.data[e.first] == e.second;
                if (fits) found.push_back(l.first);
            }
            done(seat[me].online, found);
        });
    }
    void join_lobby(int me, uint64_t lobby, std::function<void(bool, uint64_t)> done) override {
        after(me, 0.3, [this, me, lobby, done] {
            const auto it = lobbies.find(lobby);
            if (it == lobbies.end() || !seat[me].online) return done(false, lobby);
            it->second.members.push_back(me);
            done(true, lobby);
        });
    }
    void leave_lobby(int me, uint64_t lobby) override {
        const auto it = lobbies.find(lobby);
        if (it == lobbies.end()) return;
        auto& m = it->second.members;
        m.erase(std::remove(m.begin(), m.end(), me), m.end());
        if (m.empty()) lobbies.erase(it);
    }
    bool set_lobby_data(int, uint64_t lobby, const char* key, const char* value) override {
        if (!lobbies.count(lobby)) return false;
        if (t < lobby_deaf_until) return ++lobby_refused, false;
        lobbies[lobby].data[key] = value;
        return true;
    }
    bool lobbies_refused = false;  // Steam opens none
    std::set<uint64_t> unseen;     // no search finds these (Steam's searches are a few seconds behind)
    double lobby_deaf_until = -1;  // Steam takes no value of a lobby until then
    int lobby_refused = 0;
    std::string lobby_data(uint64_t lobby, const char* key) override {
        return lobbies.count(lobby) ? lobbies[lobby].data[key] : std::string();
    }
    std::vector<uint64_t> lobby_members(int me, uint64_t lobby) override {
        std::vector<uint64_t> out;
        const auto it = lobbies.find(lobby);
        if (it == lobbies.end()) return out;
        for (int m : it->second.members) out.push_back(id_of(m));
        if (std::find(out.begin(), out.end(), id_of(me)) == out.end()) out.clear();
        return out;
    }
    bool is_friend(int me, uint64_t id) override { return friends.count({me, player_of_id(id)}) != 0; }
    void invited(int me, uint64_t from) override { invitations.push_back({me, player_of_id(from)}); }
    bool is_blocked(int me, uint64_t id) override { return blocked.count({me, player_of_id(id)}) != 0; }
    void befriend(int a, int b) {
        friends.insert({a, b});
        friends.insert({b, a});
    }
    static std::pair<int, int> pair_of(int a, int b) { return {std::min(a, b), std::max(a, b)}; }
    bool is_cut(int a, int b) const { return cut.count(pair_of(a, b)) != 0; }
    void set_cut(int a, int b, bool on) {
        note(-1, std::string("=== the link ") + std::to_string(a) + "-" + std::to_string(b) + (on ? " breaks" : " is back"));
        if (on) {
            cut.insert(pair_of(a, b));
            cut_since[pair_of(a, b)] = t;
        } else {
            cut.erase(pair_of(a, b));
        }
    }
    // The first word between two players takes Steam a while (3.7 s); from then on their link is up. 0: no such thing.
    double first_word = 0;
    std::map<std::pair<int, int>, double> link_up;
    double up_at(int a, int b) {
        if (!first_word) return 0;
        return link_up.insert({pair_of(a, b), t + first_word}).first->second;
    }
    // The game's join writes to all who are in the session at once, and waits for each.
    bool links_up(int i) {
        if (!first_word) return true;
        double up = 0;
        for (int k = 0; k < count; ++k) {
            if (!running(k) || seat[k].state != kHost || seat[k].serial != seat[i].serial) continue;
            up = up_at(i, k);
            for (const auto& m : seat[k].members) up = m.first == i ? up : std::max(up, up_at(i, m.first));
        }
        return t >= up;
    }
    bool say_in_lobby(int me, uint64_t lobby, const void* data, uint32_t size) override {
        const auto it = lobbies.find(lobby);
        if (it == lobbies.end() || std::find(it->second.members.begin(), it->second.members.end(), me) == it->second.members.end()) return false;
        ++words;
        const auto* bytes = static_cast<const uint8_t*>(data);
        const std::vector<uint8_t> all(bytes, bytes + size);
        for (int k : it->second.members) {
            after(k, 0.1, [this, k, me, lobby, all] {
                if (seat[k].on_word && !seat[k].old_words) seat[k].on_word(lobby, id_of(me), all.data(), static_cast<uint32_t>(all.size()));
            });
        }
        return true;
    }
    int words = 0;  // said in lobbies
    void lobby_words(int me, std::function<void(uint64_t, uint64_t, const uint8_t*, uint32_t)> fn) override { seat[me].on_word = std::move(fn); }
    bool send(int me, uint64_t to, const void* data, uint32_t size, bool reliable) override {
        const int k = player_of_id(to);
        if (k == me || k < 0 || k >= count + ghosts) {
            check(false, "a message to nobody, or to ourselves");
            return false;
        }
        seat[me].open.insert(k);
        ++wrote[{me, k}];
        const auto* bytes = static_cast<const uint8_t*>(data);
        // (a version from before NetworkTickRate: its message is shorter)
        if (seat[me].old_info && size > 4 && bytes[4] == coop::protocol::kInfo) size = coop::protocol::kInfoLeast;
        if (running(k) && !mute.count(pair_of(me, k))) mail[{me, k}].push_back({std::max(t, up_at(me, k)) + kLatency, reliable, std::vector<uint8_t>(bytes, bytes + size)});
        return true;
    }
    void poll(int me, const std::function<void(uint64_t, const uint8_t*, uint32_t)>& fn) override {
        Seat& s = seat[me];
        std::vector<std::pair<int, Mail>> got;
        for (int from = 0; from < count + ghosts; ++from) {
            auto& box = mail[{from, me}];
            if (is_cut(from, me)) {
                const bool lost = t - cut_since[pair_of(from, me)] > 15;
                box.erase(std::remove_if(box.begin(), box.end(), [lost](const Mail& m) { return lost || !m.reliable; }), box.end());
                continue;
            }
            if (!box.empty() && !s.open.count(from)) {
                if (!s.accept || !s.accept(id_of(from))) {
                    s.waiting.insert(from);
                    continue;
                }
                s.open.insert(from);
            }
            while (!box.empty() && box.front().at <= t) {
                got.push_back({from, std::move(box.front())});
                box.pop_front();
            }
        }
        for (const auto& g : got) fn(id_of(g.first), g.second.data.data(), static_cast<uint32_t>(g.second.data.size()));
    }
    void accept_check(int me, std::function<bool(uint64_t)> fn) override { seat[me].accept = std::move(fn); }
    void accept_waiting(int me) override {
        Seat& s = seat[me];
        for (int from : s.waiting) {
            if (s.accept && s.accept(id_of(from))) s.open.insert(from);
        }
        s.waiting.clear();
    }
    void close(int me, uint64_t peer) override {
        const int k = player_of_id(peer);
        seat[me].open.erase(k);
        mail[{k, me}].clear();
    }

    View view(int me) override {
        const Seat& s = seat[me];
        View v{};
        v.in_game = s.character && !s.load;
        v.loading = s.load || s.trip;
        const bool in = s.state == kHost || s.state == kGuest;
        v.standing = v.in_game && !s.trip && (!in || s.protocol == 6);
        v.own_world = s.world == me && !s.persons;
        v.quit = s.quit;
        v.on_trip = s.trip;
        v.state = s.state;
        v.protocol = s.protocol;
        v.at = place(s.pos[0], s.pos[1], s.cave);
        v.grace = s.grace;
        v.level = s.level;
        v.down = s.down;
        v.boss = s.boss;
        v.combat = s.combat;
        v.closed = s.closed;
        v.storys = s.storys;
        v.sign = s.sign;
        v.persons = s.persons;
        v.travels = s.travels;
        return v;
    }
    // Tile m60_42_36 is where the plane begins; a place in a tile is told from its middle.
    static coop::game::Place place(float x, float z, int cave) {
        coop::game::Place p;
        if (cave) {
            p.map = 0x1F000000 + (static_cast<uint32_t>(cave) << 16);
            p.pos[0] = x;
            p.pos[2] = z;
            return p;
        }
        const int tx = static_cast<int>(std::floor((x + 128) / 256)), tz = static_cast<int>(std::floor((z + 128) / 256));
        p.map = 0x3C2A2400 + (static_cast<uint32_t>(tx) << 16) + (static_cast<uint32_t>(tz) << 8);
        p.pos[0] = x - 256.0f * static_cast<float>(tx);
        p.pos[2] = z - 256.0f * static_cast<float>(tz);
        return p;
    }
    void goes_to(Seat& s, const coop::game::Place& p) {
        const uint32_t area = p.map >> 24;
        check(area == 0x3C || area == 0x1F, "a place in this world");
        s.load_cave = area == 0x1F ? static_cast<int>(p.map >> 16 & 0xFF) : 0;
        s.load_pos[0] = p.pos[0];
        s.load_pos[1] = p.pos[2];
        if (s.load_cave) return;
        s.load_pos[0] += 256.0f * (static_cast<float>(p.map >> 16 & 0xFF) - 0x2A);
        s.load_pos[1] += 256.0f * (static_cast<float>(p.map >> 8 & 0xFF) - 0x24);
    }
    // The hunted player's own game answers this.
    bool spot(int me, bool whatever_boss, coop::game::Place* out) override {
        const Seat& s = seat[me];
        check(view(me).standing && !s.down, "a spot is looked for without a character");
        if (s.spots == 0 || (s.spots == 2 && !whatever_boss)) return false;
        *out = place(s.pos[0] + s.spot_off, s.pos[1], s.cave);
        return true;
    }
    std::vector<coop::invasion::Held> blocks_of(int me, uint64_t owner) override {
        check(seat[me].state == 3, "somebody who is no host asks for the owners of the blocks");
        std::vector<coop::invasion::Held> out;
        for (const auto& b : blocks) {
            if (id_of(b.second.owner) != owner) continue;
            out.push_back({b.first, {}});
            for (int p : b.second.has) {
                if (p != b.second.owner) out.back().loaded_by.push_back(id_of(p));
            }
        }
        return out;
    }
    bool give_block(int me, uint32_t block, uint64_t to) override {
        Block& b = blocks.at(block);
        const int p = player_of_id(to);
        check(me == 0 && std::count(b.has.begin(), b.has.end(), p) == 1, "a block goes to somebody who does not have it");
        b.owner = p;
        return true;
    }
    // The game's own measure knows a cave only while it is loaded: while its player is in it.
    float metres(int me, const coop::game::Place& a, const coop::game::Place& b) override {
        for (const auto* p : {&a, &b}) {
            if (p->map >> 24 == 0x1F && p->map != place(0, 0, seat[me].cave).map) return -1;
        }
        if (a.map >> 24 != b.map >> 24) return -1;
        Seat one, other;
        goes_to(one, a);
        goes_to(other, b);
        return std::hypot(one.load_pos[0] - other.load_pos[0], one.load_pos[1] - other.load_pos[1]);
    }
    float apart(int a, int b) {
        if (seat[a].cave != seat[b].cave) return 1e6f;
        return std::hypot(seat[a].pos[0] - seat[b].pos[0], seat[a].pos[1] - seat[b].pos[1]);
    }
    bool move(int me, const coop::game::Place& to) override {
        check(seat[me].api->invader() && !seat[me].down, "only an invader is moved, and alive");
        if (!load(me, 0)) return false;
        ++g_seen.moves;
        seat[me].moves = true;
        goes_to(seat[me], to);
        return true;
    }
    bool rune_arcs(int me, int n) override {
        check(n > 0 && view(me).standing && !seat[me].down, "Rune Arcs for a player who stands");
        check(!seat[me].api->invader(), "an invader is paid at home");
        if (seat[me].takes_nothing) return false;
        seat[me].arcs += n;
        note(me, "game: " + std::to_string(n) + " Rune Arc(s)");
        return true;
    }
    bool data(int me, uint32_t* regulation, int* maps) override {
        *regulation = seat[me].regulation;
        *maps = seat[me].maps;
        return true;
    }
    bool member(int me, uint64_t id) override { return in_games_session(me) && seat[me].members.count(player_of_id(id)); }
    bool in_games_session(int i) const { return seat[i].state == kHost || seat[i].state == kGuest || seat[i].state == kLeaving; }
    bool same_session(int a, int b) const { return in_games_session(a) && in_games_session(b) && seat[a].serial == seat[b].serial; }
    bool lets_in(int me, int other) {
        const auto list = deaf_filter ? peers(me) : std::vector<PeerView>();
        return seat[me].admitted.count(id_of(other)) &&
               (!deaf_filter || std::any_of(list.begin(), list.end(), [&](const PeerView& p) { return p.id == id_of(other); }));
    }
    // The games' frames get through between these two.
    bool passes(int a, int b) { return running(a) && running(b) && !is_cut(a, b) && lets_in(a, b) && lets_in(b, a); }
    std::vector<uint64_t> game_members(int me) override {
        std::vector<uint64_t> all;
        if (!in_games_session(me)) return all;
        all.push_back(id_of(me));
        for (const auto& m : seat[me].members) all.push_back(id_of(m.first));
        return all;
    }
    int last_place(int me) override {
        int last = 0;
        const int host = seat[me].state == kHost ? me : seat[me].host;
        if (!in_games_session(me) || !running(host)) return 0;
        for (const auto& p : seat[host].place) last = seat[host].members.count(p.first) ? std::max(last, p.second) : last;
        return last;
    }
    bool create(int me, int max) override {
        Seat& s = seat[me];
        check(s.state == kNone || s.state == kCreateFailed || s.state == kJoinFailed, "create over another session");
        check(view(me).standing && s.world == me, "create without a world of our own");
        check(!s.sign && !s.persons, "create on the way into a fight at a sign, or in it");
        check(s.sign_in == 2, "create without the sign-in to Steam");
        free_or_not(me, "a session");
        s.state = kCreating;
        s.timer = t + 1;
        s.max = max;
        return true;
    }
    bool invitation(int me, uint8_t out[8]) override {
        if (seat[me].state != kHost) return false;
        std::memcpy(out, &seat[me].serial, 8);
        return true;
    }
    bool join(int me, const uint8_t in[8], const coop::game::Place& at, int, bool invader) override {
        Seat& s = seat[me];
        check(s.state == kNone || s.state == kCreateFailed || s.state == kJoinFailed, "join over another session");
        check(view(me).standing && s.world == me, "join from no world of our own");
        check(s.sign_in == 2, "join without the sign-in to Steam");
        check(invader == s.api->invader(), "the kind of the join");
        free_or_not(me, "a join");
        s.invades = invader;
        s.reads_why = false;
        goes_to(s, at);
        std::memcpy(&s.serial, in, 8);
        s.state = kJoining;
        // (the game says "You are being summoned to another world..." in this call, three times running, if it may)
        check(s.who->now(static_cast<uint64_t>(t * 1000)) != coop::notices::We::NoSession, "our session is told before the game's join");
        s.protocol = 0;
        s.timer = t + 1;
        return true;
    }
    void undo_join(int me) override {
        Seat& s = seat[me];
        check(!s.load || s.load_into == me, "a join undone in its load");
        for (int i = 0; i < count; ++i) seat[i].members.erase(me);
        s.members.clear();
        s.state = kNone;
        s.protocol = 0;
        s.host = -1;
    }
    void leave_by_game(int me) {
        Seat& s = seat[me];
        const double until = t + (s.quit ? kQuitMost : leave_most);
        if (s.state != kLeaving) {
            s.leaving_since = t;
            s.leave_until = until;
            s.leads_home = s.state == kGuest || s.world != me;
            if (s.leads_home && !s.quit) connection_error(me);
            s.word.clear();
        }
        s.leave_until = std::min(s.leave_until, until);
        s.leads_home = s.leads_home && !s.quit;
        s.kicked.clear();
        s.state = kLeaving;
        s.protocol = 0;
        s.host = -1;
    }
    void leave_frame(int me) {
        Seat& s = seat[me];
        for (auto it = s.members.begin(); it != s.members.end();) {
            const int m = it->first;
            double& since = s.word[m];
            if (!passes(me, m)) {
                since = 0;
            } else if (!since) {
                since = t;
            }
            if (since && t - since >= kWord) {
                seat[m].members.erase(me);
                seat[m].kicked.erase(me);
                it = s.members.erase(it);
            } else {
                ++it;
            }
        }
        if (s.members.empty() ? t - s.leaving_since < 0.5 : t < s.leave_until) return;
        note(me, "game: out of the session after " + std::to_string(t - s.leaving_since) + " s");
        s.members.clear();
        s.state = kNone;
        goes_home(s, s.leads_home);
    }
    void goes_home(Seat& s, bool yes) {
        if (yes) connection_error(static_cast<int>(&s - &seat[0]));
        s.stayed = yes && s.stays;
        s.home_at = yes && !s.stays ? t + kHomeAfter : 0;
    }
    bool fallen(int me) override { return seat[me].dead; }
    bool scene_plays(int me) override { return t < seat[me].scene_until; }
    bool way_home_counted(int me) override { return seat[me].home_at > 0 || (seat[me].stayed && seat[me].counts); }
    bool ask_way_home(int me) override {
        Seat& s = seat[me];
        note(me, "game: asked for the load home");
        check(s.state == kNone && s.world >= 0 && s.world != me && !s.load && !s.quit, "asked for the load home at a wrong time");
        check(s.stayed, "asked for the load home although the game begins it by itself");
        ++s.asks;
        if (s.deaf_asks > 0) return --s.deaf_asks, false;
        enter(me);
        return true;
    }
    void enter(int me) {
        Seat& s = seat[me];
        if (s.world < 0 && s.put_away_at) s.put_away_at = t, s.arming = 0, s.free_memory = false;  // (a load from the save comes)
        s.home_at = 0;
        s.load = true;
        s.load_into = me;
        s.load_until = t + kLoad;
        s.moves = true;
        s.load_pos[0] = s.load_pos[1] = 0;
        s.load_cave = 0;
        s.down = false;
    }
    void leave(int me) override {
        note(me, "game: leaves the session");
        if (seat[me].hangs && seat[me].state == kGuest) return;
        if (seat[me].state != kNone) leave_by_game(me);
    }
    void abort(int me) override {
        Seat& s = seat[me];
        const bool visits = (s.state == kGuest || s.state == kLeaving) && s.world >= 0 && s.world != me && !s.load;
        s.state = kNone;
        s.protocol = 0;
        s.members.clear();
        if (visits) goes_home(s, true);
    }
    void send_away(int me, uint64_t id) override {  // a word to that player's library, which leaves by itself
        if (seat[me].members.count(player_of_id(id))) seat[me].kicked.insert(player_of_id(id));
    }
    void rules(int me, const coop::game::Rules& r) override { seat[me].rules = r; }
    bool allow_sessions(int me) override { return seat[me].allow; }
    int sign_in_state(int me) override { return seat[me].sign_in; }
    bool sign_in(int me) override {  // done at once; the title stops it (seen in the game)
        if (seat[me].sign_in == 0) seat[me].sign_in = 2;
        return true;
    }

    // A load of the player's own: `result` as TripEnd.
    bool load(int me, uint32_t grace, TripEnd result = TripEnd::Arrived) {
        Seat& s = seat[me];
        if (!view(me).standing) return false;
        note(me, "game: a load (grace " + std::to_string(grace) + ")");
        if (s.state == kHost || s.state == kGuest) {
            if (!s.rules.keep || !s.rules.keep()) {
                leave_by_game(me);
                return true;
            }
            s.rules.trip_begins(grace);
            s.protocol = 7;
            s.trip = true;
            s.trip_since = t;
            s.trip_result = static_cast<int>(result);
        }
        if (s.state == kJoining) {  // the world ends, and the game leaves the session it joins
            s.state = kNone;
            s.protocol = 0;
        }
        s.moves = false;
        if (result != TripEnd::NotLoaded) {
            s.load = true;
            s.load_into = s.world;
            s.load_until = result == TripEnd::Arrived ? t + (long_loads ? 5 * kLoad : kLoad) : t + 1e9;
        }
        if (grace) s.grace = grace;
        return true;
    }
    bool travel(int me, uint32_t grace) override { return load(me, grace); }
    void game_tick(int me) override {  // the watch of game.cpp
        Seat& s = seat[me];
        if (!s.trip) return;
        const TripEnd result = static_cast<TripEnd>(s.trip_result);
        TripEnd end;
        if (s.protocol != 6 && s.protocol != 7) {
            end = TripEnd::Gone;
        } else if (result == TripEnd::Arrived && !s.load) {
            end = result;
        } else if ((result == TripEnd::NotLoaded && t - s.trip_since > 5) || (result == TripEnd::Lost && t - s.trip_since > 10) ||
                   (result == TripEnd::GaveUp && t - s.trip_since > 180)) {
            end = result;
        } else {
            return;
        }
        s.trip = false;
        if (end != TripEnd::Gone && end != TripEnd::GaveUp) s.protocol = 6;
        s.rules.trip_ends(end, t - s.trip_since);
    }
    void quit_to_title(int me) {
        Seat& s = seat[me];
        if (!s.character && !s.load) return;
        note(me, "=== quits to the title");
        s.quit = true;
        s.quit_until = t + 1;
        s.invades = false;
        if (s.state != kNone) leave_by_game(me);
        s.load = false;
        s.character = false;
        s.world = -1;
        s.grace = 0;
        s.sign_in = 0;
        s.home_at = 0;
        s.down = s.boss = false;
    }
    void kill(int i) {
        Seat& s = seat[i];
        if (!view(i).standing || s.down) return;
        note(i, "=== dies");
        ++g_seen.deaths;
        s.down = true;
        s.down_at = t;
    }
    // After a death: rules.cpp lets it wait for the outcome of a fight; then a load of the player's own, back at the grace,
    // or for an invader the game's own way home.
    void death_goes_on(int i) {
        Seat& s = seat[i];
        if (!s.down || t - s.down_at < 5 || (s.deaths_wait && s.api->fallen_waits())) return;
        if (s.state == kGuest && s.api->invader()) {
            note(i, "game: the invader who fell goes home");
            return leave_by_game(i);
        }
        if (!load(i, 0)) return;
        s.down = false;
        s.moves = true;
        s.load_pos[0] = s.pos[0] + 500;
        s.load_pos[1] = s.pos[1];
        s.load_cave = s.cave;
    }

    // ------------------------------------------------------------ the games' own frame
    void game_frame(int i) {
        Seat& s = seat[i];
        if (s.quit && t >= s.quit_until) {  // the title begins
            s.quit = false;
            ++s.titles;
            if (s.arming == 1) s.arming = 3;
            if (s.arming == 2) s.put_away_at = t + s.put_away_takes;
        }
        if (s.arming == 1 && t >= s.arm_at) {
            s.arming = s.vault_fails || !s.character ? 3 : 2;
            s.armed_times += s.arming == 2;
        }
        if (s.put_away_at && t >= s.put_away_at) {
            s.put_away_at = 0;
            s.arming = 0;
            s.free_memory = false;  // (the game reads the save again)
        }
        death_goes_on(i);
        if (s.state == kCreating && t >= s.timer) {
            const bool bad = s.fail_create > 0;
            if (bad) --s.fail_create;
            s.state = bad ? kCreateFailed : kHost;
            s.protocol = bad ? 0 : 6;
            s.serial = ++next_number;
            s.members.clear();
            s.kicked.clear();
        }
        if (s.state == kJoining && t >= s.timer && links_up(i)) {
            int host = -1;
            for (int k = 0; k < count; ++k) {
                if (running(k) && seat[k].state == kHost && seat[k].serial == s.serial) host = k;
            }
            bool good = host >= 0 && !is_cut(i, host);
            if (good && s.fail_join > 0) {
                --s.fail_join;
                good = false;
            }
            if (good && (seat[host].load || !seat[host].character)) good = false;  // the game sends them away
            if (good) {
                check(passes(i, host), "the filter drops a joiner's frames");
                check(static_cast<int>(seat[host].members.size()) + 2 <= seat[host].max, "more players than the session holds");
                check(!seat[host].members.count(i), "a joiner who is in it already");
                s.members.clear();
                for (const auto& m : seat[host].members) {
                    s.members[m.first] = 0;
                    seat[m.first].members[i] = 0;
                }
                s.members[host] = 0;
                seat[host].members[i] = 0;
                std::set<int> held;
                for (auto p = seat[host].place.begin(); p != seat[host].place.end();) {
                    const bool there = p->first != i && seat[host].members.count(p->first);
                    if (there) held.insert(p->second);
                    p = there ? std::next(p) : seat[host].place.erase(p);
                }
                int place = 1;
                while (held.count(place)) ++place;
                seat[host].place[i] = place;
                // The tables of a game started with six end there.
                for (const auto& m : s.members) {
                    if (seat[m.first].room > 6) continue;
                    check(seat[host].members.size() < 6 && place < 6, "more players than one of the games has room for");
                }
                if (s.room <= 6) check(seat[host].members.size() < 6 && last_place(host) < 6, "more players than the joiner's game has room for");
                seat[host].kicked.erase(i);
                s.host = host;
                s.protocol = 2;
                s.timer = t + 1;
            }
            s.state = good ? kGuest : kJoinFailed;
            if (!good) ++g_seen.failed_joins;
        } else if (s.state == kGuest && s.protocol == 2 && t >= s.timer) {
            s.protocol = 5;
            s.load = true;
            s.load_into = s.host;
            s.load_until = t + kLoad;
            s.moves = true;  // (to the place of the join)
            s.down = false;
        }
        if (s.load && t >= s.load_until) {
            s.load = false;
            if (s.invades && s.load_into == i && s.world != i) check(s.reads_why, "an invader comes home and has not read why");
            if (s.load_into == i) s.invades = false;
            s.world = s.load_into;
            s.character = true;
            if (s.moves) {
                std::copy(s.load_pos, s.load_pos + 2, s.pos);
                s.cave = s.load_cave;
            }
            s.moves = false;
            if (s.protocol == 5 || s.protocol == 7) s.protocol = 6;
        }
        if (s.state == kLeaving) leave_frame(i);
        if (s.home_at && t < s.scene_until) s.home_at += kFrame;
        if (s.home_at && t >= s.home_at) {
            s.home_at = 0;
            enter(i);
        }
        if (s.state == kHost || s.state == kGuest) {
            for (auto it = s.members.begin(); it != s.members.end();) {
                const int m = it->first;
                if (same_session(i, m) && passes(i, m)) {
                    it->second = 0;
                } else if (!it->second) {
                    it->second = t;
                }
                const bool drop = it->second && t - it->second > kSilence;
                if (drop) s.kicked.erase(m);
                it = drop ? s.members.erase(it) : std::next(it);
            }
        }
        if (s.state == kGuest) {
            const bool sent_away = s.members.count(s.host) && seat[s.host].kicked.count(i) && passes(i, s.host);
            if (sent_away || !s.members.count(s.host)) {
                note(i, sent_away ? "game: sent away" : "game: the session is over");
                leave_by_game(i);
            }
        }
    }

    void watch(int i) {
        Seat& s = seat[i];
        if (!s.api) return;
        // What is in the memory is free play's as long as the vault is armed.
        const bool member = s.api->free_in();
        check(!s.free_memory || s.arming == 2, "free play's character in the memory, and the vault is away");
        check(!s.free_memory || member, "free play's character in the memory, and the session does not know it");
        check(member == s.api->lists_aside() && member == s.api->free_rules(), "what is owed and the rules go with free play");
        check(!member || s.api->active(), "in free play is in a session, for the items and the pages");
        // Who passes the filter is in the session, or was a moment ago; and who is in it passes.
        for (const PeerView& p : peers(i)) {
            s.peer_at[p.id] = t;
            check(s.admitted.count(p.id) == 1, "a player of the session does not pass the filter");
        }
        for (const uint64_t id : s.admitted) {
            const auto at = s.peer_at.find(id);
            check(at != s.peer_at.end() && t - at->second < kFilterMost + 0.2, "somebody passes the filter who is out");
        }
        if (!s.api->active()) {
            check(!s.begun, "the parts were not told of the end");
            check(s.world < 0 || s.world == i || s.load || !s.character, "the session is over, and the player stands in another's world");
        }
        if (s.api->in_session() && !s.api->hosting()) check(s.begun, "in a session without begin");
        // An invader is a guest for nobody.
        bool host, guest, invader;
        s.api->rules(&host, &guest, &invader);
        check(!invader || (!host && !guest), "an invader is taken for a host or a guest");
        check(invader == (s.api->invader() && s.api->in_session()), "the rules know the invader");
        // (An old knock as a guest may be answered before the one as an invader comes. And who has lost the host hears nothing any
        // more of who is in there, until they are at home: that can take them 45 s.)
        bool told = false;
        for (uint64_t id : s.plain_joined) {
            const int k = player_of_id(id);
            told = told || (s.plain_begun && (s.state == kHost || s.state == kGuest) && running(k) && seat[k].api->invader() && seat[k].begun && seat[k].state == kGuest &&
                            seat[k].serial == s.serial && !is_cut(i, k));
        }
        s.told_since = !told ? 0 : s.told_since ? s.told_since : t;
        check(!s.told_since || t - s.told_since < 2, "the plain part of " + std::to_string(i) + " knows an invader");
        // An invasion has one outcome, the same in every game, and no invader stays after it.
        const coop::invasion::View& v = s.api->invasion();
        const bool decided = s.api->in_session() && v.on && v.outcome != coop::invasion::Outcome::None;
        if (decided && (s.state == kHost || s.state == kGuest)) {
            const auto known = outcomes.emplace(std::make_pair(s.serial, v.number), v.outcome);
            if (known.second) {
                ++g_seen.invasions;
                ++(v.outcome == coop::invasion::Outcome::Won ? g_seen.won : g_seen.repelled);
            }
            check(known.first->second == v.outcome, "one outcome for everybody");
        }
        if (!decided || !invader || s.load) {
            s.decided_since = 0;
        } else if (!s.decided_since) {
            s.decided_since = t;
        }
        check(!s.decided_since || t - s.decided_since < 45, "an invader who stays although it is decided");
        check(!s.api->fallen_waits() || s.down || s.load || t - s.down_at > 0, "a wait without a death");
        // No step lasts for ever. (Unless the game does not go to its title when it is asked to.)
        if (!s.api->active() || s.api->in_session() || s.api->hosting() || s.deaf_title) {
            s.busy_since = 0;
        } else if (!s.busy_since) {
            s.busy_since = t;
        }
        check(!s.busy_since || t - s.busy_since < 420, "a join or a way home that does not end");
        // Two guests whose games play together must let each other's frames through.
        bool missing = false;
        if (s.state == kHost) {
            for (const auto& a : s.members) {
                for (const auto& b : s.members) {
                    if (a.first == b.first || a.second || b.second || seat[a.first].protocol < 6 || seat[b.first].protocol < 6) continue;
                    missing = missing || !seat[a.first].admitted.count(id_of(b.first));
                }
            }
        }
        if (!missing) {
            s.not_admitted_since = 0;
        } else if (!s.not_admitted_since) {
            s.not_admitted_since = t;
        }
        // (a cut link to the host keeps its list away for up to fifteen seconds and more)
        check(!s.not_admitted_since || t - s.not_admitted_since < (cut_since.empty() ? 2 : 90), "guests who do not hear each other");
    }

    void frame() {
        t += kFrame;
        for (int i = 0; i < count; ++i) {
            if (!running(i) || seat[i].frozen) continue;
            game_frame(i);
            std::vector<Later> due;
            for (auto it = later.begin(); it != later.end();) {
                if (it->who != i || it->at > t) {
                    ++it;
                    continue;
                }
                if (it->life == seat[i].life) due.push_back(*it);
                it = later.erase(it);
            }
            for (auto& d : due) d.what();
            seat[i].api->tick();
            watch(i);
        }
    }
    void run(double seconds) {
        for (const double end = t + seconds; t < end;) frame();
    }
    template <typename F>
    bool until(double most, F what) {
        for (const double end = t + most; t < end;) {
            if (what()) return true;
            frame();
        }
        return what();
    }

    // ------------------------------------------------------------ what the scenes ask
    bool said(int i, const wchar_t* text) const {
        for (const std::wstring& s : seat[i].shown) {
            if (s.find(text) != std::wstring::npos) return true;
        }
        return false;
    }
    // How many lines have told this player that another one is gone. (The game's own are left out: tests/er_notices_test.h.)
    int told_gone(int i, int who) const {
        const std::wstring whose = L"Tarnished " + std::to_wstring(who) + L" ";
        int n = 0;
        for (const std::wstring& s : seat[i].shown) {
            for (const wchar_t* how : {L"has died", L"has left", L"lost the connection"}) n += s.find(whose + how) != std::wstring::npos;
        }
        return n;
    }
    std::vector<PeerView> peers(int i) {
        std::vector<PeerView> out;
        seat[i].api->peers(&out);
        return out;
    }
    // Everybody named stands in the host's world, and every game shows all the others as arrived.
    bool together(int host, const std::vector<int>& guests) {
        std::vector<int> all = guests;
        all.push_back(host);
        for (int i : all) {
            if (!running(i) || !seat[i].api->in_session() || !view(i).standing || seat[i].world != host) return false;
            const auto list = peers(i);
            if (list.size() + 1 != all.size()) return false;
            for (const PeerView& p : list) {
                if (!p.arrived || p.name.empty() || p.loading) return false;
            }
            if (seat[i].joined.size() + 1 != all.size() || seat[i].arrived.size() + 1 != all.size()) return false;
        }
        return true;
    }
    void gather(int host, const std::vector<int>& guests) {
        seat[host].api->host();
        check(until(30, [&] { return seat[host].api->in_session(); }), "the host's session comes up");
        for (int g : guests) seat[g].api->join();
        check(until(120, [&] { return together(host, guests); }), "everybody comes together");
    }
    bool idle_at_home(int i) {
        return running(i) && !seat[i].api->active() && seat[i].world == i && view(i).standing && seat[i].state == kNone;
    }
};

// ---------------------------------------------------------------- the scenes
void lobby_refuses() {
    Sim w("Steam does not take what our lobby says for a while", 2);
    const auto says = [&](const char* key) { return w.lobbies.empty() ? std::string("?") : w.lobbies.begin()->second.data[key]; };
    w.lobby_deaf_until = w.t + 12;
    w.seat[0].api->host();
    w.run(6);
    w.check(w.lobbies.size() == 1 && w.lobby_refused > 0 && says("ptcer").empty(), "the lobby is there and says nothing");
    w.check(w.until(15, [&] { return says("ptcer") == "1"; }), "each value is tried again until Steam takes it");
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "a friend finds the world by its password");
    // A change that is refused is not taken for said.
    w.lobby_deaf_until = w.t + 1000;
    w.seat[0].character = false;
    w.run(40);
    const std::string before = says("ptcer");
    w.lobby_deaf_until = -1;
    w.check(before == "1" && w.until(5, [&] { return says("ptcer") == "0"; }), "nor is a refused change later on");
    w.seat[0].character = true;
    w.check(w.until(5, [&] { return says("ptcer") == "1"; }), "and it is shown again");
    // An older set of the lobby's values comes in after ours.
    for (auto& v : w.lobbies.begin()->second.data) v.second = v.first == "ptcer" ? "0" : "";
    w.check(w.until(3, [&] { return says("ptcer") == "1" && !says("ptcer_proto").empty(); }), "what an older set took back is written again");
}

void two_players() {
    Sim w("two players: open, join, stand together, leave, join again", 2);
    w.gather(0, {1});
    w.check(w.said(0, L"Tarnished 1 has joined!"), "the host reads who joined");
    w.check(w.said(1, L"Joined another world!"), "the guest reads that it joined");
    const std::vector<std::string> order = {"begin", "joined", "load_ended", "arrived"};
    w.check(w.seat[1].calls == order, "the order of the guest's calls");
    w.run(5);
    w.check(w.seat[0].messages > 10 && w.seat[1].messages > 10, "the parts' messages come");
    w.check(w.peers(1)[0].rtt >= 100 && w.peers(1)[0].rtt < 300, "the round trip is measured");
    w.check(w.lobbies.size() == 1 && w.lobbies.begin()->second.members.size() == 1, "the guest is out of the lobby");
    w.seat[1].may_leave = false;
    w.seat[1].api->leave();
    w.run(1);
    w.check(w.seat[1].api->in_session(), "the leave waits for the parts");
    w.seat[1].may_leave = true;
    w.check(w.until(20, [&] { return w.idle_at_home(1); }), "the guest is home");
    w.check(w.said(0, L"Tarnished 1 has left"), "the host reads who left");
    w.check(w.peers(0).empty() && w.seat[0].api->in_session(), "the host's world stays open");
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "a second visit");
    w.seat[1].may_leave = false;  // a part that never gets done
    w.seat[1].api->leave();
    w.check(w.until(20, [&] { return w.idle_at_home(1); }), "home although a part is not done");
}

void network_updates() {
    Sim w("NetworkTickRate: the host's, and the game's own while one of them cannot take more", 4);
    for (int i = 0; i < 4; ++i) w.seat[i].api->configure("", 6, false, 0);
    w.seat[0].api->set_net(30, true);
    w.seat[1].api->set_net(60, true);
    w.seat[2].api->set_net(60, false);  // its receiving side did not go in
    w.seat[3].api->set_net(60, true);
    w.seat[3].old_info = true;
    const auto all = [&](int players, int rate) {
        for (int i = 0; i < players; ++i) {
            if (w.seat[i].api->net() != rate) return false;
        }
        return true;
    };
    w.check(w.seat[0].api->net() == 0, "nobody there: the game's own");
    w.gather(0, {1});
    w.check(w.until(5, [&] { return all(2, 30); }), "the host's rate for both");
    w.seat[0].api->set_net(15, true);
    w.check(w.until(5, [&] { return all(2, 15); }), "the host changes it, and the guest follows");
    w.seat[0].api->set_net(60, true);
    w.check(w.until(5, [&] { return all(2, 60); }), "and up again");
    w.seat[2].api->join();
    w.check(w.until(120, [&] { return w.together(0, {1, 2}); }), "a third comes");
    w.run(3);
    w.check(all(3, 0), "one who cannot take more: the game's own for all");
    w.seat[2].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(2) && all(2, 60); }), "they have left: the host's again");
    w.seat[3].api->join();
    w.check(w.until(120, [&] { return w.together(0, {1, 3}); }), "another comes");
    w.run(3);
    w.check(w.seat[0].api->net() == 0 && w.seat[1].api->net() == 0, "an older version among us: the game's own");
}

void host_closes() {
    Sim w("the host closes its world and opens it again", 3);
    w.gather(0, {1, 2});
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(0) && w.idle_at_home(1) && w.idle_at_home(2); }), "all are home");
    w.check(w.said(1, L"The host closed their world"), "the guests read why");
    w.check(w.said(0, L"Your world is closed"), "the host reads that it is closed");
    w.check(w.lobbies.empty(), "no lobby is left");
    w.gather(0, {1, 2});
}

void host_journey_ends() {
    Sim w("an ending of the host's closes its world", 4);
    w.gather(0, {1, 2});
    w.seat[0].api->leave_for_journey();
    w.check(w.until(30, [&] { return w.idle_at_home(0) && w.idle_at_home(1) && w.idle_at_home(2); }), "all are home");
    for (const int guest : {1, 2}) {
        w.check(w.said(guest, L"journey has ended") && !w.said(guest, L"closed their world") && !w.said(guest, L"Lost the connection"),
                "the guests read that the journey has ended, and nothing else");
    }
    w.gather(0, {1, 2});
}

void refusals() {
    Sim w("refusals: password, game data, maps, full, protocol", 5);
    w.seat[0].api->configure("secret", 3, false, 0);
    w.gather(0, {1});
    w.seat[2].api->configure("another", 6, false, 0);
    w.seat[2].api->join();
    w.check(w.until(30, [&] { return w.said(2, L"No sessions found with your password"); }), "another password finds nothing");
    w.seat[2].api->configure("secret", 6, false, 0);
    w.seat[2].regulation = 2;
    w.seat[2].api->join();
    w.check(w.until(30, [&] { return w.said(2, L"Tarnished 0's game has another version"); }), "another regulation");
    w.seat[2].regulation = 1;
    w.seat[2].maps = 80;
    w.seat[2].api->join();
    w.check(w.until(30, [&] { return w.said(2, L"Tarnished 0 has Shadow of the Erdtree and you do not"); }), "fewer maps");
    w.seat[2].maps = 120;
    w.seat[2].api->join();
    w.check(w.until(30, [&] { return w.said(2, L"You have Shadow of the Erdtree"); }), "more maps");
    w.seat[2].maps = 100;
    w.seat[2].api->configure("secret", 6, false, coop::protocol::kProtocol + 1);
    w.seat[2].api->join();
    w.check(w.until(30, [&] { return w.said(2, L"Can't join: the host has Prepare to Co-op"); }), "another protocol");
    w.seat[2].api->configure("secret", 6, false, 0);
    w.check(w.until(5, [&] { return w.idle_at_home(2); }), "a refused player is idle");
    w.seat[2].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "the third comes in");
    w.seat[3].api->join();
    w.check(w.until(30, [&] { return w.said(3, L"That world is full"); }), "the fourth finds it full");
    w.check(w.together(0, {1, 2}), "nobody else noticed");
}

void six_at_once() {
    Sim w("five join at the same moment", 6);
    w.gather(0, {1, 2, 3, 4, 5});
    w.run(30);
    w.check(w.together(0, {1, 2, 3, 4, 5}), "they stay together");
}

// MaxPlayers above six: everybody hears of everybody, through trips and an invasion, and as they come and go.
void twelve_players() {
    Sim w("twelve players, MaxPlayers 64", 14);
    w.rooms(0, 13, 64);
    w.seat[0].api->invasions(true, 1000, 1, 0, true);
    std::vector<int> guests;
    for (int i = 1; i < 12; ++i) guests.push_back(i);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the host's session comes up");
    for (int g : guests) w.seat[g].api->join();
    w.check(w.until(400, [&] { return w.together(0, guests); }), "everybody comes together");
    w.run(20);
    w.load(3, 0);
    w.run(20);
    w.check(w.together(0, guests), "after a load of one of them");
    w.seat[12].api->invade();
    std::vector<int> all = guests;
    all.push_back(12);
    w.check(w.until(120, [&] { return w.together(0, all); }), "an invader is with them");
    w.run(5);
    w.check(w.seat[12].api->invasion().on && w.seat[12].api->invasion().who.size() == 13, "and knows of all thirteen: " + std::to_string(w.seat[12].api->invasion().who.size()));
    w.seat[12].api->leave();
    w.until(60, [&] { return w.idle_at_home(12); });
    for (int g : {2, 7}) w.seat[g].api->leave();
    guests.erase(std::remove_if(guests.begin(), guests.end(), [](int g) { return g == 2 || g == 7; }), guests.end());
    w.check(w.until(60, [&] { return w.together(0, guests); }), "two have gone");
    guests.push_back(13);
    w.seat[13].api->join();
    w.check(w.until(60, [&] { return w.together(0, guests); }), "another one has come");
}

// A game with room for six among others with more: the session stays at six while it is there, and it never gets a place that its
// tables do not have.
void small_among_wide() {
    Sim w("a game with the game's own room among wide ones", 9);
    w.rooms(0, 8, 64);
    w.rooms(1, 1, 6);
    w.gather(0, {1, 2, 3, 4});
    w.gather(0, {1, 2, 3, 4, 5});
    w.seat[6].api->join();
    w.check(w.until(30, [&] { return w.said(6, L"That world is full"); }), "the seventh finds it full");
    w.seat[1].api->leave();
    w.check(w.until(60, [&] { return w.idle_at_home(1) && w.together(0, {2, 3, 4, 5}); }), "the small one goes");
    w.gather(0, {2, 3, 4, 5, 6, 7, 8});
    w.seat[1].api->join();
    w.check(w.until(30, [&] { return w.said(1, L"That world is full"); }), "now there are more than it has room for");
    // Those with the first places go: few are left, but one of them has the seventh.
    for (int g : {2, 3, 4, 5, 6}) w.seat[g].api->leave();
    w.check(w.until(90, [&] { return w.together(0, {7, 8}); }), "three are left");
    w.check(w.last_place(0) >= 6, "with a place that the small game does not have");
    w.seat[1].shown.clear();
    w.run(5);
    w.seat[1].api->join();
    w.check(w.until(30, [&] { return w.said(1, L"That world is full"); }), "so it is not let in");
    w.seat[8].api->leave();
    w.check(w.until(60, [&] { return w.together(0, {7}); }), "the one with that place goes");
    w.run(3);
    if (w.last_place(0) >= 6) {
        w.seat[7].api->leave();
        w.until(60, [&] { return w.idle_at_home(7); });
        w.seat[7].api->join();
        w.check(w.until(60, [&] { return w.together(0, {7}); }), "... and the other one, who comes back");
    }
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 7}); }), "now it is");
}

void sixty_four() {
    Sim w("sixty-four players", kMost);
    w.rooms(0, kMost - 1, 64);
    std::vector<int> guests;
    for (int i = 1; i < kMost; ++i) guests.push_back(i);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the host's session comes up");
    const double from = w.t;
    // (a try ends after a while: whoever has not come in knocks again, as a player would)
    for (int round = 0; round < 40 && !w.together(0, guests); ++round) {
        for (int g : guests) {
            if (!w.seat[g].api->active()) w.seat[g].api->join();
        }
        w.until(30, [&] { return w.together(0, guests); });
    }
    w.check(w.together(0, guests), "everybody comes together");
    std::printf("        all 64 were together after %.0f s\n", w.t - from);
    w.run(15);
    for (int g : {5, 40, 63}) w.seat[g].api->leave();
    guests.erase(std::remove_if(guests.begin(), guests.end(), [](int g) { return g == 5 || g == 40 || g == 63; }), guests.end());
    w.check(w.until(60, [&] { return w.together(0, guests); }), "three go");
    w.seat[0].api->leave();
    w.check(w.until(120, [&] {
        for (int i = 0; i < kMost; ++i) {
            if (!w.idle_at_home(i)) return false;
        }
        return true;
    }), "the world closes, and everybody is home");
}

void trips() {
    Sim w("travels: the session stays, the others may follow, a knock waits", 4);
    w.gather(0, {1, 2});
    w.load(1, 777);
    w.check(w.until(2, [&] { return w.said(0, L"Tarnished 1 travels to another site of grace"); }), "the travel is told");
    uint64_t who = 0;
    uint32_t grace = 0;
    w.check(w.seat[0].api->offer(&who, &grace) && who == id_of(1) && grace == 777, "the host may follow");
    w.check(w.seat[2].api->offer(&who, &grace) && grace == 777, "the other guest may follow");
    w.check(!w.seat[1].api->offer(&who, &grace), "who travels is offered nothing");
    w.check(w.until(10, [&] { return w.peers(0)[0].grace == 777; }), "the last grace is told");
    w.check(w.seat[2].api->travel_to(777), "the other guest follows");
    w.run(1);
    w.check(!w.seat[2].api->offer(&who, &grace) && !w.seat[1].api->offer(&who, &grace), "who follows is not followed");
    w.run(20);
    w.check(!w.seat[0].api->offer(&who, &grace), "the offer runs out");
    w.check(w.together(0, {1, 2}), "together after two travels");
    w.load(2, 0);
    w.run(1);
    w.check(!w.seat[0].api->offer(&who, &grace), "a load that is no travel is not offered");
    w.run(8);
    // The host's own load: a knock waits for its end.
    w.load(0, 555);
    w.seat[3].api->join();
    w.run(3);
    w.check(w.peers(0).size() == 2, "nobody is let in during the host's load");
    w.check(w.until(60, [&] { return w.together(0, {1, 2, 3}); }), "the fourth comes in after it");
    // A load that never comes.
    w.load(1, 0, TripEnd::NotLoaded);
    w.run(8);
    w.check(w.together(0, {1, 2, 3}), "a travel without a load changes nothing");
}

// What the others read about a travel.
void words_about_travels() {
    Sim w("travels: what the others read", 4);
    w.gather(0, {1, 2});
    const auto forget = [&] { for (Seat& s : w.seat) s.shown.clear(); };
    w.load(1, 1042361951);
    w.check(w.until(2, [&] { return w.said(0, L"Tarnished 1 travels to Grace 1042361951. Open the map to follow"); }), "where to, and how to follow");
    w.check(w.said(2, L"Tarnished 1 travels to Grace 1042361951. Open the map to follow"), "the other guest reads it too");
    w.run(6);
    w.load(0, 1042361951);
    w.check(w.until(2, [&] { return w.said(1, L"Tarnished 0 is following you to Grace 1042361951"); }), "who is followed reads that");
    w.check(w.until(2, [&] { return w.said(2, L"Tarnished 0 travels to Grace 1042361951"); }), "the third reads of a travel");
    w.run(10);
    // A sending gate, a trapped chest, a scene: no travel to a grace.
    const auto taken = [&](int who, float x, int cave) {
        forget();
        w.load(who, 0);
        w.seat[who].moves = true;
        w.seat[who].load_pos[0] = x;
        w.seat[who].load_pos[1] = 0;
        w.seat[who].load_cave = cave;
        w.run(10);
        w.check(w.together(0, {1, 2}), "together after it");
    };
    taken(1, 3000, 0);
    w.check(w.said(0, L"Tarnished 1 is now near Grace ") && w.said(2, L"Tarnished 1 is now near Grace "), "the others read where it has led");
    taken(1, 3050, 0);
    w.check(!w.said(0, L"is now near"), "a load that leads nowhere is not told");
    taken(2, 3040, 0);
    w.check(w.said(0, L"Tarnished 2 is now near") && !w.said(1, L"is now near"), "who stands there already reads nothing");
    taken(0, 10, 99);
    w.check(w.said(1, L"Tarnished 0 is now somewhere else"), "a place without a grace");
    // A death is no such thing.
    forget();
    w.kill(1);
    w.run(20);
    w.check(!w.said(0, L"is now near") && !w.said(0, L"is now somewhere else"), "nor is a death");
}

void host_fights_a_boss() {
    Sim w("a join waits while the host fights a boss", 5);
    w.gather(0, {1});
    w.seat[0].boss = true;
    w.run(1);
    w.seat[2].api->join();
    w.check(w.until(10, [&] { return w.said(2, L"Tarnished 0 is in a boss fight") && w.said(2, L"You join when the fight is over"); }),
            "the guest reads why it takes so long");
    w.run(200);  // (longer than a host that says "wait" is asked for otherwise)
    w.check(w.peers(0).size() == 1 && w.seat[2].api->active(), "nobody is set down in the fight, and the guest still waits");
    // The host falls, the friend fights on, and the host watches.
    w.seat[1].boss = true;
    w.run(2);
    w.seat[0].down = true;
    w.seat[0].down_at = w.t + 1000;  // (this world lets the fallen get up after 5 s; the team's rules let them wait)
    w.seat[0].boss = false;
    w.run(20);
    w.check(w.peers(0).size() == 1, "a host who watches a friend's boss fight is in it");
    w.seat[1].boss = w.seat[0].down = false;
    w.check(w.until(30, [&] { return w.together(0, {1, 2}); }), "the guest comes in by themselves when it is over");
    // A guest's fight is elsewhere: who joins comes to the host.
    w.seat[1].boss = true;
    w.run(2);
    w.seat[3].api->join();
    w.check(w.until(30, [&] { return w.together(0, {1, 2, 3}); }), "a guest's boss fight holds nobody up");
    w.check(!w.said(3, L"boss fight"), "and nothing is said of it");
    w.seat[1].boss = false;
    // The fight begins when a guest is on the way in already: they come (and count in it, bossrooms.h).
    w.seat[4].api->join();
    w.check(w.until(30, [&] { return w.peers(0).size() == 4; }), "the last one is let in");
    w.seat[0].boss = true;
    w.check(w.until(30, [&] { return w.together(0, {1, 2, 3, 4}); }), "who was on the way in comes in");
}

void regions_told() {
    Sim w("where a player stands is told by the play region too, at once, and kept over a load", 2);
    w.gather(0, {1});
    w.run(3);
    w.check(w.peers(0)[0].region == 6100000, "the region is told");
    for (int i = 0; i < 8; ++i) {
        w.run(0.13);
        w.seat[1].closed = !w.seat[1].closed;
        w.run(0.3);
        w.check(w.peers(0)[0].region == (w.seat[1].closed ? 1110000u : 6100000u), "a step into another region is told at once");
    }
    w.load(1, 0);
    w.check(w.until(3, [&] { return w.peers(0)[0].loading; }), "a load");
    w.run(1.2);
    w.check(w.peers(0)[0].loading && w.peers(0)[0].region == 6100000, "the last one that is known stays");
    w.check(!w.peers(0)[0].travels, "a load whose end has the game's motion is not told as a travel");
    w.check(w.until(30, [&] { return !w.peers(0)[0].loading; }), "it ends");
    w.seat[1].travels = true;
    w.run(1);
    w.check(!w.peers(0)[0].travels, "and nobody travels who stands");
    w.load(1, 0);
    // (the trip's own message comes first, and says no more than that they load)
    w.check(w.until(3, [&] { return w.peers(0)[0].loading; }) && w.until(0.5, [&] { return w.peers(0)[0].travels; }) && w.peers(0)[0].loading,
            "a travel is told while they load");
    w.seat[1].travels = false;
}

void host_load_in_a_join() {
    for (int step = 0; step < 60; ++step) {
        Sim w("soak-like: the host sets out " + std::to_string(step * 0.1) + " s after a join began", 2);
        w.seat[0].api->host();
        w.until(30, [&] { return w.seat[0].api->in_session(); });
        w.seat[1].api->join();
        w.run(step * 0.1);
        w.load(0, 555);
        w.check(w.until(90, [&] { return w.together(0, {1}); }), "the guest comes in all the same");
        w.check(!w.said(1, L"Failed"), "no failure is told");
    }
}

// Three loads of the host, each just when the guest's game has begun its join: none of them counts as a failed try.
void restless_host() {
    Sim w("the host sets out three times while a guest tries to come in", 2);
    w.seat[0].api->host();
    w.until(30, [&] { return w.seat[0].api->in_session(); });
    w.seat[1].api->join();
    for (int i = 0; i < 3; ++i) {
        w.check(w.until(60, [&] { return w.seat[1].state == kJoining; }), "the guest's game joins");
        w.load(0, 555);
        w.check(w.until(5, [&] { return w.seat[1].state != kJoining; }), "that join is over");
    }
    w.check(w.until(90, [&] { return w.together(0, {1}); }), "the guest comes in at last");
    w.check(!w.said(1, L"Failed"), "no failure is told");
}

void own_load_in_a_join() {
    for (int step = 0; step < 60; ++step) {
        Sim w("soak-like: a load of our own " + std::to_string(step * 0.1) + " s after our join began", 2);
        w.long_loads = true;
        w.seat[0].api->host();
        w.until(30, [&] { return w.seat[0].api->in_session(); });
        w.seat[1].api->join();
        w.run(step * 0.1);
        w.load(1, 0);
        w.check(w.until(120, [&] { return w.together(0, {1}); }), "we come in after it");
        w.check(!w.said(1, L"Failed"), "no failure is told");
    }
    Sim w("the title in the middle of a join", 2);
    w.seat[0].api->host();
    w.until(30, [&] { return w.seat[0].api->in_session(); });
    w.seat[1].ready = false;
    w.seat[1].api->join();
    w.run(3);
    w.quit_to_title(1);
    w.check(w.until(10, [&] { return !w.seat[1].api->active() && w.peers(0).empty(); }), "the join ends, the host knows");
}

// A blow kills us while the Lantern is still at work (two PCs, 2026-12-27: the load of the death fell into the game's join and ended the
// game): no join begins for a dead player, and one that has begun is undone within two frames, long before that load.
void own_death_in_a_join() {
    for (int step = 0; step < 80; ++step) {
        Sim w("soak-like: we die " + std::to_string(step * 0.05) + " s after we asked to join", 2);
        w.long_loads = true;
        w.seat[0].api->host();
        w.until(30, [&] { return w.seat[0].api->in_session(); });
        w.seat[1].api->join();
        w.run(step * 0.05);
        const bool too_late = w.seat[1].state == kGuest;  // (the load into the host's world has begun, or we are in it)
        w.kill(1);
        w.run(0.05);
        bool joins = false;
        while (w.seat[1].down && !too_late) {
            joins |= w.seat[1].state == kJoining;
            w.frame();
        }
        w.check(!joins, "nobody joins who lies dead");
        w.check(w.until(120, [&] { return w.together(0, {1}); }), "we come in when we have risen");
        w.check(!w.said(1, L"Failed"), "no failure is told");
    }
}

void failing_joins() {
    Sim w("the game's join fails once, then twice", 2);
    w.seat[1].fail_join = 1;
    w.gather(0, {1});
    w.check(w.seat[1].begins == 2, "the second try begins anew");
    w.seat[1].api->leave();
    w.until(30, [&] { return w.idle_at_home(1); });
    w.seat[1].fail_join = 2;
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.said(1, L"Failed to connect"); }), "two failures are told");
    w.check(w.until(5, [&] { return w.idle_at_home(1); }), "and the player is where they were");
    w.seat[1].api->join();
    w.check(w.until(120, [&] { return w.together(0, {1}); }), "a later join works");
}

void parts_not_ready() {
    Sim w("a part that is not ready", 2);
    w.seat[1].ready = false;
    w.seat[0].api->host();
    w.until(30, [&] { return w.seat[0].api->in_session(); });
    w.seat[1].api->join();
    w.run(6);
    w.check(w.seat[1].state == kNone && w.seat[1].begun, "the join waits for it");
    w.seat[1].ready = true;
    w.check(w.until(30, [&] { return w.together(0, {1}); }), "then it goes on");
    w.seat[1].api->leave();
    w.until(30, [&] { return w.idle_at_home(1); });
    w.seat[1].ready = false;
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.said(1, L"Failed to connect"); }), "never ready: told, nothing changed");
    w.check(w.seat[1].world == 1 && w.seat[1].state == kNone, "the guest has not moved");
}

void sign_in() {
    Sim w("the session library's sign-in is late, or refused", 2);
    w.seat[0].sign_in = 1;
    w.seat[0].api->host();
    w.run(10);
    w.check(!w.seat[0].api->in_session() && w.seat[0].api->active(), "the host waits for the sign-in");
    w.seat[0].sign_in = 2;
    w.check(w.until(10, [&] { return w.seat[0].api->in_session(); }), "then the world opens");
    w.seat[1].sign_in = 4;
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.said(1, L"The game is not ready to play together yet"); }), "a failed sign-in is told");
    w.seat[1].sign_in = 2;
    w.seat[1].allow = false;
    w.seat[1].shown.clear();
    w.seat[1].api->join();
    w.check(!w.seat[1].api->active() && w.said(1, L"not ready"), "without the cut-off's yes nothing begins");
}

void lobbies_and_sessions() {
    Sim w("the game's session fails while our lobby is up, and the other way round", 2);
    w.seat[0].fail_create = 2;
    w.seat[0].api->host();
    w.run(3);
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "two failed sessions: the knock waits, then comes in");
    // Steam lost for a while: our lobby is gone, the session stays.
    w.seat[0].online = false;
    const uint64_t first = w.lobbies.begin()->first;
    w.leave_lobby(0, first);
    w.run(20);
    w.check(w.together(0, {1}), "the session does not need our lobby");
    w.check(w.lobbies.empty(), "no lobby while Steam is out");
    w.seat[0].online = true;
    w.check(w.until(10, [&] { return w.lobbies.size() == 1 && w.lobbies.begin()->second.data["ptcer"] == "1"; }), "a new lobby");
    w.seat[0].api->leave();
    w.until(30, [&] { return w.idle_at_home(0) && w.idle_at_home(1); });
    w.seat[0].fail_create = 1000;
    w.seat[0].api->host();
    w.run(5);
    w.seat[1].api->join();
    w.check(w.until(120, [&] { return w.said(0, L"Failed to create session") && !w.seat[0].api->active(); }), "the host gives up");
    w.check(w.until(30, [&] { return w.said(1, L"Failed to connect") && !w.seat[1].api->active(); }), "and so does who waited");
    w.seat[0].fail_create = 0;
    w.seat[0].online = false;
    w.seat[0].shown.clear();
    w.seat[0].api->host();
    w.check(!w.seat[0].api->active(), "without Steam nothing begins");
}

void crashes() {
    Sim w("crashes: the host's, a guest's who comes back at once", 3);
    w.gather(0, {1, 2});
    w.crash(1);
    w.run(1);
    w.restart(1);
    w.until(20, [&] { return w.view(1).standing; });
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "back in the same world");
    w.crash(1);
    w.check(w.until(90, [&] { return w.said(0, L"Tarnished 1 lost the connection") && w.together(0, {2}); }), "a lost player is told");
    w.check(w.said(2, L"Tarnished 1 lost the connection") && !w.said(2, L"Tarnished 1 has left"), "to the other guest as well, in the same words");
    w.crash(0);
    w.check(w.until(120, [&] { return w.idle_at_home(2); }), "the guest gets home without its host");
    w.check(w.said(2, L"Lost the connection to the host"), "and reads why");
    w.check(w.lobbies.empty(), "no lobby without a host is left");
}

void broken_links() {
    Sim w("broken links: short, long, between guests", 3);
    w.gather(0, {1, 2});
    w.set_cut(0, 1, true);
    w.run(5);
    w.set_cut(0, 1, false);
    w.run(5);
    w.check(w.together(0, {1, 2}), "five seconds do no harm");
    w.set_cut(0, 1, true);
    w.check(w.until(60, [&] { return w.idle_at_home(1) && w.peers(0).size() == 1; }), "a long one ends the visit");
    w.set_cut(0, 1, false);
    w.run(10);
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "back after it");
    w.set_cut(1, 2, true);
    w.run(8);
    w.set_cut(1, 2, false);
    w.run(10);
    w.check(w.together(0, {1, 2}), "a link between guests");
}

// A game that hangs: its own threads keep the session alive, so only our own messages show it.
void hangs() {
    Sim w("a game that hangs", 3);
    w.gather(0, {1, 2});
    w.seat[1].frozen = true;
    w.run(12);
    w.seat[1].frozen = false;
    w.run(3);
    w.check(w.together(0, {1, 2}), "twelve seconds do no harm");
    w.seat[1].frozen = true;
    const double from = w.t;
    w.check(w.until(20, [&] { return w.peers(0).size() == 1; }), "a guest that hangs is let go within twenty seconds");
    w.check(w.t - from > 14, "but not before fifteen");
    w.check(w.until(3, [&] { return w.peers(2).size() == 1; }), "for the other guest too");
    w.run(15);
    w.seat[1].frozen = false;
    w.check(w.until(30, [&] { return w.idle_at_home(1); }), "it runs again: home");
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "and back");
    // In a load a game may be silent for longer: it has said so.
    w.seat[2].load = true;
    w.seat[2].load_into = w.seat[2].world;
    w.seat[2].load_until = w.t + 45;
    w.run(0.5);
    w.seat[2].frozen = true;
    w.run(40);
    w.check(w.peers(0).size() == 2 && w.peers(1).size() == 2, "a guest in a load of forty seconds stays");
    w.seat[2].frozen = false;
    w.check(w.until(30, [&] { return w.together(0, {1, 2}); }), "and stands with the others after it");
    // The host.
    w.seat[0].frozen = true;
    w.check(w.until(30, [&] { return w.idle_at_home(1) && w.idle_at_home(2); }), "the host hangs: its guests are home");
    w.seat[0].frozen = false;
    w.check(w.until(30, [&] { return w.peers(0).empty() && w.seat[0].api->hosting(); }), "its world is open again");
    w.run(kFilterMost + 1);
    w.seat[1].api->join();
    w.seat[2].api->join();
    w.check(w.until(120, [&] { return w.together(0, {1, 2}); }), "and they come again");
}

void dead_channel() {
    Sim w("our own channel is dead while the game's session goes on", 3);
    w.gather(0, {1, 2});
    w.mute.insert({0, 1});
    w.check(w.until(100, [&] { return w.idle_at_home(1) && w.together(0, {2}); }), "after a while the two let go of each other");
    w.check(w.said(1, L"Lost the connection to the host"), "the guest reads it");
    w.check(w.said(0, L"Tarnished 1 lost the connection"), "the host reads it");
    w.check(w.said(2, L"Tarnished 1 has left"), "the other guest too");
    w.mute.clear();
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "and it can come back");
}

void title_and_back() {
    Sim w("the host quits to the title and loads its character again", 3);
    w.gather(0, {1});
    w.quit_to_title(0);
    w.check(w.until(30, [&] { return w.idle_at_home(1); }), "the guest is home");
    w.check(w.seat[0].api->active(), "the host's world stays announced");
    w.run(12);
    w.check(w.lobbies.begin()->second.data["ptcer"] == "0", "but no search finds it at the title");
    w.enter(0);
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "open again after the load");
    w.seat[1].api->join();
    w.seat[2].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "both come in");
    w.quit_to_title(1);
    w.run(15);
    w.check(!w.seat[1].api->active(), "a guest at the title is out");
    w.check(w.together(0, {2}), "the others go on");
}

// Whether System > Quit Game is grey (menuquit.h): never at home without a session nor for a host whose open world is empty, always while
// somebody else is there, for both.
void quit_is_grey() {
    Sim w("Quit Game is grey while somebody else is in the session", 3);
    const auto grey = [&](int i) { return w.seat[i].api->with_others(); };
    w.check(!grey(0) && !grey(1), "not without a session");
    w.gather(0, {});
    w.run(10);
    w.check(w.seat[0].api->in_session() && !grey(0), "not for a host whose open world is empty");
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1}); }) && grey(0) && grey(1) && !grey(2), "for the host and the guest");
    w.seat[1].api->leave();
    w.check(w.until(60, [&] { return w.idle_at_home(1) && w.peers(0).empty(); }) && !grey(0) && !grey(1), "not after the guest is home");
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1}); }) && grey(0), "again when they are back");
    w.seat[0].api->leave();
    w.check(w.until(60, [&] { return w.idle_at_home(1) && !w.seat[0].api->active(); }) && !grey(0) && !grey(1), "not after the world is closed");
}

// Quit Game in the host's world is a leave like the one on the page.
void guest_quits() {
    Sim w("a guest quits to the title: nobody has lost anybody", 3);
    w.gather(0, {1, 2});
    w.quit_to_title(1);
    w.check(w.until(3, [&] { return w.said(0, L"Tarnished 1 has left") && w.said(2, L"Tarnished 1 has left"); }), "the others read that they left");
    w.run(15);
    w.check(!w.seat[1].api->active(), "their session is over at the title");
    w.enter(1);
    w.check(w.until(30, [&] { return w.idle_at_home(1); }), "their own world after it");
    w.run(130);
    w.check(!w.said(1, L"Lost the connection") && !w.said(1, L"closed their world"), "and no line about a lost host");
    w.check(!w.said(0, L"lost the connection") && !w.said(2, L"lost the connection"), "nor for the others");
    const auto& calls = w.seat[1].calls;
    w.check(std::count(calls.begin(), calls.end(), "going_home") == 1, "the parts are told once that we go home");
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "and they can come back");
}

// How long the ways out of a session take, for who goes and for those who stay.
void ways_out() {
    const auto measure = [](Sim& w, double most, const char* what, auto done) {
        const double from = w.t;
        const bool good = w.until(most, done);
        std::printf("        %s: %.1f s\n", what, w.t - from);
        w.check(good, std::string(what) + ": takes too long");
    };
    const auto free_of = [](Sim& w, int who) {  // nobody's game has them any more
        for (int i = 0; i < w.count; ++i) {
            if (i != who && w.seat[i].members.count(who)) return false;
        }
        return true;
    };
    {
        Sim w("the ways out: a guest leaves, hangs, crashes, is put out", 4);
        w.gather(0, {1, 2, 3});
        w.seat[1].api->leave();
        measure(w, 2, "a guest leaves: gone for the others", [&] { return free_of(w, 1); });
        measure(w, 2, "  and out of the session", [&] { return w.seat[1].state == kNone; });
        measure(w, 11, "  and home", [&] { return w.idle_at_home(1); });
        w.check(w.together(0, {2, 3}), "the others noticed nothing");
        for (int i : {0, 2, 3}) w.check(!w.seat[i].admitted.count(id_of(1)), "the filter is closed after a leave");
        w.seat[1].api->join();
        w.check(w.until(60, [&] { return w.together(0, {1, 2, 3}); }), "they come back");
        // The game does not carry out the leave: the host's word to their library does.
        w.seat[2].hangs = true;
        w.seat[2].api->leave();
        measure(w, 4, "a guest says goodbye and its game hangs: gone for the others", [&] { return free_of(w, 2); });
        w.seat[2].hangs = false;
        w.check(w.until(12, [&] { return w.idle_at_home(2); }), "and home");
        // Dead right after the goodbye.
        w.seat[3].api->leave();
        w.until(2, [&] { return w.peers(0).size() == 1; });
        w.crash(3);
        const double dead = w.t;
        w.run(kFilterMost + 0.5);
        w.check(!w.seat[0].admitted.count(id_of(3)), "the filter is closed although the game still holds them");
        w.check(w.until(kSilence, [&] { return free_of(w, 3); }) && w.t - dead < kSilence + 1, "a dead guest is dropped by the game's silence");
        // Our own channel is dead: the host puts them out.
        w.mute.insert({0, 1});
        w.check(w.until(100, [&] { return w.peers(0).empty(); }), "put out after a while");
        measure(w, 3, "a guest is put out: gone for the others", [&] { return free_of(w, 1); });
        w.run(1.2);
        w.check(w.seat[0].admitted.empty(), "nobody passes the filter after it");
    }
    {
        Sim w("the ways out: the host closes, quits to the title, crashes", 4);
        w.gather(0, {1, 2, 3});
        const auto all_home = [&] { return w.idle_at_home(1) && w.idle_at_home(2) && w.idle_at_home(3); };
        w.seat[0].api->leave();
        measure(w, 2.5, "the host closes: its session has ended", [&] { return w.seat[0].state == kNone; });
        measure(w, 12, "  and its guests are home", all_home);
        w.run(2);
        for (int i = 0; i < 4; ++i) w.check(w.seat[i].admitted.empty(), "no filter stays open");
        w.gather(0, {1, 2, 3});
        w.quit_to_title(0);
        measure(w, 13, "the host quits to the title: its guests are home", all_home);
        w.enter(0);
        w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "its world opens again");
        for (int g : {1, 2, 3}) w.seat[g].api->join();
        w.check(w.until(90, [&] { return w.together(0, {1, 2, 3}); }), "all come back");
        w.crash(0);
        measure(w, kSilence + 12, "the host's game ends: its guests are home", all_home);
        w.check(w.said(1, L"Lost the connection to the host"), "and read why");
    }
    {
        // The filter as it was, and the game's own 30 s: what the players saw (25.6 s in the host's world).
        Sim w("the ways out as they were: the test sees the wait", 2);
        w.deaf_filter = true;
        w.leave_most = 30;
        w.gather(0, {1});
        w.seat[1].api->leave();
        w.run(20);
        w.check(w.seat[1].state == kLeaving && w.seat[0].members.count(1), "without the filter's patience nobody hears the goodbye");
        w.check(w.until(30, [&] { return w.idle_at_home(1); }), "home at last");
    }
}

// The game does not begin the way home: seen on 2026-12-23. The session is not over before our own world is back.
void game_stays() {
    Sim w("the game does not take a guest home by itself: we ask for the load", 3);
    w.gather(0, {1, 2});
    w.seat[1].api->leave();
    w.check(w.until(20, [&] { return w.idle_at_home(1); }) && w.seat[1].asks == 0, "a game that goes home by itself is not asked");
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "they come back");

    w.seat[1].scene_until = w.t + 60;
    w.seat[1].api->leave();
    w.check(w.until(90, [&] { return w.idle_at_home(1); }) && w.seat[1].asks == 0 && w.t > w.seat[1].scene_until, "a cutscene is seen to its end");
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "they come back after it");

    w.seat[1].stays = true;
    for (const bool counts : {true, false}) {
        w.seat[1].counts = counts;
        w.seat[1].asks = 0;
        w.seat[1].api->leave();
        const double from = w.t;
        w.check(w.until(20, [&] { return w.seat[1].load; }), "home, by our asking");
        std::printf("        the game's timer %s: we ask after %.1f s\n", counts ? "stands still" : "is not there", w.t - from);
        w.check(counts ? w.t - from > 8 && w.t - from < 9.5 : w.t - from < 3.5, "a timer is given its time, and none is not waited for");
        w.check(w.until(20, [&] { return w.idle_at_home(1); }) && w.seat[1].asks == 1, "asked once");
        if (!counts) break;
        w.seat[1].api->join();
        w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "they come back from it");
    }
    w.check(w.together(0, {2}), "the others noticed nothing");
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "and they can come back");

    // It takes the first thirty as nothing.
    w.seat[1].deaf_asks = 30;
    w.seat[1].api->leave();
    w.run(220);
    w.check(w.seat[1].api->active() && !w.seat[1].api->in_session(), "after more than three minutes it is not over");
    w.seat[1].api->join();
    w.seat[1].api->host();
    w.run(5);
    w.check(w.seat[1].state == kNone && w.seat[1].api->active(), "and nothing else begins");
    w.check(w.until(60, [&] { return w.idle_at_home(1); }) && w.seat[1].asks == 32, "asked until it does");

    // Dead: their own end leads to a load; we wait longer for it.
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "they come back again");
    w.seat[1].dead = true;
    w.seat[1].api->leave();
    w.run(18);
    w.check(w.seat[1].asks == 32, "who lies dead is given more time");
    w.check(w.until(20, [&] { return w.idle_at_home(1); }) && w.seat[1].asks == 33, "and is taken home too");
    w.seat[1].dead = w.seat[1].stays = false;

    // The host goes; both games stay.
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "they come back once more");
    w.seat[1].stays = w.seat[2].stays = true;
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(1) && w.idle_at_home(2); }), "the host closes: both are home");
}
void session_stays() {
    Sim w("the game does not get out of its session: it is dropped", 2);
    w.deaf_filter = true;
    w.leave_most = 100000;
    w.gather(0, {1});
    w.seat[1].api->leave();
    w.run(38);
    w.check(w.seat[1].state == kLeaving, "the game's own limit is waited for");
    w.check(w.until(20, [&] { return w.idle_at_home(1); }), "then the session is dropped, and the game goes home");
}

// The same player again while the last end is not over: the old end does not take the new visit with it.
void back_at_once() {
    for (int step = 0; step < 30; ++step) {
        Sim w("soak-like: a join fails and the next begins at once; " + std::to_string(step * 0.1) + " s", 3);
        w.gather(0, {2});
        w.seat[1].fail_join = 1;
        w.seat[1].api->join();
        w.check(w.until(60, [&] { return w.seat[1].state == kJoining; }), "the first try");
        w.run(step * 0.1);
        w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "they come in");
        w.run(kFilterMost + 1);  // (every end is over; watch() asks for the filter in every frame)
        w.check(w.together(0, {1, 2}), "and stay");
    }
    Sim w("one player in and out twelve times", 3);
    w.gather(0, {2});
    for (int i = 0; i < 12; ++i) {
        w.seat[1].api->join();
        w.check(w.until(60, [&] { return w.peers(0).size() == 2; }), "let in");
        w.run(0.05 * (i % 6));
        w.seat[1].api->leave();
        w.check(w.until(200, [&] { return w.peers(0).size() == 1 && !w.seat[1].api->active(); }), "out again");
    }
    w.seat[1].api->join();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "and in for good");
}

// The next life of a crashed game knocks while the host still waits for the last one.
void crash_on_the_way_in() {
    for (int wait = 1; wait <= 40; wait += 3) {
        Sim w("a guest crashes on the way in and knocks again after " + std::to_string(wait) + " s", 2);
        w.seat[0].api->host();
        w.until(30, [&] { return w.seat[0].api->in_session(); });
        w.seat[1].ready = false;
        w.seat[1].api->join();
        w.check(w.until(20, [&] { return w.seat[1].begun; }), "the host says come");
        w.crash(1);
        w.run(wait);
        w.restart(1);
        w.until(20, [&] { return w.view(1).standing; });
        w.seat[1].api->join();
        w.check(w.until(60, [&] { return w.together(0, {1}); }), "they come in");
        const auto& calls = w.seat[0].calls;
        w.check(std::count(calls.begin(), calls.end(), "joined") == 2, "the host's parts hear of the second knock");
        w.check(w.seat[1].begins == 1, "with the first try");
    }
}

void bad_loads() {
    Sim w("loads that are lost or never end", 3);
    w.gather(0, {1, 2});
    w.load(1, 0, TripEnd::Lost);
    w.check(w.until(60, [&] { return w.idle_at_home(1) && w.together(0, {2}); }), "a guest's lost load takes it home");
    w.load(2, 0, TripEnd::GaveUp);
    w.run(100);
    w.check(w.seat[2].api->in_session(), "a long load is waited for");
    w.check(w.until(150, [&] { return w.idle_at_home(2) && w.peers(0).empty(); }), "for three minutes, then it goes home");
    w.seat[1].api->join();
    w.until(60, [&] { return w.together(0, {1}); });
    w.load(0, 0, TripEnd::GaveUp);
    w.check(w.until(250, [&] { return w.idle_at_home(1); }), "a host's endless load sends the guests home");
    w.enter(0);
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "and its world opens again");
}

// ---------------------------------------------------------------- what is open to everyone (openworlds.h)
int times_said(const Sim& w, int i, const wchar_t* text) {
    int n = 0;
    for (const std::wstring& s : w.seat[i].shown) n += s.find(text) != std::wstring::npos;
    return n;
}
// Back at the title and in again.
void enter_anew(Sim& w, int i) {
    w.seat[i].shown.clear();
    ++w.seat[i].titles;
}

void open_lines() {
    using namespace coop::openworlds;
    Sim w("what is open: a lobby's players, and the lines for each choice", 1);
    int p = 0, r = 0;
    w.check(read_fill(fill(3, 6), &p, &r) && p == 3 && r == 6, "what is written is read");
    for (const char* bad : {"", "x", "3", "/6", "0/6", "3/0", "-1/6"}) {
        w.check(!read_fill(bad, &p, &r) && p == 1 && r == 2, std::string("a world that does not say it holds its host: ") + bad);
    }
    const auto is = [](const std::vector<Line>& l, std::vector<const wchar_t*> texts) {
        if (l.size() != texts.size()) return false;
        for (size_t i = 0; i < l.size(); ++i) {
            const std::wstring s(l[i].text);
            const size_t holes = (s.find(L"{}") != std::wstring::npos) + (s.find(L"{}") != s.rfind(L"{}"));
            if (s != texts[i] || holes != static_cast<size_t>((l[i].first >= 0) + (l[i].second >= 0))) return false;
        }
        return true;
    };
    Count none, some;
    some.add_open(2), some.add_open(3), some.add_free(1), some.add_free(4), some.add_free(2), some.add_locked(5);
    w.check(some.open == 2 && some.open_players == 5 && some.free_players == 4 && some.locked == 1 && some.locked_players == 5, "the sums");
    w.check(is(on_entering(none, Mode::Open, true), {kOpenNone, kFreeEmptySet}), "entering, nothing open: Open world");
    w.check(is(on_entering(none, Mode::Free, true), {kOpenNoneSet, kFreeEmpty}), "... Free play");
    w.check(is(on_entering(none, Mode::Password, true), {kOpenNoneSet, kFreeEmptySet}), "... Friends / Password");
    w.check(is(on_entering(none, Mode::Open, false), {kOpenNone}), "... free play not offered");
    w.check(is(on_entering(some, Mode::Open, true), {kOpenHere, kFreeHereSet}), "entering, both open: Open world");
    w.check(is(on_entering(some, Mode::Free, true), {kOpenHereSet, kFreeHere}), "... Free play");
    w.check(is(on_entering(some, Mode::Password, true), {kOpenHereSet, kFreeHereSet}), "... Friends / Password");
    Count one, deaf;
    one.add_free(1);
    w.check(is(on_entering(one, Mode::Free, true), {kOpenNoneSet, kFreeHereOne}) && is(on_entering(one, Mode::Open, true), {kOpenNone, kFreeHereOneSet}), "one player");
    deaf.open_known = deaf.free_known = false;
    w.check(is(on_entering(deaf, Mode::Open, true), {}), "Steam did not answer: nothing is called empty");
    w.check(is(elsewhere(none, Mode::Open, true), {}) && is(elsewhere(none, Mode::Password, true), {}), "nothing found, and nothing open elsewhere: no line");
    w.check(is(elsewhere(some, Mode::Open, true), {kFreeHereSet, kPasswordHereSet}), "elsewhere: Open world");
    w.check(is(elsewhere(some, Mode::Free, true), {kOpenHereSet, kPasswordHereSet}), "... Free play");
    w.check(is(elsewhere(some, Mode::Password, true), {kOpenHereSet, kFreeHereSet}), "... Friends / Password");
    w.check(is(elsewhere(some, Mode::Password, false), {kOpenHereSet}) && is(elsewhere(one, Mode::Open, true), {kFreeHereOneSet}), "... free play not offered; one player");
}

// What the bell (the lantern) asks now: 0 nothing, 1 an open world, 2 the free play world; `count`: "worlds players", "?" when not known.
int asks(Sim& w, int i, bool lantern, std::string* count = nullptr) {
    int worlds = 0, players = 0;
    const int what = w.seat[i].api->question(lantern, &worlds, &players);
    if (count) *count = worlds < 0 ? "?" : std::to_string(worlds) + " " + std::to_string(players);
    return what;
}

void worlds_asked() {
    Sim w("the question before an open world, and what kind of world was opened", 6);
    for (int i : {0, 1, 2, 3, 4, 5}) w.seat[i].api->configure(i == 3 ? "secret" : "", 6, false, 0);
    std::string count;
    w.run(10);
    w.check(asks(w, 0, false, &count) == 1 && count == "0 0", "the bell asks, and no other is up: " + count);
    w.check(asks(w, 0, true) == 0, "the lantern joins, and asks nothing");
    w.check(asks(w, 3, false) == 0, "a world with a password is opened without a question");
    w.gather(0, {1});
    w.seat[2].api->host();
    w.seat[3].api->host();
    w.run(5);
    w.check(asks(w, 0, false) == 0 && asks(w, 1, false) == 0 && asks(w, 2, false) == 0, "nothing in a session");
    w.check(w.said(2, L"You opened an open world: anyone may join. Your progress is saved") && w.said(2, L"Invaders may come too"), "an open world says so");
    w.check(w.said(3, L"You opened a password world: ") && !w.said(3, L"You opened an open world"), "a password world too");
    w.run(60);
    w.check(asks(w, 4, false, &count) == 1 && count == "2 3", "counted again while the player stands at home: " + count);
    w.seat[2].api->leave();
    w.run(60);
    asks(w, 4, false, &count);
    w.check(count == "1 2", "one closed: " + count);
    w.check(asks(w, 2, false, &count) == 1 && count == "1 2", "and who closed it is asked again, without their own: " + count);
}

// The Pilgrim's Lantern (lanternorder.h): the fullest open world first, and not at once the one just left.
void lantern_goes_round() {
    Sim w("the Lantern: the fullest world, and another one than the one just left", 6);
    for (int i : {0, 1, 2, 3, 4, 5}) w.seat[i].api->configure(i >= 4 ? "secret" : "", 6, false, 0);
    const auto back = [&](int who) { return times_said(w, who, L"No other open world can take you right now: back to the one you left"); };
    const auto round = [&](int who) { return times_said(w, who, L"You have been to every open world with room: back to the one you left longest ago"); };
    const auto leaves = [&](int who) {
        w.seat[who].api->leave();
        w.check(w.until(60, [&] { return !w.seat[who].api->active(); }), "left");
        w.run(5);
        w.seat[who].shown.clear();
    };
    w.gather(1, {2});
    w.seat[0].api->host();
    w.run(10);
    w.seat[3].api->join();
    w.check(w.until(60, [&] { return w.together(1, {2, 3}); }), "the world with more players");
    leaves(3);
    w.seat[3].api->join();
    w.check(w.until(60, [&] { return w.together(0, {3}); }), "just left: the other one, though it has fewer");
    w.check(back(3) == 0, "nothing is said of it");
    leaves(3);
    w.seat[3].api->join();
    w.check(w.until(60, [&] { return w.together(1, {2, 3}); }) && round(3) == 1 && back(3) == 0, "both left: round again, the one left longer ago, and the player reads so");
    leaves(3);
    w.seat[1].api->leave();
    w.check(w.until(60, [&] { return !w.seat[1].api->active() && !w.seat[2].api->active(); }), "that world closes");
    w.run(5);
    w.seat[3].api->join();
    w.check(w.until(60, [&] { return w.together(0, {3}); }) && back(3) == 1 && round(3) == 0, "the only one there is, and the player reads so");
    leaves(3);
    w.run(600);
    w.seat[3].api->join();
    w.check(w.until(60, [&] { return w.together(0, {3}); }) && back(3) + round(3) == 0, "after ten minutes it is one like the others");
    // With a password one comes back to one's friends.
    w.gather(4, {5});
    leaves(5);
    w.seat[5].api->join();
    w.check(w.until(60, [&] { return w.together(4, {5}); }) && back(5) + round(5) == 0, "a world with a password has no such rule");
}

void worlds_on_entering() {
    Sim w("what is open, on entering the game", 6);
    for (int i : {0, 1, 2, 3, 4, 5}) w.seat[i].api->configure(i == 3 ? "secret" : "", 6, false, 0);
    w.run(10);
    w.check(times_said(w, 5, L"Open worlds (progress saved): none is open. Use the Hearth Bell to open yours") == 1, "nothing is open: said once");
    w.gather(0, {1});
    w.seat[2].api->host();
    w.seat[3].api->host();
    w.run(20);
    w.seat[4].shown.clear();
    w.run(60);
    w.check(!w.said(4, L"Open worlds"), "not again while the player stays in the game");
    enter_anew(w, 4);
    w.run(2);
    w.check(!w.said(4, L"Open worlds"), "not at once");
    w.run(6);
    w.check(times_said(w, 4, L"Open worlds (progress saved): 2 open, 3 playing. Use the Pilgrim's Lantern to join") == 1, "two open worlds with three players: the one with a password is none");
    w.check(!w.said(4, L"Password worlds"), "... and is not told of here");
    w.check(times_said(w, 4, L"Free play: no free play world is open. To open one, set") == 1, "free play in its own line");
    w.check(!w.said(0, L"Open worlds (progress saved): 1") && !w.said(1, L"Open worlds (progress saved): 1"), "nothing in a session");
    // A choice of another kind reads where to change it.
    w.seat[5].api->configure("other", 6, false, 0);
    enter_anew(w, 5);
    w.run(8);
    w.check(times_said(w, 5, L"2 open, 3 playing. To join, set \"Who can join\" to Open world") == 1, "with a password of one's own: the way there");
    // Friends come first, once they have been looked at.
    w.seat[5].api->friend_lines(false, true, false);
    enter_anew(w, 5);
    w.run(15);
    w.check(!w.said(5, L"Open worlds"), "the friends are not looked through yet: it waits");
    w.seat[5].api->friend_lines(true, true, false);
    w.run(2);
    w.check(!w.said(5, L"Open worlds") && !w.said(5, L"Free play:"), "a friend plays: their line stands for both");
    w.seat[5].api->friend_lines(true, false, false);
    enter_anew(w, 5);
    w.run(8);
    w.check(times_said(w, 5, L"Open worlds") == 1, "no friend plays: the two lines");
    // Steam does not answer.
    w.seat[5].online = false;
    enter_anew(w, 5);
    w.run(10);
    w.check(!w.said(5, L"Open worlds") && !w.said(5, L"Free play:"), "Steam does not answer: nothing is said");
    w.seat[5].online = true;
    // Not in a load; after it.
    enter_anew(w, 5);
    w.run(3.2);
    w.load(5, 76101);
    w.run(4);
    w.check(!w.said(5, L"Open worlds"), "the answer comes into a load: it waits");
    w.check(w.until(15, [&] { return w.said(5, L"Open worlds"); }), "and is read after it");
}

void worlds_elsewhere() {
    Sim w("what else is open, after a join that found no world", 6);
    for (int i : {0, 1, 2, 3, 4, 5}) w.seat[i].api->configure(i == 0 ? "secret" : i == 2 ? "other" : "", i == 3 ? 2 : 6, false, 0);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "a world with a password");
    w.run(10);
    w.seat[1].shown.clear();
    w.seat[1].api->join();
    w.check(w.until(30, [&] { return w.said(1, L"No sessions found"); }), "no open world");
    w.run(5);
    w.check(times_said(w, 1, L"Password worlds: 1 open, 1 playing. To join, set \"Who can join\" to Friends / Password") == 1, "the world with a password is told of");
    w.check(!w.said(1, L"Open worlds") && !w.said(1, L"Free play:"), "and nothing that is not open");
    // A world that is full is none.
    w.seat[3].api->host();
    w.seat[4].api->join();
    w.check(w.until(60, [&] { return w.together(3, {4}); }), "a world for two is full");
    w.seat[2].shown.clear();
    w.seat[2].api->join();
    w.check(w.until(30, [&] { return w.said(2, L"No sessions found with your password"); }), "another password finds nothing");
    w.run(5);
    w.check(!w.said(2, L"Open worlds") && !w.said(2, L"Password worlds"), "the full world is not offered, nor what one's own choice looked for");
    w.seat[1].shown.clear();
    w.seat[1].api->join();
    w.check(w.until(40, [&] { return w.said(1, L"That world is full"); }), "the only open world is full");
    w.run(5);
    w.check(times_said(w, 1, L"Password worlds: 1 open") == 1, "... and what else is open follows");
    w.seat[4].api->leave();
    w.check(w.until(60, [&] { return !w.seat[4].api->active(); }), "one leaves");
    w.run(5);
    w.seat[2].shown.clear();
    w.seat[2].api->friend_lines(true, false, true);
    w.seat[2].api->join();
    w.run(15);
    w.check(times_said(w, 2, L"Open worlds (progress saved): 1 open, 1 playing. To join, set") == 1, "there is room again");
    w.check(times_said(w, 2, L"Your friend Anna has a world open to you") == 1, "a friend's world comes first");
    // A world for friends alone is not one that a password opens.
    w.seat[0].api->leave();
    w.check(w.until(60, [&] { return !w.seat[0].api->active(); }), "the world with a password closes");
    w.seat[0].api->friends("a secret of its own", 6, 0, true, true, true);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "one for friends alone opens");
    w.seat[3].api->leave();
    w.check(w.until(60, [&] { return !w.seat[3].api->active(); }), "and the open one closes");
    w.run(5);
    w.seat[1].shown.clear();
    w.seat[1].api->join();
    w.check(w.until(30, [&] { return w.said(1, L"No sessions found"); }), "nothing is found");
    w.run(5);
    w.check(!w.said(1, L"Password worlds"), "and nobody is sent to look for its password");
    // An invasion that finds nothing says nothing of it.
    w.seat[1].shown.clear();
    w.seat[5].api->host();
    w.check(w.until(30, [&] { return w.seat[5].api->in_session(); }), "another world");
    w.seat[5].api->invasions(false, 20, 1, 0, true);
    w.seat[0].api->leave();
    w.run(20);
    w.seat[1].api->invade();
    w.check(w.until(30, [&] { return w.said(1, L"Failed to find session to invade"); }), "no world to invade");
    w.run(5);
    w.check(!w.said(1, L"Password worlds") && !w.said(1, L"Open worlds"), "an invader reads nothing about worlds to join");
}

// The two searches for the player's news never stand in the way of a join.
void asides_give_way() {
    Sim w("the searches for what is open give way to a join", 3);
    for (int i : {0, 1, 2}) w.seat[i].api->configure("", 6, false, 0);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "a world");
    w.run(10);
    enter_anew(w, 1);
    w.run(3.2);  // (its searches are out)
    w.seat[1].shown.clear();
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "a join at that moment goes on");
    w.check(!w.said(1, L"Open worlds") && !w.said(1, L"Free play:"), "and the player reads nothing else");
    w.seat[1].api->leave();
    w.check(w.until(60, [&] { return w.idle_at_home(1); }), "home again");
    w.run(20);
    w.check(!w.said(1, L"Open worlds"), "nor later, in the same visit");
    // The item is raised (look_ahead) while they are out.
    enter_anew(w, 2);
    w.run(3.2);
    w.seat[2].shown.clear();
    w.seat[2].api->look_ahead();
    w.run(1.2);
    w.seat[2].api->join();
    w.check(w.until(60, [&] { return w.together(0, {2}); }), "a join that looked ahead");
    w.check(!w.said(2, L"Open worlds"), "reads nothing else either");
}

// ---------------------------------------------------------------- free play
// Everybody plays free play, in a realm of the test's own.
void all_free(Sim& w, const char* realm = "test") {
    for (int i = 0; i < w.count; ++i) w.seat[i].api->free_play(realm, true);
}
// In free play and at home, between two worlds.
bool between(Sim& w, int i) { return w.seat[i].api->free_in() && !w.seat[i].api->in_session() && w.seat[i].world == i && w.view(i).standing; }
void open_free(Sim& w, int i) {
    w.seat[i].api->free_entry();
    w.check(w.until(20, [&] { return !w.seat[i].api->active(); }), "nobody has one open: the search ends");
    w.seat[i].api->free_entry();
    w.check(w.until(30, [&] { return w.seat[i].api->hosting() && w.seat[i].api->in_session(); }), "asked again, a world is opened");
}
void come_free(Sim& w, int host, const std::vector<int>& guests, const std::vector<int>& all) {
    for (int g : guests) w.seat[g].api->free_entry();
    w.check(w.until(120, [&] { return w.together(host, all); }), "everybody comes together in the free play world");
}
// At the title, the vault put away, nothing left of free play.
bool out_of_free(Sim& w, int i) {
    const Seat& s = w.seat[i];
    return w.running(i) && !s.character && !s.quit && !s.load && s.arming == 0 && !s.api->free_in() && !s.api->active();
}
int free_host(Sim& w) {
    int host = -1;
    for (int i = 0; i < w.count; ++i) {
        if (!w.running(i) || !w.seat[i].api->hosting() || !w.seat[i].api->in_session() || !w.seat[i].api->free_world()) continue;
        if (host >= 0) return -2;
        host = i;
    }
    return host;
}
// Everybody of these in one free play world, whoever hosts it.
bool one_world(Sim& w, const std::vector<int>& who) {
    const int host = free_host(w);
    if (host < 0) return false;
    std::vector<int> guests;
    for (int i : who) {
        if (!w.seat[i].api->free_in()) return false;  // (an invader from outside)
        if (i != host) guests.push_back(i);
    }
    return guests.size() + 1 == who.size() && w.together(host, guests);
}

void free_words() {
    using namespace coop::freeplan;
    Sim w("free play: what a lobby says, and which world it is", 1);
    coop::freeplan::World a, b;
    a.lobby = 7;
    a.born = 1700000000, a.tie = 4000000000u, a.beat = 1700000100, a.players = 3, a.room = 6;
    b.lobby = 9;
    w.check(read(words(a), &b) && b.lobby == 9 && b.born == a.born && b.tie == a.tie && b.beat == a.beat && b.players == 3 && b.room == 6, "what is written is read");
    for (const char* bad : {"", "x", "1 2 3", "0 1 1 1 6", "5 1 1 0 6", "5 1 1 1 65", "5 1 1 1 1", "5 1 1 -4 6", "99999999999 1 1 1 6"}) {
        coop::freeplan::World c;
        c.room = -5;
        w.check(!read(bad, &c) && c.room == -5, std::string("rubbish is not read: ") + bad);
    }
    w.check(fit(a, 3, 6, a.beat + 10) == Fit::Yes && fit(a, 4, 6, a.beat + 10) == Fit::Full, "room for three");
    w.check(fit(a, 1, 5, a.beat) == Fit::TooBig && fit(a, 1, 64, a.beat) == Fit::Yes, "a game with less room than the world");
    w.check(fit(a, 1, 6, a.beat + 61) == Fit::Dead && fit(a, 1, 6, a.beat - 5) == Fit::Yes && fit(a, 1, 6, 0) == Fit::Yes, "a dead one");
    b = a;
    w.check(!older(a, b) && !older(b, a), "none is older than itself");
    ++b.tie;
    w.check(older(a, b) && !older(b, a), "the same second");
    --b.born;
    w.check(older(b, a) && !older(a, b), "a second earlier");
    w.check(rank({5, 9, 2}, 6) == 2 && rank({}, 6) == 0 && rank({7, 8}, 6) == 0, "the order of the turns");
    w.check(rank({1, 2, 3, 4, 5, 6, 7, 8, 9}, 50) == kTurnsMost, "from the seventh on together");
    uint8_t data[32] = {1}, maps[32] = {2}, other[32] = {3};
    const std::string k = key("", 5, data, maps);
    w.check(k.size() == 32 && k == key("", 5, data, maps), "one key for games that are the same");
    w.check(k != key("x", 5, data, maps) && k != key("", 6, data, maps) && k != key("", 5, other, maps) && k != key("", 5, data, other), "another for any other");
    coop::session::Config own;
    own.password = "mine";
    own.friends_only = own.friends_join = true;
    own.allow_invaders = own.invasion_rewards = own.invasion_bonus = false;
    own.max_players = 2;
    own.room = 6;
    own.net_rate = 60;
    coop::session::Config r = rules(own);
    w.check(r.password.empty() && !r.friends_only && !r.friends_join && r.allow_invaders && r.invasion_rewards && r.invasion_bonus && !r.invasion_cooldown_s &&
            r.invader_level_gap == levelcap::kGapOff && r.max_players == 6 && r.room == 6 && r.net_rate == 60, "the fixed rules, for a game with room for six");
    own.room = 64;
    w.check(rules(own).max_players == 64 && rules(own).net_rate == 60, "for 64: how often the places go does not hang on the room");
    w.check(net_rate(60, 1) == 60 && net_rate(60, 8) == 60 && net_rate(60, 9) == 30 && net_rate(60, 17) == 20 && net_rate(60, 33) == 15, "but on who is there");
    w.check(net_rate(15, 2) == 15 && net_rate(20, 9) == 20, "a slower rate of the player's stays");
}

void free_refused() {
    {
        Sim w("FreePlay on, and what else may be opened or joined then", 3);
        w.seat[0].api->configure("secret", 6, true, 0);  // a password comes first
        w.seat[1].api->configure("secret", 6, true, 0);
        w.check(!w.seat[0].api->free_entry(), "with a password the way in is the ordinary one");
        w.gather(0, {1});
        w.check(!w.seat[0].api->free_world() && w.seat[0].armed_times == 0, "and nothing of free play begins");
    }
    Sim v("free play without a vault, or with a vault that does not close", 2);
    all_free(v);
    v.seat[0].vault_there = false;
    v.check(v.seat[0].api->free_entry(), "the request is answered");
    v.check(v.said(0, L"Free play is not available"), "and said");
    v.seat[0].api->host();
    v.seat[0].api->join();
    v.run(2);
    v.check(!v.seat[0].api->active() && v.lobbies.empty(), "no world is opened or joined instead");
    v.seat[0].vault_there = true;
    v.seat[0].vault_fails = true;
    v.seat[0].shown.clear();
    v.seat[0].api->free_entry();
    v.run(10);
    v.seat[0].api->free_entry();
    v.check(v.until(20, [&] { return v.said(0, L"Free play is not available"); }), "the vault does not close: said");
    v.run(1);
    v.check(v.idle_at_home(0) && v.lobbies.empty() && v.seat[0].arming == 0, "no world, and all is as before");
    v.seat[0].vault_fails = false;
    open_free(v, 0);
    v.seat[1].vault_fails = true;
    v.seat[1].api->free_entry();
    v.check(v.until(40, [&] { return v.said(1, L"Free play is not available"); }), "the same for a guest");
    v.run(2);
    v.check(v.idle_at_home(1) && v.peers(0).empty(), "who stays at home, and the host hears of it");
    v.seat[1].vault_fails = false;
    come_free(v, 0, {1}, {1});
}

void free_first() {
    Sim w("free play: none is open, one is opened, others come and go", 4);
    all_free(w);
    w.seat[0].api->free_entry();
    w.check(w.said(0, L"Looking for the free play world"), "the search is said");
    w.check(w.until(20, [&] { return w.said(0, L"No free play world is open. Use it again to open one"); }), "none");
    w.check(w.idle_at_home(0) && w.seat[0].armed_times == 0, "and nothing has begun");
    w.run(70);
    w.seat[0].shown.clear();
    w.seat[0].api->free_entry();
    w.check(w.until(20, [&] { return w.said(0, L"No free play world is open"); }), "after a minute it is looked for again");
    w.check(asks(w, 0, false) == 2 && asks(w, 0, true) == 2, "both the Hearth Bell and the Lantern ask before it is opened");
    w.seat[0].api->free_entry();
    w.check(w.until(30, [&] { return w.said(0, L"You opened the free play world: anyone may join. Nothing done here is saved"); }), "and opened");
    const auto says = [&](const char* key) { return w.lobbies.empty() ? std::string("?") : w.lobbies.begin()->second.data[key]; };
    w.run(2);
    w.check(says("ptcer_free") == "1" && says("ptcer") == "1" && says("ptcer_free_world").size() > 10, "its lobby says what it is");
    w.check(says("ptcer_invade") == "1/test" && says("ptcer_gap") == "off", "open to invaders of any level, of this realm: " + says("ptcer_invade") + " " + says("ptcer_gap"));
    come_free(w, 0, {1, 2}, {1, 2});
    w.check(w.said(1, L"Free play: nothing done here is saved. The Vesper Crystal leaves"), "a guest reads where it is");
    w.check(w.said(0, L"everyone here has +300 item discovery") && w.said(1, L"everyone here has +300 item discovery"), "and what it gives");
    w.check(w.seat[0].api->discovery() == 300 && w.seat[1].api->discovery() == 300, "which they have");
    w.check(w.seat[0].api->friends_see_free() && w.seat[1].api->friends_see_free(), "friends see it");
    w.load(1, 100);
    w.run(10);
    w.check(w.said(0, L"travels to"), "a travel is told there too");
    w.seat[1].api->leave();
    w.check(w.said(1, L"Leaving free play for the title screen"), "a guest leaves");
    w.check(w.until(20, [&] { return out_of_free(w, 1); }), "for the title, where it is over");
    w.check(w.until(20, [&] { return w.together(0, {2}); }), "the others go on");
    w.enter(1);
    w.check(w.until(20, [&] { return w.idle_at_home(1); }), "the save is loaded, all as before");
    w.quit_to_title(2);  // by the game's own menu
    w.check(w.until(20, [&] { return out_of_free(w, 2) && w.peers(0).empty(); }), "Quit Game does the same");
    w.enter(2);
    w.run(20);
    come_free(w, 0, {1, 2, 3}, {1, 2, 3});
    w.run(910);
    w.check(w.said(0, L"Free play: nothing is saved. The Vesper Crystal leaves for the title screen"), "it is said again after a while");
}

void free_next_host() {
    Sim w("free play: the host leaves, crashes or quits, and the others gather again", 5);
    all_free(w);
    open_free(w, 3);
    come_free(w, 3, {0, 1, 2, 4}, {0, 1, 2, 4});
    w.seat[3].api->leave();
    w.check(w.until(20, [&] { return out_of_free(w, 3); }), "the host is at the title");
    w.check(w.until(90, [&] { return one_world(w, {0, 1, 2, 4}); }), "the others are together again");
    w.check(free_host(w) == 0 && w.said(0, L"The free play world is yours now"), "in the world of the first of them");
    w.check(w.said(1, L"The free play world closed. Looking for the next one"), "and read why");
    w.crash(0);
    w.check(w.until(180, [&] { return one_world(w, {1, 2, 4}); }), "after a crash too");
    w.quit_to_title(free_host(w));
    w.check(w.until(90, [&] { return free_host(w) >= 0 && w.seat[free_host(w)].joined.size() == 1; }), "and after Quit Game");
    w.enter(3);
    w.run(20);
    w.seat[3].api->free_entry();
    w.check(w.until(60, [&] { return free_host(w) >= 0 && w.seat[3].api->in_session() && w.seat[free_host(w)].joined.size() == 2; }), "one who left comes back");
}

void free_two_worlds() {
    Sim w("free play: two worlds become one, the older", 5);
    all_free(w);
    open_free(w, 1);
    w.run(5);
    const uint64_t older = w.lobbies.begin()->first;
    w.unseen.insert(older);
    open_free(w, 0);
    w.unseen.clear();
    w.check(free_host(w) == -2, "there are two");
    w.seat[0].boss = true;
    w.run(80);
    w.check(free_host(w) == -2, "in a boss fight nobody moves");
    w.seat[0].boss = false;
    w.check(w.until(150, [&] { return w.together(1, {0}); }), "then the younger one's players go to the older");
    w.check(w.said(0, L"An older free play world has room. Everyone moves there"), "and read it");
}

void free_full() {
    {
        Sim w("free play: a full world, and a second one until there is room", 9);
        all_free(w);
        open_free(w, 0);
        come_free(w, 0, {1, 2, 3, 4, 5}, {1, 2, 3, 4, 5});
        w.seat[6].api->free_entry();
        w.check(w.until(20, [&] { return w.said(6, L"The free play world is full. Use it again to open another"); }), "said");
        w.seat[6].api->free_entry();
        w.check(w.until(30, [&] { return w.seat[6].api->in_session() && w.seat[6].api->hosting(); }), "and another is opened");
        w.seat[7].api->free_entry();
        w.check(w.until(60, [&] { return w.together(6, {7}); }), "where the next one goes");
        w.seat[1].api->leave();
        w.run(100);
        w.check(w.together(6, {7}), "room for one is not enough for two");
        w.seat[2].api->leave();
        w.check(w.until(180, [&] { return w.together(0, {3, 4, 5, 6, 7}); }), "with room for both they move");
    }
    // A game that holds six never comes into a world of 64, nor does that world shrink for it.
    Sim v("free play: worlds of 64 and games with room for six", 4);
    v.rooms(0, 1, 64);
    all_free(v);
    open_free(v, 0);
    v.seat[2].api->free_entry();
    v.check(v.until(20, [&] { return v.said(2, L"The free play world has room for 64 players. Restart the game once to join it"); }), "a game with less room is told so");
    come_free(v, 0, {1}, {1});
    v.check(v.seat[0].max == 64, "the world holds 64");
    v.seat[2].api->free_entry();
    v.check(v.until(30, [&] { return v.seat[2].api->hosting() && v.seat[2].api->in_session(); }), "it opens one of its own");
}

void free_cancelled() {
    Sim w("free play: given up before it has begun", 2);
    all_free(w);
    w.seat[0].api->free_entry();
    w.run(10);
    w.seat[0].arm_takes = 5;
    w.seat[0].api->free_entry();
    w.run(2);
    w.check(w.seat[0].api->active() && w.seat[0].arming == 1, "the vault is on its way");
    w.seat[0].api->leave();
    w.run(1);
    w.check(w.idle_at_home(0) && w.seat[0].arming == 0 && w.lobbies.empty(), "nothing has happened, and no title is needed");
    w.run(10);
    w.seat[0].arm_takes = 1.5;
    open_free(w, 0);
    w.seat[1].arm_takes = 5;
    w.seat[1].api->free_entry();
    w.check(w.until(20, [&] { return w.seat[1].arming == 1; }), "a guest's");
    w.seat[1].api->leave();
    w.run(2);
    w.check(w.idle_at_home(1) && w.seat[1].arming == 0 && w.peers(0).empty(), "the same");
    w.seat[1].api->free_entry();
    w.check(w.until(20, [&] { return w.seat[1].arming == 1; }), "again");
    w.quit_to_title(1);
    w.check(w.until(20, [&] { return out_of_free(w, 1) && w.peers(0).empty(); }), "to the title meanwhile");
    // Once it has begun only the title ends it, also when the join fails.
    w.enter(1);
    w.run(8);
    w.seat[1].arm_takes = 1;
    w.seat[1].fail_join = 1;
    w.seat[1].api->free_entry();
    w.check(w.until(90, [&] { return w.together(0, {1}); }), "a join that fails is tried again");
    w.seat[1].deaf_title = true;
    w.seat[1].api->leave();
    w.check(w.until(30, [&] { return w.said(1, L"Choose Quit Game to finish leaving free play"); }), "no title comes: the player reads what to do");
    w.quit_to_title(1);
    w.check(w.until(10, [&] { return out_of_free(w, 1); }), "and does it");
}

void free_title_late() {
    Sim w("free play: the vault is put away late, or by the next load", 2);
    all_free(w);
    open_free(w, 0);
    w.seat[0].put_away_takes = 6;
    w.seat[0].api->leave();
    w.run(4);
    w.check(w.seat[0].api->free_in() && w.seat[0].arming == 2, "the game still writes: it stays");
    w.check(w.until(10, [&] { return out_of_free(w, 0); }), "until it is done");
    w.enter(0);
    w.run(10);
    open_free(w, 0);
    w.seat[0].put_away_takes = 1000;
    w.seat[0].api->leave();
    w.run(4);
    w.enter(0);
    w.check(w.until(20, [&] { return w.idle_at_home(0); }), "a load from the save puts it away first");
}

void free_apart() {
    {
        Sim w("free play and ordinary worlds do not mix", 6);
        // 0, 1: free play of one realm; 2: of none; 3: no free play, no password; 4: another realm; 5: a password
        w.befriend(0, 3);
        w.seat[0].api->friends("", 6, 0, true, true, false);
        w.seat[0].api->free_play("test", true);
        w.seat[1].api->free_play("test", true);
        w.seat[2].api->free_play("", false);
        w.seat[3].api->friends("", 6, 0, true, true, false);
        w.seat[4].api->free_play("other", true);
        open_free(w, 0);
        w.seat[2].api->free_entry();
        w.check(w.until(20, [&] { return w.said(2, L"No free play world is open"); }), "a realm's world is not found without its word");
        w.seat[4].api->free_entry();
        w.check(w.until(20, [&] { return w.said(4, L"No free play world is open"); }), "nor with another");
        w.seat[3].api->join();
        w.check(w.until(20, [&] { return !w.seat[3].api->active(); }) && w.peers(0).empty(), "nor by a join without a password");
        w.seat[5].api->invade();
        w.check(w.until(20, [&] { return !w.seat[5].api->active(); }), "nor by an invader from outside");
        w.check(!w.said(5, L"Invading another world!"), "who has not been there");
        // A friend knocks at the free play world directly: not without its word.
        w.seat[3].api->join_friend(id_of(0));
        w.run(20);
        w.check(w.peers(0).empty() && !w.seat[3].api->in_session(), "a friend's knock does not open it");
        w.check(!w.seat[0].api->invite(id_of(3)), "nor is anybody invited");
        w.seat[3].api->leave();
        w.check(w.until(30, [&] { return w.idle_at_home(3); }), "the friend is home");
        w.seat[3].api->host();
        w.check(w.until(30, [&] { return w.seat[3].api->in_session(); }), "an ordinary world without a password");
        w.check(!w.seat[0].api->join_friend(id_of(3)) && w.said(0, L"Not in free play"), "a friend's world is not entered out of free play");
        w.seat[0].shown.clear();
        w.seat[0].api->invade();
        w.check(w.said(0, L"Not in free play"), "nor is anybody invaded");
        come_free(w, 0, {1}, {1});
        w.check(w.seat[3].api->in_session() && w.peers(3).empty(), "and the search found the right one");
    }
    Sim v("a test machine opens no free play world without a realm", 1);
    v.seat[0].api->free_play("", true);
    v.check(v.seat[0].api->free_entry() && v.said(0, L"FreePlayRealm"), "it is told so");
    v.run(5);
    v.check(v.idle_at_home(0) && v.lobbies.empty(), "and does nothing");
}

void free_invaders() {
    Sim w("free play: invaders come and go, and save as ever", 4);
    all_free(w);
    w.seat[2].api->configure("another", 6, false, 0);
    w.seat[2].api->free_play("test", true);  // (its invasions are the realm's; FreePlay does not stand in the way of an invasion)
    w.seat[2].level = 700;
    open_free(w, 0);
    come_free(w, 0, {1}, {1});
    for (int k = 0; k < 3; ++k) {
        w.seat[2].api->invade();
        w.check(w.until(90, [&] { return w.seat[2].api->in_session() && w.seat[2].api->invader() && w.view(2).standing && w.seat[2].world == 0; }), "an invader is in, time " + std::to_string(k));
        w.check(!w.seat[2].api->free_in() && w.seat[2].arming == 0, "and not in free play");
        w.check(!w.seat[0].api->no_travel() && !w.seat[1].api->no_travel(), "no fight holds a travel up");
        w.run(3);
        w.seat[0].api->memory_used();
        w.run(3);
        w.check(w.seat[2].api->in_session(), "a Memory of Grace takes its user alone");
        w.kill(2);
        w.check(w.until(90, [&] { return w.idle_at_home(2); }), "home again");
        w.seat[2].shown.clear();
    }
    w.check(w.seat[0].arcs > 0 && w.seat[0].arming == 2, "the Rune Arcs of free play are paid in it");
    w.seat[0].api->leave();
    w.check(w.until(20, [&] { return out_of_free(w, 0); }), "a host need not wait for an invader");
    const int arcs = w.seat[0].arcs;
    w.enter(0);
    w.run(20);
    w.check(w.seat[0].arcs == arcs, "and none is paid at home for it");
}

// In free play the Tome raises a hand: each player's own, told to all.
void free_duels() {
    Sim w("free play: duels", 3);
    all_free(w);
    open_free(w, 0);
    come_free(w, 0, {1, 2}, {1, 2});
    w.run(3);
    w.check(w.seat[0].api->law() == 16 && w.seat[1].api->law() == 16, "all hands are down");
    w.seat[0].api->fingers(true);
    w.run(2);
    w.check(!w.said(1, L"taunted"), "no taunt in free play");
    w.check(w.seat[1].api->tome() && w.said(1, L"You are open to duels") && w.seat[1].api->law() == 48, "a guest raises theirs");
    w.check(w.until(2, [&] { return w.seat[0].api->hand(id_of(1)) == 1 && w.seat[2].api->hand(id_of(1)) == 1; }), "all the others know it");
    w.check(w.said(0, L"is open to duels. Use the Ominous Tome to accept"), "and read how to answer");
    w.check(w.seat[0].api->tome() && w.until(2, [&] { return w.seat[1].api->hand(id_of(0)) == 1; }), "the host's is up too");
    w.check(times_said(w, 1, L"is open to duels") == 1 && times_said(w, 1, L"Tome to accept") == 0, "who has raised theirs need not be told how");
    w.check(w.seat[1].api->tome() && w.said(1, L"You stand down from duels") && w.until(2, [&] { return w.said(0, L"stands down from duels"); }), "down again");
    w.check(w.seat[0].api->hand(id_of(1)) == 0 && w.seat[2].api->hand(id_of(0)) == 1, "each one's own");
}

// What the co-op owes from before, and the player's own settings, wait for the end.
void free_keeps_debts() {
    Sim w("free play: debts and settings from before come back after it", 3);
    w.gather(0, {1});
    w.seat[2].api->invade();
    w.check(w.until(90, [&] { return w.seat[2].api->in_session() && w.view(2).standing && w.seat[2].world == 0; }), "an invader is in");
    w.run(5);
    w.kill(0);  // ... so that it cannot be paid on the spot
    w.kill(1);
    w.check(w.until(30, [&] { return w.seat[2].api->invasion().outcome == coop::invasion::Outcome::Won; }), "the invader wins");
    w.seat[2].takes_nothing = true;
    w.check(w.until(120, [&] { return w.idle_at_home(2); }), "and is home, not paid yet");
    w.check(w.seat[2].arcs == 0, "nothing was given");
    w.seat[2].api->free_play("test", true);
    open_free(w, 2);
    w.seat[2].takes_nothing = false;
    w.run(20);
    w.check(w.seat[2].arcs == 0, "nor in free play, where they would be lost");
    w.seat[2].api->leave();
    w.check(w.until(20, [&] { return out_of_free(w, 2); }), "back at the title");
    w.enter(2);
    w.run(10);
    w.check(w.seat[2].arcs == 2, "they come in the player's own world after it");
    w.quit_to_title(2);
    w.run(5);
    // The settings: a password typed in free play holds after it.
    w.seat[1].api->leave();
    w.run(40);
    w.seat[1].api->free_play("test", true);
    w.seat[0].api->leave();
    w.run(20);
    open_free(w, 1);
    w.seat[1].api->settings("new", false, false);
    w.run(5);
    const auto lobby = [&]() -> std::map<std::string, std::string>* {
        for (auto& l : w.lobbies) {
            if (l.second.data["ptcer_free"] == "1") return &l.second.data;
        }
        return nullptr;
    };
    w.check(lobby() && (*lobby())["ptcer_invade"] == "1/test", "the page changes nothing of the world's rules");
    w.seat[1].api->leave();
    w.check(w.until(20, [&] { return out_of_free(w, 1); }), "out");
    w.enter(1);
    w.run(10);
    w.check(!w.seat[1].api->free_entry(), "the new settings hold");
    w.seat[1].api->host();
    w.check(w.until(30, [&] { return w.seat[1].api->in_session(); }) && !w.seat[1].api->free_world(), "in an ordinary world");
    w.run(2);
    bool closed = false;
    for (auto& l : w.lobbies) closed = closed || (l.second.members[0] == 1 && l.second.data["ptcer_invade"] == "0" && !l.second.data.count("ptcer_free"));
    w.check(closed, "without invaders, as was chosen");
}

void free_blocked() {
    Sim w("free play: players who have blocked each other, and dead worlds", 4);
    all_free(w);
    open_free(w, 0);
    w.blocked.insert({1, 0});
    w.seat[1].api->free_entry();
    w.check(w.until(30, [&] { return !w.seat[1].api->active(); }) && w.peers(0).empty(), "the world of one we have blocked is passed over");
    w.blocked = {{0, 1}};
    w.run(130);
    w.seat[1].api->free_entry();
    w.check(w.until(30, [&] { return !w.seat[1].api->active(); }) && w.peers(0).empty(), "and one whom the host has blocked is not let in");
    w.check(w.seat[1].armed_times == 0, "nothing has begun for them");
    // The join fails for good after the vault was armed: the player is at home and in free play, and is told so.
    w.blocked.clear();
    w.run(130);
    w.seat[1].fail_join = 2;
    w.seat[1].shown.clear();
    w.seat[1].api->free_entry();
    w.check(w.until(60, [&] { return w.said(1, L"Free play: nothing is saved. The Vesper Crystal leaves for the title screen"); }), "a join that fails late");
    w.check(between(w, 1) && w.seat[1].arming == 2, "leaves the player in free play, at home");
    w.check(w.until(200, [&] { return one_world(w, {0, 1}); }), "and a world is found again");
    w.seat[1].api->leave();
    w.run(20);
    if (!w.seat[0].api->hosting()) return w.check(false, "the first world is still the host's");
    // A lobby whose host's game is gone, held by somebody who hangs in it.
    w.blocked.clear();
    const uint64_t dead = w.lobbies.begin()->first;
    w.lobbies[dead].members.push_back(3);
    w.crash(0);
    w.run(1);
    w.check(w.lobbies.count(dead) == 1, "a dead world's lobby");
    w.run(80);
    w.seat[2].api->free_entry();
    w.check(w.until(20, [&] { return w.said(2, L"No free play world is open"); }), "is not taken for a world");
    w.seat[2].api->free_entry();
    w.check(w.until(30, [&] { return w.seat[2].api->hosting() && w.seat[2].api->in_session(); }), "so one can be opened");
    w.lobbies.erase(dead);
}

// Everything at random with everybody in free play; the watch of each frame has the rules (Sim::watch, free_or_not). Then all who
// are in it gather in one world, and all get out.
void free_soak(unsigned seed) {
    std::mt19937 r(seed * 7919);
    const int players = 2 + static_cast<int>(r() % 6);
    Sim w("soak of free play " + std::to_string(seed) + " (" + std::to_string(players) + " players)", players);
    const auto chance = [&](unsigned n) { return r() % n == 0; };
    // One of them has an ordinary world without a password, now and then, and takes nobody of free play.
    const int plain = players > 3 ? players - 1 : -1;
    const auto set_up = [&](int i) {
        if (!w.running(i)) return;
        if (i == plain) return w.seat[i].api->invasions(true, 20, 1, 15, true);
        w.seat[i].api->free_play("test", true);
    };
    for (int i = 0; i < players; ++i) set_up(i);
    for (int turn = 0; turn < 350; ++turn) {
        w.run(0.05 * (1 + r() % 100));
        const int i = static_cast<int>(r() % players);
        Seat& s = w.seat[i];
        if (!w.running(i)) {
            w.restart(i);
            set_up(i);
            continue;
        }
        switch (r() % 18) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4:
                if (chance(3)) s.api->look_ahead();
                if (!s.api->free_entry()) s.api->join();
                break;
            case 5: s.api->host(); break;
            case 6: s.api->leave(); break;
            case 7:
            case 8: w.load(i, chance(3) ? 0 : 100 + r() % 5); break;
            case 9: if (s.state == kHost || s.state == kGuest) w.load(i, 0, chance(2) ? TripEnd::NotLoaded : chance(2) ? TripEnd::Lost : TripEnd::GaveUp); break;
            case 10: if (chance(2)) w.quit_to_title(i); break;
            case 11: {
                const int k = static_cast<int>(r() % players);
                if (k != i) w.set_cut(i, k, !w.is_cut(i, k));
                break;
            }
            case 12: s.fail_join = static_cast<int>(r() % 3); s.fail_create = static_cast<int>(r() % 3); break;
            case 13: if (chance(3)) w.crash(i); break;
            case 14: s.ready = chance(4) ? !s.ready : true; s.may_leave = !chance(4); s.hangs = chance(6); s.stays = chance(4); break;
            case 15: s.vault_fails = chance(4); s.deaf_title = chance(5); s.arm_takes = chance(3) ? 12 : 1.5; s.put_away_takes = chance(3) ? 4 : 0; break;
            case 16: if (i == plain || chance(3)) s.api->invade(); break;
            case 17: s.boss = !s.boss && chance(3); if (chance(3)) w.kill(i); break;
        }
        if (!w.running(i) || s.quit) continue;
        const bool stuck = s.load && !s.trip && s.load_until > w.t + 100;
        if ((s.world < 0 && !s.load) || stuck) w.enter(i);
    }
    while (!w.cut.empty()) w.set_cut(w.cut.begin()->first, w.cut.begin()->second, false);
    std::vector<int> all;
    for (int i = 0; i < players; ++i) {
        if (!w.running(i)) {
            w.restart(i);
            set_up(i);
        }
        Seat& s = w.seat[i];
        s.boss = s.vault_fails = s.deaf_title = s.hangs = s.stays = false;
        s.fail_join = s.fail_create = 0;
        s.ready = s.may_leave = true;
        s.arm_takes = 1.5;
        s.put_away_takes = 0;
        if (i != plain) all.push_back(i);
    }
    if (plain >= 0) w.seat[plain].api->leave();
    const auto on_their_feet = [&] {
        for (int i = 0; i < players; ++i) {
            Seat& s = w.seat[i];
            if ((s.world < 0 && !s.load && !s.quit && s.arming != 2) || (s.load && s.load_until > w.t + 100)) w.enter(i);
        }
    };
    // Whoever is not in free play asks for it, now and then, as a player would.
    double asked = 0;
    const bool gathered = w.until(900, [&] {
        on_their_feet();
        if (w.t - asked > 9) {
            asked = w.t;
            for (int i : all) {
                if (w.seat[i].api->free_in()) continue;
                if (w.seat[i].api->invader()) w.seat[i].api->leave();
                if (!w.seat[i].api->active() && w.view(i).standing) w.seat[i].api->free_entry();
            }
        }
        return one_world(w, all);
    });
    w.check(gathered, "everybody of free play is in one world at last");
    for (int i : all) w.seat[i].api->leave();
    w.check(w.until(120, [&] {
        for (int i : all) {
            if (!out_of_free(w, i)) return false;
        }
        return true;
    }), "and out of it at the title");
    w.run(5);
    w.check(w.lobbies.empty() || plain >= 0, "no lobby is left");
}

// A Steam friend knocks without the password. Who is let in, and who learns that a world is there.
coop::protocol::HelloMsg hello_of(int from, int to, uint8_t as, const char* password) {
    coop::protocol::HelloMsg m{};
    m.h = {coop::protocol::kMagic, coop::protocol::kHello};
    m.protocol = coop::protocol::kProtocol;
    m.game = coop::protocol::kGameER;
    m.as = as;
    if (password) coop::joinproof::make(password, id_of(to), id_of(from), m.proof);
    m.regulation = 1;
    std::memset(m.regulation_hash, 7, 32);
    std::memset(m.maps_hash, 100, 32);
    m.maps = 100;
    m.max_players = 6;
    m.level = 9;
    wcscpy_s(m.name, L"Stranger");
    return m;
}
void knock_raw(Sim& w, int from, int to, uint8_t as, const char* password) {
    const coop::protocol::HelloMsg m = hello_of(from, to, as, password);
    for (int i = 0; i < 5; ++i) {
        w.send(from, id_of(to), &m, sizeof(m), true);
        w.run(1);
    }
}

// More of them than the list of those on the way out holds, within a second: the oldest end comes sooner, no other suffers.
void many_out() {
    Sim w("twenty who are let in and leave at once", 2);
    w.ghosts = 20;
    w.gather(0, {1});
    size_t most = 0;
    for (int k = 2; k < 22; ++k) {
        w.lobbies.begin()->second.members.push_back(k);
        const coop::protocol::HelloMsg hello = hello_of(k, 0, coop::protocol::kAsCoop, "secret");
        coop::protocol::ByeMsg bye{};
        bye.h = {coop::protocol::kMagic, coop::protocol::kBye};
        bye.reason = coop::protocol::kByeLeaves;
        const auto put = [&](const void* m, size_t size, double after) {
            const auto* b = static_cast<const uint8_t*>(m);
            w.mail[{k, 0}].push_back({w.t + kLatency + after, true, std::vector<uint8_t>(b, b + size)});
        };
        put(&hello, sizeof(hello), 0);
        put(&bye, sizeof(bye), kFrame);
        w.frame();
        w.frame();  // (one at a time is on the way in)
        most = std::max(most, w.seat[0].admitted.size());
    }
    w.run(0.2);
    w.check(std::count(w.seat[0].calls.begin(), w.seat[0].calls.end(), "left") == 20, "all were let in and are out");
    w.check(most > 6 && most <= 13, "at most eight on the way out beside the five in the session: " + std::to_string(most));
    w.check(w.seat[0].admitted.count(id_of(1)) == 1, "the guest who stays passes the filter");
    w.run(1.2);
    w.check(w.seat[0].admitted.size() == 1, "and nobody else after it");
    w.check(w.together(0, {1}), "nothing has changed for the two");
}

void friends_come() {
    Sim w("friends: in without the password, full, versions, a load, an invader", 5);
    for (int i = 1; i < 5; ++i) w.befriend(0, i);
    w.seat[0].api->friends("secret", 3, 0, true, true, false);
    for (int i = 1; i < 5; ++i) w.seat[i].api->friends("", 6, i == 3 ? coop::protocol::kProtocol + 1 : 0, true, true, false);
    w.check(!w.seat[1].api->invite(id_of(0)), "nobody is invited to no world");
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the world is up");
    bool hosting, open, guest;
    int players;
    w.seat[0].api->world(&hosting, &open, &guest, &players);
    w.check(hosting && open && !guest && players == 1, "what friends may be told of the world");
    w.check(w.seat[1].api->join_friend(id_of(0)), "a friend knocks");
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "and is in");
    w.check(w.lobbies.size() == 1 && w.lobbies.begin()->second.members.size() == 1, "without our lobby");
    w.seat[1].api->world(&hosting, &open, &guest, &players);
    w.check(!hosting && !open && guest && players == 2, "what friends may be told of a guest");
    w.check(!w.seat[1].api->join_friend(id_of(2)), "no second session");
    w.seat[3].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(3, L"Can't join: the host has Prepare to Co-op"); }), "a friend with another protocol");
    w.check(times_said(w, 0, L"A player with Prepare to Co-op") == 1 && w.said(0, L"can't join\nYou have Prepare to Co-op") && w.said(0, L"Please update to play with them"),
            "the host reads it too, and who has to update");
    w.seat[3].api->join_friend(id_of(0));
    w.run(10);
    w.check(times_said(w, 0, L"A player with Prepare to Co-op") == 1, "not again at each knock");
    w.seat[3].api->friends("", 6, 0, true, true, false);
    w.seat[3].regulation = 2;
    w.seat[3].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(3, L"Tarnished 0's game has another version"); }), "a friend with other game data");
    // An invader is no guest: a friend's door does not know one.
    const int before = w.wrote[{0, 4}];
    w.seat[4].talks = false;
    knock_raw(w, 4, 0, 1, nullptr);
    w.check(w.wrote[{0, 4}] == before && w.peers(0).size() == 1, "an invader who is a friend gets no answer");
    // A load of the host's: wait, then come in.
    w.load(0, 101);
    w.seat[2].api->join_friend(id_of(0));
    w.run(2);
    w.check(w.seat[2].api->active() && !w.seat[2].api->in_session() && w.wrote[{0, 2}] > 0, "told to wait in the host's load");
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "and in after it");
    // The host is in a fight begun at a sign: standing, but in the world of one of the people. The same.
    w.seat[2].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(2); }), "the friend leaves again");
    w.seat[0].world = 99;
    const int asked = w.wrote[{0, 2}];
    w.seat[2].api->join_friend(id_of(0));
    w.run(5);
    w.check(w.seat[2].api->active() && !w.seat[2].api->in_session() && w.wrote[{0, 2}] > asked && w.peers(0).size() == 1,
            "told to wait in the host's fight");
    w.check(w.seat[1].api->in_session() && w.seat[0].api->in_session(), "and the session goes on");
    w.seat[0].world = 0;
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "and in when the host is back");
    w.seat[4].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(4, L"That world is full"); }), "a full world");
    w.check(w.until(5, [&] { return w.idle_at_home(4); }), "a refused friend is idle");
    // Off the list while inside: nobody is thrown out.
    w.friends.clear();
    w.run(20);
    w.check(w.together(0, {1, 2}), "a guest who is no friend any more stays");
    w.seat[1].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(1); }), "and leaves");
    w.run(10);
    const int then = w.wrote[{0, 1}];
    w.friends.insert({1, 0});  // on their side it still says so
    w.seat[1].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(1, L"Failed to connect"); }), "a friend who was removed does not come in again");
    w.check(w.wrote[{0, 1}] == then && !w.seat[0].open.count(1), "and hears nothing");
}

void strangers_knock() {
    Sim w("friends: whoever is none hears nothing", 4);
    w.befriend(0, 1);
    w.befriend(0, 3);
    w.friends.insert({2, 0});  // player 2 says so, player 0 does not
    w.seat[0].api->friends("secret", 6, 0, true, true, false);
    for (int i = 1; i < 4; ++i) w.seat[i].api->friends("", 6, 0, true, true, false);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the world is up");
    w.seat[2].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(2, L"Failed to connect"); }), "a stranger reads what a game without a world would say");
    w.check(w.wrote[{0, 2}] == 0 && !w.seat[0].open.count(2), "and nothing was sent to them, not even a link");
    // Removed in the middle of their knock: the host's load keeps them waiting, then they are off the list.
    w.load(0, 0);
    w.seat[1].api->join_friend(id_of(0));
    w.run(1.5);
    w.check(w.wrote[{0, 1}] > 0, "a friend is told to wait");
    w.friends.erase({0, 1});
    w.run(0.2);
    const int told = w.wrote[{0, 1}];
    w.check(w.until(40, [&] { return w.said(1, L"Failed to connect"); }), "removed while they wait: they do not come in");
    w.run(8);
    w.check(w.wrote[{0, 1}] == told && w.peers(0).empty() && !w.seat[0].open.count(1), "nothing more is said, and the link is closed");
    // A link that is still there for any reason: a knock without the password.
    w.seat[2].talks = false;
    w.seat[0].open.insert(2);
    knock_raw(w, 2, 0, 0, nullptr);
    w.check(w.wrote[{0, 2}] == 0, "no answer over an open link either");
    // The list is off at the host: friends are strangers.
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(0); }), "closed");
    w.seat[0].api->friends("secret", 6, 0, false, true, false);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "opened with the list off");
    w.seat[3].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(3, L"Failed to connect"); }), "the list is off: a friend does not come in");
    w.check(w.wrote[{0, 3}] == 0 && !w.seat[0].api->invite(id_of(3)), "hears nothing and cannot be invited");
    w.seat[3].api->friends("secret", 6, 0, false, true, false);
    w.check(!w.seat[3].api->join_friend(id_of(0)), "with the list off nobody knocks as a friend");
    w.seat[3].api->join();
    w.check(w.until(60, [&] { return w.together(0, {3}); }), "the password works as ever");
}

// A friend of a guest's comes in by that guest's word, and only so.
void friends_of_guests() {
    Sim w("friends of guests: in by a guest's word; no word, no answer", 5);
    w.befriend(1, 2);
    w.befriend(1, 3);
    w.friends.insert({2, 0});  // they say so, and the other side does not: a knock goes out, and is nobody's
    w.friends.insert({4, 1});
    w.seat[0].api->friends("secret", 6, 0, true, true, false);
    for (int i = 1; i < 5; ++i) w.seat[i].api->friends(i == 1 ? "secret" : "", 6, 0, true, true, false);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the world is up");
    w.check(!w.seat[0].api->door() && !w.seat[1].api->door(), "a host has no door of this kind, nor has somebody at home");
    w.seat[1].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "a guest with the password");
    w.check(w.until(5, [&] { return w.seat[1].api->door(); }), "the guest's friends may be told that they can come");
    // Nobody has spoken for them: as any stranger.
    w.seat[2].api->join_friend(id_of(0));
    w.run(2);
    w.check(w.wrote[{0, 2}] == 0 && !w.seat[0].open.count(2), "their knock at the host's hears nothing without a word for them");
    w.seat[2].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(2); }), "idle");
    w.check(w.seat[2].api->join_there(id_of(1)), "the guest's friend asks the guest");
    w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), "and is in, without the password");
    w.check(w.lobbies.begin()->second.members.size() <= 2, "not through the lobby");
    // No friend of the guest's: no answer, and the host hears nothing of them.
    w.seat[4].api->join_there(id_of(1));
    w.check(w.until(30, [&] { return w.said(4, L"Failed to connect"); }), "who is no friend of the guest's gets no answer");
    w.check(w.wrote[{1, 4}] == 0 && w.wrote[{0, 4}] == 0, "not one word from either");
    // Another protocol, and the host's no.
    w.seat[3].api->friends("", 6, coop::protocol::kProtocol + 1, true, true, false);
    w.seat[3].api->join_there(id_of(1));
    w.check(w.until(30, [&] { return w.said(3, L"lets in only its host's own friends"); }), "a game with another protocol is turned away by their friend");
    w.seat[3].api->friends("", 6, 0, true, true, false);
    w.seat[0].api->friends("secret", 6, 0, true, false, false);
    w.check(w.until(10, [&] { return !w.seat[1].api->door(); }), "the host switches FriendsJoin off: the guests' games know it");
    w.seat[3].api->join_there(id_of(1));
    w.check(w.until(30, [&] { return times_said(w, 3, L"lets in only its host's own friends") == 2; }), "and their friends read it");
    w.check(w.wrote[{0, 3}] == 0 && w.idle_at_home(3), "without a word from the host, and are idle");
    w.check(w.together(0, {1, 2}), "nobody who is in is thrown out");
    // The word holds for as long as the guest who gave it is there.
    w.seat[0].api->friends("secret", 6, 0, true, true, false);
    w.check(w.until(10, [&] { return w.seat[1].api->door(); }), "on again");
    w.seat[2].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(2); }), "the friend leaves");
    w.seat[1].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(1); }), "and so does the guest");
    w.run(10);
    const int then = w.wrote[{0, 2}];
    w.seat[2].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(2, L"Failed to connect"); }), "nobody is there any more to speak for them");
    w.check(w.wrote[{0, 2}] == then, "and the host's game says nothing");
    // Their friend is at home, or goes in the middle of it: no waiting for ever.
    w.seat[2].api->join_there(id_of(1));
    w.check(w.until(20, [&] { return w.idle_at_home(2); }), "a friend who is in no world: over soon");
}

void friends_invited() {
    Sim w("friends: FriendsJoin off, and an invitation", 3);
    w.befriend(0, 1);
    w.seat[0].api->friends("secret", 6, 0, true, false, false);
    w.seat[1].api->friends("", 6, 0, true, true, false);
    w.seat[2].api->friends("", 6, 0, true, true, false);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the world is up");
    bool hosting, open, guest;
    int players;
    w.seat[0].api->world(&hosting, &open, &guest, &players);
    w.check(hosting && !open, "it does not look open to friends");
    w.seat[1].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(1, L"their world asks friends for its password"); }), "a friend is told what it asks for");
    w.check(w.until(5, [&] { return w.idle_at_home(1); }), "idle");
    w.check(!w.seat[0].api->invite(id_of(2)), "a stranger cannot be invited");
    w.check(w.seat[0].api->invite(id_of(1)), "a friend can");
    w.run(1);
    w.check(w.invitations == std::vector<std::pair<int, int>>{{1, 0}}, "and their game hears of it");
    w.check(!w.seat[1].api->active(), "nothing happens before they choose it");
    w.seat[1].api->join_friend(id_of(0));
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "invited, they come in");
    w.run(40);
    w.check(w.together(0, {1}), "and stay when the invitation's link would close");
    // The next world has no invitations yet; a stranger's invitation is not handed on.
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(0) && w.idle_at_home(1); }), "closed");
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "a new world");
    w.seat[1].shown.clear();
    w.seat[1].api->join_friend(id_of(0));
    w.check(w.until(30, [&] { return w.said(1, L"their world asks friends for its password"); }), "last time's invitation is over");
    coop::protocol::InviteMsg m{};
    m.h = {coop::protocol::kMagic, coop::protocol::kInvite};
    m.protocol = coop::protocol::kProtocol;
    w.send(2, id_of(1), &m, sizeof(m), true);
    w.seat[1].open.insert(2);
    w.send(2, id_of(1), &m, sizeof(m), true);
    w.run(2);
    w.check(w.invitations.size() == 1, "a stranger's invitation is dropped");
}

void friends_only() {
    Sim w("friends: a world that only friends can join, and no invaders: it has no lobby", 4);
    w.befriend(0, 1);
    w.befriend(0, 2);
    w.seat[0].api->friends("the host's own secret", 6, 0, true, true, true);
    w.seat[0].api->invasions(false, 20, 1, 0, true);
    w.seat[1].api->friends("", 6, 0, true, true, false);
    w.seat[2].api->friends("another secret", 6, 0, true, true, true);
    w.seat[3].api->friends("the host's own secret", 6, 0, true, true, false);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the world is up");
    w.seat[3].api->join();
    w.check(w.until(30, [&] { return w.said(3, L"No sessions found"); }), "no search finds it");
    w.seat[3].talks = false;
    knock_raw(w, 3, 0, 0, "the host's own secret");
    w.seat[0].open.insert(3);
    knock_raw(w, 3, 0, 0, "the host's own secret");
    w.check(w.wrote[{0, 3}] == 0, "no password opens it, and nobody hears that it is there");
    w.seat[1].api->join_friend(id_of(0));
    w.seat[2].api->join_friend(id_of(0));
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "both friends are in");
    w.run(30);
    w.check(w.lobbies.empty(), "there was no lobby all the time");
    w.quit_to_title(0);
    w.run(20);
    bool hosting, open, guest;
    int players;
    w.seat[0].api->world(&hosting, &open, &guest, &players);
    w.check(!hosting && !open, "at the title nobody can come in, and friends are not told otherwise");
    w.enter(0);
    w.check(w.until(60, [&] { return w.seat[0].api->in_session() && w.view(0).standing; }), "the world is up again");
    w.check(w.until(60, [&] { return w.idle_at_home(1) && w.idle_at_home(2); }), "the guests are home");
    w.seat[1].api->join_friend(id_of(0));
    w.check(w.until(90, [&] { return w.together(0, {1}); }), "and can come again");
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(0) && w.idle_at_home(1); }), "closed");
    // The list off, and the INI says friends alone: no world.
    w.seat[0].api->friends("the host's own secret", 6, 0, false, true, true);
    w.seat[0].api->host();
    w.check(!w.seat[0].api->active() && w.lobbies.empty(), "no world for friends alone without the friends list");
}

void garbage() {
    Sim w("garbage and strangers", 3);
    w.gather(0, {1});
    std::mt19937 r(5);
    w.seat[0].open.insert(2);
    w.seat[1].open.insert(2);
    for (auto& s : w.seat) s.talks = false;
    for (int i = 0; i < 20000; ++i) {
        std::vector<uint8_t> m(r() % 300);
        for (auto& b : m) b = static_cast<uint8_t>(r());
        const uint8_t head[4] = {0x50, 0x53, 0x43, 0x31};
        if (m.size() >= 5) {
            std::memcpy(m.data(), head, 4);
            m[4] = static_cast<uint8_t>(r() % 48);  // (every number that a message of ours has)
            if (m[4] == 1 && m.size() >= 9 && r() % 2) std::memcpy(m.data() + 5, &coop::protocol::kProtocol, 4);
            if (m[4] == 20 || m[4] == 21) m[4] = 2;
        }
        const int to = static_cast<int>(r() % 2);
        if (!m.empty()) w.send(2, id_of(to), m.data(), static_cast<uint32_t>(m.size()), true);
        if (i % 20 == 0) w.frame();
    }
    w.run(5);
    w.check(w.together(0, {1}), "a stranger's garbage changes nothing");
}

// ---------------------------------------------------------------- invasions
// The hunted player, as the host counts it; -1 nobody.
int hunted(Sim& w, int seen_by = 0) {
    for (const auto& f : w.seat[seen_by].api->invasion().who) {
        if (f.hunted) return player_of_id(f.id);
    }
    return -1;
}
bool fell(Sim& w, int seen_by, int who) {
    const auto* f = w.seat[seen_by].api->invasion().find(id_of(who));
    return f && f->fell;
}
bool fights(Sim& w, int seen_by, int who) {
    const auto* f = w.seat[seen_by].api->invasion().find(id_of(who));
    return f && f->fights;
}
coop::invasion::Outcome outcome(Sim& w, int i) { return w.seat[i].api->invasion().outcome; }
using coop::invasion::Outcome;

// The world of player 0, with a password, and its guests; `invader` comes in as one.
void open_to_invaders(Sim& w, const std::vector<int>& guests) {
    w.seat[0].api->configure("secret", 6, false, 0);
    for (int g : guests) w.seat[g].api->configure("secret", 6, false, 0);
    w.gather(0, guests);
}
void invade(Sim& w, int invader, const std::vector<int>& all_guests, double most = 60) {
    w.seat[invader].api->invade();
    w.check(w.until(most, [&] { return w.together(0, all_guests); }), "the invader stands in the world");
    w.check(w.seat[invader].api->invader(), "as an invader");
}
bool home_from_invasion(Sim& w, int i, double most = 60) {
    return w.until(most, [&] { return w.idle_at_home(i); });
}

// AllowInvaders alone says whether invaders come, whoever may join.
void friends_only_invaded() {
    Sim w("friends: a world that only friends can join takes invaders, and nobody else", 5);
    w.befriend(0, 1);
    w.seat[0].api->friends("the host's own secret", 6, 0, true, true, true);
    w.seat[0].api->invasions(true, 20, 1, 0, true);
    w.seat[1].api->friends("", 6, 0, true, true, false);
    w.seat[2].api->configure("", 6, false, 0);
    w.seat[3].api->configure("their own", 6, false, 0);
    w.seat[4].api->configure("the host's own secret", 6, false, 0);
    // Steam opens no lobby at first: their friends can come in all the same.
    w.lobbies_refused = true;
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the world is up");
    w.seat[1].api->join_friend(id_of(0));
    w.check(w.until(60, [&] { return w.together(0, {1}); }), "a friend is in, and Steam has opened no lobby yet");
    w.check(w.lobbies.empty(), "it has not");
    w.lobbies_refused = false;
    w.check(w.until(15, [&] { return w.lobbies.size() == 1; }), "the lobby is there as soon as Steam opens one");
    w.run(5);
    w.check(w.said(0, L"Invaders may come too"), "the host reads for whom it is open");
    for (int i : {2, 3}) {
        w.seat[i].api->join();
        w.check(w.until(30, [&] { return w.said(i, L"No sessions found"); }), "nobody finds it who looks for a world to join");
    }
    w.seat[4].api->join();  // (nobody has that secret; and if they had)
    w.check(w.until(60, [&] { return w.idle_at_home(4); }) && w.together(0, {1}), "nor does its own secret let anybody in");
    invade(w, 2, {1, 2});
    w.check(w.said(0, L"Tarnished 2 has invaded!") && w.said(1, L"Tarnished 2 has invaded!"), "an invader comes, without a password");
    w.check(w.lobbies.size() == 1 && w.lobbies.begin()->second.members.size() == 1, "and is out of the lobby");
    // Past the lobby an invader hears nothing, as everywhere.
    w.seat[3].talks = false;
    knock_raw(w, 3, 0, 1, "");
    w.check(w.wrote[{0, 3}] == 0, "who knocks as an invader without having found the lobby hears nothing");
    w.seat[2].api->leave();
    w.check(home_from_invasion(w, 2), "the invader is home");
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(0) && w.idle_at_home(1); }) && w.lobbies.empty(), "closed, and the lobby with it");
    // The switch counts from the next world on.
    w.seat[0].api->invasions(false, 20, 1, 0, true);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "open again, with AllowInvaders off");
    w.seat[2].api->invade();
    w.check(w.until(60, [&] { return w.idle_at_home(2); }) && w.lobbies.empty(), "no lobby, and no invader finds it");
}

void invade_and_win() {
    Sim w("invasion: in without the password, a guest for nobody, and won", 3);
    open_to_invaders(w, {1});
    w.check(w.said(0, L"Invaders may come too"), "the host reads for whom it is open");
    w.check(w.said(1, L"This world is open to invaders: you have +50 item discovery here"), "the guest reads it too");
    w.seat[1].closed = true;  // (so that the host is hunted)
    w.run(3);
    invade(w, 2, {1, 2});
    w.check(w.said(0, L"Tarnished 2 has invaded!") && w.said(1, L"Tarnished 2 has invaded!"), "both read who invades");
    w.check(!w.said(0, L"Tarnished 2 has joined!") && !w.said(1, L"Tarnished 2 has joined!"), "and nobody that they have joined");
    w.check(w.said(2, L"Invaded another world! Defeat the players near you"), "the invader reads what to do");
    w.check(hunted(w, 0) == 0 && hunted(w, 1) == 0 && hunted(w, 2) == 0, "every game knows who is hunted");
    w.check(w.apart(0, 2) > 30 && w.apart(0, 2) < 50, "they appear at the point the game has found");
    w.check(w.lobbies.size() == 1 && w.lobbies.begin()->second.members.size() == 1, "the invader is out of the lobby");
    w.run(3);
    for (int i = 0; i < 3; ++i) w.check(fights(w, i, 0) && fights(w, i, 1), "both co-op players are in the fight, in every game");
    w.check(w.seat[2].messages > 0, "the invader's part hears the host's");
    w.check(w.seat[0].api->no_travel() && w.seat[1].api->no_travel() && w.seat[0].api->no_rest(), "no travel and no rest in the fight");
    w.check(!w.seat[1].api->travel_to(777) && !w.seat[2].api->travel_to(777), "neither the guest nor the invader travels");
    w.seat[0].api->leave();
    w.run(1);
    w.check(w.seat[0].api->in_session() && w.said(0, L"Not while an invader is in your world"), "the host does not close it now");
    w.kill(1);
    w.run(20);
    w.check(w.seat[1].down && w.seat[1].api->fallen_waits(), "the guest who fell waits for the outcome");
    w.check(w.said(2, L"Tarnished 1 has died"), "the invader reads who died");
    w.check(outcome(w, 0) == Outcome::None, "it goes on while the host stands");
    w.kill(0);
    w.check(w.until(3, [&] { return outcome(w, 0) == Outcome::Won && outcome(w, 1) == Outcome::Won && outcome(w, 2) == Outcome::Won; }),
            "one outcome in every game");
    w.check(w.seat[2].api->invasion().units == 2, "two are defeated");
    w.check(w.said(2, L"Invasion success! Returning to your world"), "the invader reads it");
    w.check(home_from_invasion(w, 2, 25), "and is home a moment later");
    w.check(w.until(15, [&] { return w.seat[2].arcs == 2; }), "with a Rune Arc for each");
    w.run(10);
    w.check(w.seat[0].arcs == 0 && w.seat[1].arcs == 0 && w.seat[2].arcs == 2, "and the others with none");
    w.check(!w.seat[0].down && !w.seat[1].down && w.together(0, {1}), "the co-op players stand again, together");
    w.check(!w.said(2, L"The host closed") && !w.said(0, L"Tarnished 2 lost the connection"), "no wrong line");
    for (int i : {0, 1}) w.check(w.told_gone(i, 2) == 1 && w.said(i, L"Tarnished 2 has left"), "one line says that the winner is gone");
    w.check(!w.seat[0].api->invasion().on && !w.seat[1].api->invasion().on && !w.seat[1].api->no_travel(), "it is over");
    // The cooldown.
    w.seat[2].api->invade();
    w.check(w.until(20, [&] { return w.said(2, L"That world was invaded recently. Invaders can enter again in 6:"); }), "the cooldown is told");
    w.check(home_from_invasion(w, 2), "and nothing is left of the search");
    w.run(420);
    w.seat[1].closed = true;
    invade(w, 2, {1, 2});
    w.check(w.seat[0].api->invasion().number == 2 && w.seat[2].api->invasion().number == 2, "the second invasion, seven minutes later");
}

void invade_and_lose() {
    Sim w("invasion: repelled, by a co-op player and by all three invaders' falls", 6);
    w.seat[0].api->configure("secret", 6, false, 0);
    w.seat[0].api->invasions(true, 20, 1, 0, true);
    w.seat[1].api->configure("secret", 6, false, 0);
    w.gather(0, {1});
    invade(w, 2, {1, 2});
    w.kill(2);
    w.check(w.until(3, [&] { return outcome(w, 1) == Outcome::Repelled && outcome(w, 2) == Outcome::Repelled; }), "the invader is down");
    w.check(w.said(0, L"Tarnished 2 has died") && w.said(1, L"Tarnished 2 has died"), "the co-op players read it");
    w.check(w.said(2, L"Invasion failed... Returning to your world"), "the invader too");
    w.check(home_from_invasion(w, 2, 30), "home by the game's own way");
    w.check(w.until(10, [&] { return w.seat[0].arcs == 1 && w.seat[1].arcs == 1; }), "one Rune Arc each");
    w.run(10);
    w.check(w.seat[2].arcs == 0 && !w.said(0, L"lost the connection") && !w.said(0, L"Tarnished 2 has left"), "that they have gone is no news");
    for (int i : {0, 1}) w.check(w.told_gone(i, 2) == 1, "one line for one who fell");
    w.check(!w.said(2, L"Lost the connection") && !w.said(2, L"The host closed"), "nor a lost host");
    // Three: as many as there are co-op players, and ExtraInvaders.
    for (int i : {2, 3, 4}) w.seat[i].api->invade();
    w.check(w.until(90, [&] { return w.together(0, {1, 2, 3, 4}); }), "three invaders");
    w.run(2);
    w.seat[5].api->invade();
    w.check(w.until(30, [&] { return w.said(5, L"That world is full"); }), "a fourth finds it full");
    w.kill(3);
    w.run(15);
    w.check(w.seat[3].down && w.seat[3].api->fallen_waits() && outcome(w, 3) == Outcome::None, "who fell waits for the others");
    w.check(w.said(2, L"Tarnished 3 has died"), "the other invaders read it");
    w.kill(2);
    w.run(8);
    w.check(outcome(w, 0) == Outcome::None, "one still stands");
    // Both sides at the same moment: who has fallen has not won.
    w.kill(4);
    w.kill(0);
    w.kill(1);
    w.check(w.until(3, [&] { return outcome(w, 4) != Outcome::None && outcome(w, 0) != Outcome::None; }), "decided");
    for (int i = 0; i < 5; ++i) w.check(outcome(w, i) == Outcome::Repelled && w.seat[i].api->invasion().units == 3, "all three are down");
    w.check(home_from_invasion(w, 2, 40) && home_from_invasion(w, 3, 40) && home_from_invasion(w, 4, 40), "all are home");
    w.check(w.until(15, [&] { return w.seat[0].arcs == 4 && w.seat[1].arcs == 4; }), "three more Rune Arcs for each");
    w.check(w.seat[2].arcs + w.seat[3].arcs + w.seat[4].arcs == 0, "none for the invaders");
}

void invaders_refused() {
    Sim w("invasion: who is not let in, and what they read", 5);
    const auto none = [&](int i, const wchar_t* line, const char* what) {
        w.seat[i].shown.clear();
        w.seat[i].api->invade();
        w.check(w.until(45, [&] { return w.said(i, line); }), what);
        w.check(home_from_invasion(w, i, 5) && w.seat[i].begins == 0, "refused before any join");
    };
    none(2, L"Failed to find session to invade", "no world at all");
    open_to_invaders(w, {1});
    const auto set = [&](bool allow, int gap = 20, int extra = 1) {
        w.seat[0].api->configure("secret", 6, false, 0);
        w.seat[0].api->invasions(allow, gap, extra, 300, true);
        w.run(2.5);
    };
    set(false);
    none(2, L"Failed to find session to invade", "AllowInvaders off");
    set(true);
    w.seat[2].level = 200;
    none(2, L"Your level is too high for that world: it takes invaders up to level 32", "level 200 against level 11");
    w.check(w.said(2, L"Use a lower-level character to invade that world"), "and what to do");
    set(true, -1);
    w.seat[2].level = 10;
    w.seat[0].boss = true;
    w.run(2);
    // The guest can still be hunted, so one boss fight does not shut the world; two do.
    w.seat[1].boss = true;
    w.run(2);
    none(2, L"boss fight", "everybody is in a boss fight");
    w.seat[0].boss = w.seat[1].boss = false;
    w.seat[0].closed = w.seat[1].closed = true;
    w.run(2);
    none(2, L"takes no invaders right now", "nobody may be invaded where they stand");
    w.seat[0].closed = w.seat[1].closed = false;
    w.run(2);
    w.blocked.insert({0, 2});
    none(2, L"takes no invaders right now", "the host has blocked them, and the line does not say so");
    w.check(w.peers(0).size() == 1, "nobody else has noticed");
    w.blocked = {{2, 0}};
    none(2, L"Failed to find session to invade", "their own block passes the world over");
    w.blocked.clear();
    w.seat[2].api->configure("", 6, false, coop::protocol::kProtocol + 1);
    none(2, L"the host has Prepare to Co-op", "another protocol");
    w.seat[2].api->configure("", 6, false, 0);
    w.seat[2].regulation = 2;
    none(2, L"game has another version", "other game data");
    w.seat[2].regulation = 1;
    // MaxPlayers.
    w.seat[0].api->configure("secret", 2, false, 0);
    w.run(2.5);
    none(2, L"That world is full", "no room by MaxPlayers");
    set(true);
    // The host's load is so long that the invader gives up.
    w.load(0, 0, TripEnd::GaveUp);
    none(2, L"busy", "a host who loads for ever");
    w.enter(0);
    w.until(30, [&] { return w.seat[0].api->in_session() && w.view(0).standing; });
    // A world for friends alone whose host wants no invaders has no lobby at all. (With them: friends_only_invaded.)
    w.seat[0].api->leave();
    w.until(20, [&] { return w.idle_at_home(0) && w.idle_at_home(1); });
    w.befriend(0, 2);
    w.seat[0].api->friends("", 6, 0, true, true, true);
    w.seat[0].api->invasions(false, 20, 1, 300, true);
    w.seat[0].api->host();
    w.until(30, [&] { return w.seat[0].api->in_session(); });
    none(2, L"Failed to find session to invade", "a world for friends alone, and AllowInvaders off");
    // While we host: that is the group's invasion, and there is no world for one.
    w.seat[0].api->invade();
    w.check(w.until(30, [&] { return w.said(0, L"No world can take an invader right now"); }) && w.seat[0].api->hosting(), "from an open world too, if there were one");
}

void invaders_search() {
    Sim w("invasion: two worlds, the next is tried, the last one is passed over", 5);
    for (int host : {0, 1}) {
        w.seat[host].api->configure(host ? "one" : "nought", 6, false, 0);
        w.seat[host].api->invasions(true, 20, 1, 0, true);
        w.seat[host].api->host();
    }
    w.check(w.until(30, [&] { return w.seat[0].api->in_session() && w.seat[1].api->in_session(); }), "both are open");
    w.run(2);
    // One of the two says no when it is asked (its lobby has not heard of it): the other is taken, whichever comes first.
    w.blocked.insert({0, 2});
    for (int i = 0; i < 6; ++i) {
        w.seat[2].api->invade();
        w.check(w.until(60, [&] { return w.seat[2].api->in_session() && w.view(2).standing; }), "in one of them");
        w.check(w.seat[2].world == 1, "in the one that takes them");
        w.seat[2].api->leave();
        w.check(home_from_invasion(w, 2), "home by the crystal");
        w.run(35);
    }
    w.blocked.clear();
    // The world just left is not the next one, while there is another.
    int last = 1;
    w.seat[2].api->invade();
    w.until(60, [&] { return w.seat[2].api->in_session() && w.view(2).standing; });
    last = w.seat[2].world;
    for (int i = 0; i < 6; ++i) {
        w.seat[2].api->leave();
        w.check(home_from_invasion(w, 2), "home");
        w.seat[2].api->invade();
        w.check(w.until(60, [&] { return w.seat[2].api->in_session() && w.view(2).standing; }), "at once in another");
        w.check(w.seat[2].world == 1 - last, "in the other world");
        last = w.seat[2].world;
    }
    w.check(!w.said(last, L"lost the connection") && w.said(last, L"Tarnished 2 has left"), "the host reads that they left");
    w.seat[2].api->leave();
    home_from_invasion(w, 2);
    // Alone, it is invaded again at once.
    w.seat[1 - last].api->leave();
    w.until(20, [&] { return w.idle_at_home(1 - last); });
    w.seat[2].api->invade();
    w.check(w.until(60, [&] { return w.seat[2].api->in_session() && w.seat[2].world == last; }), "the only world there is");
}

void places_for_invaders() {
    Sim w("invasion: where the invader appears", 4);
    w.seat[0].api->configure("secret", 6, false, 0);
    w.seat[0].api->invasions(true, 20, 1, 0, true);
    w.seat[1].api->configure("secret", 6, false, 0);
    w.gather(0, {1});
    w.seat[1].pos[0] = 3000;
    w.seat[0].closed = true;  // the guest is hunted: their game looks for the place
    w.run(3);
    const auto visit = [&](const char* what, float x, bool host_fights = false) {
        w.seat[2].api->invade();
        if (!w.mute.empty()) w.check(w.until(60, [&] { return w.seat[2].begun; }), "let in without the guest's answer");
        w.mute.clear();
        w.check(w.until(60, [&] { return w.together(0, {1, 2}); }), what);
        w.check(hunted(w) == 1, "the guest is hunted");
        w.check(std::fabs(w.seat[2].pos[0] - x) < 1 && std::fabs(w.seat[2].pos[1]) < 1 && w.seat[2].cave == w.seat[1].cave,
                std::string("the place: ") + what);
        w.run(2);
        w.check(fights(w, 0, 1) && w.seat[1].api->no_travel(), "the guest is in the fight");
        w.check(fights(w, 0, 0) == host_fights && w.seat[0].api->no_travel() == host_fights, "the host only when near");
        w.seat[2].api->leave();
        w.check(home_from_invasion(w, 2), "home");
        w.run(2);
    };
    visit("a spot", 3040);
    w.seat[1].spots = 2;
    w.seat[1].spot_off = 60;
    visit("a spot, whatever its boss", 3060);
    w.seat[1].spots = 0;
    visit("no spot: beside them", 3000);
    w.seat[1].spots = 1;
    w.seat[1].spot_off = 149;
    visit("a spot at 149 metres", 3149);
    w.seat[1].spot_off = 151;
    visit("a spot at 151 metres: beside them", 3000);
    w.seat[0].pos[0] = 3300;
    w.run(2);
    visit("a spot at 151 metres, and as far from the host", 3151, true);
    w.seat[0].pos[0] = 0;
    // In a cave that the host has not loaded: its game could not tell how far they are from each other.
    w.seat[1].cave = 3;
    w.seat[1].spot_off = 70;
    w.run(2);
    visit("a spot in a cave", 3070);
    w.seat[1].spot_off = 400;
    visit("a spot in a cave, far off: beside them", 3000);
    w.seat[1].cave = 0;
    w.seat[1].spot_off = 40;
    w.run(2);
    // The guest's game does not answer: where the host has last heard of them.
    w.mute.insert({0, 1});
    visit("no answer", 3000);
    // The hunted player loads when the invader knocks: they wait, and come in when the load is over.
    w.load(1, 0);
    visit("a load of the hunted player's", 3040);
}

void hunt_another() {
    Sim w("invasion: another player to hunt, three times", 4);
    open_to_invaders(w, {1, 2});
    w.seat[1].pos[0] = 3000;
    w.seat[2].pos[0] = 6000;
    w.run(2);
    invade(w, 3, {1, 2, 3});
    w.run(2);
    for (int n = 0; n < 3; ++n) {
        const int before = hunted(w);
        w.check(w.seat[3].api->hunt_refusal() == nullptr, "another player can be asked for");
        w.seat[3].combat = true;
        w.check(w.seat[3].api->hunt_refusal() != nullptr, "not in combat");
        w.seat[3].combat = false;
        w.seat[3].api->invade();
        w.check(w.seat[3].api->hunt_refusal() != nullptr, "not twice at once");
        w.check(w.until(20, [&] { return hunted(w, 3) != before && w.view(3).standing; }), "somebody else is hunted");
        w.run(2);
        w.check(w.apart(3, hunted(w)) < 50, "and near");
    }
    const int moves = g_seen.moves;
    w.check(w.seat[3].api->hunt_refusal() != nullptr, "three times is the most");
    w.seat[3].api->invade();
    w.run(5);
    w.check(g_seen.moves == moves, "and nothing happens");
    w.check(w.seat[3].api->invasion().undecided() && w.together(0, {1, 2, 3}), "it goes on");
    w.seat[3].api->leave();
    home_from_invasion(w, 3);
    w.check(outcome(w, 0) == Outcome::None && w.seat[0].arcs + w.seat[1].arcs + w.seat[3].arcs == 0, "a leave is no outcome");
}

void hunt_nobody_else() {
    Sim w("invasion: nobody else to hunt", 2);
    open_to_invaders(w, {});
    invade(w, 1, {1});
    w.run(1);
    w.seat[1].api->invade();
    w.run(10);
    w.check(hunted(w) == 0 && w.together(0, {1}), "alone, the host is hunted on");
    w.seat[0].closed = true;
    w.run(2);
    w.seat[1].api->invade();
    w.check(w.until(10, [&] { return w.said(1, L"There is nobody else to hunt right now"); }), "nobody may be hunted now: it is said");
    w.run(1);
    w.check(w.seat[1].api->hunt_refusal() == nullptr, "and has cost nothing");
}

void rest_ends_invasion() {
    Sim w("invasion: after three minutes a rest ends it", 3);
    open_to_invaders(w, {1});
    invade(w, 2, {1, 2});
    w.run(5);
    w.seat[0].api->rest_begins();
    w.run(3);
    w.check(w.together(0, {1, 2}) && w.seat[1].api->no_rest(), "not before");
    w.check(w.until(130, [&] { return w.said(2, L"In one minute the host's party may rest"); }), "the invader is warned");
    w.check(!w.said(0, L"You may now rest"), "the others are not told yet");
    w.check(w.until(70, [&] { return w.said(2, L"The host's party may now rest") && w.said(1, L"You may now rest at a site of grace"); }), "now");
    w.run(2);
    w.check(!w.seat[0].api->no_rest() && !w.seat[1].api->no_rest() && w.seat[0].api->no_travel(), "a rest is open, a travel is not");
    // It begins in every game of the party, and in the invader's nothing does.
    w.seat[1].api->rest_begins();
    w.seat[2].api->rest_begins();
    w.check(w.said(1, L"The rest sends the invaders home") && !w.said(2, L"The rest sends the invaders home"), "the guest reads it");
    w.run(1);
    w.check(w.together(0, {1, 2}), "the host's game alone sends them home");
    w.seat[0].api->rest_begins();
    w.check(w.said(0, L"The rest sends the invaders home"), "the host reads it");
    w.check(home_from_invasion(w, 2, 15), "the invader is home");
    w.check(w.said(2, L"The host's party rested at a site of grace") && !w.said(2, L"The host closed"), "and reads why");
    w.run(10);
    for (int i : {0, 1}) w.check(w.told_gone(i, 2) == 1 && w.said(i, L"Tarnished 2 has left"), "one line says that the invader is gone");
    w.check(w.seat[0].arcs + w.seat[1].arcs + w.seat[2].arcs == 0 && outcome(w, 0) == Outcome::None, "nobody has won");
    w.check(w.together(0, {1}), "the others go on");
    w.seat[2].api->invade();
    w.check(w.until(20, [&] { return w.said(2, L"invaded recently"); }), "the cooldown runs");
    // A host may close the world after three minutes.
    w.run(425);
    invade(w, 2, {1, 2});
    w.run(185);
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(0) && w.idle_at_home(1) && w.idle_at_home(2); }), "closed, and all are home");
    w.check(w.said(2, L"The host closed their world"), "the invader reads it");
}

void memory_ends_invasion() {
    Sim w("invasion: the Memory of Grace ends it at any time", 4);
    open_to_invaders(w, {1, 2});
    int times = 0;
    const auto over = [&](const char* whose) {
        w.check(home_from_invasion(w, 3, 15), whose);
        w.check(w.said(3, L"The Memory of Grace was used in this world"), "and reads why");
        for (int i = 0; i < 3; ++i) w.check(w.said(i, L"The Memory of Grace sends the invaders home"), "the party reads it");
        w.run(10);
        ++times;
        for (int i = 0; i < 3; ++i) w.check(w.told_gone(i, 3) == times, "one line each time says that the invader is gone");
        w.check(outcome(w, 0) == Outcome::None && w.seat[0].arcs + w.seat[1].arcs + w.seat[2].arcs + w.seat[3].arcs == 0, "nobody has won");
        w.check(w.together(0, {1, 2}), "the others go on");
    };
    w.seat[0].api->memory_used();
    w.seat[1].api->memory_used();
    w.run(2);
    w.check(!w.said(0, L"The Memory of Grace") && !w.said(1, L"The Memory of Grace") && w.together(0, {1, 2}), "without an invader nothing is said");
    invade(w, 3, {1, 2, 3});
    w.run(5);
    w.check(w.seat[1].api->no_rest(), "a rest would not end it yet");
    w.seat[3].api->memory_used();
    w.run(3);
    w.check(w.together(0, {1, 2, 3}), "an invader's word does nothing");
    w.seat[1].api->memory_used();
    over("a guest's: the invader is home");
    w.run(425);
    invade(w, 3, {1, 2, 3});
    w.run(5);
    w.seat[0].api->memory_used();
    over("the host's: the invader is home");
}

void boss_ends_invasion() {
    Sim w("invasion: the hunted player's boss fight", 4);
    open_to_invaders(w, {1, 2});
    w.seat[1].closed = w.seat[2].closed = true;
    w.seat[2].pos[0] = 3000;
    w.run(3);
    invade(w, 3, {1, 2, 3});
    w.seat[1].closed = w.seat[2].closed = false;
    w.run(3);
    w.check(hunted(w) == 0, "the host is hunted");
    const int moves = g_seen.moves;
    w.seat[2].boss = true;
    w.run(4);
    w.check(hunted(w) == 0 && g_seen.moves == moves && w.together(0, {1, 2, 3}), "a boss fight far away changes nothing");
    w.seat[2].boss = false;
    w.seat[0].boss = true;
    w.check(w.until(5, [&] { return hunted(w, 3) == 1; }), "who stands beside them is hunted from now on");
    w.check(g_seen.moves == moves, "and nobody is carried anywhere");
    w.run(2);
    w.seat[1].boss = true;
    w.check(w.until(20, [&] { return hunted(w, 3) == 2 && w.view(3).standing && w.apart(2, 3) < 50; }), "then the one far away, and the invader is taken there");
    w.run(2);
    w.seat[2].boss = true;
    w.check(home_from_invasion(w, 3, 20), "nobody is left: home");
    w.check(w.said(3, L"The players here are in a boss fight. Returning to your world"), "and why");
    w.check(outcome(w, 0) == Outcome::None && w.seat[3].arcs == 0, "nobody has won");
    w.check(w.together(0, {1, 2}), "the others go on");
}

void carried_away() {
    Sim w("invasion: a scene or a warp takes the hunted player away", 3);
    open_to_invaders(w, {1});
    w.seat[0].closed = true;
    w.seat[0].pos[0] = 3000;
    w.run(3);
    invade(w, 2, {1, 2});
    w.run(2);
    w.check(hunted(w) == 1, "the guest is hunted");
    w.load(1, 0);
    w.seat[1].moves = true;
    w.seat[1].load_pos[0] = 9000;
    w.check(w.until(30, [&] { return w.view(1).standing && w.view(2).standing && w.apart(1, 2) < 50; }), "the invader is taken after them");
    w.run(3);
    w.check(hunted(w) == 1 && w.together(0, {1, 2}), "and hunts on");
    w.check(w.seat[2].api->hunt_refusal() == nullptr, "it has not cost a try");
    // A travel by the map is their own escape, out of the fight.
    w.seat[1].pos[0] = 20000;
    w.run(15);
    w.check(!w.seat[1].api->no_travel(), "out of the fight ten seconds after the last sight");
    const int moves = g_seen.moves;
    w.load(1, 555);
    w.run(20);
    w.check(g_seen.moves == moves, "the invader is not taken along on a travel");
    w.seat[2].api->invade();
    w.check(w.until(20, [&] { return w.view(2).standing && w.apart(1, 2) < 50; }), "for that they have the orb");
    // The hunted player goes home: the host, whom nobody may hunt, is all there is.
    w.seat[1].api->leave();
    w.run(12);
    w.check(w.together(0, {2}) && g_seen.moves == moves + 1, "nobody to hunt: the invader stays where they are");
    w.seat[0].closed = false;
    w.check(w.until(20, [&] { return hunted(w) == 0 && w.view(2).standing && w.apart(0, 2) < 50; }), "until the host can be hunted");
}

void invasion_lost_links() {
    Sim w("invasion: lost links, crashes and the title", 4);
    w.seat[0].api->configure("secret", 6, false, 0);
    w.seat[0].api->invasions(true, 20, 1, 0, true);
    w.seat[1].api->configure("secret", 6, false, 0);
    w.gather(0, {1});
    invade(w, 2, {1, 2});
    w.set_cut(0, 2, true);
    w.run(5);
    w.set_cut(0, 2, false);
    w.run(5);
    w.check(w.together(0, {1, 2}), "five seconds do no harm");
    w.set_cut(0, 2, true);
    w.check(home_from_invasion(w, 2, 90), "a long one: home");
    w.check(w.said(2, L"Lost the connection to the host"), "the invader reads it");
    w.check(w.until(30, [&] { return w.together(0, {1}); }) && w.said(0, L"Tarnished 2 lost the connection"), "the host too");
    w.run(5);
    for (int i : {0, 1}) w.check(w.told_gone(i, 2) == 1, "one line for one who was lost");
    w.check(!w.seat[0].api->invasion().on && outcome(w, 0) == Outcome::None, "over, and nobody has won");
    w.set_cut(0, 2, false);
    w.run(35);
    invade(w, 2, {1, 2});
    w.crash(2);
    w.check(w.until(90, [&] { return w.together(0, {1}); }) && !w.seat[0].api->invasion().on, "the invader's game crashes");
    w.restart(2);
    w.until(20, [&] { return w.view(2).standing; });
    invade(w, 2, {1, 2});
    // Who has fallen and quits has fallen all the same.
    w.seat[0].shown.clear();
    w.kill(2);
    w.run(0.3);
    w.quit_to_title(2);
    w.check(w.until(10, [&] { return outcome(w, 0) == Outcome::Repelled && outcome(w, 1) == Outcome::Repelled; }), "a quit after the fall does not undo it");
    w.check(w.until(15, [&] { return w.seat[0].arcs == 1 && w.seat[1].arcs == 1; }), "it is paid");
    w.run(20);
    w.enter(2);
    w.until(20, [&] { return w.idle_at_home(2); });
    w.check(w.seat[2].arcs == 0, "but not to them");
    invade(w, 2, {1, 2});
    w.quit_to_title(0);
    w.check(home_from_invasion(w, 2, 30) && w.until(30, [&] { return w.idle_at_home(1); }), "the host quits: all are home");
    w.enter(0);
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "open again");
    w.seat[1].api->join();
    w.until(60, [&] { return w.together(0, {1}); });
    w.run(30);
    invade(w, 2, {1, 2});
    w.crash(0);
    w.check(home_from_invasion(w, 2, 120), "the host's game crashes: the invader gets home");
    w.check(w.said(2, L"Lost the connection to the host") && w.lobbies.empty(), "and reads why");
}

// Who is in the fight, and who is not.
void who_is_near() {
    using coop::invasion::Spot;
    {
        Sim w("invasion: how far apart two places are", 1);
        const auto m = [](uint32_t a, float ax, float az, uint32_t b, float bx, float bz) {
            return coop::invasion::metres(Spot{a, {ax, 7, az}}, Spot{b, {bx, 7, bz}});
        };
        w.check(m(0x3C2A2400, 100, 0, 0x3C2B2400, -100, 0) == 56, "over the edge of a tile");
        w.check(m(0x3C2A2400, 0, 30, 0x3C2A2300, 0, -10) == 296, "and to the south");
        w.check(m(0x3C2A2400, 0, 0, 0x3C2A2410, 0, 0) == 0, "another version of the same tile");
        w.check(m(0x3C2A2400, -128, -128, 0x3C151201, -256, -256) == 0, "a tile of 512 metres begins where its first small one does");
        w.check(m(0x3C282400, -128, -128, 0x3C0A0902, -512, -512) == 0, "and so does one of 1024");
        w.check(m(0x1F030000, 5, 0, 0x1F030000, 8, 4) == 5, "in one cave");
        w.check(m(0x1F030000, 5, 0, 0x1F040000, 5, 0) < 0 && m(0x1F030000, 5, 0, 0x3C2A2400, 5, 0) < 0, "two maps: only the game knows");
        w.check(m(0x3C2A2400, 5, 0, 0x3D2A2400, 5, 0) < 0, "two worlds");
        w.check(m(0xFFFFFFFF, 0, 0, 0xFFFFFFFF, 0, 0) < 0, "no place");
    }
    for (int boss = 0; boss < 2; ++boss) {
        Sim w(boss ? "invasion: who fights a boss is safe" : "invasion: 250 metres", 3);
        open_to_invaders(w, {1});
        w.seat[1].closed = true;  // the host is hunted
        w.seat[1].pos[0] = 3000;
        w.run(3);
        invade(w, 2, {1, 2});
        w.seat[1].closed = false;
        w.run(12);
        w.check(hunted(w) == 0 && fights(w, 2, 0) && !fights(w, 2, 1), "the host alone is in the fight");
        w.seat[1].pos[0] = 40 + 251;
        w.run(3);
        w.check(!fights(w, 2, 1) && !w.seat[1].api->no_rest() && !w.seat[1].api->no_travel(), "at 251 metres the guest rests and travels");
        w.seat[1].pos[0] = 40 + 249;
        w.run(3);
        w.check(fights(w, 2, 1) && w.seat[1].api->no_rest() && w.seat[1].api->no_travel(), "at 249 metres they do not");
        w.seat[1].pos[0] = 40 + 251;
        w.run(8);
        w.check(fights(w, 0, 1), "for ten seconds more");
        w.run(4);
        w.check(!fights(w, 0, 1), "and no longer");
        w.seat[1].pos[0] = 45;
        w.run(3);
        w.check(fights(w, 0, 1), "in it again");
        if (boss) {
            w.seat[1].boss = true;
            w.run(1.5);
            w.check(!fights(w, 0, 1) && !w.seat[1].api->no_travel(), "in a boss fight, and out of this one at once");
        }
        w.kill(0);
        w.run(3);
        if (!boss) {
            w.check(outcome(w, 2) == Outcome::None && w.seat[0].api->fallen_waits(), "the guest still stands");
            w.kill(1);
        }
        w.check(w.until(3, [&] { return outcome(w, 2) == Outcome::Won; }), "all in the fight are down: the invader has won");
        w.check(w.seat[2].api->invasion().units == (boss ? 1 : 2), "and so many were defeated");
        w.check(home_from_invasion(w, 2), "home");
    }
    {
        Sim w("invasion: who has fallen stays in the fight, whatever they fight", 3);
        open_to_invaders(w, {1});
        w.seat[1].closed = true;
        w.run(3);
        invade(w, 2, {1, 2});
        w.run(2);
        w.kill(1);
        w.run(2);
        w.seat[1].boss = true;
        w.run(12);
        w.check(fights(w, 0, 1) && fell(w, 0, 1) && outcome(w, 0) == Outcome::None, "they lie there, and wait");
        w.kill(0);
        w.check(w.until(3, [&] { return outcome(w, 2) == Outcome::Won; }) && w.seat[2].api->invasion().units == 2, "both were defeated");
    }
}

// A host leads its party into another world, and opens its own again afterwards.
void group_worlds(Sim& w, const std::vector<int>& party, int target, const std::vector<int>& theirs) {
    for (int i : party) w.seat[i].api->configure("secret", 6, false, 0);
    w.seat[target].api->configure("another", 6, false, 0);
    w.seat[target].api->invasions(true, 1000, 1, 0, true);  // (no cooldown)
    for (int i : theirs) w.seat[i].api->configure("another", 6, false, 0);
    w.gather(target, theirs);
    w.gather(party[0], std::vector<int>(party.begin() + 1, party.end()));
    w.run(3);
}
void group_invades() {
    Sim w("a group invasion: out together, and back", 5);
    group_worlds(w, {0, 1, 2}, 3, {4});
    w.seat[0].api->tome();
    w.seat[0].api->fingers(true);
    w.run(3);
    w.seat[0].api->invade();
    w.check(w.said(0, L"Looking for a world your group of 3 can invade"), "the host reads what is looked for");
    w.check(w.until(40, [&] { return w.said(1, L"Your group invades another world. Going home first") && w.said(2, L"Going home first"); }),
            "a world with room for three is found, and the guests go home");
    w.check(w.said(1, L"is looking for a world to invade with everyone") && w.said(0, L"Your world closes for now"), "everybody read what goes on");
    w.check(w.until(120, [&] { return w.together(3, {4, 0, 1, 2}); }), "all three stand in the other world");
    w.check(w.seat[0].api->invader() && w.seat[1].api->invader() && w.seat[2].api->invader(), "as invaders");
    w.check(w.said(3, L"Beware! A band of 3 invaders") && w.said(4, L"Beware! A band of 3 invaders"), "the invaded world was warned");
    w.check(w.peers(3).size() == 4 && !w.said(1, L"The host closed"), "and nobody was sent home by their own host");
    w.run(5);
    for (int i : {0, 1, 2}) w.check(w.said(i, L"2 other invaders are in this world. Mind your blows"), "each invader reads that they can harm each other");
    w.check(!w.said(3, L"Mind your blows") && !w.said(4, L"Mind your blows"), "and nobody else does");
    w.seat[3].api->memory_used();
    w.check(w.until(180, [&] { return w.together(0, {1, 2}); }), "the invasion over, the party is together in its own world");
    w.check(w.said(0, L"Your world is open again: your group is coming back") && w.said(1, L"Returning to"), "and read that");
    w.check(w.until(5, [&] { return w.seat[1].api->law() == 1; }) && w.seat[0].api->law() == 1, "the Tome's page is what it was");
    w.check(w.together(3, {4}), "the other two play on");
    w.run(200);
    w.check(w.together(0, {1, 2}), "and so do they, for as long as they like");
    // Once more, by the same three.
    w.run(60);
    for (Seat& s : w.seat) s.shown.clear();
    w.seat[0].api->invade();
    w.check(w.until(200, [&] { return w.together(3, {4, 0, 1, 2}); }), "a second time");
    w.run(5);
    for (int i : {0, 1, 2}) w.check(w.said(i, L"2 other invaders are in this world"), "and read it again");
    w.seat[3].api->memory_used();
    w.check(w.until(180, [&] { return w.together(0, {1, 2}); }), "and back");
}
// Who is home first waits for the leader, however long that takes; and who is late goes home with them.
void group_waits() {
    Sim w("a group invasion: a member home first, a leader home first", 5);
    group_worlds(w, {0, 1, 2}, 3, {4});
    w.seat[0].api->invade();
    w.check(w.until(160, [&] { return w.together(3, {4, 0, 1, 2}); }), "all three stand in the other world");
    w.seat[1].api->leave();
    w.check(w.until(60, [&] { return w.said(1, L"to open their world again"); }), "one goes home and waits");
    w.run(120);
    w.check(!w.said(1, L"did not open their world again"), "for as long as the leader is out there");
    w.seat[0].api->leave();
    w.check(w.until(90, [&] { return w.together(0, {1}); }), "the leader is home: these two are together");
    w.run(240);
    w.check(w.together(3, {4, 2}) && w.together(0, {1}), "the third fights on, for minutes");
    w.seat[2].api->leave();
    w.check(w.until(90, [&] { return w.together(0, {1, 2}); }), "and still comes back without the password");
    // The leader closes the world while it opens again: it stays closed, and nobody waits.
    w.run(60);
    for (Seat& s : w.seat) s.shown.clear();
    w.seat[0].api->invade();
    w.check(w.until(160, [&] { return w.together(3, {4, 0, 1, 2}); }), "out again");
    w.seat[3].api->memory_used();
    w.check(w.until(60, [&] { return w.idle_at_home(0) || w.said(0, L"Your world is open again"); }), "home");
    w.until(20, [&] { return w.seat[0].api->hosting(); });
    w.seat[0].api->leave();
    w.run(100);
    w.check(w.idle_at_home(0) && w.idle_at_home(1) && w.idle_at_home(2), "a leader who closes it has it closed, and the others are free");
}
void group_refused() {
    Sim w("a group invasion: no room, called off, a target that closes", 5);
    group_worlds(w, {0, 1, 2}, 3, {});
    w.seat[1].api->invade();
    w.run(1);
    w.check(w.together(0, {1, 2}), "a guest leads nobody anywhere");
    w.seat[0].storys = 1;
    w.seat[0].api->invade();
    w.check(w.until(2, [&] { return w.said(0, L"Not while an invader is in your world"); }) && w.together(0, {1, 2}),
            "not while one of the story's invaders is there");
    w.seat[0].storys = 0;
    w.seat[0].api->invade();
    w.check(w.until(40, [&] { return w.said(0, L"No world can take your group right now") && w.said(1, L"found no world your group can invade"); }),
            "a host alone takes two invaders, not three");
    w.check(w.together(0, {1, 2}) && w.lobbies.size() == 2, "nothing has changed");
    w.seat[4].api->configure("another", 6, false, 0);
    w.seat[4].api->join();
    w.check(w.until(60, [&] { return w.together(3, {4}); }), "now they are two");
    w.run(3);
    w.seat[0].api->invade();
    w.seat[0].api->invade();
    w.check(w.said(0, L"The search for a world to invade is called off"), "the orb again: called off");
    w.run(10);
    w.check(w.together(0, {1, 2}) && w.together(3, {4}), "and nobody goes");
    // The other world closes while they are on the way.
    w.seat[0].api->invade();
    w.check(w.until(40, [&] { return w.said(1, L"Going home first"); }), "they go");
    w.seat[3].api->leave();
    w.check(w.until(180, [&] { return w.together(0, {1, 2}); }), "nobody is there any more: they gather again at home");
    w.check(w.said(1, L"Returning to") && w.said(2, L"Returning to"), "all of them");
}
void group_alone() {
    Sim w("a group invasion: of one, places kept, an invader comes first", 4);
    group_worlds(w, {0}, 1, {});
    w.seat[0].api->invade();
    w.check(w.said(0, L"Looking for a world to invade. Your world stays open"), "alone");
    w.check(w.until(120, [&] { return w.together(1, {0}); }) && w.seat[0].api->invader(), "in the other world");
    w.seat[0].api->leave();
    w.check(w.until(120, [&] { return w.seat[0].api->hosting() && w.seat[0].api->in_session() && w.said(0, L"Your world is open again"); }), "and home, with the world open");
    // An invader comes into our world: that comes first.
    w.run(60);
    for (int i : {2}) w.seat[i].api->configure("third", 6, false, 0);
    w.seat[1].boss = true;  // (so that the only world to invade is ours)
    w.run(5);
    w.seat[2].api->invade();
    w.check(w.until(90, [&] { return w.together(0, {2}); }), "an invader is here");
    w.seat[0].api->invade();
    w.check(w.said(0, L"Not while an invader is in your world"), "the host stays");
    w.seat[0].api->memory_used();
    w.check(w.until(60, [&] { return w.idle_at_home(2); }), "the invader is gone");
    w.seat[1].boss = false;
    w.run(20);
    // The leader opens nothing again when the player begins something else.
    w.seat[0].api->invade();
    w.check(w.until(120, [&] { return w.together(1, {0}); }), "out again");
    w.quit_to_title(0);
    w.run(20);
    w.enter(0);
    w.run(30);
    w.check(w.idle_at_home(0), "Quit Game ends it: the world stays closed");
}

// A fight at a sign, alone in the open world: the game closes its session on the way in, while the old world still stands. None
// may be made before we are home again (seen 2026-12-29: one was, and in Leda's fight no weapon worked).
void sign_alone() {
    Sim w("a fight at a sign, alone in the open world", 2);
    group_worlds(w, {0}, 1, {});
    w.check(w.seat[0].api->hosting() && w.seat[0].state == kHost, "the world is open");
    w.run(60);  // (right after it was made the next one waits anyway)
    w.seat[0].sign = true;
    w.leave_by_game(0);
    w.check(w.until(30, [&] { return w.seat[0].state == kNone; }), "the game closes its session");
    w.run(3);
    w.check(w.seat[0].state == kNone, "none is made on the way in");
    w.seat[0].sign = false, w.seat[0].persons = true;
    w.run(150);
    w.check(w.seat[0].state == kNone && w.seat[0].api->hosting(), "none in there, however long it takes; the world counts as open");
    w.seat[0].persons = false;
    w.check(w.until(30, [&] { return w.seat[0].state == kHost && w.seat[0].api->in_session(); }), "home: the game hosts again");
}

// The Ominous Tome and the taunt: the host's word, in every game of the session, and gone with it.
void pages_and_taunt() {
    Sim w("the Ominous Tome's pages, and the taunt", 4);
    w.seat[0].api->configure("secret", 6, false, 0);
    w.seat[1].api->configure("secret", 6, false, 0);
    w.check(!w.seat[0].api->tome() && w.seat[0].api->law() == 0, "at home the Tome does nothing");
    w.gather(0, {1});
    w.run(3);
    w.check(!w.seat[1].api->tome(), "nor in a guest's hand");
    static const wchar_t* const kLines[] = {L"World rules: allies can harm each other", L"World rules: the host against the guests",
                                            L"World rules: free for all", L"World rules: allies cannot harm each other"};
    for (int page = 1; page <= 4; ++page) {
        w.check(w.seat[0].api->tome() && w.said(0, kLines[page - 1]), "the host turns a page, and reads it");
        w.check(w.until(2, [&] { return w.seat[1].api->law() == page % 4; }) && times_said(w, 1, kLines[page - 1]) == 1,
                "the guest's game has it within two seconds, and says it once");
    }
    w.check(times_said(w, 1, L"World rules: allies cannot") == 1, "peace was not said on the way in");
    w.seat[0].api->tome();
    w.seat[0].api->fingers(true);
    w.check(w.until(2, [&] { return w.said(1, L"Invaders are taunted into this world"); }), "the guest reads of the taunt");
    w.check(times_said(w, 1, L"World rules: allies can harm each other") == 2, "and of the rule again");
    w.seat[3].api->configure("secret", 6, false, 0);
    w.seat[3].api->join();
    w.check(w.until(60, [&] { return w.together(0, {1, 3}); }), "another guest");
    w.run(2);
    w.check(w.seat[3].api->law() == 1 && times_said(w, 3, L"World rules: allies can harm each other") == 1 && times_said(w, 3, L"Invaders are taunted") == 1,
            "who comes later reads both");
    invade(w, 2, {1, 2, 3});
    w.run(2);
    w.check(w.seat[2].api->law() == 0 && !w.said(2, L"World rules") && !w.said(2, L"taunted"), "an invader has no part in it");
    w.seat[2].api->leave();
    w.check(home_from_invasion(w, 2), "home");
    w.seat[0].api->fingers(false);
    w.check(w.until(2, [&] { return times_said(w, 1, L"Invaders are no longer taunted") == 1; }), "the taunt is stopped");
    w.seat[1].api->leave();
    w.check(w.until(60, [&] { return w.idle_at_home(1); }) && w.seat[1].api->law() == 0, "at home there is peace");
    w.seat[0].api->leave();
    w.check(w.until(60, [&] { return w.idle_at_home(0); }), "the world closes");
    w.gather(0, {1});
    w.run(2);
    w.check(w.seat[0].api->law() == 0 && w.seat[1].api->law() == 0, "and opens again in peace");
}

void whoever_is_hunted() {
    Sim w("invasion: anyone is hunted, and their fall is enough", 3);
    open_to_invaders(w, {1});
    w.seat[1].pos[0] = 3000;
    w.run(2);
    bool seen[2] = {};
    for (int i = 0; i < 12 && !(seen[0] && seen[1]); ++i) {
        w.seat[0].api->fingers(true);  // (no cooldown)
        invade(w, 2, {1, 2});
        const int who = hunted(w);
        w.check(who == 0 || who == 1, "somebody is hunted");
        seen[who == 1] = true;
        w.run(2);
        w.check(w.seat[who].api->no_travel() && !w.seat[1 - who].api->no_travel(), "only the hunted one is held");
        w.kill(who);
        w.check(w.until(3, [&] { return outcome(w, 2) == Outcome::Won; }) && w.seat[2].api->invasion().units == 1, "their fall is enough");
        w.check(home_from_invasion(w, 2), "home");
        w.run(12);
        w.seat[0].pos[0] = 0;
        w.seat[1].pos[0] = 3000;
        w.run(2);
    }
    w.check(seen[0] && seen[1], "both are hunted, by chance");
}

// An invader keeps a block of the map only while no co-op player has it.
void blocks_of_an_invader() {
    Sim w("invasion: the blocks an invader owns", 4);
    open_to_invaders(w, {1});
    w.run(3);
    w.seat[1].closed = true;
    invade(w, 2, {1, 2});
    constexpr uint32_t kA = 0x3C2A2400, kB = 0x3C2B2400, kC = 0x1F030000, kD = 0x3C2C2400;
    w.blocks[kA] = {2, {2}};        // the invader walks there alone
    w.blocks[kB] = {2, {0, 1, 2}};  // ... and has owned this one since before the others came
    w.blocks[kC] = {1, {1, 2}};     // a guest's
    w.blocks[kD] = {0, {0, 2}};     // the host's
    const auto owns = [&](int a, int b, int c, int d) {
        return w.blocks[kA].owner == a && w.blocks[kB].owner == b && w.blocks[kC].owner == c && w.blocks[kD].owner == d;
    };
    w.run(4);
    w.check(owns(2, 2, 1, 0), "nobody gets a block before they can know how it stands");
    w.run(3);
    w.check(owns(2, 0, 1, 0), "the first in the list has it now, and nothing else has changed");
    w.blocks[kA].has.push_back(1);
    w.run(3);
    w.blocks[kA].has.pop_back();  // they have only passed by
    w.run(5);
    w.blocks[kA].has.push_back(1);
    w.run(4);
    w.check(owns(2, 0, 1, 0), "the time counts from their coming back");
    w.travel(1, 7);  // a load of theirs
    w.run(1.5);
    w.check(w.view(1).loading && owns(2, 0, 1, 0), "and not while they load");
    w.run(30);
    w.check(owns(1, 0, 1, 0), "it is theirs after that");
    w.blocks[kB] = {2, {2, 1}};  // the host has gone, and the game has picked the invader
    w.run(8);
    w.check(owns(1, 1, 1, 0), "a block that the game gives to an invader goes on to a co-op player");
}

// InvasionDiscoveryBonus: whose item discovery is higher, and that everybody reads what they have.
void discovery_bonus() {
    Sim w("invasion: +50 item discovery while the world is open to invaders", 4);
    const auto has = [&](int i, int points) { return w.until(5, [&] { return w.seat[i].api->discovery() == points; }); };
    w.check(w.seat[0].api->discovery() == 0, "nothing without a session");
    w.seat[2].old_info = true;
    open_to_invaders(w, {1, 2});
    w.check(has(0, 50) && has(1, 50) && has(2, 50), "the host and every guest have it");
    w.check(w.said(0, L"Invaders may come too: +50 item discovery for you and your party"), "the host reads it");
    invade(w, 3, {1, 2, 3});
    w.check(w.seat[3].api->discovery() == 0 && has(1, 50), "an invader has none, and takes it from nobody");
    w.seat[3].api->leave();
    w.check(home_from_invasion(w, 3), "home");
    for (Seat& s : w.seat) s.shown.clear();
    w.seat[0].api->open_to(true, false);
    w.check(has(0, 0) && has(1, 0) && has(2, 0), "the host turns the bonus off: nobody has it any more");
    w.check(w.said(0, L"Invaders may come too") && !w.said(0, L"+50"), "the host reads that it is open");
    w.check(w.until(5, [&] { return w.said(1, L"This world is open to invaders"); }) && !w.said(1, L"+50"), "and the guest");
    w.seat[0].api->open_to(false, true);
    w.check(w.until(5, [&] { return w.said(1, L"This world is closed to invaders: no item discovery bonus here"); }) &&
            w.said(0, L"Allow them for +50"), "closed to invaders: both read why there is none");
    w.check(w.seat[0].api->discovery() == 0 && w.seat[1].api->discovery() == 0 && w.seat[2].api->discovery() == 0, "and there is none");
    w.seat[0].api->open_to(true, true);
    w.check(has(0, 50) && has(1, 50), "open again, and back it is");
    w.run(10);
    w.check(std::count_if(w.seat[1].shown.begin(), w.seat[1].shown.end(), [](const std::wstring& s) { return s.find(L"This world is") != std::wstring::npos; }) == 3,
            "each change is read once");
    w.seat[1].api->leave();
    w.check(w.until(60, [&] { return w.idle_at_home(1); }) && w.seat[1].api->discovery() == 0, "a guest who goes home leaves it behind");
    w.seat[0].api->leave();
    w.check(w.until(30, [&] { return w.idle_at_home(0); }) && w.seat[0].api->discovery() == 0, "and so does the host who closes");
    // A host whose version knows no bonus.
    w.seat[0].old_info = true;
    w.seat[1].shown.clear();
    open_to_invaders(w, {1});
    w.run(5);
    w.check(w.seat[1].api->discovery() == 0 && w.said(1, L"This world is open to invaders") && !w.said(1, L"+50"), "with an older host there is none, and none is told");
}

void join_lines() {
    Sim w("the way in: what is read", 5);
    const auto times = [&](int i, const wchar_t* line) {
        return std::count_if(w.seat[i].shown.begin(), w.seat[i].shown.end(), [&](const std::wstring& s) { return s.find(line) != std::wstring::npos; });
    };
    const wchar_t *const search = L"Looking for a world to join", *const in = L"Joining another world as a guest";
    w.seat[1].api->join();
    w.check(times(1, search) == 1, "a search is called a search");
    w.check(w.until(30, [&] { return w.idle_at_home(1); }) && times(1, in) == 0, "there is no world: nobody reads that they join one");
    w.seat[1].shown.clear();
    w.seat[0].api->host();
    w.until(30, [&] { return w.seat[0].api->in_session(); });
    w.gather(0, {1, 2});
    w.check(times(1, search) == 1 && times(1, in) == 1, "let in: both lines, once each");
    // An invader's.
    w.seat[4].api->invade();
    w.check(times(4, L"Looking for a world to invade") == 1 && times(4, L"Invading another world") == 0, "an invader's search");
}

// Steam's first word between two players takes 3.7 s. It is waited for once, not with the host and then with the guests; and it begins
// with the Lantern's motion.
void met_before_the_join() {
    enum How { kAsNow, kWithoutAhead, kOldHost };
    double took[3] = {};
    for (const How how : {kAsNow, kWithoutAhead, kOldHost}) {
        Sim w("the way in with Steam's slow first word, " + std::to_string(how), 5);
        w.first_word = 3.7;
        w.gather(0, {1, 2});
        w.seat[0].old_words = how == kOldHost;
        const int words = w.words;
        const double press = w.t;
        w.seat[3].shown.clear();  // (what is open to everyone, on entering the game)
        if (how != kWithoutAhead) w.seat[3].api->look_ahead();
        w.run(1.2);
        w.check(w.seat[3].shown.empty() && !w.seat[3].api->active(), "nothing is seen before the item acts");
        w.seat[3].api->join();
        w.check(w.until(40, [&] { return w.seat[3].load; }), "the load begins");
        took[how] = w.t - press;
        w.check(w.until(40, [&] { return w.together(0, {1, 2, 3}); }), "everybody together");
        w.check(w.words - words == (how == kOldHost ? 1 : 2), "one word of the joiner's, one of the host's");
        // The same again: all links are up.
        w.seat[3].api->leave();
        w.until(40, [&] { return w.idle_at_home(3); });
        w.seat[3].api->join();
        w.check(w.until(40, [&] { return w.together(0, {1, 2, 3}); }), "and once more");
    }
    std::printf("      from the item's motion to the load: %.1f s; without the look ahead %.1f s; with an older host %.1f s\n", took[kAsNow],
                took[kWithoutAhead], took[kOldHost]);
    g_checks += 2;
    if (took[kAsNow] > 7.5 || took[kWithoutAhead] > took[kAsNow] + 1.4 || took[kOldHost] < took[kAsNow] + 2.5) {
        ++g_failed;
        std::printf("FAILED: the way in is waited for once\n");
    }
    Sim w("looked ahead for nothing", 5);
    w.run(6);
    w.seat[1].shown.clear();
    w.seat[1].api->look_ahead();
    w.run(8);
    w.check(w.seat[1].shown.empty() && w.idle_at_home(1), "no world: nothing is said");
    w.gather(0, {2});
    w.seat[1].api->look_ahead();
    w.run(2);
    w.check(w.lobbies.begin()->second.members.size() == 2, "in the lobby ahead");
    w.run(6);
    w.check(w.lobbies.begin()->second.members.size() == 1 && w.seat[1].shown.empty() && w.idle_at_home(1), "the use was broken off: out of the lobby again");
    w.run(35);
    w.check(!w.seat[1].open.count(0) && !w.seat[1].open.count(2) && !w.seat[2].open.count(1), "... and no link stays open");
    w.seat[1].api->look_ahead();
    w.seat[1].api->join();  // at once: the search is still on its way
    w.check(w.until(40, [&] { return w.together(0, {1, 2}); }), "used while the search is on its way");
    // Who does not prove the password is told nobody.
    w.seat[4].api->configure("secret", 6, false, 0);
    coop::protocol::MeetMsg m{};
    m.h = {coop::protocol::kMagic, coop::protocol::kMeet};
    m.what = coop::protocol::kMeetIn;
    m.who = id_of(4);
    w.lobbies.begin()->second.members.push_back(4);
    const int words = w.words;
    w.say_in_lobby(4, w.lobbies.begin()->first, &m, static_cast<uint32_t>(coop::protocol::meet_size(0)));
    w.run(2);
    w.check(w.words == words + 1 && !w.seat[2].open.count(4) && !w.seat[0].open.count(4), "a word without the password: no answer");
}

void rewards_off() {
    Sim w("invasion: InvasionRewards off, and who comes when it is decided", 4);
    for (int i = 0; i < 4; ++i) w.seat[i].api->invasions(true, 20, 1, 300, false);
    w.seat[0].api->host();
    w.until(30, [&] { return w.seat[0].api->in_session(); });
    invade(w, 1, {1});
    w.kill(0);
    w.check(w.until(3, [&] { return outcome(w, 1) == Outcome::Won; }), "won");
    w.seat[2].api->invade();
    w.check(home_from_invasion(w, 1), "home");
    w.check(home_from_invasion(w, 2, 60) && w.seat[2].begins == 0, "nobody comes in after the outcome");
    w.run(15);
    w.check(w.seat[1].arcs == 0 && w.seat[0].arcs == 0, "nothing is paid");
}

// Everything at random; then the links heal, everybody goes home, and one more clean session must work.
void soak(unsigned seed) {
    std::mt19937 r(seed);
    // One run in eight with more than the game's six; the last of them has a game that was started with six.
    const bool wide = seed % 8 == 7;
    const int players = wide ? 7 + static_cast<int>(r() % 6) : 2 + static_cast<int>(r() % 4);
    Sim w("soak " + std::to_string(seed) + " (" + std::to_string(players) + " players)", players);
    const auto chance = [&](unsigned n) { return r() % n == 0; };
    if (wide) w.rooms(0, players - 2, 64);
    const int small = wide ? players - 1 : -1;
    // Half of the runs with Steam friends, half of those in worlds for friends alone.
    const bool friends = seed % 2 == 0, only = seed % 4 == 0;
    if (friends) {
        for (int i = 0; i < players; ++i) {
            for (int k = 0; k < i; ++k) w.befriend(i, k);
        }
    }
    const auto set_up = [&](int i) {
        if (friends && w.running(i)) w.seat[i].api->friends("secret", w.seat[i].room, 0, true, true, only);
    };
    const bool invaders = seed % 3 != 0;  // two of three runs
    const auto as_invader = [&](int i) {
        if (!invaders || !w.running(i)) return;
        w.seat[i].api->invasions(true, 20, 1, 15, true);
    };
    const auto come = [&](int i, int host) {
        if (friends && (only || chance(2)) && host != i) {
            w.seat[i].api->join_friend(id_of(host));
        } else {
            if (chance(2)) w.seat[i].api->look_ahead();
            if (!chance(9)) w.seat[i].api->join();  // (now and then the use is broken off)
        }
    };
    if (seed % 4 == 1) w.first_word = 3.7;
    for (int i = 0; i < players; ++i) {
        set_up(i);
        as_invader(i);
    }
    for (int turn = 0; turn < 400; ++turn) {
        w.run(0.05 * (1 + r() % 100));
        // (Each one's turn comes seldom among so many: a fight would last for ever, and so would the wait for its end.)
        for (int k = 0; wide && k < players; ++k) w.seat[k].boss = w.seat[k].boss && !chance(12);
        const int i = static_cast<int>(r() % players);
        Seat& s = w.seat[i];
        if (!w.running(i)) {
            w.restart(i);
            set_up(i);
            as_invader(i);
            continue;
        }
        if (invaders && chance(2)) {
            const auto anywhere = [&](Seat& p) {
                p.pos[0] = chance(2) ? 0.0f : chance(2) ? 200.0f : 3000.0f;
                p.cave = chance(3) ? 1 + static_cast<int>(r() % 2) : 0;
            };
            switch (r() % 12) {
                case 10:
                    s.spots = static_cast<int>(r() % 3);
                    s.spot_off = chance(2) ? 40.0f : chance(2) ? 140.0f : 400.0f;
                    break;
                case 0:
                case 1:
                case 2:
                case 3: s.api->invade(); break;
                case 4: w.kill(i); break;
                case 5: {  // the invaders, or the co-op players, one after the other
                    const bool those = chance(2);
                    for (int k = 0; k < players; ++k) {
                        if (w.running(k) && w.seat[k].api->in_session() && w.seat[k].api->invader() == those) w.kill(k);
                        w.run(0.05 * (r() % 40));
                    }
                    break;
                }
                case 6: s.boss = !s.boss && chance(2); break;
                case 7: s.closed = !s.closed && chance(2); break;
                case 8: anywhere(s); break;
                case 9: s.api->rest_begins(); s.deaths_wait = !chance(4); break;
                case 11: s.api->memory_used(); break;
            }
        }
        if (!w.running(i)) continue;
        switch (r() % 14) {
            case 0: s.api->host(); break;
            case 1:
            case 2:
            case 3:
            case 4: come(i, static_cast<int>(r() % players)); break;
            case 5: if (chance(2)) s.api->leave(); break;
            case 6:
            case 7: w.load(i, chance(3) ? 0 : 100 + r() % 5); break;
            case 8: if (s.state == kHost || s.state == kGuest) w.load(i, 0, chance(2) ? TripEnd::NotLoaded : chance(2) ? TripEnd::Lost : TripEnd::GaveUp); break;
            case 9: if (chance(3)) w.quit_to_title(i); break;
            case 10: {
                const int k = static_cast<int>(r() % players);
                if (k != i) w.set_cut(i, k, !w.is_cut(i, k));
                break;
            }
            case 11: s.fail_join = static_cast<int>(r() % 3); s.fail_create = static_cast<int>(r() % 3); break;
            case 12: if (chance(3)) w.crash(i); break;
            case 13: s.ready = chance(4) ? !s.ready : true; s.may_leave = !chance(4); s.hangs = chance(6); s.stays = chance(4); s.deaf_asks = chance(3) ? 2 : 0; break;
        }
        if (!w.running(i) || s.quit) continue;
        const bool stuck = s.load && !s.trip && s.load_until > w.t + 100;  // (only this test's games get out of it)
        if ((s.world < 0 && !s.load) || stuck) w.enter(i);
    }
    while (!w.cut.empty()) w.set_cut(w.cut.begin()->first, w.cut.begin()->second, false);
    for (int i = 0; i < players; ++i) {
        if (!w.running(i)) {
            w.restart(i);
            set_up(i);
            as_invader(i);
        }
        w.seat[i].boss = w.seat[i].closed = false;
        w.seat[i].fail_join = w.seat[i].fail_create = 0;
        w.seat[i].ready = w.seat[i].may_leave = true;
        w.seat[i].hangs = false;
    }
    w.run(200);
    for (int i = 0; i < players; ++i) {
        w.seat[i].api->leave();
        if (w.seat[i].world < 0 || (w.seat[i].load && w.seat[i].load_until > w.t + 100)) w.enter(i);
    }
    const auto all_home = [&] {
        for (int i = 0; i < players; ++i) {
            if (!w.idle_at_home(i)) return false;
        }
        return true;
    };
    bool home = w.until(200, all_home);
    if (!home) {  // (a host may not leave in the first three minutes of an invasion: then it asks once more, as a player does)
        for (int i = 0; i < players; ++i) w.seat[i].api->leave();
        home = w.until(420, all_home);
    }
    // A group's leader who comes home opens their world again: closed once more.
    for (int more = 0; home && more < 5; ++more) {
        w.run(3);
        if (all_home()) break;
        for (int i = 0; i < players; ++i) w.seat[i].api->leave();
        home = w.until(200, all_home);
    }
    w.check(home, "everybody is home at the end");
    w.check(w.lobbies.empty(), "no lobby is left");
    if (!home) return;
    std::vector<int> guests;
    for (int i = 1; i < players; ++i) {
        if (i != small) guests.push_back(i);
    }
    if (!only) return w.gather(0, guests);
    w.seat[0].api->host();
    w.check(w.until(30, [&] { return w.seat[0].api->in_session(); }), "the host's session comes up");
    for (int g : guests) w.seat[g].api->join_friend(id_of(0));
    w.check(w.until(120, [&] { return w.together(0, guests); }), "everybody comes together");
}

// Everything, in parts side by side: the scenes, and the soak's seeds in five equal shares. Each part is a run of this
// program with its own arguments, so a part that fails can be run alone. Exit code 1 if one failed or did not come to its end.
int in_parts(const char* self) {
    constexpr unsigned kShares = 5, kEach = 40;
    std::vector<std::pair<std::string, FILE*>> parts;
    const auto add = [&](const std::string& what) {
        const std::string line = "\"\"" + std::string(self) + "\" " + what + " 2>&1\"";
        parts.push_back({what, _popen(line.c_str(), "r")});
    };
    add("scenes");
    add("freesoak " + std::to_string(3 * kEach / 2) + " 1");
    for (unsigned i = 0; i < kShares; ++i) add("soak " + std::to_string(kEach) + " " + std::to_string(1 + i * kEach));
    int checks = 0, failed = 0, bad = 0;
    for (auto& p : parts) {
        std::printf("---- %s\n", p.first.c_str());
        bool ended = false;
        char text[4096];
        while (p.second && std::fgets(text, sizeof(text), p.second)) {
            int c = 0, f = 0;
            if (sscanf_s(text, "%d checks, %d failed", &c, &f) == 2) {
                ended = true;
                checks += c;
                failed += f;
            }
            std::fputs(text, stdout);
        }
        const int code = p.second ? _pclose(p.second) : -1;
        if (code == 0 && ended) continue;
        ++bad;
        std::printf("FAILED  the part '%s' (exit code %d%s)\n", p.first.c_str(), code, ended ? "" : ", it did not come to its end");
    }
    std::printf("%d parts, %d of them failed\n%d checks, %d failed\n", static_cast<int>(parts.size()), bad, checks, failed);
    return bad ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 1) return in_parts(argv[0]);
    std::string only;
    unsigned seeds = 0, first = 1;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-v") {
            g_verbose = true;
        } else if (only == "soak" || only == "freesoak") {
            (seeds ? first : seeds) = static_cast<unsigned>(std::atoi(argv[i]));
        } else {
            only = a;
        }
    }
    const std::pair<const char*, void (*)()> scenes[] = {
        {"lobbysays", lobby_refuses}, {"two", two_players},      {"net", network_updates},   {"close", host_closes},      {"journey", host_journey_ends}, {"refuse", refusals},     {"six", six_at_once}, {"twelve", twelve_players}, {"small", small_among_wide}, {"sixtyfour", sixty_four},
        {"trips", trips}, {"tripwords", words_about_travels}, {"bosswait", host_fights_a_boss}, {"regions", regions_told}, {"hostload", host_load_in_a_join}, {"restless", restless_host}, {"ownload", own_load_in_a_join}, {"owndeath", own_death_in_a_join}, {"fail", failing_joins}, {"ready", parts_not_ready},
        {"signin", sign_in},       {"lobby", lobbies_and_sessions},  {"crash", crashes},   {"links", broken_links},
        {"channel", dead_channel}, {"hangs", hangs},
        {"friends", friends_come}, {"strangers", strangers_knock}, {"invited", friends_invited}, {"friendsofguests", friends_of_guests}, {"friendsonly", friends_only}, {"friendsinvaded", friends_only_invaded},
        {"title", title_and_back}, {"quit", guest_quits}, {"grey", quit_is_grey}, {"out", ways_out}, {"stays", game_stays}, {"sessionstays", session_stays}, {"again", back_at_once}, {"many", many_out}, {"crashin", crash_on_the_way_in}, {"loads", bad_loads},         {"garbage", garbage},
        {"win", invade_and_win},   {"repelled", invade_and_lose},    {"norefuge", invaders_refused}, {"search", invaders_search},
        {"places", places_for_invaders}, {"another", hunt_another},  {"nobody", hunt_nobody_else},  {"rest", rest_ends_invasion},
        {"memory", memory_ends_invasion},
        {"boss", boss_ends_invasion}, {"carried", carried_away},     {"lostinvader", invasion_lost_links},
        {"free", free_first}, {"freewords", free_words}, {"freerefused", free_refused}, {"freehost", free_next_host}, {"freetwo", free_two_worlds}, {"freefull", free_full},
        {"worldsasked", worlds_asked}, {"freecancel", free_cancelled}, {"freetitle", free_title_late}, {"freeapart", free_apart}, {"freeinvaders", free_invaders}, {"freeduels", free_duels},
        {"freedebts", free_keeps_debts}, {"freeblocked", free_blocked},
        {"openlines", open_lines}, {"entering", worlds_on_entering}, {"elsewhere", worlds_elsewhere}, {"lantern", lantern_goes_round}, {"asideonly", asides_give_way},
        {"meet", met_before_the_join}, {"near", who_is_near}, {"hunted", whoever_is_hunted}, {"tome", pages_and_taunt}, {"group", group_invades}, {"grouprefused", group_refused}, {"groupwaits", group_waits}, {"groupalone", group_alone}, {"signalone", sign_alone}, {"rewards", rewards_off}, {"joinlines", join_lines}, {"discovery", discovery_bonus}, {"blocks", blocks_of_an_invader}};
    bool known = only.empty() || only == "scenes" || only == "soak" || only == "freesoak";
    for (const auto& s : scenes) {
        if (!only.empty() && only != "scenes" && only != s.first) continue;
        known = true;
        s.second();
    }
    if (!known) {
        std::printf("no scene of that name: %s\n", only.c_str());
        return 2;
    }
    if (only == "freesoak") {
        const int before = g_failed;
        if (!seeds) seeds = 60;
        for (unsigned n = first; n < first + seeds; ++n) free_soak(n);
        std::printf("%s  soak of free play, %u seeds\n", g_failed == before ? "ok    " : "FAILED", seeds);
    }
    if (only.empty() || only == "soak") {
        const int before = g_failed;
        if (!seeds) seeds = 200;
        for (unsigned s = first; s < first + seeds; ++s) soak(s);
        std::printf("%s  soak, %u seeds\n", g_failed == before ? "ok    " : "FAILED", seeds);
    }
    std::printf("%d visits, %d loads in a session, %d joins that failed, %d leaves, %d crashes, %d messages of the part\n",
                g_seen.visits, g_seen.trips, g_seen.failed_joins, g_seen.homes, g_seen.crashes, g_seen.messages);
    std::printf("%d invasions decided: %d won, %d repelled; %d deaths, %d invaders sent to another place\n", g_seen.invasions,
                g_seen.won, g_seen.repelled, g_seen.deaths, g_seen.moves);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
