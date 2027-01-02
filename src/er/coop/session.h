// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the co-op session. Finding and joining players with the same password, hosting, who is here, and leaving.
// Runs on the game's main thread, from the co-op's tick. The names are those of the other editions where the meaning is
// the same, so that what is ported from them finds them.
//
// The shape: the host opens a lobby of ours that a search by the password finds, and has the game make a session of its
// own (game.h). A joiner enters the lobby, says hello until the host's welcome comes, and with the welcome's invitation
// has the game join the host's session as a friend; the game then loads the host's world. In it every player loads alone
// and the session stays (a "trip", game.h): there is no travel of the whole party in this edition.
//
// A Steam friend (friends.h) knocks at the host directly, without a lobby and without the password. The host lets in who
// is on its own Steam friends list, by the sender that Steam names; whoever else knocks so gets no answer at all, so that
// nobody learns of a world by knocking. A world that only friends can join has a lobby for invaders' searches alone: the
// password in it is a secret that no player has (coop.cpp). With AllowInvaders off it has none.
//
// An invader (invasion.h) looks for a world of any password whose host takes invaders, and knocks through its lobby like a
// joiner; the way in is the same, the game is only told another kind. It is never a guest: guest() and together() are
// false in its game, and the parts of the session know nothing of it unless they ask to (sessionpart.h).
//
// Free play (docs/FREE-PLAY.md; the rules: freeplan.h, the hold on the game: freeplay.h) is a world of that same kind, found by a
// word of its own instead of a password. What is new is the player: from the moment a free play world takes them (or they open
// one) until the title screen they are "in free play", in a world or at home between two, and nothing of it is saved.
//
// NOT PORTED yet: group invasions, covenants.

#include "invasion.h"
#include "roomlogic.h"
#include "sessionpart.h"
#include "tome.h"
#include "worldwords.h"

#include <cstdint>
#include <string>
#include <vector>

namespace coop::session {

constexpr int kMaxSessionPlayers = players::kMaxPlayers;  // (the game's own: players::kGamePlayers)

// Filled by coop.cpp from the INI.
struct Config {
    std::string password;  // empty: a world for everyone who has set none either
    bool allow_invaders = true;
    // The friends list is on (ShowFriends): Steam friends may knock without the password, and invite us. Off: a knock that
    // comes past our lobby is not answered, whoever sends it, and the next two do nothing.
    bool friends_list = false;
    bool friends_join = true;   // as host: friends come in without the password (off: those we invite, and no others)
    bool friends_only = false;  // as host: friends alone can join, no password opens it; `password`: a secret
    bool invasion_rewards = true;
    bool invasion_bonus = true;  // InvasionDiscoveryBonus, as host: item_discovery()
    int invasion_cooldown_s = 420;
    int invader_level_gap = 20;
    int extra_invaders = 1;
    int max_players = players::kGamePlayers;  // MaxPlayers, 2 to 64
    int room = players::kGamePlayers;         // what this run of the game has room for (players.h); a session of ours holds no more
    int net_rate = 60;    // NetworkTickRate, 15 to 60: as host, for the whole session (net_rate())
    bool free_play = false;    // FreePlay: with no password, the way into a world leads to the free play world
    std::string free_realm;    // FreePlayRealm (diagnostics): its worlds and its invasions meet no others
    bool test_machine = false;  // RemoteControl is on (diagnostics): no free play without a realm of its own
    int test_protocol = 0;     // hidden test keys: speak another protocol, be another version
    std::string test_version;
};

struct PeerInfo {
    uint64_t id = 0;
    std::string name;         // their Steam name, for the screen only (never the log); a label until char_name is told
    std::wstring char_name;
    int soul_level = 0;
    bool invader = false;
    bool arrived = false;     // stands in this world (before: on the way in)
    bool loading = false;     // a load of theirs runs, or they have no character (the title)
    bool down = false;        // dead, until the load that ends it
    bool boss_fight = false;  // ... or a fight that began at a sign (signfight.h)
    bool fights = false;      // in a fight that a map's start would forget (worldflags.h, in_a_fight)
    bool elsewhere = false;   // in the world of one of the story's people (game.h, persons_world)
    bool hand = false;        // free play: their hand is up for a duel (tome.h)
    bool travels = false;     // while they load: they come without a motion, and we show a light there (arrivals.h)
    bool trip = false;        // a load of theirs runs, by their own word. `loading` alone is also no place for a moment, or the title
    int map = -1;             // the block they stand in, -1 while they load
    float pos[3] = {};        // ... and where in it
    uint32_t region = 0;      // the play region they stand in, or stood in last before a load (game.h, own_region)
    uint32_t last_grace = 0;  // the grace they rested at or travelled to last (its entity), 0 none
    int ping_ms = -1;         // their round trip to the host, as they say
    int rtt_ms = -1;          // ours to them
    double last_seen = 0;     // game::now() of their last message
    std::string mod;          // their Prepare to Co-op version (a guest knows its host's only)
};

void configure(const Config& cfg);
// The settings page changed something (any thread): taken over on the next tick without a session, else when it ends.
void reconfigure(const Config& cfg);
void tick();
void game_closing();     // the others are told
void log_state();        // for the test commands (sessioncmd.h)
std::string game_tag();  // (not used in this edition)

// The player's requests. Each does nothing, and says why in the log, when it does not apply.
void host();
void join();
// The item that joins is in the player's hand, and acts in a moment: the search, the lobby and Steam's first contact begin now.
// Nothing of it is seen, and it is taken back when no join() follows.
void look_ahead();
void leave();   // a guest goes home; a host closes its world
void leave_for_journey();  // the same, and a host's guests read that this world's journey has ended (endings.cpp)
void invade();  // looks for a world to invade; an invader: another player to hunt (three times)

// ---------------------------------------------------------------- Steam friends (friends.h)
// What a friend may be told of our world.
struct FriendWorld {
    bool hosting = false;  // our world is up, and somebody can come in
    bool open = false;     // ... friends without the password
    bool guest = false;    // we are in another player's world, or on the way there
    bool door = false;     // ... whose host lets the friends of its guests in
    bool free = false;     // we are in free play: nobody comes in or is invited by friendship
    int players = 1, limit = 0;  // in our world, us included, and the most (as host)
    uint32_t grace = 0;    // our last grace, 0 none
};
FriendWorld friend_world();
const char* begin_refusal();     // why no world can be opened or joined now (for the log), null: it can
// Knocks at this friend's world; `through`: at that of the host they are with. False: refused, with a line for the player where they
// can help it.
bool join_friend(uint64_t id, bool through = false);
bool invite_friend(uint64_t id);  // tells this friend's game; from here on they come in while our world is open
void on_invited(void (*fn)(uint64_t from, uint32_t protocol, const std::string& mod));  // a friend invites us
// A line in the game's message box, in the player's language. `name`: its {} is a person's Steam name; `logged` stands there
// in the log (their short number: steam.h, never the name).
void tell(const std::wstring& english, const std::wstring& name = {}, const std::string& logged = {});
extern const wchar_t* const kMsgInvitesYou;  // friends.cpp's, and as important as an invader's arrival: how often it comes is said here
// The friends' part of what is said on entering the game and after a join that found no world (openworlds.h).
struct FriendLines {
    bool (*looked)() = nullptr;     // the friends have all been looked at once
    bool (*entering)() = nullptr;   // a friend is playing, and the player has read or reads it now: no line on the open worlds
    void (*elsewhere)() = nullptr;  // whose world we could join
};
void set_friend_lines(const FriendLines& lines);
void tell_elsewhere();  // no world was found: what is open under the other choices of "Who can join"

bool active();      // any role, also while searching and joining; and in free play between two worlds
bool in_session();  // we host, or stand in the host's world
bool with_others();  // in_session, and not alone in a world of our own that is open
bool hosting();
// Our world as our lobby tells it to everybody, for the activity page (src/shared/activityweb.h): "key=value" lines. Players,
// their roles and levels, invasions, whether it takes invaders and has a password; no name, no Steam id. False: no world of
// ours is open to others (or only to Steam friends, without a lobby).
bool world_words(std::string* out);
bool guest();    // a co-op guest, never an invader
bool invader();  // from the search on
bool coop_guest_in_world();
// Whose world we stand in (as a guest or an invader): our own id at home.
uint64_t world_owner();
// Everyone else in the session, also those on the way in.
const std::vector<PeerInfo>& peers();
// Out of the session, while the two games still say goodbye: nothing of theirs is to change anything here. Any thread.
bool on_the_way_out(uint64_t id);
bool player_loading(uint64_t id);
bool anyone_loading();

// ---------------------------------------------------------------- invasions (invasion.h)
// How the invasion of the world we are in stands, or how the last one went. The same in every game of the session.
const invasion::View& invasion();
bool no_travel();  // a co-op player in the fight with an invader does not travel ...
bool no_rest();    // ... nor rest, before three minutes have passed
// Our own death waits: we have fallen in that fight, as invader or as co-op player, and one of our side still stands in it.
bool fallen_waits();
void rest_begins();  // a co-op player's rest puts the world back now. After three minutes the host sends the invaders home, and all read it
void memory_used();  // our Memory of Grace takes us to our last grace (graceitem.cpp): every invader goes home, at any time
void set_boss_fight(bool on);  // we fight a boss (team.cpp says so, each frame)
bool boss_fight();
// Host: the Taunter's Tongue asks for invaders, until it is used again or the world closes: found more often, and no cooldown.
bool can_taunt();
void taunt();
bool taunting();
// The Ominous Tome (tome.h): what holds between the co-op players of the world we stand in; peace without a session and for an
// invader. A use turns the page as its host, and in free play raises or lowers our hand.
tome::Law law();
bool can_use_tome();
void use_tome();
bool can_group_invade();       // host: the Baleful Eye Orb leads our party into another world
const char* hunt_refusal();    // invader: why no other player can be hunted now (for the log), null: it can

// ---------------------------------------------------------------- travel to the others (E40)
// After a player's travel by the map or a grace the others may follow for 20 seconds; and at any time everyone may travel
// to any player's last grace. Both are the game's own travel to that grace. Whether the player is in combat is not asked
// here: whoever offers it asks the game, as the game's own map does.
struct TravelOffer {
    uint64_t who = 0;
    uint32_t grace = 0;
    double seconds_left = 0;
};
bool travel_offer(TravelOffer* out);  // the latest one that still stands
const char* travel_refusal();         // why no travel can begin now (for the log), null: it can
bool travel_to(uint32_t grace);       // false: refused
void comes_to_us(uint64_t id);        // the Death Knell brings that player to ours, who reads it. Main thread.
// That player has gone into a fight in a world of its own without us (Ensha's in the Roundtable Hold, one at a sign), or is
// back: nobody here can see them meanwhile, and we read why. Main thread.
void fights_elsewhere(uint64_t id, bool there);
// Gives a grace's name in the game's language for the line "X travels to PLACE" (empty: not known). Main thread.
void set_grace_name(std::wstring (*name)(uint32_t grace));
// Whether our player is in such a fight (PeerInfo::fights), asked each frame. Main thread.
void set_in_fight(bool (*fn)());
// As the host: the highest place that a player has in our world, by the game's records or our own counts (roomlogic.h).
void set_last_place(int (*fn)());
// The same for PeerInfo::travels: asked while our own load runs.
void set_travels(bool (*fn)());

// How often a second the games of the session tell where everybody is: the host's NetworkTickRate. 0, the game's own rate,
// without another player and as long as one of us cannot take more: their version does not know it, or its receiving side
// is not in (theirs or ours). Main thread.
int net_rate();
void set_net_ready(bool ready);  // our receiving side is in (netrate::install), false until this is called

// What this player's item discovery gains by the session, in the game's points: 50 for the host and the co-op guests of a world
// that is open to invaders (InvasionDiscoveryBonus, the host's), 300 in free play, 0 for an invader and without a session. The
// other editions' figures. Main thread.
constexpr int kDiscoveryOpen = 50, kDiscoveryFree = 300;
int item_discovery();

// ---------------------------------------------------------------- free play
// The player asks for a world, to open or to join, and FreePlay is on with no password (or they are in free play): the
// request is answered here, and no ordinary world may be opened or joined for it, because the player believes that nothing is
// saved. False: it is not free play's.
bool free_entry();
bool free_play_on();  // that is so: FreePlay on, no password, not for friends alone; or in free play
// What the Hearth Bell asks, yes or no, before it opens a world to everyone; `lantern`: the Pilgrim's Lantern, which asks when it
// would open the free play world. The game's main thread. While it could be asked, the open worlds are counted now and then.
worldwords::Question question(bool lantern);
bool free_in();       // in free play: from the first world that takes us, or that we open, until the title screen
bool free_world();    // the session we are in, or on the way into, is a free play world's
// The fixed rules that are not the session's (the enemies' strength, spirit ashes): true when free play begins, false when it
// is over and the player's own settings hold again. Main thread.
void set_free_rules(void (*fn)(bool on));

// Not ported yet: they do nothing and say that all is well.
void show_block_tick();
bool install_invader_bars();
bool install_save_world();

}  // namespace coop::session
