// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: Prepare to Co-op's wire format, the messages on our Steam channel (steam::kChannel) and the values in our
// lobbies. This edition's own: it plays with no other, and its lobby keys start with "ptcer", so that no search of
// another edition finds them.
//
// Rules for everything here: fixed-width fields only (no pointer, size_t, long or bool), packed to 1, little-endian, a
// size check for each message. Once released, a new field goes behind the last one, and a receiver takes a message that is
// longer than it knows. A message that changes its meaning needs a new kProtocol.

#include <cstddef>
#include <cstdint>

namespace coop::protocol {

static_assert(sizeof(wchar_t) == 2, "names are UTF-16 on the wire");

constexpr uint32_t kMagic = 0x31435350;  // "PSC1"
constexpr uint32_t kProtocol = 19;       // players of the same number play together
constexpr uint8_t kGameER = 3;           // (0, 1, 2: the other editions')

// Our lobby's data. All of it can be read by anyone who finds the lobby.
constexpr const char* kLobbyKeyWorld = "ptcer";         // "1": a world to join; "0": its host is at the title
constexpr const char* kLobbyKeyPassword = "ptcer_key";  // the password's hash
constexpr const char* kLobbyKeyProtocol = "ptcer_proto";
constexpr const char* kLobbyKeyMod = "ptcer_mod";       // the host's Prepare to Co-op version, for its messages
constexpr const char* kLobbyKeyPlayers = "ptcer_players";      // who is in it, and its room: "3/6" (openworlds.h)
constexpr const char* kLobbyKeyFriendsOnly = "ptcer_friends";  // "1": no password opens it, only the host's friends come in; "0"
// For invaders: they need no password, so all of it is in the lobby.
constexpr const char* kLobbyKeyInvade = "ptcer_invade";       // "1": the world takes invaders (AllowInvaders), "0"
constexpr const char* kLobbyKeyInvadeNow = "ptcer_now";       // "open", "full" or "boss": what a knock would get
constexpr const char* kLobbyKeyInvadeRoom = "ptcer_inv_room";  // how many invaders have a place at this moment (groups)
constexpr const char* kLobbyKeyLevels = "ptcer_levels";       // the levels of the co-op players, "45,52"
constexpr const char* kLobbyKeyGap = "ptcer_gap";             // InvaderLevelGap (src/shared/levelcap.h)
constexpr const char* kLobbyKeyCooldown = "ptcer_cooldown";   // until when nobody comes in, in Steam's time; "0"
constexpr const char* kLobbyKeyFingers = "ptcer_fingers";     // "1": the host asks for invaders
// A free play world only (freeplan.h). No other lobby has them, and a game without free play never asks for them: it does not find
// such a world to join, because kLobbyKeyPassword holds a word there that is no password's.
constexpr const char* kLobbyKeyFree = "ptcer_free";             // "1"
constexpr const char* kLobbyKeyFreeWorld = "ptcer_free_world";  // since when, its number, its host's sign of life, the players, the room
// Steam's room in our lobby: more than the session's, so that knocks that fail cannot fill it.
constexpr int lobby_room(int players) { return players + 10; }

constexpr int kNameLength = 17;     // 16 characters and the 0
constexpr int kVersionLength = 16;
constexpr int kPlayers = 64;        // the most a session can hold (MaxPlayers)
// The lists of players in these messages grew from six to 64 without a new kProtocol: a session of up to six says what it always
// said, and a longer list goes on where the message ended before. A game that knows six is in no session with more.
constexpr int kListed = 6;

enum MsgType : uint8_t {
    kHello = 1,    // a joiner -> the host, again and again until its Welcome: please let me in
    kWelcome = 2,  // the host -> that joiner: come in, wait, or no
    kState = 3,    // the host -> everyone, each second and at a change: who is in the session, and as what
    kInfo = 4,     // everyone -> everyone, each second and at a change: how we are, and our last grace
    kPing = 5,     // everyone -> everyone, each second (unreliable)
    kPong = 6,     // the answer
    kArrived = 7,  // a guest -> the host: I stand in your world
    kTrip = 8,     // everyone -> everyone: a load of mine that keeps the session begins, or is over
    kBye = 9,      // everyone -> everyone: I leave, or: you are out
    kInvite = 10,  // a host -> a Steam friend in no world whose game runs the mod: come to my world
    kDoor = 17,    // the friends of a guest: a joiner -> their friend, that guest -> the host, and the answer back (DoorMsg)
    kGroup = 25,   // a group invasion: between its players (GroupMsg) ...
    kGroupAsk = 26,  // ... and its leader's question to the host of the world it wants to invade
    // Invasions (coop/invasion.h).
    kPlaceAsk = 11,  // the host -> a co-op player: an invader is to appear near you, where?
    kPlace = 12,     // the answer
    kInvasion = 13,  // the host -> everyone, each second of an invasion and at a change: how it stands, and its outcome
    kAgain = 14,     // an invader -> the host: another player, please
    kMove = 15,      // the host -> an invader: go there
    kMemory = 16,    // a guest -> the host: I have used the Memory of Grace; the host -> its guests: it sends the invaders home
    // The parts' own (coop/sessionpart.h; their structs are in their files).
    kFlags = 20,       // guest -> host: a numbered batch of flag changes; host -> all: a change of its world with who
                       // made it, or the receipt
    kWorldFlags = 21,  // host -> one guest: the full copy of the world's lasting flags and of what its people have said
    kGifts = 22,       // everyone -> everyone: my game has given me this, take it too if you have not got it (coop/handout.cpp)
    kBossRunes = 23,   // everyone -> everyone: my game pays so many runes for this boss (coop/drops.cpp)
    kParry = 24,       // everyone -> everyone: I have parried an enemy that another game runs (coop/parries.cpp)
    kTeam = 30,        // deaths, rests, wipes
    kScaling = 31,     // host -> guests: for how many players the enemies are scaled, and the settings
    kKnell = 32,       // one player -> another: may my Death Knell bring me to you, and where to; and the answer (coop/knell.cpp)
    kSignFight = 33,   // the fights that begin at a sign: who comes along, who is in there (coop/signfight.cpp)
    kSign = 34,        // everyone -> everyone: where I have left a summon sign, or that it is taken away (coop/signs.cpp)
    kHelpSign = 35,    // a friend -> the host: call this helper of the story for us; and what the host says (coop/helpsigns.cpp)
    kIntruder = 36,    // a friend -> the host: I am where this invader of the story comes in: call them (coop/intruders.cpp)
    kSummonedFell = 37,  // a friend -> the host: this summoned character of the story has fallen where I am (coop/summoned.cpp)
    kSpirits = 40,     // spirit ashes: the host's setting, and everybody's spirits (coop/spirits.cpp)
    kMount = 41,       // everyone -> everyone: how my Torrent is, at a change and every two seconds (coop/mounts.cpp)
    kTalk = 42,        // everyone -> everyone: one of the people says this line to my player, goes on with it, or has ended (coop/talk.cpp)
    kMind = 43,        // everyone -> everyone: what the AI of an enemy that I run remembers has changed (coop/aimemory.cpp)
    kGraceLit = 44,    // everyone -> everyone: I have lit this grace (coop/gracelit.cpp; an older game passes it over)
    // The beacons on the map are everybody's (coop/waypoints.cpp; an older game passes them over).
    kWaypointAsk = 45,  // a guest -> the host: I have set this one, taken it away, or been there
    kWaypoints = 46,    // the host -> each co-op player: these are all of them now
    kHour = 47,        // a guest -> the host: I have passed time at a grace, until then (coop/passtime.cpp; an older game passes it over)
    kMeet = 48,        // before a join: who comes, and who is there, so that all links open at once (MeetMsg; an older game passes it over)
};

enum WelcomeStatus : uint8_t {
    kCome = 0,          // the rest of the message holds
    // Not at this moment (a load, another player is on the way in): knock again. `value` 1, to an invader: soon; kWaitBoss, to a
    // guest: the host fights a boss, and that may take long
    kWait = 1,
    kFull = 2,
    kPassword = 3,      // the proof is not this world's (to a friend who knocked without one: this world asks for it)
    kProtocolOther = 4,   // another protocol; `mod` says which version
    kRegulationOther = 5,  // another version of the game's data, or a mod that changes it
    kMapsMissing = 6,      // the joiner's world has fewer maps than the host's: no DLC
    kMapsMore = 7,         // ... or more
    kNoRoomForUs = 8,      // our game takes fewer players than are here
    // To an invader.
    kNoInvaders = 9,       // none at all, or not this one, or not where the players are
    kCooldown = 10,        // not again so soon: `value` seconds more
    kBossFight = 11,       // whoever could be hunted fights a boss
    kLevelTooHigh = 12,    // `value` is the highest level that may come
};

constexpr uint16_t kWaitBoss = 2;

enum ByeReason : uint8_t {
    kByeLeaves = 0,  // of my own will
    kByeCloses = 1,  // the host closes its world
    kByeOut = 2,     // the host -> one guest: you are not in the session (any more)
    kByeJourney = 3,  // as kByeCloses: an ending or the next journey begins for the host
    // The host -> an invader: home, and nobody has won.
    kByeBoss = 4,    // a boss fight, and nobody else to hunt
    kByeRest = 5,    // a co-op player has rested
    kByeMemory = 6,  // a co-op player has used the Memory of Grace
};

// HelloMsg.as: what the joiner wants to be. A host that does not know the value gives no answer.
constexpr uint8_t kAsCoop = 0;
constexpr uint8_t kAsInvader = 1;

// What a player is in a session (StateMsg, WelcomeMsg).
constexpr uint8_t kIsGuest = 0, kIsInvader = 1;

#pragma pack(push, 1)
struct Header {
    uint32_t magic;
    uint8_t type;
};
struct Place {
    uint32_t map;
    float pos[3];
    float angle;
};
struct HelloMsg {
    Header h;
    uint32_t protocol;  // stays first in every protocol, so that any version can say what is wrong
    uint8_t game;
    char mod[kVersionLength];
    uint8_t as;              // kAsCoop, kAsInvader
    uint8_t proof[32];       // src/shared/joinproof.h; all 0 from a Steam friend who knocks without the password
    uint32_t regulation;     // the game's data: its version ...
    uint8_t regulation_hash[32];  // ... and its hash
    uint8_t maps_hash[32];   // the world's list of maps, and how many
    uint16_t maps;
    uint8_t max_players;     // what our game holds
    uint8_t attempt;         // another number for each new try, so that the host knows a repeated knock
    uint16_t level;
    wchar_t name[kNameLength];
};
struct WelcomeMsg {
    Header h;
    uint8_t status;
    uint8_t attempt;  // the knock's: an answer to an earlier one can come late (Steam keeps what waits for a link)
    char mod[kVersionLength];
    uint32_t protocol;
    wchar_t name[kNameLength];  // the host's
    // kCome only:
    uint32_t world;         // a number that is new for each world that is opened
    uint8_t invitation[8];  // the game's own session's (its Steam lobby)
    Place at;               // where to appear: where the host stands
    uint8_t max_players;
    uint8_t others;         // who is here already
    uint64_t other[kListed];
    uint8_t other_is[kListed];  // kIsGuest, kIsInvader
    uint8_t invaders;       // the world takes invaders
    // In every answer.
    uint16_t value;         // by the status
    uint8_t as;             // the knock's: as what they are let in
    // Sent only as far as it is used (welcome_size): who else is here, from the seventh on.
    struct More {
        uint64_t id;
        uint8_t is;
    } more[kPlayers - kListed];
};
// What a player of another protocol must still find in it.
constexpr size_t kWelcomeLeast = 5 + 1 + 1 + 16 + 4 + 34;
// In the lobby, through Steam's servers: a joiner's kMeetIn with the proof of its Hello, and the host's kMeetHere with those who
// are in its world. From player to player: the host's kMeetComes to these, and kMeetOpen, which only opens the link.
enum MeetWhat : uint8_t { kMeetIn = 0, kMeetHere = 1, kMeetComes = 2, kMeetOpen = 3 };
struct MeetMsg {
    Header h;
    uint8_t what;
    uint8_t count;
    uint64_t who;       // the joiner
    uint8_t proof[32];  // kMeetIn
    uint64_t id[kPlayers];  // kMeetHere; sent as far as it is used
};
struct StateMsg {
    Header h;
    uint32_t world;
    uint8_t count;
    struct Entry {
        uint64_t id;
        uint8_t arrived;  // 1: stands in the world (0: on the way in)
        uint8_t is;       // kIsGuest, kIsInvader
    } guest[kPlayers];  // sent as far as it is used, and never less than kListed (list_size)
};
// Flags of InfoMsg.
constexpr uint8_t kInfoLoading = 1;  // a load, or no character (the title)
constexpr uint8_t kInfoDown = 2;     // dead, until the load that ends it
constexpr uint8_t kInfoBoss = 4;     // in a boss fight
constexpr uint8_t kInfoClosed = 8;   // where the game lets nobody be invaded
constexpr uint8_t kInfoFights = 16;     // in a fight that a map's start would forget (eventlists.h); a boss's bar is team's
constexpr uint8_t kInfoElsewhere = 32;  // in the world of one of the story's people (signfight.h)
constexpr uint8_t kInfoHand = 128;      // free play: this co-op player's hand is up for a duel (tome.h)
constexpr uint8_t kInfoTravels = 64;    // with kInfoLoading: a load whose end has no motion; the others show a light there (arrivals.h)
struct InfoMsg {
    Header h;
    uint8_t flags;
    uint16_t level;
    wchar_t name[kNameLength];
    Place at;             // map 0xFFFFFFFF: none (a load)
    uint32_t last_grace;  // the grace's entity as in the game's own table, 0 none
    int16_t ping_ms;      // to the host, -1 not known
    uint32_t region;      // the game's play region the player stands in, 0: not known (a load)
    // Not in every version's message: a shorter one ends before it (kInfoLeast).
    uint8_t net_rate;     // NetworkTickRate, the host's holds for all; 0: a version that knows only the game's own rate
    uint8_t world;        // the host's: kWorldTold and what holds in its world; 0: a guest, or a version without it
};
constexpr uint8_t kWorldTold = 1;
constexpr uint8_t kWorldInvaders = 2;  // it takes invaders (AllowInvaders)
constexpr uint8_t kWorldRule = 48;     // the Ominous Tome's page (tome.h, Rule), times 16
constexpr uint8_t kWorldTaunt = 64;    // the host taunts invaders into it
constexpr uint8_t kWorldFriends = 8;   // the friends of whoever is in it come in without its password (FriendsJoin)
constexpr uint8_t kWorldBonus = 4;     // InvasionDiscoveryBonus is on: with kWorldInvaders more item discovery for its co-op players
struct PingMsg {
    Header h;
    uint32_t number;
};
struct InviteMsg {
    Header h;
    uint32_t protocol;
    char mod[kVersionLength];
};
// A Steam friend of a guest's comes into the host's world without its password. The host's game does not know them, and answers no
// stranger's knock. So the joiner asks their friend, that game its host, and the host's yes comes back the same way with the host's
// number: only then does the joiner knock, and the host knows whose word lets them in.
enum DoorWhat : uint8_t { kDoorAsk = 0, kDoorVouch = 1, kDoorAnswer = 2 };
struct DoorMsg {
    Header h;
    uint8_t what;
    uint8_t yes;        // kDoorAnswer
    uint32_t protocol;  // kDoorAsk: the joiner's
    uint64_t who;       // kDoorVouch, and the host's answer: the joiner; the answer to the joiner: the host, with a yes
};
// A host leads its party into another world. The world it chose keeps a place for each of them first.
constexpr int kGroupMost = 8;
struct GroupAskMsg {
    Header h;
    uint8_t count;
    uint64_t who[kGroupMost];  // the leader first
    HelloMsg hello;            // the leader's, with the group's highest level and its least room
};
enum GroupWhat : uint8_t {
    kGroupAnswer = 0,  // the asked host -> the leader: `status` and `value` as in WelcomeMsg
    // The leader -> its group:
    kGroupLooks = 1,   // a world is looked for; status 1: none was found
    kGroupGo = 2,      // go home, and from there to `lobby`
    kGroupOff = 3,     // whoever is not there yet: it has come to nothing. The leader -> the asked host: we do not come. A player of
                       // the group -> the leader: do not wait for me
    kGroupBack = 4,    // status 1: the leader's world is open again, come; 0: they are home, and it will be; 2: it will not be
    kGroupAway = 6,    // the leader is still out there
    // The host who is about to be invaded by a group -> its guests: `value` invaders come
    kGroupComes = 5,
};
struct GroupMsg {
    Header h;
    uint8_t what;
    uint8_t status;
    uint16_t value;
    uint64_t lobby;
};
struct SimpleMsg {  // kArrived
    Header h;
};
struct TripMsg {
    Header h;
    uint8_t begins;  // 1 it begins, 0 it is over
    uint32_t grace;  // a travel to this grace, which the others may follow; 0: any other load
};
struct ByeMsg {
    Header h;
    uint8_t reason;
};
struct PlaceAskMsg {
    Header h;
    uint32_t number;
};
struct PlaceMsg {
    Header h;
    uint32_t number;  // the question's
    uint8_t how;      // invasion::Found; 0: not now, and neither place is told
    Place at;         // the spot, if there is one
    Place stands;     // where the player stands
};
// InvasionMsg.who[].what
constexpr uint8_t kWhoInvader = 1, kWhoFights = 2, kWhoFell = 4, kWhoHunted = 8;
struct InvasionMsg {
    Header h;
    uint32_t number;   // goes up with each invasion of this world
    uint8_t on;        // 0: the last invader has gone
    uint8_t outcome;   // invasion::Outcome
    uint8_t units;     // how many have been defeated, on the side that lost
    uint16_t seconds;  // since the first invader came
    uint8_t count;
    struct Entry {
        uint64_t id;
        uint8_t what;
    } who[kPlayers];  // as StateMsg's
};
struct GraceLitMsg {
    Header h;
    uint32_t flag;  // its mark on the map, 71000 to 76999
};
struct WaypointSpot {
    uint8_t place;  // 0 to 4, the number on the map less one
    uint8_t layer;
    float x, z;  // on the map
};
struct WaypointAskMsg {
    Header h;
    uint32_t number;  // goes up with each change of this player
    uint8_t what;     // 0 taken away on the map, 1 set, 2 this player has been there
    WaypointSpot spot;
};
struct WaypointsMsg {
    Header h;
    uint32_t number;  // the last change of the one it goes to that is in it
    uint8_t count;
    WaypointSpot spot[5];  // the oldest first
};
struct HourMsg {
    Header h;
    uint8_t choice;  // the menu's: 0 morning, 1 noon, 2 nightfall
};
struct MoveMsg {
    Header h;
    uint8_t go;    // 0: nobody else can be hunted now
    uint8_t left;  // how often the invader may still ask
    Place at;
};
#pragma pack(pop)

static_assert(sizeof(Header) == 5, "Header");
static_assert(sizeof(Place) == 20, "Place");
static_assert(sizeof(HelloMsg) == 5 + 4 + 1 + 16 + 1 + 32 + 4 + 32 + 32 + 2 + 1 + 1 + 2 + 34, "HelloMsg");
static_assert(sizeof(InviteMsg) == 5 + 4 + 16, "InviteMsg");
// Bytes of a message with a list, for `n` players in it: what goes out, and the least that is taken.
constexpr size_t welcome_size(int n) { return offsetof(WelcomeMsg, more) + static_cast<size_t>(n > kListed ? n - kListed : 0) * sizeof(WelcomeMsg::More); }
constexpr size_t state_size(int n) { return offsetof(StateMsg, guest) + static_cast<size_t>(n > kListed ? n : kListed) * sizeof(StateMsg::Entry); }
constexpr size_t invasion_size(int n) { return offsetof(InvasionMsg, who) + static_cast<size_t>(n > kListed ? n : kListed) * sizeof(InvasionMsg::Entry); }
static_assert(welcome_size(0) == kWelcomeLeast + 4 + 8 + 20 + 1 + 1 + 48 + 6 + 1 + 2 + 1 && welcome_size(kPlayers) == sizeof(WelcomeMsg), "WelcomeMsg");
static_assert(offsetof(WelcomeMsg, world) == kWelcomeLeast, "WelcomeMsg's beginning");
static_assert(state_size(0) == 5 + 4 + 1 + 6 * 10 && state_size(kPlayers) == sizeof(StateMsg), "StateMsg");
constexpr uint32_t kInfoLeast = 5 + 1 + 2 + 34 + 20 + 4 + 2 + 4;
static_assert(offsetof(InfoMsg, net_rate) == kInfoLeast && sizeof(InfoMsg) == kInfoLeast + 2, "InfoMsg");
static_assert(sizeof(PingMsg) == 9 && sizeof(SimpleMsg) == 5 && sizeof(TripMsg) == 10 && sizeof(ByeMsg) == 6, "small ones");
static_assert(sizeof(PlaceAskMsg) == 9 && sizeof(PlaceMsg) == 50 && sizeof(MoveMsg) == 27, "an invader's place");
static_assert(sizeof(HourMsg) == 6, "HourMsg");
constexpr size_t meet_size(int n) { return offsetof(MeetMsg, id) + static_cast<size_t>(n) * sizeof(uint64_t); }
static_assert(meet_size(0) == 47 && meet_size(kPlayers) == sizeof(MeetMsg), "MeetMsg");
static_assert(invasion_size(0) == 5 + 4 + 3 + 2 + 1 + 6 * 9 && invasion_size(kPlayers) == sizeof(InvasionMsg), "InvasionMsg");

}  // namespace coop::protocol
