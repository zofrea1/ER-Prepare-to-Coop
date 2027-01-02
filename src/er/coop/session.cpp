// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: the co-op session (session.h). Written new for this game on the model of src/ds3/coop/session.cpp, whose
// timings it keeps where the same thing is timed. It touches the game only through game.h and Steam only through steam.h;
// tests/er/session_test.cpp runs several of it against each other with stand-ins for both.
#include "session.h"

#include "../../shared/joinproof.h"
#include "../er_version.h"
#include "../protocol.h"
#include "cutoff.h"
#include "deaths.h"
#include "freeplan.h"
#include "freeplay.h"
#include "game.h"
#include "graceplaces.h"
#include "invasion.h"
#include "lang.h"
#include "log.h"
#include "openworlds.h"
#include "refusals.h"
#include "rules.h"
#include "sendrate.h"
#include "steam.h"
#include "summoned.h"
#include "text.h"
#include "lanternorder.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <utility>

namespace coop::session {

static const char* begin_blocked();  // begin_refusal() without the question whether a session is on

namespace {

using namespace protocol;
using invasion::Found;
using invasion::Outcome;
using refusals::Why;

// ---------------------------------------------------------------- the lines on the screen (the other editions')
constexpr const wchar_t* kMsgJoined = TR(L"{} has joined!");
constexpr const wchar_t* kMsgLeft = TR(L"{} has left");
constexpr const wchar_t* kMsgLost = TR(L"{} lost the connection");
constexpr const wchar_t* kMsgHostLost = TR(L"Lost the connection to the host. Returning to your world...");
constexpr const wchar_t* kMsgHostClosed = TR(L"The host closed their world. Returning to your world...");
constexpr const wchar_t* kMsgEndingHome = TR(L"This world's journey has ended. Returning to your world...");
constexpr const wchar_t* kMsgSearch = TR(L"Looking for a world to join...");  // until a host lets us in
constexpr const wchar_t* kMsgGuestStart = TR(L"Joining another world as a guest...");
constexpr const wchar_t* kMsgGuestMission = TR(L"Joined another world!");
constexpr const wchar_t* kMsgHostTimeout = TR(L"Failed to create session");
constexpr const wchar_t* kMsgJoinTimeout = TR(L"Failed to find session");
// (Said after the line that names the kind of world, worldwords.h, and alone when the host changes either.)
constexpr const wchar_t* kMsgOpenCoop = TR(L"Invaders are kept out");
constexpr const wchar_t* kMsgOpenInvaders = TR(L"Invaders may come too");
constexpr const wchar_t* kMsgOpenBonus = TR(L"Invaders may come too: +50 item discovery for you and your party");
constexpr const wchar_t* kMsgOpenOffer = TR(L"Invaders are kept out. Allow them for +50 item discovery for you and your party");
constexpr const wchar_t* kMsgGuestInvaders = TR(L"This world is open to invaders");
constexpr const wchar_t* kMsgGuestCoop = TR(L"This world is closed to invaders");
constexpr const wchar_t* kMsgGuestBonus = TR(L"This world is open to invaders: you have +50 item discovery here");
constexpr const wchar_t* kMsgGuestOffer = TR(L"This world is closed to invaders: no item discovery bonus here");
constexpr const wchar_t* kMsgFreeBonus = TR(L"Free play: everyone here has +300 item discovery");
constexpr const wchar_t* kMsgInvaded = TR(L"{} has invaded!");
constexpr const wchar_t* kMsgDied = TR(L"{} has died");
constexpr const wchar_t* kMsgInvadeWon = TR(L"Invasion success! Returning to your world");
constexpr const wchar_t* kMsgInvadeLost = TR(L"Invasion failed... Returning to your world");
constexpr const wchar_t* kMsgReturnHome = TR(L"Returning to your world...");
constexpr const wchar_t* kMsgTryAnother = TR(L"Trying another world...");
constexpr const wchar_t* kMsgInvaderHere = TR(L"Not while an invader is in your world");
constexpr const wchar_t* kMsgNotFromHere = TR(L"You cannot invade from your world right now");
constexpr const wchar_t* kMsgFreeNoVault = TR(L"Free play is not available: the save file could not be protected");
constexpr const wchar_t* kMsgFreeLook = TR(L"Looking for the free play world");
constexpr const wchar_t* kMsgFreeNone = TR(L"No free play world is open. Use it again to open one");
constexpr const wchar_t* kMsgFreeFull = TR(L"The free play world is full. Use it again to open another");
constexpr const wchar_t* kMsgFreeRestart = TR(L"The free play world has room for 64 players. Restart the game once to join it");
constexpr const wchar_t* kMsgFreeArrived = TR(L"Free play: nothing done here is saved. The Vesper Crystal leaves");
constexpr const wchar_t* kMsgFreeClosed = TR(L"The free play world closed. Looking for the next one");
constexpr const wchar_t* kMsgFreeOurs = TR(L"The free play world is yours now. The others are on their way");
constexpr const wchar_t* kMsgFreeLeave = TR(L"Leaving free play for the title screen. Nothing was saved");
constexpr const wchar_t* kMsgFreeQuit = TR(L"Choose Quit Game to finish leaving free play. Nothing is saved");
constexpr const wchar_t* kMsgFreeRemind = TR(L"Free play: nothing is saved. The Vesper Crystal leaves for the title screen");
constexpr const wchar_t* kMsgFreeOlder = TR(L"An older free play world has room. Everyone moves there");
constexpr const wchar_t* kMsgRule[tome::kRules] = {
    TR(L"World rules: allies cannot harm each other"), TR(L"World rules: allies can harm each other"),
    TR(L"World rules: the host against the guests"), TR(L"World rules: free for all")};
constexpr const wchar_t* kMsgTauntOn = TR(L"Invaders are taunted into this world");
constexpr const wchar_t* kMsgTauntOff = TR(L"Invaders are no longer taunted into this world");
constexpr const wchar_t* kMsgHandUp = TR(L"You are open to duels. Use the Ominous Tome again to stand down");
constexpr const wchar_t* kMsgHandDown = TR(L"You stand down from duels");
constexpr const wchar_t* kMsgTheirHandUp = TR(L"{} is open to duels");
constexpr const wchar_t* kMsgTheirHandAsks = TR(L"{} is open to duels. Use the Ominous Tome to accept");
constexpr const wchar_t* kMsgTheirHandDown = TR(L"{} stands down from duels");
// Dark Souls 1's lines for a group invasion.
constexpr const wchar_t* kMsgGroupSearch = TR(L"Looking for a world your group of {} can invade...");
constexpr const wchar_t* kMsgGroupSearchSolo = TR(L"Looking for a world to invade. Your world stays open");
constexpr const wchar_t* kMsgGroupSearchMate = TR(L"{} is looking for a world to invade with everyone");
constexpr const wchar_t* kMsgGroupNoneMate = TR(L"{} found no world your group can invade");
constexpr const wchar_t* kMsgGroupNone = TR(L"No world can take your group right now");
constexpr const wchar_t* kMsgGroupNoneSolo = TR(L"No world can take an invader right now");
constexpr const wchar_t* kMsgGroupCalledOff = TR(L"The search for a world to invade is called off");
constexpr const wchar_t* kMsgGroupNotNow = TR(L"You cannot invade from your world right now");
constexpr const wchar_t* kMsgGroupInvader = TR(L"Not while an invader is in your world");
constexpr const wchar_t* kMsgGroupIncoming = TR(L"Not while invaders are on their way to your world");
constexpr const wchar_t* kMsgGroupBoss = TR(L"Not during a boss fight");
constexpr const wchar_t* kMsgGroupWait = TR(L"Wait until {} stands in your world");
constexpr const wchar_t* kMsgGroupTooMany = TR(L"A group invasion takes up to eight players (yours has {})");
constexpr const wchar_t* kMsgGroupGoLeader = TR(L"Your group invades another world. Your world closes for now");
constexpr const wchar_t* kMsgGroupGoSolo = TR(L"Invading another world. Your world closes for now");
constexpr const wchar_t* kMsgGroupGoMember = TR(L"Your group invades another world. Going home first...");
constexpr const wchar_t* kMsgGroupJoining = TR(L"Joining your group's invasion...");
constexpr const wchar_t* kMsgGroupOff = TR(L"Your group's invasion is called off");
constexpr const wchar_t* kMsgGroupBack = TR(L"Your world is open again: your group is coming back");
constexpr const wchar_t* kMsgGroupBackSolo = TR(L"Your world is open again");
constexpr const wchar_t* kMsgGroupWaiting = TR(L"Waiting for {} to open their world again...");
constexpr const wchar_t* kMsgGroupReturning = TR(L"Returning to {}'s world...");
constexpr const wchar_t* kMsgGroupNotBack = TR(L"{} did not open their world again");
constexpr const wchar_t* kMsgGroupOffInvader = TR(L"An invader came into your world: the search is called off");
constexpr const wchar_t* kMsgGroupOffIncoming = TR(L"Invaders are on their way to your world: the search is called off");
constexpr const wchar_t* kMsgGroupComing = TR(L"Beware! A band of {} invaders is breaking into this world!");
// To an invader among others (as in Dark Souls 1 and III): a group's blows hit each other too.
constexpr const wchar_t* kMsgFellowInvader = TR(L"Another invader is in this world. Mind your blows: you can harm each other");
constexpr const wchar_t* kMsgFellowInvaders = TR(L"{} other invaders are in this world. Mind your blows: you can harm each other");
constexpr const wchar_t* kMsgFreeNot = TR(L"Not in free play");
constexpr const wchar_t* kMsgFreeRealm = TR(L"A test machine: free play needs a FreePlayRealm of its own in the INI");
// New in this edition; the wording is a proposal.
constexpr const wchar_t* kMsgAfterBoss = TR(L"You join when the fight is over");
constexpr const wchar_t* kMsgClosed = TR(L"Your world is closed");
constexpr const wchar_t* kMsgTravels = TR(L"{} travels to {}");
constexpr const wchar_t* kMsgTravelsSomewhere = TR(L"{} travels to another site of grace");
constexpr const wchar_t* kMsgTravelsFollow = TR(L"{} travels to {}. Open the map to follow");
constexpr const wchar_t* kMsgFollows = TR(L"{} is following you to {}");
constexpr const wchar_t* kMsgNowNear = TR(L"{} is now near {}");
constexpr const wchar_t* kMsgNowElsewhere = TR(L"{} is now somewhere else");
constexpr const wchar_t* kMsgComing = TR(L"{} is coming to you");
constexpr const wchar_t* kMsgFightsElsewhere = TR(L"{} fights elsewhere and will be back");
constexpr const wchar_t* kMsgFightOver = TR(L"{} is back from that fight");
constexpr const wchar_t* kMsgInvadeSearch = TR(L"Looking for a world to invade...");
constexpr const wchar_t* kMsgInvadeStart = TR(L"Invading another world...");
constexpr const wchar_t* kMsgInvadeMission = TR(L"Invaded another world! Defeat the players near you");
constexpr const wchar_t* kMsgAgain = TR(L"Looking for another player to hunt...");
constexpr const wchar_t* kMsgNobodyElse = TR(L"There is nobody else to hunt right now");
constexpr const wchar_t* kMsgRestSoonInvader = TR(L"In one minute the host's party may rest at a site of grace to send you home");
constexpr const wchar_t* kMsgRestOpenInvader = TR(L"The host's party may now rest at a site of grace to send you home");
constexpr const wchar_t* kMsgRestOpen = TR(L"You may now rest at a site of grace, while out of combat, to end the invasion");
constexpr const wchar_t* kMsgRestSends = TR(L"The rest sends the invaders home");
constexpr const wchar_t* kMsgRestHome = TR(L"The host's party rested at a site of grace. Returning to your world...");
constexpr const wchar_t* kMsgMemorySends = TR(L"The Memory of Grace sends the invaders home");
constexpr const wchar_t* kMsgMemoryHome = TR(L"The Memory of Grace was used in this world. Returning to your world...");
constexpr const wchar_t* kMsgBossHome = TR(L"The players here are in a boss fight. Returning to your world...");

// ---------------------------------------------------------------- times, in seconds
constexpr double kHelloEvery = 1.0;       // a knock, until it is answered
constexpr double kHelloWait = 10.0;       // no answer at all: this host cannot be reached
constexpr double kBusyMax = 180.0;        // a host that says "wait" for so long is given up
constexpr double kBossSaid = 30.0;        // the host fights a boss: said so often to the guest who waits
constexpr double kReadyMax = 10.0;        // a part that waits for the host's data (sessionpart.h)
constexpr double kSignInMax = 40.0;       // the game's session library signs in to Steam
constexpr double kStandMax = 60.0;        // our own load, before a join can begin
constexpr double kJoinMax = 45.0;         // the game's join, whose own timers are 30 s
constexpr double kLoadMax = 180.0;        // the load of the host's world, and the one home
constexpr double kMayLeaveMax = 3.0;      // the parts' last messages
constexpr double kCloseAfterBye = 0.5;    // a host's session ends this long after its goodbye, so that it is read
constexpr double kCreateEvery = 5.0;      // between two tries to have the game make its session, when it refuses at once
// ... and after one that came to nothing, or a session that broke off. The game's library needs the pause: tries every 5 s failed
// one after the other for 90 s, and one after 12 s without any was good at once (seen in the game, 2026-12-27).
constexpr double kCreateAgain = 13.0;
constexpr double kCreateMax = 90.0;       // no session of the game's in a loaded world of ours for so long
constexpr double kOnTheWayMax = 75.0;     // host: a guest who was let in is not in the game's session yet
constexpr double kGoneAfter = 3.0;        // host: a guest is no longer in the game's session
// Nothing from a player. A game says that it loads before it does, and may then be silent for a while. One that stands in
// the world speaks every second: if it stops, it hangs, and the enemies that it moves stand still for everybody.
constexpr double kSilentMax = 15.0, kSilentLoad = 60.0, kLostSilence = 5.0;
constexpr double kByeLate = 0.5;          // guest: the game has seen the end before the host's goodbye came
constexpr double kByeUnheeded = 4.0;      // guest: the host said goodbye, and the game has not noticed (kMayLeaveMax and a second)
// The game takes a visitor home by itself, five seconds after its session has ended. It has once not done so (2026-12-23, a guest
// who stood in the host's world for good). So when no load has come of it we ask for that load, and again until one comes. A
// timer that is there may stand still for a while (a rest's reset); where there is none and the scripts run, nothing will come.
constexpr double kHomeAsk = 8.0, kHomeAskUncounted = 2.0;
constexpr double kHomeAskFallen = 20.0;   // whoever dies in those seconds: their death ends in a load of its own
constexpr double kLeaveMost = 40.0;       // ... and its session has not ended for so long (its own limit: 30 s): dropped
constexpr double kInfoEvery = 1.0;
constexpr double kAwayHide = 10.0;        // host: at the title for so long: hidden from searches
constexpr double kTitleAfter = 3.0;       // no character and no load for so long: the title
constexpr double kLobbyCheck = 5.0;
// The game's session library ends a link as TCP does: each side waits for the other's word, 25 s when none comes. So whoever
// is out still passes the filter until the game has let go of them, and a moment longer for the last frames.
constexpr double kWayOutAfter = 1.0, kWayOutMost = 8.0;
constexpr double kWayOutHelp = 2.0;  // host: their game said goodbye and does not leave (it hangs, or its leave failed)
constexpr int kWaysOut = 32;  // the filter has room for as many beside a full session (steam.cpp)
constexpr double kLinkCloseAfter = 5.0;   // a player who is gone: our channel to them closes, the last messages are out
constexpr double kDoorEvery = 2.0;        // a joiner asks their friend in another's world again after this ...
constexpr double kDoorWait = 12.0;        // ... and gives up after this
constexpr double kVouchFor = 60.0;        // a guest's word for a friend holds so long after their last knock
// A group invasion.
constexpr double kGroupHoldFor = 60.0;     // a world keeps the group's places so long: they go home first, a load, and come one by one;
constexpr double kGroupHoldMost = 300.0;   // ... longer while the next of them is at the door
constexpr double kGroupAskEvery = 1.5;     // its leader asks again after this ...
constexpr double kGroupAskWait = 6.0;      // ... and the next world after this
constexpr double kGroupGoMost = 60.0;      // a player of the group who is not on the way by then stays at home
constexpr double kGroupBeat = 3.0;         // the leader's word to its group while its world is not open again
constexpr double kGroupQuiet = 45.0;       // ... without which they stop waiting for it
constexpr double kGroupGather = 900.0;     // the open world takes those of its group in who still fight, so long
constexpr double kGroupTry = 2.0;          // the leader's game opens the world again as soon as it can, and tries this often
constexpr double kInviteLink = 30.0;      // our channel to a friend we have invited: Steam may take its time to make it
constexpr double kFollowFor = 20.0;       // E40
// In a free play world with more co-op players than that, a travel is told so often at most: 64 would fill the screen.
constexpr size_t kTravelsTold = 8;
constexpr double kTravelToldEvery = 15.0;
constexpr double kBeenThere = 60.0;       // a travel to where we have just travelled ourselves is not offered
// Invasions.
constexpr double kInvadeBusy = 7.5;       // a host that says "wait" to an invader is asked for so long ...
constexpr double kInvadeBusyMore = 3.0;   // ... or so long, while another world is left to try
constexpr int kMostWorlds = 5;            // tried for one invasion
constexpr int kMostJoins = 10;            // ... and for one join
constexpr double kPlaceWait = 3.0;        // the hunted player's game says where, else we do
constexpr double kMeetFor = 30.0;         // a link that was opened for a join waits for it this long
constexpr double kAheadFor = 5.0;         // the item acts 1.2 s after its motion's start; no join() by then: it was broken off
constexpr double kPlaceKeep = 10.0;       // a place that was found, until the knock that takes it
constexpr double kMoveWait = 15.0;        // an invader told to go elsewhere, and its game cannot yet
constexpr double kFallenHome = 8.0;       // an invader who has fallen: before the game's own rising (10.7 s), whose load is then the way home
constexpr double kSentHome = 5.0;         // an invader who has been sent home is put out of the session after this
constexpr double kOverdue = 25.0;         // ... and so is one who is still here so long after the outcome
constexpr double kPayAgain = 30.0;

// ---------------------------------------------------------------- state
enum class Step {
    Idle,
    // host
    Opening,  // our lobby is being made
    Hosting,
    Closing,  // the guests have been told; the parts' last messages, then the game's session ends
    // guest and invader
    Searching,
    Entering,   // a found lobby
    Knocking,
    Preparing,  // welcome: the parts and the game get ready
    Joining,    // the game joins the host's session
    Loading,    // the host's world
    InWorld,
    Leaving,    // we want to go: the parts' last messages
    GoingHome,  // the game's session is left; until our own world stands
};
const char* step_name(Step s) {
    static const char* const kNames[] = {"idle",      "opening", "hosting", "closing",      "searching", "entering",  "knocking",
                                         "preparing", "joining", "loading", "in the world", "leaving",   "going home"};
    return kNames[static_cast<int>(s)];
}

struct Peer : PeerInfo {
    Role role = Role::Guest;
    double welcomed_at = 0;    // host: let in
    uint8_t attempt = 0;       // host: which of their tries that was
    WelcomeMsg welcome{};      // host: for the same knock again
    bool member = false;       // host: has been in the game's session
    double missing_since = 0;  // host: since when the game's session lacks them
    uint32_t trip_grace = 0;   // their last travel to a grace ...
    double trip_at = -1000;    // ... and when it began
    graceplaces::Spot stood;   // where they stood last
    double comes_at = -1000;   // they were told that they may come to us (comes_to_us)
    bool taken = false;        // a load of theirs, no travel and no death: `stood` is where it began, until they stand again
    bool closed = false;       // they stand where nobody may be invaded
    double arrived_at = 0;     // host
    // host: an invader's
    uint64_t hunted = 0;
    bool carried = false;      // a scene or a warp has taken that player somewhere else
    double look_at = 0;        // when a place is looked for again
    int moves = 0;             // how often they have asked for another player
    double sent_home_at = 0;
    bool fall_told = false;    // an invader's: the screen has said that they have died, which is their departure
    int room = players::kGamePlayers;  // host: how many players their game has room for
    int net_rate = 0;  // their NetworkTickRate, 0: not heard, or their version does not know it
    uint8_t world = 0;  // the host: its InfoMsg::world
};

Config g_cfg;
bool g_net_ready = false;
std::mutex g_next_lock;
Config g_next_cfg;
bool g_next = false;
bool g_next_new = false;  // not looked at yet: a session takes what can change at once

std::string g_key, g_mod;
Role g_role = Role::None;
Step g_step = Step::Idle;
double g_step_at = 0;
uint64_t g_lobby = 0, g_host = 0;
uint32_t g_world = 0;   // the number of the world we are in
uint32_t g_ticket = 0;  // goes up when a session begins or ends: an answer of Steam's from before is dropped
std::vector<Peer> g_peers;
std::vector<PeerInfo> g_public;  // peers()
std::vector<Part> g_parts;
bool g_begun = false;      // the parts have been told of a session
bool g_left_game = false;  // we have left the game's session on purpose

// host
bool g_up = false;  // the game's session is up
uint8_t g_invitation[8] = {};
double g_create_pause = kCreateEvery;  // how long after g_create_at the next try is
double g_create_at = -1000, g_no_session_since = 0, g_no_character_since = 0, g_lobby_check_at = 0;
bool g_hidden = false;
std::set<uint64_t> g_invited;  // Steam friends invited to this world
// Friends of our guests (protocol.h, DoorMsg): whom a guest of ours has vouched for, and until when that holds.
struct Vouched {
    uint64_t by = 0;
    double until = 0;
};
std::map<uint64_t, Vouched> g_vouched;
std::map<uint64_t, double> g_door_asked;  // as a guest: friends who have asked us, whom the host's answer is for, and since when

// An invader who needs a place near a co-op player: at the door, or already here.
struct Wanted {
    uint64_t invader = 0, hunted = 0;
    int level = 0;
    bool here = false;            // they are in our world: the answer is a kMove
    bool asked_for = false;       // ... which they have asked for
    uint32_t number = 0;          // of the question to the hunted player's game
    double asked_at = 0, found_at = 0;
    Found how = Found::Nothing;
    game::Place at;
    std::vector<uint64_t> no_use;  // players whose games found none
};
std::vector<Wanted> g_wanted;
uint32_t g_place_number = 0;
invasion::Host g_invasion;
invasion::Blocks g_blocks;  // an invader's, and who else has them
double g_blocks_at = 0;
double g_invasion_said_at = 0, g_outcome_at = 0;
double g_invade_open_at = 0;  // InvasionCooldown runs until then
// A group invasion of ours (groups_tick): its players, us included, and how far it has come. It outlives the sessions: our own world
// that closes, the one we invade, and ours opened again.
struct Group {
    enum class Phase { None, Search, Ask, Close, Go, There, Back } phase = Phase::None;
    bool lead = false;
    uint64_t leader = 0;
    std::vector<uint64_t> members;
    std::vector<uint64_t> worlds;   // the leader's: the lobbies still to ask
    invasion::Refused refused;      // ... and what has become of the others
    int searches = 0;
    double search_at = 0;
    uint64_t lobby = 0, host = 0;   // the world that is asked, then the one we go to
    double since = 0, sent_at = -1000, asked_at = 0;
    bool joined = false;            // we have stood in it
    tome::Rule rule = tome::Rule::Peace;  // our own world's, for when it opens again
    bool taunt = false, reopened = false, told = false;
    double heard_at = 0;            // a member's: the leader's last word
} g_group;
uint32_t g_group_ticket = 0;
bool in_group(uint64_t id) { return std::count(g_group.members.begin(), g_group.members.end(), id) != 0; }
bool g_group_starts = false;  // the session that begins now is the group's own doing
// As a host: places kept for a group that is on its way to us.
struct Held {
    std::vector<uint64_t> who;
    uint64_t by = 0;  // their leader
    double since = 0, until = 0;
    uint64_t hunted = 0;  // the first one's prey is the others' too
    size_t warned = 0;    // of so many, once the first of them was let in
} g_held;
bool held(uint64_t id) { return game::now() < g_held.until && std::count(g_held.who.begin(), g_held.who.end(), id) != 0; }
// The places that nobody but them may take.
int kept_from(uint64_t id) {
    if (game::now() >= g_held.until) return 0;
    return static_cast<int>(g_held.who.size()) - (held(id) ? 1 : 0);
}
bool g_fingers = false;
tome::Rule g_rule = tome::Rule::Peace;  // host: the Ominous Tome's page
bool g_hand = false;                    // free play: ours is up for a duel
double g_said_in_lobby_at = -1000;
std::map<std::string, std::string> g_lobby_said;  // what we have written to our lobby
int g_lobby_again = 0;                            // ... and had to write again: the first few are told in the log

// guest and invader
struct Knock {
    std::vector<uint64_t> worlds;  // the lobbies still to try
    int searches = 0;
    double search_at = 0;          // the second search, 0 none
    uint8_t attempt = 0;           // goes up with every new try at a host
    double first_at = 0, sent_at = -1000, heard_at = 0;
    int failures = 0;              // joins that failed, at this host
    bool by_friendship = false;    // no lobby: we knock at a Steam friend's, without the password
    uint64_t through = 0;          // the friend we have asked for the way into the world they are in (DoorMsg)
    bool told_in = false;          // the player has read that we join
    std::wstring why;              // the last refusal, said when no world is left
    WelcomeMsg welcome{};
    double boss_said_at = -1000;   // the player has read that the host fights a boss
    // An invader's.
    uint64_t lobby = 0;            // of the world we were let into
    double busy_since = 0;         // the host says "wait"
    invasion::Refused refused;     // what has become of the worlds found
} g_knock;
struct {
    uint64_t lobby = 0, host = 0;
    double at = -1000;
} g_invaded;               // the world we have invaded last, and when that ended
double g_home_at = 0;      // invader: it is decided, and we go home then
struct Fellows {           // invader: the other invaders here (fellows_tick)
    int seen = -1, told = 0;
    double since = 0;
} g_fellows;
game::Place g_move_to;     // invader: the host sends us there ...
double g_move_at = 0;      // ... since when, 0 nowhere
int g_moves_left = 0;
double g_again_at = 0;     // invader: another player was asked for, no answer yet
bool g_home_line = false;  // on the way home: the player has still to read why
double g_home_since = 0;   // ... since when we stand in the other world for nothing, 0: a load or a scene runs, or the session still ends
int g_home_asked = 0;      // ... how often we have asked for the load
double g_home_late = 0;    // ... when the log says again that it takes so long
bool g_bye_heard = false;  // the host has said that it is over ...
uint8_t g_bye_why = 0;     // ... and why, by its first word
double g_bye_at = 0;       // ... at this time

// all
bool g_boss_fight = false, g_closed = false;  // our own player
double g_looked_at = -1000;
invasion::View g_view;  // invasion()
double g_view_at = 0;
int g_rest_said = 0;    // the lines about the rest that ends it: 1 soon, 2 now
int g_owed = 0;         // Rune Arcs, until our character stands (an invader's: at home)
// Free play (freeplan.h).
struct Free {
    bool world = false;     // this session is a free play world's: one is looked for, opened, or we are in it
    bool member = false;    // free play is on: what is owed to our character is put by, and only the title screen ends it (once armed)
    bool been = false;      // ... and we have been in one of its worlds
    unsigned title = 0;     // how often the title had begun when it did
    std::string key;        // the word of the last search, or of our own world
    uint64_t lobby = 0;     // guest: of the world we knock at, or are in
    std::map<uint64_t, double> passed;  // worlds passed over until then
    bool full = false;      // the last look found worlds, and no room in them
    bool big = false;       // ... only such with room for more than our game has (it was started with FreePlay off)
    int rate = 0;           // as the host: the last our_rate()
    double offer_until = 0;  // asked for again before then: a world of our own
    // host
    freeplan::World ours;
    bool lobby_asked = false, yielded = false;
    double opened_at = 0, beat_at = 0;
    double merge_at = 0;    // the last look for an older world ...
    uint32_t merges = 0;    // ... its number
    uint64_t older = 0;     // ... and what it found, with that world's sign of life
    uint32_t older_beat = 0;
    // between two worlds
    int rank = 0;
    double look_at = 0, turn_at = 0;  // the next look; from when on we open one ourselves
    bool leaving = false;   // the player wants to go
    double leaving_at = 0, asked_at = 0;
    bool quit_told = false;
    double reminded_at = 0;
} g_free;
Config g_own_cfg;  // the player's own settings, while free play's rules are in g_cfg
void (*g_free_rules)(bool) = nullptr;
double g_pay_at = 0;
std::mt19937_64 g_random;
double g_info_at = 0;
uint32_t g_ping = 0;
std::map<uint32_t, double> g_pings;  // sent when
uint8_t g_sent_flags = 0;            // what our last Info said
uint8_t g_sent_world = 0;
uint8_t g_told_law = 0;              // guest: the same of the Tome's page and the taunt
uint8_t g_told_world = 0;            // guest: what the player has read about the world, as InfoMsg::world
uint32_t g_sent_grace = 0;
uint32_t g_sent_region = 0;
uint32_t g_been_grace = 0;  // our own last travel to a grace
double g_been_at = -1000;
std::map<uint64_t, double> g_links_to_close, g_told_out;
std::map<uint64_t, double> g_expected;  // no peers yet, but somebody has told us of them: whose links we take, until when
// What was looked for before the item acted (look_ahead).
struct Ahead {
    bool on = false;
    bool used = false;  // the item has acted since: what is found is the join's
    double since = 0;
    std::string key;    // the password's, as it was then
    std::vector<uint64_t> worlds;  // the others that were found
    uint64_t lobby = 0, host = 0;  // where we are in already
} g_ahead;
uint32_t g_ahead_ticket = 0;
void ahead_ends();
std::set<uint64_t> g_let_go;  // players we have put out: they may not know it, and are told again
struct WayOut {  // out of the session, and not yet out of the game's
    std::atomic<uint64_t> id{0};  // (the game may read its packets on another thread)
    double since = 0, gone_at = 0;  // gone_at: when the game had let go of them, 0 not yet
    bool shut = false;              // the filter lets nothing of theirs pass any more
    bool sent_away = false;
} g_ways_out[kWaysOut];
std::map<uint64_t, uint8_t> g_told_status;  // the last answer to a knock, for the log
std::wstring (*g_grace_name)(uint32_t) = nullptr;
bool (*g_in_fight)() = nullptr;
int (*g_last_place)() = nullptr;
bool (*g_travels)() = nullptr;
void (*g_invited_fn)(uint64_t, uint32_t, const std::string&) = nullptr;

using game::now;

void set_step(Step s) {
    if (s == g_step) return;
    LOG_INFO("[coop] Session: %s -> %s (after %.1f s)", step_name(g_step), step_name(s), g_step_at ? now() - g_step_at : 0.0);
    g_step = s;
    g_step_at = now();
}
double in_step() { return now() - g_step_at; }

// ---------------------------------------------------------------- texts
std::string utf8(const std::wstring& w) {
    std::string out;
    for (size_t i = 0; i < w.size(); ++i) {
        uint32_t c = w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size()) c = 0x10000 + ((c - 0xD800) << 10) + (w[++i] - 0xDC00u);
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | c >> 6);
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | c >> 12);
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | c >> 18);
            out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// The English pattern with its {} filled, on the screen in the player's language.
std::wstring filled(std::wstring line, const std::wstring& first, const std::wstring& second) {
    size_t at = line.find(L"{}");
    if (at != std::wstring::npos) {
        line.replace(at, 2, first);
        at = line.find(L"{}", at + first.size());
        if (at != std::wstring::npos) line.replace(at, 2, second);
    }
    return line;
}
// `logged`: what stands in the log for `first` when that is a Steam name (steam.h: never in the log); empty: `first` itself.
// How often a line comes on the screen, by its importance: Dark Souls 1's table (src/coop/session.cpp kImportance), the
// user's rule. The game shows its own three times. What is not here comes once: the answers to the player's own actions
// (a search, a refusal, the world closed), what comes often, and free play's lines. What kind of world we opened comes twice.
int importance(const std::wstring& line) {
    // Something hostile has come (to an invader, another one: news); the host is gone.
    if (line == kMsgGroupComing) return 3;
    if (line == kMsgInvaded) return g_role == Role::Invader ? 2 : 3;
    if (line == kMsgHostLost || line == kMsgInvitesYou) return 3;
    if (line == kMsgFellowInvader || line == kMsgFellowInvaders) return 2;
    if (std::find(std::begin(kMsgRule), std::end(kMsgRule), line) != std::end(kMsgRule)) return 2;
    // The session's news, about the others or about to move the player. (In free play somebody travels all the time.)
    if (g_free.world && (line == kMsgTravels || line == kMsgTravelsSomewhere || line == kMsgTravelsFollow || line == kMsgNowNear ||
                         line == kMsgNowElsewhere || line == kMsgFightsElsewhere || line == kMsgFightOver)) {
        return 1;
    }
    for (const wchar_t* l : {kMsgJoined, kMsgLost, kMsgDied, kMsgHostClosed, kMsgEndingHome, kMsgRestHome,
                             kMsgMemoryHome, kMsgBossHome, kMsgGuestMission, kMsgInvadeMission, kMsgInvadeWon, kMsgInvadeLost,
                             kMsgRestSoonInvader, kMsgRestOpenInvader, kMsgRestOpen, kMsgTravels, kMsgTravelsSomewhere,
                             kMsgTravelsFollow, kMsgNowNear, kMsgNowElsewhere, kMsgFightsElsewhere, kMsgFightOver,
                             worldwords::kOpenedOpen, worldwords::kOpenedFree, worldwords::kOpenedFriends, worldwords::kOpenedPassword,
                             worldwords::kOpenedPasswordFriends}) {
        if (line == l) return 2;
    }
    return 1;
}
// On the way into a world: worth nothing once the load begins, and the next of them takes its place.
bool on_the_way_in(const std::wstring& line) {
    for (const wchar_t* l : {kMsgSearch, kMsgGuestStart, kMsgInvadeSearch, kMsgInvadeStart, kMsgTryAnother, kMsgFreeLook}) {
        if (line == l) return true;
    }
    return false;
}
void say(const std::wstring& line, const std::wstring& first = {}, const std::wstring& second = {},
         const std::wstring& logged = {}) {
    text::show(tr_line(filled(line, first, second)), importance(line), on_the_way_in(line));
    LOG_INFO("[coop] (on the screen) %s", utf8(filled(line, logged.empty() ? first : logged, second)).c_str());
}

// The password as our lobby shows it and a search looks for it. Whoever finds the lobby can read it and try passwords
// against it, and it can have no salt of its own (a joiner knows nothing but the password), so each try is made dear: a
// tenth of a second at most for us, once for each password.
constexpr int kKeyRounds = 100000;
std::string key_of(const std::string& password) {
    const std::string s = "ptcer/key/1/" + password;
    uint8_t hash[32];
    joinproof::sha256(s.data(), s.size(), hash);
    for (int i = 1; i < kKeyRounds; ++i) joinproof::sha256(hash, sizeof(hash), hash);
    char hex[33] = {};
    for (int i = 0; i < 16; ++i) std::snprintf(hex + 2 * i, 3, "%02x", hash[i]);
    return hex;
}

// Two games whose Prepare to Co-op do not fit (Dark Souls III's lines): to the one that wants to join, and to the host.
std::wstring version_words(const std::string& theirs, uint32_t protocol) {
    return theirs.empty() ? (protocol > kProtocol ? tr(L"a newer Prepare to Co-op") : tr(L"an older Prepare to Co-op"))
                          : tr(L"Prepare to Co-op ") + text::widen(theirs);
}
std::wstring other_version_knocks(const std::string& theirs, uint32_t protocol) {
    return tr(L"A player with ") + version_words(theirs, protocol) + tr(L" can't join") + L"\n" + tr(L"You have ") +
           tr(L"Prepare to Co-op ") + text::widen(g_mod) +
           (protocol > kProtocol ? tr(L". Please update to play with them") : tr(L". They need to update"));
}
std::wstring other_version(const std::string& theirs, uint32_t protocol) {
    return tr(L"Can't join: the host has ") + version_words(theirs, protocol) + L"\n" + tr(L"You have ") + tr(L"Prepare to Co-op ") + text::widen(g_mod) +
           (protocol > kProtocol ? tr(L". Please update to join this host") : tr(L". The host needs to update"));
}

// ---------------------------------------------------------------- players
Peer* find(uint64_t id) {
    for (Peer& p : g_peers) {
        if (p.id == id) return &p;
    }
    return nullptr;
}
// For the log: the character's name and a short tag, never the Steam id or the Steam name.
std::string who(uint64_t id) {
    const Peer* p = find(id);
    return (p && !p->char_name.empty() ? utf8(p->char_name) + " " : std::string()) + steam::tag(id);
}
// For the screen.
std::wstring label(const Peer& p) { return p.char_name.empty() ? text::widen(p.name) : p.char_name; }
void say_of(const Peer& p, const std::wstring& line, const std::wstring& second = {}) {
    say(line, label(p), second, p.char_name.empty() ? text::widen(steam::tag(p.id)) : std::wstring());
}

// We are in another player's world, or on the way there or back.
bool visiting() { return g_role == Role::Guest || g_role == Role::Invader; }

// In an invader's game only the parts for invaders take part (sessionpart.h).
bool takes_part(const Part& p) { return g_role != Role::Invader || p.invaders; }
template <typename... Args, typename... Given>
void tell_parts(void (*Part::*what)(Args...), Given... args) {
    for (const Part& p : g_parts) {
        if (p.*what && takes_part(p)) (p.*what)(args...);
    }
}
void tell_parts_about(uint64_t id, Role role, void (*Part::*what)(uint64_t)) {
    for (const Part& p : g_parts) {
        if (p.*what && takes_part(p) && (role != Role::Invader || p.invaders)) (p.*what)(id);
    }
}
const char* part_not_ready(bool (*Part::*what)()) {
    for (const Part& p : g_parts) {
        if (p.*what && takes_part(p) && !(p.*what)()) return p.name;
    }
    return nullptr;
}
void parts_begin(Role role) {
    g_begun = true;
    tell_parts(&Part::begin, role, g_world);
}
void parts_end() {
    if (g_begun) tell_parts(&Part::end);
    g_begun = false;
}
// The parts are told of everybody who has arrived (`what` = arrived) or is in the session (joined).
void parts_about_all(void (*Part::*what)(uint64_t), bool arrived_only) {
    std::vector<std::pair<uint64_t, Role>> ids;
    for (const Peer& p : g_peers) {
        if (p.arrived || !arrived_only) ids.push_back({p.id, p.role});
    }
    for (const auto& id : ids) tell_parts_about(id.first, id.second, what);
}

template <typename T>
T message(MsgType type) {
    T m{};
    m.h.magic = kMagic;
    m.h.type = type;
    return m;
}
template <typename T>
void to_all(const T& m, bool reliable = true) {
    for (const Peer& p : g_peers) steam::send(p.id, &m, sizeof(m), reliable);
}

// One with a list at its end, as far as that is used (protocol.h).
template <typename T>
void to_all_list(const T& m, size_t size) {
    for (const Peer& p : g_peers) steam::send(p.id, &m, static_cast<uint32_t>(size), true);
}

void send_bye(uint64_t to, ByeReason reason) {
    ByeMsg m = message<ByeMsg>(kBye);
    m.reason = reason;
    steam::send(to, &m, sizeof(m));
}
void bye_to_all(ByeReason reason) {
    for (const Peer& p : g_peers) send_bye(p.id, reason);
}

// This player's game hangs, or our messages do not reach each other.
bool silent(const Peer& p) { return now() - p.last_seen > (p.loading || !p.arrived ? kSilentLoad : kSilentMax); }

bool in_fight() { return g_in_fight && g_in_fight(); }
uint8_t condition() {
    return static_cast<uint8_t>((game::standing() ? 0 : g_travels && g_travels() ? kInfoLoading | kInfoTravels : kInfoLoading) | (game::down() ? kInfoDown : 0) | (g_boss_fight ? kInfoBoss : 0) |
                                (g_closed ? kInfoClosed : 0) | (in_fight() ? kInfoFights : 0) |
                                (game::persons_world() ? kInfoElsewhere : 0) | (g_free.world && g_hand ? kInfoHand : 0));
}
// As host: the Steam friends of our guests come in without the password, as our own do. A world for our friends alone (FriendsOnly)
// is for ours and for nobody else's.
bool guests_friends_come_in() {
    return g_cfg.friends_list && !g_cfg.friends_only && (g_cfg.friends_join || g_cfg.password.empty()) && !g_free.world;
}
constexpr uint8_t kWorldRead = kWorldTold | kWorldInvaders | kWorldBonus;  // the part that has lines
// What holds in our world, for its guests; and in one that said `w`, the lines for its host and for a guest.
uint8_t world_told() {
    if (g_role != Role::Host) return 0;
    return static_cast<uint8_t>(kWorldTold | (g_cfg.allow_invaders ? kWorldInvaders : 0) | (g_cfg.invasion_bonus ? kWorldBonus : 0) |
                                (guests_friends_come_in() ? kWorldFriends : 0) | (static_cast<uint8_t>(g_rule) * 16) |
                                (g_fingers ? kWorldTaunt : 0));
}
const wchar_t* host_reads(uint8_t w) {
    if (w & kWorldInvaders) return w & kWorldBonus ? kMsgOpenBonus : kMsgOpenInvaders;
    return w & kWorldBonus ? kMsgOpenOffer : kMsgOpenCoop;
}
const wchar_t* guest_reads(uint8_t w) {
    if (w & kWorldInvaders) return w & kWorldBonus ? kMsgGuestBonus : kMsgGuestInvaders;
    return w & kWorldBonus ? kMsgGuestOffer : kMsgGuestCoop;
}
uint32_t region_told() { return game::standing() ? game::own_region() : 0; }
bool info_changed() {
    return g_sent_flags != condition() || g_sent_grace != game::last_grace() || g_sent_region != region_told() ||
           g_sent_world != world_told();
}

// A goodbye is said, ours or the host's: nothing more to tell.
bool parted() { return g_left_game || g_bye_heard; }

// As the host: how often a second the games tell where everybody is. In free play it goes by who is there now.
int our_rate() {
    if (!g_free.world || g_role != Role::Host) return g_cfg.net_rate;
    const int rate = freeplan::net_rate(g_cfg.net_rate, static_cast<int>(g_peers.size()) + 1);
    if (rate != g_free.rate) {
        g_free.rate = rate;
        LOG_INFO("[coop] Free play: %zu here: %d updates a second", g_peers.size() + 1, rate);
    }
    return rate;
}

void send_info() {
    if (parted()) return;
    InfoMsg m = message<InfoMsg>(kInfo);
    game::Place at;
    m.flags = g_sent_flags = condition();
    g_sent_grace = game::last_grace();
    m.at.map = 0xFFFFFFFF;
    if (!(m.flags & kInfoLoading) && game::own_place(&at)) {
        m.at.map = at.map;
        std::copy(at.pos, at.pos + 3, m.at.pos);
        m.at.angle = at.angle;
    }
    m.region = g_sent_region = region_told();
    m.level = static_cast<uint16_t>(game::own_level());
    wcsncpy_s(m.name, game::own_name().c_str(), _TRUNCATE);
    m.last_grace = g_sent_grace;
    const Peer* host = find(g_host);
    m.ping_ms = static_cast<int16_t>(host ? host->rtt_ms : g_role == Role::Host ? 0 : -1);
    m.net_rate = static_cast<uint8_t>(g_net_ready ? our_rate() : 0);
    m.world = g_sent_world = world_told();
    to_all(m);
    g_info_at = now();
}

void send_state() {
    if (g_role != Role::Host) return;
    StateMsg m = message<StateMsg>(kState);
    m.world = g_world;
    for (const Peer& p : g_peers) {
        if (m.count >= kPlayers) break;
        m.guest[m.count].id = p.id;
        m.guest[m.count].arrived = p.arrived ? 1 : 0;
        m.guest[m.count].is = p.role == Role::Invader ? kIsInvader : kIsGuest;
        ++m.count;
    }
    to_all_list(m, state_size(m.count));
}

// The game's frames of this player pass from here on, and their messages are heard.
Peer& add_peer(uint64_t id, Role role) {
    if (Peer* p = find(id)) return *p;
    g_links_to_close.erase(id);
    g_expected.erase(id);
    g_told_out.erase(id);
    g_let_go.erase(id);
    for (WayOut& w : g_ways_out) {
        if (w.id == id) w.id = 0;  // back within these seconds: the old end is not theirs any more
    }
    steam::admit(id);
    Peer p;
    p.id = id;
    p.role = role;
    p.invader = role == Role::Invader;
    p.name = steam::persona(id);
    p.last_seen = now();
    g_peers.push_back(p);
    return g_peers.back();
}

// Out of the session: our messages, our parts and what the game takes from the others (rests.cpp) know them no more. The
// game's frames pass a little longer, for the goodbye of the two games.
void show_out(uint64_t id) {
    WayOut* to = nullptr;
    for (WayOut& w : g_ways_out) {
        const uint64_t there = w.id;
        if (there == id || !there) {
            to = &w;
            if (there) break;
        } else if (!to || (to->id && w.since < to->since)) {
            to = &w;
        }
    }
    if (to->id && to->id != id && !to->shut) steam::dismiss(to->id);
    to->since = now();
    to->shut = to->sent_away = false;
    to->gone_at = game::session_member(id, nullptr) ? 0 : now();
    to->id = id;
}

void close_ways_out() {
    for (WayOut& w : g_ways_out) {
        const uint64_t id = w.id;
        if (!id) continue;
        if (!w.gone_at && !game::session_member(id, nullptr)) {
            w.gone_at = now();
            LOG_INFO("[coop] Session: the game has let go of %s, %.1f s after the goodbye", steam::tag(id).c_str(), now() - w.since);
        }
        if (!w.gone_at && !w.sent_away && now() - w.since > kWayOutHelp && game::session_state() == game::kHosting) {
            LOG_INFO("[coop] Session: %s is still in the game's session: sent away", steam::tag(id).c_str());
            game::send_away(id);  // their session library leaves by itself then, whatever their game does
            w.sent_away = true;
        }
        const bool late = now() - w.since > kWayOutMost;
        if (!w.shut && (late || (w.gone_at && now() - w.gone_at >= kWayOutAfter))) {
            if (!w.gone_at) {
                LOG_INFO("[coop] Session: the game still holds %s %.0f s after the goodbye; nothing passes any longer",
                         steam::tag(id).c_str(), kWayOutMost);
            }
            steam::dismiss(id);
            w.shut = true;
        }
        if (w.shut && w.gone_at) w.id = 0;
    }
}

enum class Gone { Left, Lost, Quiet };  // Quiet: nothing on the screen
void remove_peer(uint64_t id, Gone how, const char* why) {
    const auto it = std::find_if(g_peers.begin(), g_peers.end(), [id](const Peer& p) { return p.id == id; });
    if (it == g_peers.end()) return;
    const Peer p = *it;
    LOG_INFO("[coop] Session: %s is out (%s)", who(id).c_str(), why);
    if (!p.arrived) LOG_INFO("[coop] Session: they never got in; our link to them: %s", steam::link_queue(id).c_str());
    g_peers.erase(it);
    show_out(id);
    g_links_to_close[id] = now() + kLinkCloseAfter;
    if (how != Gone::Left && g_role == Role::Host) g_let_go.insert(id);
    if (g_begun) tell_parts_about(id, p.role, &Part::left);
    if (p.fall_told) how = Gone::Quiet;
    if (p.arrived && how != Gone::Quiet) say_of(p, how == Gone::Left ? kMsgLeft : kMsgLost);
}

// ---------------------------------------------------------------- the end of a session
void count_invasion();  // below: without its invaders an invasion is over
void free_session_ends();

void group_ends(const char* why);
void group_invade();
void group_tick();
void on_group(uint64_t from, const GroupMsg& m);
void on_group_ask(uint64_t from, const GroupAskMsg& m);

void finish(const std::wstring& line = {}) {
    if (!line.empty()) say(line);
    free_session_ends();
    g_home_line = false;
    parts_end();
    for (const Peer& p : g_peers) {
        g_links_to_close[p.id] = now() + kLinkCloseAfter;
        show_out(p.id);
    }
    if (g_host) g_links_to_close[g_host] = now() + kLinkCloseAfter;
    g_peers.clear();
    g_invited.clear();
    g_vouched.clear();
    g_rule = tome::Rule::Peace;
    g_hand = g_fingers = false;
    g_held = Held{};
    g_door_asked.clear();
    if (g_lobby) steam::leave_lobby(g_lobby);
    if (g_role == Role::Invader && g_knock.lobby) g_invaded = {g_knock.lobby, g_host, now()};
    if (g_role == Role::Host) count_invasion();
    if (g_ahead.on) ahead_ends();
    g_lobby = g_host = 0;
    ++g_ticket;
    g_role = Role::None;
    g_up = g_hidden = g_left_game = g_bye_heard = false;
    g_view = invasion::View{};
    g_wanted.clear();
    g_lobby_said.clear();
    g_home_at = g_move_at = g_again_at = 0;
    g_knock = Knock{};
    g_pings.clear();
    set_step(Step::Idle);
}

void finish(const std::vector<std::wstring>& lines) {
    finish(lines.empty() ? std::wstring() : lines[0]);
    for (size_t i = 1; i < lines.size(); ++i) say(lines[i]);
}

// Our own leave of the game's session. The rules let the game's own code run from here on, so they are told first.
void leave_the_game() {
    g_left_game = true;
    rules::state().leaving = true;
    game::leave_session();
}

// The game's sessions need its session library signed in to Steam, which the cut-off allows from here on (cutoff.h).
// False: refused for good or for now; the cut-off's own line says why.
bool sign_in() { return cutoff::allow_steam_sessions() && cutoff::steam_sign_in(); }

// ---------------------------------------------------------------- how an invasion stands, in every game
bool counts_invaders() { return g_role == Role::Host ? g_step == Step::Hosting : visiting() && g_step == Step::InWorld; }

void outcome_is(const invasion::View& v) {
    const bool invader = g_role == Role::Invader, ours = (v.outcome == Outcome::Won) == invader;
    LOG_INFO("[coop] Invasion %u: %s; %d defeated%s", v.number,
             v.outcome == Outcome::Won ? "the invaders have won" : "every invader is down", v.units,
             ours && g_cfg.invasion_rewards ? ": as many Rune Arcs for us" : "");
    if (ours && g_cfg.invasion_rewards) g_owed += v.units;
    if (!invader) return;
    say(v.outcome == Outcome::Won ? kMsgInvadeWon : kMsgInvadeLost);
    g_home_at = now() + (v.outcome == Outcome::Won ? invasion::kHomeAfterWin : kFallenHome);
}

void take_view(const invasion::View& v) {
    const invasion::View old = g_view;
    g_view = v;
    g_view_at = now();
    if (!counts_invaders()) return;
    const uint64_t self = steam::self();
    const bool same = old.number == v.number;
    if (v.on && (!same || !old.on)) {
        g_rest_said = v.seconds >= invasion::kRestOpen ? 2 : v.seconds >= invasion::kRestSoon ? 1 : 0;
        LOG_INFO("[coop] Invasion %u of this world begins", v.number);
    }
    // The co-op players hear of each other's deaths from team.cpp, which has no part in an invader's game.
    for (const invasion::Fighter& f : v.who) {
        const invasion::Fighter* before = same ? old.find(f.id) : nullptr;
        Peer* p = find(f.id);
        if (f.fell && before && !before->fell && p && f.id != self && (f.invader || g_role == Role::Invader)) {
            say_of(*p, kMsgDied);
            p->fall_told = f.invader;
        }
        const bool in = f.fights && !f.invader && f.id == self;
        if (in && v.undecided() && !(before && before->fights)) LOG_INFO("[coop] Invasion %u: we are in the fight", v.number);
    }
    // (Who comes when it is decided has no part in it.)
    if (same && old.outcome == Outcome::None && v.outcome != Outcome::None) outcome_is(v);
    const int rest = !v.undecided() ? 0 : v.seconds >= invasion::kRestOpen ? 2 : v.seconds >= invasion::kRestSoon ? 1 : 0;
    if (rest <= g_rest_said) return;
    g_rest_said = rest;
    if (g_role == Role::Invader) {
        say(rest == 1 ? kMsgRestSoonInvader : kMsgRestOpenInvader);
    } else if (rest == 2) {
        say(kMsgRestOpen);
    }
}

void look_around() {
    if (now() - g_looked_at < kInfoEvery) return;
    g_looked_at = now();
    g_closed = game::standing() && !game::invaders_may_come();
}

void pay() {
    if (!g_owed || g_role == Role::Invader || now() < g_pay_at || !game::standing() || game::down()) return;
    const bool given = game::give_rune_arcs(g_owed);
    LOG_INFO("[coop] Invasion: %d Rune Arc(s): %s", g_owed, given ? "given" : "NOT given; tried again later");
    if (given) g_owed = 0;
    g_pay_at = given ? 0 : now() + kPayAgain;
}

// ---------------------------------------------------------------- host: invaders
bool takes_invaders() { return g_cfg.allow_invaders; }  // (AllowInvaders alone decides, whoever may join)
// Friends knock at us directly. The lobby is for the searches: of who has our password, and of invaders.
bool has_lobby() { return !g_cfg.friends_only || takes_invaders(); }
int coop_players() {
    return 1 + static_cast<int>(std::count_if(g_peers.begin(), g_peers.end(), [](const Peer& p) { return !p.invader; }));
}
int invaders() { return static_cast<int>(g_peers.size()) + 1 - coop_players(); }
// The players our session can hold now. Every game in it needs room for all of them: one with less keeps the session at its own
// number for as long as it is there.
int holds() {
    int n = g_cfg.max_players;
    for (const Peer& p : g_peers) n = std::min(n, p.room);
    return n;
}
// Is there a game's own table with a place for everybody here? A place is a player's as long as they are in the session, also when
// others with a lower one have gone: then a game with room for six has none for them, however few are left.
bool has_places(int room) { return room > players::kGamePlayers || !g_last_place || g_last_place() < players::kGamePlayers; }
// How many more invaders there is room for, beside the places kept for others than `id`.
int places_for_invaders(uint64_t id = 0) {
    const int all = holds() - 1 - static_cast<int>(g_peers.size()), theirs = coop_players() + std::max(1, g_cfg.extra_invaders) - invaders();
    return std::max(0, std::min(all, theirs) - kept_from(id));
}
bool room_for_invader(uint64_t id = 0) { return places_for_invaders(id) > 0; }

std::vector<invasion::Prey> prey() {
    std::vector<invasion::Prey> all;
    invasion::Prey me;
    me.id = steam::self();
    me.level = game::own_level();
    me.stands = game::standing() && !game::down();
    me.boss = g_boss_fight;
    me.closed = g_closed;
    all.push_back(me);
    for (const Peer& p : g_peers) {
        if (p.invader || !p.arrived) continue;
        all.push_back({p.id, p.soul_level, !p.loading && !p.down && p.map != -1, p.boss_fight, p.closed});
    }
    return all;
}
uint64_t choose_prey(const Wanted& w, uint64_t but) {
    std::vector<uint64_t> of = invasion::may_hunt(prey(), w.level, g_cfg.invader_level_gap);
    of.erase(std::remove_if(of.begin(), of.end(), [&](uint64_t id) { return std::count(w.no_use.begin(), w.no_use.end(), id) != 0; }), of.end());
    return invasion::choose(of, but, g_random);
}

Place wire(const game::Place& p) {
    Place w{};
    w.map = p.map;
    std::copy(p.pos, p.pos + 3, w.pos);
    w.angle = p.angle;
    return w;
}
game::Place from_wire(const Place& w) {
    game::Place p;
    p.map = w.map;
    std::copy(w.pos, w.pos + 3, p.pos);
    p.angle = w.angle;
    return p;
}

float metres_apart(const game::Place& a, const game::Place& b) {
    const auto spot = [](const game::Place& p) { return invasion::Spot{p.map, {p.pos[0], p.pos[1], p.pos[2]}}; };
    const float m = invasion::metres(spot(a), spot(b));
    return m >= 0 ? m : game::metres(a, b);
}
// Where a player of our session stands, as the host knows it.
bool place_of(uint64_t id, game::Place* at) {
    if (id == steam::self()) return game::own_place(at);
    const Peer* p = find(id);
    if (!p || p->map == -1) return false;
    at->map = static_cast<uint32_t>(p->map);
    std::copy(p->pos, p->pos + 3, at->pos);
    at->angle = 0;
    return true;
}
float metres_between(uint64_t one, uint64_t other) {
    game::Place a, b;
    return place_of(one, &a) && place_of(other, &b) ? metres_apart(a, b) : -1;
}

// In the hunted player's game: one of the game's invasion spots near them, and where they stand themselves.
Found find_place(game::Place* at, game::Place* stands) {
    if (!game::standing() || game::down() || !game::own_place(stands)) return Found::Nothing;
    if (game::invasion_spot(false, at)) return Found::Spot;
    if (game::invasion_spot(true, at)) return Found::AnySpot;
    return Found::Beside;
}
// The host decides: at that spot, if it is near enough to one of the co-op players, whoever that is; else beside the hunted.
void settle(Wanted& w, Found how, const game::Place& at, const game::Place& stands) {
    w.how = how;
    w.at = stands;
    w.found_at = now();
    if (how != Found::Spot && how != Found::AnySpot) return;
    float least = metres_apart(at, stands);
    const auto also = [&](uint64_t id) {
        game::Place p;
        const float m = place_of(id, &p) ? metres_apart(at, p) : -1;
        if (m >= 0 && (least < 0 || m < least)) least = m;
    };
    also(steam::self());
    for (const Peer& p : g_peers) {
        if (!p.invader && p.arrived) also(p.id);
    }
    if (least >= 0 && least <= invasion::kSpotMost) {
        w.at = at;
        return;
    }
    w.how = Found::Beside;
    LOG_INFO("[coop] Invasion: the spot that was found (%s) is %s from every co-op player, more than %.0f m: beside %s",
             game::map_name(at.map).c_str(), least < 0 ? "too far to tell" : (std::to_string(static_cast<int>(least)) + " m or more").c_str(),
             invasion::kSpotMost, who(w.hunted).c_str());
}

// The game of the player who is to be hunted looks for the place: the spots are those of its own loaded maps. `prefer`:
// this player if they can be hunted; `but`: them only if there is nobody else. False: nobody can be hunted.
bool look_for_place(Wanted& w, uint64_t prefer, uint64_t but) {
    for (;;) {
        const std::vector<uint64_t> may = invasion::may_hunt(prey(), w.level, g_cfg.invader_level_gap);
        const bool good = prefer && std::count(may.begin(), may.end(), prefer) && !std::count(w.no_use.begin(), w.no_use.end(), prefer);
        w.hunted = good ? prefer : choose_prey(w, but);
        w.number = ++g_place_number;
        w.asked_at = now();
        w.how = Found::Nothing;
        if (!w.hunted) return false;
        if (w.hunted != steam::self()) {
            PlaceAskMsg m = message<PlaceAskMsg>(kPlaceAsk);
            m.number = w.number;
            steam::send(w.hunted, &m, sizeof(m));
            return true;
        }
        game::Place at, stands;
        const Found how = find_place(&at, &stands);
        if (how != Found::Nothing) {
            settle(w, how, at, stands);
            return true;
        }
        w.no_use.push_back(w.hunted);
    }
}
Wanted* wanted(uint64_t invader) {
    for (Wanted& w : g_wanted) {
        if (w.invader == invader) return &w;
    }
    return nullptr;
}
void forget_wanted(uint64_t invader) {
    g_wanted.erase(std::remove_if(g_wanted.begin(), g_wanted.end(), [&](const Wanted& w) { return w.invader == invader; }), g_wanted.end());
}

void on_place(uint64_t from, const PlaceMsg& m) {
    for (Wanted& w : g_wanted) {
        if (w.hunted != from || w.number != m.number || w.how != Found::Nothing) continue;
        if (m.how == 0 || m.how > static_cast<uint8_t>(Found::AnySpot)) {
            w.no_use.push_back(from);
            w.asked_at = -1000;  // (places_tick asks another)
            return;
        }
        settle(w, static_cast<Found>(m.how), from_wire(m.at), from_wire(m.stands));
    }
}

void send_move(Peer& invader, const Wanted* w) {
    MoveMsg m = message<MoveMsg>(kMove);
    if (w) {
        m.go = 1;
        m.at = wire(w->at);
        if (w->asked_for) ++invader.moves;
        invader.hunted = w->hunted;
        invader.carried = false;
        g_invasion.hunts(invader.id, w->hunted);
        LOG_INFO("[coop] Invasion: %s goes near %s: to %s, %s", who(invader.id).c_str(), who(w->hunted).c_str(),
                 game::map_name(w->at.map).c_str(), invasion::found_name(w->how));
    }
    m.left = static_cast<uint8_t>(std::max(0, invasion::kMostMoves - invader.moves));
    steam::send(invader.id, &m, sizeof(m));
}

void places_tick() {
    for (size_t i = 0; i < g_wanted.size(); ++i) {
        Wanted& w = g_wanted[i];
        Peer* const invader = find(w.invader);
        const bool there = w.hunted == steam::self() || find(w.hunted);
        bool drop = w.here && !invader;
        if (!drop && w.how != Found::Nothing && w.here) {
            send_move(*invader, &w);
            drop = true;
        } else if (!drop && w.how != Found::Nothing) {
            drop = now() - w.found_at > kPlaceKeep;  // they have stopped knocking, or the hunted player has moved on
        } else if (!drop && (!there || now() - w.asked_at > kPlaceWait)) {
            const Peer* p = find(w.hunted);
            game::Place stands;
            if (p && !p->loading && place_of(p->id, &stands) && !std::count(w.no_use.begin(), w.no_use.end(), w.hunted)) {
                settle(w, Found::Beside, {}, stands);  // no answer in all that time: where we last heard of them
            } else {
                w.no_use.push_back(w.hunted);
                drop = !look_for_place(w, 0, 0);
                if (drop && w.here && w.asked_for) send_move(*invader, nullptr);
            }
        }
        if (drop) g_wanted.erase(g_wanted.begin() + static_cast<std::ptrdiff_t>(i--));
    }
}

// Home, and nobody has won.
void send_home(Peer& invader, ByeReason why) {
    if (invader.sent_home_at) return;
    invader.sent_home_at = now();
    forget_wanted(invader.id);
    LOG_INFO("[coop] Invasion: %s is sent home (%s)", who(invader.id).c_str(),
             why == kByeBoss     ? "a boss fight, and nobody else to hunt"
             : why == kByeRest   ? "a rest"
             : why == kByeMemory ? "a Memory of Grace"
                                 : "it is over");
    send_bye(invader.id, why);
}
// True: there was one to send.
bool send_all_home(ByeReason why) {
    bool any = false;
    for (Peer& p : g_peers) {
        if (!p.invader || p.sent_home_at) continue;
        send_home(p, why);
        any = true;
    }
    return any;
}
// Host. As the Darksign in the other editions: whoever of the party uses it, every invader goes home, in the first minutes of
// an invasion too.
void memory_sends_home() {
    if (g_free.world) return;  // (there it takes its user alone, and invaders go when they like)
    if (!send_all_home(kByeMemory)) return;
    say(kMsgMemorySends);
    const SimpleMsg m = message<SimpleMsg>(kMemory);
    for (const Peer& p : g_peers) {
        if (!p.invader && p.arrived) steam::send(p.id, &m, sizeof(m));
    }
}

// The player an invader hunts has gone, fights a boss, or was carried off by a scene or a warp (a travel by the map is no
// such thing: for that the invader has the orb). If somebody else of the fight is near, the hunt goes on with them;
// else the invader is taken along, or to another player.
void follow_the_hunted() {
    if (!g_view.undecided()) return;
    const std::vector<invasion::Prey> all = prey();
    for (Peer& i : g_peers) {
        if (!i.invader || !i.arrived || i.loading || i.down || i.sent_home_at || wanted(i.id)) continue;
        const auto h = std::find_if(all.begin(), all.end(), [&](const invasion::Prey& p) { return p.id == i.hunted; });
        const bool gone = h == all.end(), carried = !gone && i.carried;
        const bool boss = !gone && h->boss;
        if ((!gone && !boss && !carried) || (carried && !boss && !h->stands) || now() < i.look_at) continue;
        i.look_at = now() + 1.0;
        const std::vector<uint64_t> may = invasion::may_hunt(all, i.soul_level, g_cfg.invader_level_gap);
        uint64_t near_one = 0;
        for (const invasion::Fighter& f : g_view.who) {
            if (f.invader || f.fell || !f.fights || !std::count(may.begin(), may.end(), f.id)) continue;
            const float m = metres_between(i.id, f.id);
            if (m >= 0 && m <= invasion::kNear) near_one = f.id;
        }
        if (near_one) {
            if (near_one != i.hunted) LOG_INFO("[coop] Invasion: %s hunts %s from now on", who(i.id).c_str(), who(near_one).c_str());
            i.hunted = near_one;
            i.carried = false;
            g_invasion.hunts(i.id, near_one);
            continue;
        }
        Wanted w;
        w.invader = i.id;
        w.level = i.soul_level;
        w.here = true;
        if (look_for_place(w, boss ? 0 : i.hunted, i.hunted)) {
            g_wanted.push_back(w);
        } else if (invasion::why_nobody(all) == invasion::Nobody::Boss) {
            send_home(i, kByeBoss);
        }  // (else somebody stands again soon)
    }
}
// This player's load is no travel and no death.
void carried_off(uint64_t id) {
    for (Peer& i : g_peers) i.carried = i.carried || (i.invader && i.hunted == id);
}

void on_again(Peer& invader) {
    if (!invader.invader || !invader.arrived || wanted(invader.id)) return;
    Wanted w;
    w.invader = invader.id;
    w.level = invader.soul_level;
    w.here = w.asked_for = true;
    if (g_view.undecided() && !invader.sent_home_at && invader.moves < invasion::kMostMoves && look_for_place(w, 0, invader.hunted)) {
        g_wanted.push_back(w);
    } else {
        send_move(invader, nullptr);
    }
}

void say_invasion() {
    InvasionMsg m = message<InvasionMsg>(kInvasion);
    const invasion::View& v = g_invasion.view();
    m.number = v.number;
    m.on = v.on ? 1 : 0;
    m.outcome = static_cast<uint8_t>(v.outcome);
    m.units = static_cast<uint8_t>(v.units);
    m.seconds = static_cast<uint16_t>(std::min(v.seconds, 65535.0));
    for (const invasion::Fighter& f : v.who) {
        if (m.count >= kPlayers) break;
        m.who[m.count++] = {f.id, static_cast<uint8_t>((f.invader ? kWhoInvader : 0) | (f.fights ? kWhoFights : 0) |
                                                       (f.fell ? kWhoFell : 0) | (f.hunted ? kWhoHunted : 0))};
    }
    to_all_list(m, invasion_size(m.count));
    g_invasion_said_at = now();
}

// For the activity page: this world's invaders who came and who fell, and how often its players were defeated.
struct Fought {
    int arrived = 0, fallen = 0, lost = 0;
    std::set<uint64_t> here, down;  // of the invasion now
} g_fought;
void count_fights(const invasion::View& before, const invasion::View& v) {
    if (v.number != before.number) g_fought.here.clear(), g_fought.down.clear();
    for (const invasion::Fighter& f : v.who) {
        if (!f.invader) continue;
        if (g_fought.here.insert(f.id).second) ++g_fought.arrived;
        if (f.fell && g_fought.down.insert(f.id).second) ++g_fought.fallen;
    }
    if (before.outcome != Outcome::Won && v.outcome == Outcome::Won) ++g_fought.lost;
}

void count_invasion() {
    std::vector<invasion::Someone> here;
    here.push_back({steam::self(), false, game::standing() && !game::down(), game::down(), g_boss_fight});
    for (const Peer& p : g_peers) {
        if (p.arrived) here.push_back({p.id, p.invader, !p.loading && !p.down && p.map != -1, p.down, p.boss_fight});
    }
    const invasion::View before = g_invasion.view();
    const bool changed = g_invasion.tick(now(), here, &metres_between);
    const invasion::View& v = g_invasion.view();
    count_fights(before, v);
    if (before.outcome == Outcome::None && v.outcome != Outcome::None) g_outcome_at = now();
    if (changed || (v.on && now() - g_invasion_said_at >= kInfoEvery)) say_invasion();
    if (changed || v.on) take_view(v);
    if (!before.on || v.on) return;
    const bool cooldown = g_cfg.invasion_cooldown_s > 0 && !g_fingers;
    g_invade_open_at = cooldown ? now() + g_cfg.invasion_cooldown_s : 0;
    LOG_INFO("[coop] Invasion %u: the last invader has gone after %.0f s; the next may come %s", v.number, v.seconds,
             cooldown ? ("in " + std::to_string(g_cfg.invasion_cooldown_s) + " s (InvasionCooldown)").c_str() : "at once");
}

// An invader's blocks go to the co-op players who have them too.
void pass_on_blocks() {
    if (now() < g_blocks_at) return;
    g_blocks_at = now() + 1;
    std::vector<invasion::Held> held;
    for (const Peer& p : g_peers) {
        if (!p.invader) continue;
        const std::vector<invasion::Held> theirs = game::blocks_of(p.id);
        held.insert(held.end(), theirs.begin(), theirs.end());
    }
    const auto stands = [](uint64_t id) {
        if (id == steam::self()) return game::standing();
        const Peer* p = find(id);
        return p && !p->invader && p->arrived && !p->loading;
    };
    for (const auto& b : g_blocks.pass_on(now(), held, stands)) {
        const bool is = game::give_block(b.first, b.second);
        LOG_INFO("[coop] Invasion: %s was an invader's: %s", game::map_name(b.first).c_str(),
                 !is ? "it could not be given to a co-op player" : b.second == steam::self() ? "it is ours now" : ("now " + who(b.second) + " owns it").c_str());
    }
}

void invasion_tick() {
    if (!g_up) return;
    count_invasion();
    places_tick();
    follow_the_hunted();
    pass_on_blocks();
    std::vector<uint64_t> out;
    for (Peer& p : g_peers) {
        if (!p.invader || !p.arrived) continue;
        const bool overdue = g_view.on && g_view.outcome != Outcome::None && now() - g_outcome_at > kOverdue;
        const bool late = g_view.on && g_view.outcome != Outcome::None && p.arrived_at > g_outcome_at;
        if (overdue || late) send_home(p, kByeOut);
        if (p.sent_home_at && now() - p.sent_home_at > kSentHome) out.push_back(p.id);
    }
    for (uint64_t id : out) {
        remove_peer(id, Gone::Left, "an invader who did not go home by themselves");
        g_let_go.insert(id);
        game::send_away(id);
    }
    if (!out.empty()) send_state();
}

// A value of our lobby. What counts is what the lobby says (asked every second), not what we have written: Steam may refuse a
// value, and it sends a lobby's values as one set, so that an older set which arrives late takes a newer value back.
void put(const char* key, const std::string& value) {
    const std::string is = steam::lobby_data(g_lobby, key);
    if (is == value) return;
    const auto said = g_lobby_said.find(key);
    const bool lost = said != g_lobby_said.end() && said->second == value;
    g_lobby_said[key] = value;
    const bool taken = steam::set_lobby_data(g_lobby, key, value.c_str());
    if ((lost || !taken) && ++g_lobby_again <= 5) {  // (never the values: the password's key is among them)
        LOG_INFO("[coop] Session: \"%s\" of our lobby %s; we write it again", key, taken ? "had lost what we wrote" : "is refused by Steam");
    }
}

// What a search for a world to invade reads. (A test's worlds are for the invaders of its own realm.)
std::string invaders_word() { return g_cfg.free_realm.empty() ? "1" : "1/" + g_cfg.free_realm; }
void say_to_invaders() {
    put(kLobbyKeyInvade, takes_invaders() ? invaders_word() : "0");
    if (!takes_invaders()) return;
    const std::vector<invasion::Prey> all = prey();
    std::string levels;
    for (const invasion::Prey& p : all) {
        if (p.level > 0) levels += (levels.empty() ? "" : ",") + std::to_string(p.level);
    }
    const bool boss = invasion::may_hunt(all, 0, levelcap::kGapOff).empty() && invasion::why_nobody(all) == invasion::Nobody::Boss;
    const double left = g_invade_open_at - now();
    const uint32_t clock = left > 0 ? steam::server_time() : 0;
    static double told_for = 0;  // (the end of the cooldown does not move with the clock's own steps)
    static std::string until = "0";
    if (!clock) {
        until = "0";
        told_for = 0;
    } else if (told_for != g_invade_open_at) {
        until = std::to_string(clock + static_cast<uint32_t>(left + 1));
        told_for = g_invade_open_at;
    }
    put(kLobbyKeyInvadeRoom, std::to_string(places_for_invaders()));
    put(kLobbyKeyInvadeNow, boss ? "boss" : room_for_invader() ? "open" : "full");
    put(kLobbyKeyLevels, levels);
    put(kLobbyKeyGap, levelcap::gap_text(g_cfg.invader_level_gap));
    put(kLobbyKeyCooldown, until);
    put(kLobbyKeyFingers, g_fingers && !g_free.world ? "1" : "0");
}

// What a search for a free play world reads.
void say_to_free_players() {
    freeplan::World& w = g_free.ours;
    if (!w.beat || now() - g_free.beat_at >= freeplan::kBeatEvery) {
        w.beat = steam::server_time();
        g_free.beat_at = now();
    }
    w.players = 1 + static_cast<int>(g_peers.size());
    w.room = holds();
    put(kLobbyKeyFreeWorld, freeplan::words(w));
    put(kLobbyKeyFree, "1");
}

void say_in_lobby() {
    if (!g_lobby) return;
    g_said_in_lobby_at = now();
    static uint64_t lobby = 0;
    if (lobby != g_lobby) g_lobby_said.clear(), g_lobby_again = 0;
    lobby = g_lobby;
    say_to_invaders();
    if (g_free.world) say_to_free_players();
    put(kLobbyKeyPassword, g_free.world ? g_free.key : g_key);
    put(kLobbyKeyProtocol, std::to_string(kProtocol));
    put(kLobbyKeyMod, g_mod);
    put(kLobbyKeyPlayers, openworlds::fill(1 + static_cast<int>(g_peers.size()), holds()));
    put(kLobbyKeyFriendsOnly, g_cfg.friends_only && !g_free.world ? "1" : "0");
    put(kLobbyKeyWorld, g_hidden ? "0" : "1");  // (the last: searches find the lobby by it)
}

// ---------------------------------------------------------------- host
void free_opening();
void free_host_quits();
void free_begins();
void free_ends(const char* why);
void free_open();
void open_lobby() {
    const uint32_t ticket = g_ticket;
    steam::create_lobby(lobby_room(g_cfg.room), [ticket](bool ok, uint64_t lobby) {
        if (ticket != g_ticket) {
            if (ok) steam::leave_lobby(lobby);
            return;
        }
        if (!ok) {
            if (g_step == Step::Opening) finish(kMsgHostTimeout);
            return;  // (a lobby that was lost: the check tries again)
        }
        g_lobby = lobby;
        g_hidden = false;
        say_in_lobby();
        LOG_INFO("[coop] Session: our lobby is open (%s)", g_free.world ? "a free play world" : g_cfg.friends_only ? "for invaders; who joins is our Steam friend or invited"
                                                           : g_cfg.password.empty() ? "no password" : "with a password");
        if (g_step == Step::Opening) set_step(Step::Hosting);
    });
}

worldwords::Kind our_kind() {
    return g_free.world                                  ? worldwords::Kind::Free
           : g_cfg.friends_only                          ? worldwords::Kind::Friends
           : g_cfg.password.empty()                      ? worldwords::Kind::Open
           : g_cfg.friends_list && g_cfg.friends_join    ? worldwords::Kind::PasswordFriends
                                                         : worldwords::Kind::Password;
}

void free_world_up() {
    if (g_free.opened_at) return;  // (only the game's session is new)
    say(g_free.been ? kMsgFreeOurs : worldwords::opened(our_kind()));
    if (!g_free.been) say(kMsgFreeBonus);
    g_free.been = true;
    g_free.opened_at = now();
}

void session_up() {
    g_up = true;
    g_world = std::random_device{}();
    LOG_INFO("[coop] Session: the game hosts its session; our world is open");
    g_invasion = invasion::Host{};
    g_fought = Fought{};
    g_blocks = invasion::Blocks{};
    g_blocks_at = 0;
    g_view = invasion::View{};
    parts_begin(Role::Host);
    if (g_free.world) return free_world_up();
    say(worldwords::opened(our_kind()));
    say(host_reads(world_told()));
}

void session_down(const char* why) {
    LOG_INFO("[coop] Session: the game's session is gone (%s); %zu player(s) were in it", why, g_peers.size());
    g_up = false;
    std::vector<uint64_t> ids;
    for (const Peer& p : g_peers) ids.push_back(p.id);
    for (uint64_t id : ids) {
        send_bye(id, kByeCloses);  // their games go home by themselves; this says why
        remove_peer(id, Gone::Quiet, "the host's session ended");
    }
    count_invasion();  // (an invasion is over with it, and its cooldown runs)
    g_wanted.clear();
    parts_end();
}

// The game's own session, as long as our lobby is open. It ends with every way to the title and is made again in the next
// world of ours. The game can make one only in a loaded world.
void keep_session() {
    const int state = game::session_state();
    if (state == game::kHosting) {
        if (!g_up && game::invitation(g_invitation)) session_up();
        g_no_session_since = 0;
        return;
    }
    if (g_up) {
        session_down(state == game::kLeaving ? "the game leaves it" : "it is not hosted any more");
        if (state != game::kLeaving) {
            g_create_at = now();
            g_create_pause = kCreateAgain;
        }
    }
    // (On the way into a fight at a sign the game closes a session with nobody else in it, and the old world still stands for a
    // moment. One made then ends the load's state 7. By that state the game makes us an invader there and the world another's:
    // without it we came in as ourselves, and in Enir-Ilim, where Leda's people wait, no weapon worked.)
    if (!game::standing() || !game::own_world() || game::sign_begins() || state == game::kLeaving) {
        g_no_session_since = 0;
        return;
    }
    if (!g_no_session_since) g_no_session_since = now();
    if (now() - g_no_session_since > kCreateMax) return finish(kMsgHostTimeout);
    if (now() - g_create_at < (state == game::kCreating ? kJoinMax : g_create_pause)) return;
    if (cutoff::sign_in_state() != 2) {
        // 0 again after every return to the title: the game stops the sign-in there and does not start it again. (A failed
        // one is tried again by the cut-off.)
        if (cutoff::sign_in_state() == 0) sign_in();
        return;
    }
    g_create_at = now();
    if (state != game::kNoSession) game::abort_session();
    // (For as many as the game has room for: MaxPlayers can change while the world is open, and is asked at every knock.)
    const bool asked = game::create_session(g_cfg.room);
    g_create_pause = asked ? kCreateAgain : kCreateEvery;
    LOG_INFO("[coop] Session: the game is asked for a session of %d (MaxPlayers %d): %s", g_cfg.room, g_cfg.max_players,
             asked ? "it makes one" : "REFUSED");
}

// What stands in the way of letting somebody in at this moment, null when nothing does. Each of these passes by itself:
// the joiner knocks again. During a trip nobody comes in: the game sends a member away who joins while no world is loaded.
// Nobody is set down beside a host who fights a boss, or has fallen and watches such a fight (as in the other editions): the
// guest comes in when it is over. A guest's fight holds nobody up, for who joins comes to the host. An invader has a place of
// their own.
bool boss_holds() {
    return g_boss_fight ||
           (game::down() && std::any_of(g_peers.begin(), g_peers.end(), [](const Peer& p) { return !p.invader && p.boss_fight && !p.elsewhere; }));
}
const char* not_now(bool invader) {
    if (!g_up) return "the game's session is not up yet";
    if (game::on_trip() || !game::standing()) return "a load of ours";
    // A fight begun at a sign: the game would give them that person's empty world for ours, and a place in it.
    if (!game::own_world() || game::sign_begins()) return "we are in the world of one of its people";
    for (const Peer& p : g_peers) {
        if (!p.member) return "another player is on the way in";
    }
    // (With more than six the game's records and ours are to agree on who has which place.)
    if (g_cfg.room > players::kGamePlayers && game::session_members().size() > g_peers.size() + 1) {
        return "the game has not let go of a player who has left";
    }
    if (!invader && boss_holds()) return "we fight a boss";
    return nullptr;
}

bool in_our_lobby(uint64_t id) {
    if (!g_lobby) return false;
    const std::vector<uint64_t> all = steam::lobby_members(g_lobby);
    return std::find(all.begin(), all.end(), id) != all.end();
}
// On our Steam friends list at this moment, and we show it that we play (friends.h).
bool known_friend(uint64_t id) { return g_cfg.friends_list && steam::is_friend(id); }
// A co-op guest of ours has said that this is a Steam friend of theirs, and is still here.
bool vouched(uint64_t id) {
    const auto it = g_vouched.find(id);
    if (it == g_vouched.end() || now() >= it->second.until || !guests_friends_come_in()) return false;
    const Peer* by = find(it->second.by);
    return by && !by->invader && by->arrived;
}
// The first of a group is let in: everybody here is warned of all of them, once.
void group_comes(uint64_t id) {
    if (!std::exchange(g_held.warned, g_held.who.size()) && g_held.who.size() > 1) {
        say(kMsgGroupComing, std::to_wstring(g_held.who.size()));
        GroupMsg m = message<GroupMsg>(kGroup);
        m.what = kGroupComes;
        m.value = static_cast<uint16_t>(g_held.who.size());
        for (const Peer& p : g_peers) {
            if (!p.invader && p.arrived) steam::send(p.id, &m, sizeof(m));
        }
    }
    g_held.who.erase(std::find(g_held.who.begin(), g_held.who.end(), id));
}
// Our group's players come back into our world after the invasion, whatever it asks of others.
bool comes_back(uint64_t id) { return g_group.phase == Group::Phase::Back && g_group.lead && in_group(id); }
// The world without a password and not for friends alone is everybody's.
bool friends_come_in() { return g_cfg.friends_only || g_cfg.friends_join || g_cfg.password.empty(); }
std::string password_now() { return g_free.world ? freeplan::password(g_cfg.free_realm) : g_cfg.password; }
bool proves_password(uint64_t from, const uint8_t* given) {
    if (g_cfg.friends_only) return false;  // no password opens it
    uint8_t proof[joinproof::kBytes];
    joinproof::make(password_now(), steam::self(), from, proof);
    return joinproof::same(proof, given);
}
bool proves_password(uint64_t from, const HelloMsg& m) { return proves_password(from, m.proof); }

// kCome: the joiner's game has the same data and maps as ours.
WelcomeStatus same_game(const HelloMsg& m) {
    uint32_t version = 0;
    uint8_t hash[32];
    int maps = 0;
    if (!game::regulation(&version, hash)) return kWait;
    if (version != m.regulation || std::memcmp(hash, m.regulation_hash, sizeof(hash)) != 0) return kRegulationOther;
    if (!game::map_list(hash, &maps)) return kWait;  // no world is loaded
    if (std::memcmp(hash, m.maps_hash, sizeof(hash)) != 0) {
        return maps > m.maps ? kMapsMissing : maps < m.maps ? kMapsMore : kRegulationOther;
    }
    return kCome;
}
WelcomeStatus room_for(uint64_t from, const HelloMsg& m) {
    const int players = 2 + static_cast<int>(g_peers.size());
    if (players + kept_from(from) > holds()) return kFull;
    if (players > m.max_players || !has_places(m.max_players)) return kNoRoomForUs;
    return not_now(m.as == kAsInvader) ? kWait : kCome;
}

WelcomeStatus judge(uint64_t from, const HelloMsg& m) {
    if (m.protocol != kProtocol || m.game != kGameER) return kProtocolOther;
    // (Into a free play world comes whoever has put their own save away, and says so by its word: a friend too.)
    const bool as_friend = !g_free.world && ((known_friend(from) && (friends_come_in() || g_invited.count(from))) || vouched(from) || comes_back(from));
    if (!as_friend && !proves_password(from, m)) return kPassword;
    if (g_free.world && (steam::is_blocked(from) || m.max_players < g_cfg.max_players)) return kNoRoomForUs;  // (freeplan.h, fit)
    const WelcomeStatus same = same_game(m);
    return same == kCome ? room_for(from, m) : same;
}

// An invader needs no password. `value`: WelcomeMsg's. kCome: `at` is where they appear.
WelcomeStatus judge_invader(uint64_t from, const HelloMsg& m, uint16_t* value, game::Place* at) {
    if (m.game != kGameER) return kProtocolOther;
    if (!takes_invaders() || steam::is_blocked(from)) return kNoInvaders;  // (whom we have blocked is not told so)
    const WelcomeStatus same = same_game(m);
    if (same != kCome) return same;
    const std::vector<invasion::Prey> all = prey();
    const int cap = levelcap::cap(invasion::top_level(all), levelcap::clamp_gap(g_cfg.invader_level_gap));
    if (cap && m.level > cap) {
        *value = static_cast<uint16_t>(cap);
        return kLevelTooHigh;
    }
    const double left = g_invade_open_at - now();
    if (left > 0 && !held(from)) {
        *value = static_cast<uint16_t>(std::min(left + 1, 65535.0));
        return kCooldown;
    }
    const WelcomeStatus room = room_for(from, m);
    if (room != kCome && room != kWait) return room;
    if (!room_for_invader(from)) return kFull;
    if (invasion::may_hunt(all, m.level, g_cfg.invader_level_gap).empty()) {
        const invasion::Nobody why = invasion::why_nobody(all);
        forget_wanted(from);
        return why == invasion::Nobody::Boss ? kBossFight : why == invasion::Nobody::Closed ? kNoInvaders : kWait;
    }
    if (room == kWait || (g_view.on && !g_view.undecided())) return kWait;
    if (!wanted(from)) {
        Wanted w;
        w.invader = from;
        w.level = m.level;
        if (!look_for_place(w, held(from) ? g_held.hunted : 0, 0)) return kWait;
        g_wanted.push_back(w);
    }
    const Wanted* w = wanted(from);
    if (w->how == Found::Nothing) {
        *value = 1;
        return kWait;
    }
    *at = w->at;
    return kCome;
}

void on_hello(uint64_t from, const HelloMsg& m) {
    constexpr uint8_t kNoAnswer = 255;  // in g_told_status
    if (m.protocol == kProtocol && m.as > kAsInvader) return;
    const bool invader = m.protocol == kProtocol && m.as == kAsInvader;
    if (held(from)) g_held.until = std::min(std::max(g_held.until, now() + kGroupHoldFor), g_held.since + kGroupHoldMost);
    if (const Peer* p = find(from)) {
        // Our answer to an earlier knock of the same try may still be on its way: the same answer again.
        if (!p->arrived && !p->member && p->attempt == m.attempt && p->invader == invader) {
            steam::send(from, &p->welcome, static_cast<uint32_t>(welcome_size(p->welcome.others)));
            return;
        }
        // A new try: what was before it is over, here and in the game.
        remove_peer(from, Gone::Lost, "they knock again");
        game::send_away(from);
        send_state();
    }
    if (const auto v = g_vouched.find(from); v != g_vouched.end() && vouched(from)) v->second.until = now() + kVouchFor;
    // Any answer says that a world is here. It is for those who know that already: who found our lobby, who has the
    // password, our Steam friends, whom we tell ourselves, and a guest's friend, whom we have told through that guest. An
    // invader comes through the lobby and by no other way.
    if (!in_our_lobby(from) && (invader || (!known_friend(from) && !vouched(from) && !comes_back(from) && (m.protocol != kProtocol || !proves_password(from, m))))) {
        if (g_told_status.size() > 64) g_told_status.clear();
        uint8_t& told = g_told_status[from];
        if (told != kNoAnswer) {
            LOG_INFO("[coop] Session: %s knocks%s: no answer", steam::tag(from).c_str(),
                     invader ? " as an invader, past our lobby" : " and is no Steam friend of ours");
        }
        told = kNoAnswer;
        if (!g_links_to_close.count(from)) g_links_to_close[from] = now() + kLinkCloseAfter;
        return;
    }
    WelcomeMsg w = message<WelcomeMsg>(kWelcome);
    strncpy_s(w.mod, g_mod.c_str(), _TRUNCATE);
    wcsncpy_s(w.name, game::own_name().c_str(), _TRUNCATE);
    w.protocol = kProtocol;
    w.attempt = m.attempt;
    w.as = m.as;
    game::Place at;
    w.status = invader ? judge_invader(from, m, &w.value, &at) : judge(from, m);
    const char* wait = w.status == kWait ? not_now(invader) : nullptr;
    const bool for_a_boss = wait && !invader && boss_holds();
    if (for_a_boss) w.value = kWaitBoss;
    if (w.status == kWait && invader && !wait) wait = w.value ? "a place for them is looked for" : "nobody can be hunted at this moment";
    if (w.status == kCome && (game::session_member(from, nullptr) || (!invader && !game::own_place(&at)))) {
        w.status = kWait;
        wait = "the game has not let go of their last visit";
    }
    const uint8_t answer = static_cast<uint8_t>(w.status + (for_a_boss ? 100 : 0));  // (for the log a wait of its own)
    const auto told = g_told_status.find(from);
    if (told == g_told_status.end() || told->second != answer) {
        static const char* const kText[] = {"let in", "told to wait", "refused: full", "refused: another password",
                                            "refused: another protocol", "refused: other game data",
                                            "refused: their world has fewer maps", "refused: their world has more maps",
                                            "refused: their game holds fewer players", "refused: no invaders",
                                            "refused: invaded a short while ago", "refused: a boss fight",
                                            "refused: their level is too high"};
        LOG_INFO("[coop] Session: %s knocks%s: %s%s%s", steam::tag(from).c_str(), invader ? " as an invader" : "", kText[w.status],
                 w.status == kWait ? ", " : "", w.status == kWait ? (wait ? wait : "our world is not loaded") : "");
        if (g_told_status.size() > 64) g_told_status.clear();
        g_told_status[from] = answer;
    }
    if (w.status == kProtocolOther && m.game == kGameER && m.as == kAsCoop) {
        // (they read it too, in their own words: other_version; both must know, because either may be the one to update)
        static std::map<uint64_t, double> said;
        const auto last = said.find(from);
        if (last == said.end() || now() - last->second >= 60) {
            if (said.size() > 64) said.clear();
            said[from] = now();
            char mod[sizeof(m.mod) + 1] = {};
            std::memcpy(mod, m.mod, sizeof(m.mod));
            say(other_version_knocks(mod, m.protocol));
        }
    }
    if (w.status != kCome) {
        steam::send(from, &w, static_cast<uint32_t>(welcome_size(0)));
        return;
    }
    g_told_status.erase(from);
    w.world = g_world;
    std::memcpy(w.invitation, g_invitation, sizeof(w.invitation));
    w.at.map = at.map;
    std::copy(at.pos, at.pos + 3, w.at.pos);
    w.at.angle = at.angle;
    w.max_players = static_cast<uint8_t>(std::min<int>(g_cfg.room, m.max_players));  // (a game gets no number that it has no room for)
    w.invaders = takes_invaders() ? 1 : 0;
    for (const Peer& p : g_peers) {
        const uint8_t is = p.invader ? kIsInvader : kIsGuest;
        if (w.others < kListed) {
            w.other_is[w.others] = is;
            w.other[w.others] = p.id;
        } else {
            w.more[w.others - kListed] = {p.id, is};
        }
        if (++w.others == kPlayers) break;
    }
    const Role role = invader ? Role::Invader : Role::Guest;
    const bool of_group = held(from);
    if (of_group) group_comes(from);
    Peer& p = add_peer(from, role);
    p.welcomed_at = now();
    p.attempt = m.attempt;
    p.welcome = w;
    p.mod.assign(m.mod, strnlen(m.mod, sizeof(m.mod)));
    p.char_name.assign(m.name, wcsnlen(m.name, kNameLength));
    p.soul_level = m.level;
    p.room = m.max_players;
    if (p.room < g_cfg.max_players) {
        LOG_INFO("[coop] Session: the game of %s has room for %d players: no more come in while it is here", who(from).c_str(), p.room);
    }
    if (const Wanted* place = invader ? wanted(from) : nullptr) {
        p.hunted = place->hunted;
        g_invasion.hunts(from, place->hunted);
        if (of_group) g_held.hunted = place->hunted;
        LOG_INFO("[coop] Invasion: %s, level %d, comes near %s: to %s, %s", who(from).c_str(), m.level, who(place->hunted).c_str(),
                 game::map_name(place->at.map).c_str(), invasion::found_name(place->how));
        forget_wanted(from);
    }
    steam::send(from, &w, static_cast<uint32_t>(welcome_size(w.others)));
    send_state();  // the others' games may talk to theirs from here on
    tell_parts_about(from, role, &Part::joined);
}

void watch_guests() {
    if (!g_up) return;
    std::vector<std::pair<uint64_t, const char*>> gone;
    for (Peer& p : g_peers) {
        if (game::session_member(p.id, nullptr)) {
            if (!p.member) {
                LOG_INFO("[coop] Session: %s is in the game's session (%.1f s after our welcome)", who(p.id).c_str(),
                         now() - p.welcomed_at);
            }
            p.member = true;
            p.missing_since = 0;
        } else if (p.member && !p.missing_since) {
            p.missing_since = now();
        }
        if (p.missing_since && now() - p.missing_since > kGoneAfter) {
            gone.push_back({p.id, "the game has lost them"});
        } else if (!p.member && now() - p.welcomed_at > kOnTheWayMax) {
            gone.push_back({p.id, "they never came"});
        } else if (silent(p)) {
            LOG_INFO("[coop] Session: nothing was heard of %s for %.0f s (%s)", who(p.id).c_str(), now() - p.last_seen,
                     !p.arrived ? "on the way in" : p.loading ? "in a load" : "their game hangs, or the link is dead");
            gone.push_back({p.id, "nothing was heard of them"});
        }
    }
    for (const auto& g : gone) {
        send_bye(g.first, kByeOut);
        remove_peer(g.first, Gone::Lost, g.second);
        game::send_away(g.first);
    }
    if (!gone.empty()) send_state();
}

void watch_lobby() {
    // At the title there is no world to join; the lobby stays for the next one.
    const bool away = !game::in_game() && !game::loading();
    if (!away) {
        g_no_character_since = 0;
    } else if (!g_no_character_since) {
        g_no_character_since = now();
    }
    const bool hide = away && now() - g_no_character_since > kAwayHide;
    if (hide != g_hidden) {
        g_hidden = hide;
        if (g_lobby) {
            say_in_lobby();
            LOG_INFO("[coop] Session: our lobby is %s searches", hide ? "hidden from" : "shown to");
        }
    }
    if (!has_lobby()) return;
    if (now() - g_lobby_check_at < kLobbyCheck) return;
    g_lobby_check_at = now();
    if (!steam::online() || (g_lobby && steam::in_lobby(g_lobby))) return;
    LOG_INFO("[coop] Session: our lobby is gone (the connection to Steam was lost?): a new one");
    g_lobby = 0;
    ++g_ticket;  // an earlier try's answer would be a second lobby
    open_lobby();
}

void host_tick() {
    if (g_step == Step::Opening) {
        if (in_step() > kCreateMax) return finish(kMsgHostTimeout);
        if (g_free.world) free_opening();
        return;
    }
    if (g_step == Step::Closing) {
        if (!g_left_game) {
            const char* waits = part_not_ready(&Part::may_leave);
            if (in_step() < kCloseAfterBye || (waits && in_step() < kMayLeaveMax)) return;
            if (waits) LOG_INFO("[coop] Session: \"%s\" was not done in %.0f s; the world closes all the same", waits, kMayLeaveMax);
            leave_the_game();
            return;
        }
        const int state = game::session_state();
        const bool quiet = g_free.world || g_group.phase == Group::Phase::Close;
        if (state == game::kNoSession || state == game::kCreateFailed || in_step() > kLoadMax) finish(quiet ? std::wstring() : kMsgClosed);
        return;
    }
    if (g_free.world && game::quit_asked()) return free_host_quits();
    keep_session();
    if (g_role != Role::Host) return;
    watch_guests();
    invasion_tick();
    watch_lobby();
    if (now() - g_said_in_lobby_at >= kInfoEvery) {
#if FPSU_DIAGNOSTICS
        const auto from = std::chrono::steady_clock::now();
        say_in_lobby();
        static double longest = 0, all = 0;
        static int times = 0;
        const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
        longest = (std::max)(longest, took), all += took;
        if (++times == 60) {
            LOG_INFO("[diag] Session: what our lobby says was compared 60 times: %.3f ms each, the longest %.3f ms", all / times, longest);
            longest = all = times = 0;
        }
#else
        say_in_lobby();
#endif
    }
}

// ---------------------------------------------------------------- free play, as the host (the rest: below, after the messages)
// The vault is armed: from here on nothing reaches the save. `why`: for the log.
bool free_armed(const char* why) {
    if (freeplay::armed()) return true;
    if (freeplay::arming() == freeplay::Arming::None && game::standing() && game::own_world()) freeplay::arm(why);
    return false;
}
bool free_arming_failed() { return freeplay::arming() == freeplay::Arming::Failed; }

// False: the game has not loaded its data, or no world.
bool free_key_now() {
    uint32_t version = 0;
    uint8_t data[32], maps[32];
    int number = 0;
    if (!game::regulation(&version, data) || !game::map_list(maps, &number)) return false;
    g_free.key = freeplan::key(g_cfg.free_realm, version, data, maps);
    return true;
}

// Our world is opened once the vault is armed.
void free_opening() {
    if (g_free.lobby_asked) return;
    if (!free_armed("we open a free play world")) {
        if (free_arming_failed()) finish(kMsgFreeNoVault);
        return;
    }
    if (!free_key_now()) return;
    g_free.ours = freeplan::World{};
    g_free.ours.born = (std::max)(1u, steam::server_time());
    g_free.ours.tie = static_cast<uint32_t>(g_random());
    g_free.lobby_asked = true;
    open_lobby();
}

// Our world is over: at once for the searches of those who are sent home by it.
void free_close() {
    bye_to_all(kByeCloses);
    if (g_lobby) steam::leave_lobby(g_lobby);
    g_lobby = 0;
    ++g_ticket;
    set_step(Step::Closing);
}
// The player goes to the title: the game ends its session on the way there.
void free_host_quits() {
    LOG_INFO("[coop] Free play: we go to the title: our world closes, the others find the next one");
    free_close();
    g_left_game = true;
}

// Those of the lobbies found that `players` of us can go to now, the oldest first.
std::vector<freeplan::World> free_worlds(const std::vector<uint64_t>& found, int players, int room) {
    std::vector<freeplan::World> all;
    const uint32_t clock = steam::server_time();
    int full = 0, big = 0, dead = 0, passed = 0, other = 0;
    for (uint64_t l : found) {
        freeplan::World w;
        w.lobby = l;
        const auto until = g_free.passed.find(l);
        if (l == g_lobby) continue;
        if (steam::lobby_data(l, kLobbyKeyProtocol) != std::to_string(g_cfg.test_protocol ? static_cast<uint32_t>(g_cfg.test_protocol) : kProtocol) ||
            !freeplan::read(steam::lobby_data(l, kLobbyKeyFreeWorld), &w)) {
            ++other;
        } else if (until != g_free.passed.end() && now() < until->second) {
            ++passed;
        } else {
            switch (freeplan::fit(w, players, room, clock)) {
                case freeplan::Fit::Yes: all.push_back(w); break;
                case freeplan::Fit::Full: ++full; break;
                case freeplan::Fit::TooBig: ++big; break;
                case freeplan::Fit::Dead: ++dead; break;
            }
        }
    }
    std::sort(all.begin(), all.end(), &freeplan::older);
    if (!found.empty()) {
        LOG_INFO("[coop] Free play: %zu world(s) found; %zu with room for us, %d full, %d with room for more players than our game has, %d "
                 "passed over, %d of another version, %d with nobody in them", found.size(), all.size(), full, big, passed, other, dead);
    }
    g_free.full = all.empty() && full > 0;
    g_free.big = all.empty() && !full && big > 0;
    return all;
}

// A message with a list at its end: `least` is its size with the shortest one, and what did not come is 0.
template <typename T>
bool take_list(const uint8_t* data, uint32_t size, size_t least, T* out) {
    if (size < least) return false;
    *out = T{};
    std::memcpy(out, data, std::min<size_t>(size, sizeof(T)));
    return true;
}

// ---------------------------------------------------------------- met before the join
// The first word between two players takes Steam 3.6 to 4.1 s, in every game of ours. A joiner had one with the host, and behind it
// the game's join had one with the other guests. So that it is waited for once:
// - It begins as the item is raised, 1.2 s before it acts (look_ahead).
// - In the lobby, where words go through Steam's servers, the joiner proves its password; the host says there who is with it and
//   tells these who comes. Then all of them write to each other, before anybody is let in.
// An older game does not know these words: with it a join goes as before. An invader, who proves nothing, is told nobody.
void write_first(uint64_t id) {
    if (!id || id == steam::self() || find(id) || g_expected.size() >= 2 * kPlayers) return;
    g_expected[id] = g_links_to_close[id] = now() + kMeetFor;
    MeetMsg m = message<MeetMsg>(kMeet);
    m.what = kMeetOpen;
    steam::send(id, &m, static_cast<uint32_t>(meet_size(0)));
}

void meet_the_host(uint64_t lobby, uint64_t host) {
    write_first(host);
    MeetMsg m = message<MeetMsg>(kMeet);
    m.what = kMeetIn;
    m.who = steam::self();
    joinproof::make(password_now(), host, steam::self(), m.proof);
    steam::say_in_lobby(lobby, &m, static_cast<uint32_t>(meet_size(0)));
}

void on_lobby_word(uint64_t lobby, uint64_t from, const uint8_t* data, uint32_t size) {
    MeetMsg m;
    if (from == steam::self() || !take_list(data, size, meet_size(0), &m) || m.h.magic != kMagic || m.h.type != kMeet) return;
    if (m.what == kMeetIn) {
        if (g_role != Role::Host || g_step != Step::Hosting || lobby != g_lobby || find(from) || !proves_password(from, m.proof)) return;
        if (g_free.world && steam::is_blocked(from)) return;
        write_first(from);
        MeetMsg here = message<MeetMsg>(kMeet), comes = message<MeetMsg>(kMeet);
        here.what = kMeetHere;
        comes.what = kMeetComes;
        here.who = comes.who = from;
        for (const Peer& p : g_peers) {
            if (here.count < kPlayers) here.id[here.count++] = p.id;
            steam::send(p.id, &comes, static_cast<uint32_t>(meet_size(0)));
        }
        if (here.count) steam::say_in_lobby(g_lobby, &here, static_cast<uint32_t>(meet_size(here.count)));
        LOG_INFO("[coop] Session: %s is on the way to our door: links to them open from here and from %d other(s)", steam::tag(from).c_str(), here.count);
    } else if (m.what == kMeetHere && m.who == steam::self() && lobby && (lobby == g_lobby || lobby == g_ahead.lobby)) {
        if (from != steam::lobby_owner(lobby) || m.count > kPlayers || size < meet_size(m.count)) return;
        for (int i = 0; i < m.count; ++i) write_first(m.id[i]);
        steam::accept_waiting();
    }
}
void on_meet(uint64_t from, const uint8_t* data, uint32_t size) {
    MeetMsg m;
    if (!take_list(data, size, meet_size(0), &m) || m.what != kMeetComes || from != g_host || !visiting() || !find(from)) return;
    write_first(m.who);
    steam::accept_waiting();
}

// ---------------------------------------------------------------- the friends of a guest
void knock_at(uint64_t host);
void ask_for_the_door() {
    DoorMsg m = message<DoorMsg>(kDoor);
    m.what = kDoorAsk;
    m.protocol = g_cfg.test_protocol ? static_cast<uint32_t>(g_cfg.test_protocol) : kProtocol;
    g_knock.sent_at = now();
    steam::send(g_knock.through, &m, sizeof(m));
}
void answer_at_the_door(uint64_t to, uint64_t who, bool yes) {
    DoorMsg a = message<DoorMsg>(kDoor);
    a.what = kDoorAnswer;
    a.yes = yes ? 1 : 0;
    a.who = who;
    steam::send(to, &a, sizeof(a));
}
void on_door(uint64_t from, const DoorMsg& m) {
    if (m.what == kDoorAsk) {
        // A Steam friend of ours wants to come where we are. Whoever is no friend gets no answer.
        if (g_role != Role::Guest || !known_friend(from) || find(from)) return;
        g_links_to_close[from] = now() + kInviteLink;
        const Peer* host = find(g_host);
        if (g_step != Step::InWorld || !host || m.protocol != kProtocol || !(host->world & kWorldFriends)) return answer_at_the_door(from, 0, false);
        if (!g_door_asked.count(from)) LOG_INFO("[coop] Session: our friend %s asks to come into this world: the host is told", steam::tag(from).c_str());
        g_door_asked[from] = now();
        DoorMsg v = message<DoorMsg>(kDoor);
        v.what = kDoorVouch;
        v.who = from;
        steam::send(g_host, &v, sizeof(v));
    } else if (m.what == kDoorVouch) {
        const Peer* p = find(from);
        if (g_role != Role::Host || !p || p->invader || !p->arrived || !m.who || m.who == steam::self()) return;
        const bool yes = g_step == Step::Hosting && g_up && !g_hidden && guests_friends_come_in() && !steam::is_blocked(m.who);
        if (yes) {
            if (g_vouched.size() > 2 * kPlayers) g_vouched.clear();
            if (!g_vouched.count(m.who)) LOG_INFO("[coop] Session: %s is a Steam friend of %s: they may come in", steam::tag(m.who).c_str(), who(from).c_str());
            g_vouched[m.who] = {from, now() + kVouchFor};
        }
        answer_at_the_door(from, m.who, yes);
    } else if (m.what == kDoorAnswer && g_role == Role::Guest) {
        if (g_step == Step::Searching && g_knock.through && from == g_knock.through) {
            g_links_to_close[from] = now() + kLinkCloseAfter;
            if (!m.yes || !m.who || m.who == steam::self()) return finish(refusals::line(Why::kDoorShut, text::widen(steam::persona(from))));
            LOG_INFO("[coop] Session: %s has spoken for us: knocking at %s", steam::tag(from).c_str(), steam::tag(m.who).c_str());
            g_knock.through = 0;
            knock_at(m.who);
        } else if (from == g_host) {
            const auto it = g_door_asked.find(m.who);
            if (it == g_door_asked.end()) return;
            const bool late = now() - it->second > kDoorWait;
            g_door_asked.erase(it);
            if (!late) answer_at_the_door(m.who, m.yes ? g_host : 0, m.yes != 0);
        }
    }
}

// ---------------------------------------------------------------- guest and invader
void knock_at(uint64_t host) {
    g_host = host;
    g_links_to_close.erase(host);
    ++g_knock.attempt;
    g_knock.failures = 0;
    g_knock.busy_since = 0;
    g_knock.sent_at = -1000;
    g_knock.first_at = g_knock.heard_at = now();
    set_step(Step::Knocking);
}

// No free play world took us in. Before free play has begun the player may open one; in it we look again, and open one when it is
// our turn. `answered`: Steam did, so there is none.
void free_none(bool answered) {
    const bool in = freeplay::armed();
    const wchar_t* const why = g_free.full ? kMsgFreeFull : g_free.big ? kMsgFreeRestart : kMsgFreeNone;
    finish();
    if (in) {
        if (answered && now() >= g_free.turn_at) free_open();
        return;
    }
    free_ends("no world took us in");
    if (!answered) return say(kMsgJoinTimeout);
    g_free.offer_until = now() + freeplan::kOffer;
    say(why);
    tell_elsewhere();
}

bool our_protocol(uint64_t lobby) {
    return steam::lobby_data(lobby, kLobbyKeyProtocol) == std::to_string(g_cfg.test_protocol ? static_cast<uint32_t>(g_cfg.test_protocol) : kProtocol);
}

// key_of(""): what the lobby of a world without a password says (each key costs a tenth of a second, a game that has a password
// would work it out for this alone; session_test finds open worlds by it).
constexpr const char* kOpenKey = "ccac58d67fca35e8f8a27ff97db9f54d";

// The worlds that a join's search has found, in the order they are tried (lanternorder.h).
lanternorder::Left g_left;
uint64_t open_world(uint64_t lobby) { return steam::lobby_data(lobby, kLobbyKeyPassword) == kOpenKey ? lobby : 0; }  // (0 is never remembered)
bool g_goes_round = false;  // all with room were left a moment ago, and they are several
std::vector<uint64_t> worlds_to_join(const std::vector<uint64_t>& found) {
    std::vector<lanternorder::World> worlds;
    for (uint64_t l : found) {
        lanternorder::World w;
        w.lobby = l;
        w.name = open_world(l);
        w.other = !our_protocol(l);
        w.levels = invasion::read_levels(steam::lobby_data(l, kLobbyKeyLevels));
        int players = 0, room = 0;
        if (openworlds::read_fill(steam::lobby_data(l, kLobbyKeyPlayers), &players, &room)) w.players = players, w.room = room;
        worlds.push_back(w);
    }
    const int level = game::own_level();
    if (worlds.size() > 1) LOG_INFO("[coop] Session: worlds to join: %s", lanternorder::summary(worlds, level, g_left, now()).c_str());
    g_goes_round = lanternorder::goes_round(worlds, level, g_left, now());
    std::vector<uint64_t> out;
    for (const lanternorder::World& w : lanternorder::in_order(worlds, level, g_left, now())) {
        if (out.size() < static_cast<size_t>(kMostJoins)) out.push_back(w.lobby);
    }
    return out;
}
// The player leaves an open world as a co-op player: the Lantern looks for another one for a while.
uint64_t g_open_world = 0;  // the open world that we are in, by its lobby, which we have left on arriving
void open_world_left() {
    if (g_lobby) g_open_world = open_world(g_lobby);  // (not there yet)
    if (g_role != Role::Guest || !g_open_world) return;
    g_left.note(g_open_world, now());
    LOG_INFO("[coop] Session: an open world is left: for %.0f minutes the Lantern tries every other one first", lanternorder::kLeftFor / 60);
}
void tell_back_to_left(uint64_t lobby) {
    const bool first = std::exchange(g_goes_round, false);  // (the next one, when that one does not take us: not the first)
    if (g_role == Role::Guest && !g_knock.by_friendship && g_left.at(open_world(lobby), now()) >= 0) say(first ? worldwords::kBackToFirst : worldwords::kBackToLeft);
}

// This world is done with; the next of those found, or the end of the search with `why`, else the last reason.
void next_world(const std::wstring& why = {}) {
    if (!why.empty()) g_knock.why = why;
    if (g_free.lobby) {
        const bool full = why == refusals::line(Why::kFull);
        g_free.passed[g_free.lobby] = now() + (full ? freeplan::kPassOverFull : freeplan::kPassOver);
        g_free.full = g_free.full || full;
        g_free.lobby = 0;
    }
    if (g_lobby) steam::leave_lobby(g_lobby);
    if (g_host) g_links_to_close[g_host] = now() + kLinkCloseAfter;
    g_lobby = g_host = 0;
    if (g_knock.worlds.empty()) {
        if (g_free.world) return free_none(true);
        if (g_role == Role::Invader && g_knock.refused.all()) return finish(refusals::no_world(g_knock.refused));
        const std::wstring last = g_knock.why;
        const bool full = g_role == Role::Guest && !g_knock.by_friendship && last == refusals::line(Why::kFull);
        finish(last.empty() ? refusals::line(Why::kNoConnection) : last);
        if (full) tell_elsewhere();
        return;
    }
    const uint64_t lobby = g_knock.worlds.front();
    g_knock.worlds.erase(g_knock.worlds.begin());
    const std::string protocol = steam::lobby_data(lobby, kLobbyKeyProtocol), mod = steam::lobby_data(lobby, kLobbyKeyMod);
    if (g_group.phase != Group::Phase::Go && !our_protocol(lobby)) {  // (the group's leader has asked that world)
        LOG_INFO("[coop] Session: a world of Prepare to Co-op %s (protocol %s, ours %u) is passed over", mod.c_str(), protocol.c_str(),
                 kProtocol);
        return next_world(other_version(mod, static_cast<uint32_t>(std::strtoul(protocol.c_str(), nullptr, 10))));
    }
    if (g_role == Role::Invader && g_step != Step::Searching) say(kMsgTryAnother);
    if (g_free.world) g_free.lobby = lobby;
    tell_back_to_left(lobby);
    set_step(Step::Entering);
    const uint32_t ticket = ++g_ticket;
    steam::join_lobby(lobby, [ticket](bool ok, uint64_t entered) {
        if (ticket != g_ticket) {
            if (ok) steam::leave_lobby(entered);
            return;
        }
        const uint64_t owner = ok ? steam::lobby_owner(entered) : 0;
        if (!owner || owner == steam::self()) {
            if (ok) steam::leave_lobby(entered);
            return next_world(refusals::line(Why::kNoConnection));
        }
        if ((g_role == Role::Invader || g_free.world) && steam::is_blocked(owner)) {
            LOG_INFO("[coop] Session: a world of a player we have blocked is passed over");
            steam::leave_lobby(entered);
            return next_world(refusals::line(Why::kNoneToInvade));
        }
        g_lobby = entered;
        LOG_INFO("[coop] Session: in the lobby of %s; knocking", steam::tag(owner).c_str());
        if (g_role == Role::Guest) meet_the_host(entered, owner);
        knock_at(owner);
    });
}

// Of the worlds with invaders that a search has found: those that can be invaded now, in the order they are tried, and why
// the others cannot. Their lobbies say so, so that nobody knocks in vain.
void worlds_to_invade(const std::vector<uint64_t>& found) {
    std::vector<invasion::World> open, again;
    invasion::Refused& no = g_knock.refused;
    const std::string ours = std::to_string(g_cfg.test_protocol ? static_cast<uint32_t>(g_cfg.test_protocol) : kProtocol);
    const int level = game::own_level();
    const uint32_t clock = steam::server_time();
    int other = 0;
    for (uint64_t l : found) {
        const std::string protocol = steam::lobby_data(l, kLobbyKeyProtocol), state = steam::lobby_data(l, kLobbyKeyInvadeNow);
        if (protocol != ours) {
            ++other;
            g_knock.why = other_version(steam::lobby_data(l, kLobbyKeyMod), static_cast<uint32_t>(std::strtoul(protocol.c_str(), nullptr, 10)));
            continue;
        }
        invasion::World w;
        w.lobby = l;
        w.levels = invasion::read_levels(steam::lobby_data(l, kLobbyKeyLevels));
        w.gap = levelcap::gap_from_lobby(steam::lobby_data(l, kLobbyKeyGap));
        w.fingers = steam::lobby_data(l, kLobbyKeyFingers) == "1";
        w.free = steam::lobby_data(l, kLobbyKeyFree) == "1";
        const uint32_t until = static_cast<uint32_t>(std::strtoul(steam::lobby_data(l, kLobbyKeyCooldown).c_str(), nullptr, 10));
        if (w.cap() && level > w.cap()) {
            no.add_level(w.cap());
        } else if (clock && until > clock) {
            no.add_cooldown(until - clock);
        } else if (state == "boss") {
            ++no.boss;
        } else if (state != "open") {
            ++no.full;
        } else {
            const bool lately = l == g_invaded.lobby && now() - g_invaded.at < invasion::kPassOver;
            (lately ? again : open).push_back(w);
        }
    }
    LOG_INFO("[coop] Session: %zu world(s) take invaders; %zu to invade at level %d (%zu more invaded by us a moment ago), %d too "
             "low in level, %d invaded recently, %d in a boss fight, %d full, %d of another version", found.size(), open.size(), level,
             again.size(), no.level, no.cooldown, no.boss, no.full, other);
    g_knock.worlds = invasion::in_order(open.empty() ? again : open, level, g_random);
    if (g_knock.worlds.size() > kMostWorlds) g_knock.worlds.resize(kMostWorlds);
}

void ahead_ends() {
    ++g_ahead_ticket;
    if (g_ahead.lobby) steam::leave_lobby(g_ahead.lobby);
    if (g_ahead.host) g_links_to_close[g_ahead.host] = now() + kLinkCloseAfter;
    g_ahead = Ahead{};
}
// The item has acted, and we stand in the lobby already.
void go_on_from_ahead() {
    const Ahead a = g_ahead;
    g_ahead = Ahead{};
    ++g_ahead_ticket;
    ++g_knock.searches;
    g_knock.worlds = a.worlds;
    g_lobby = a.lobby;
    LOG_INFO("[coop] Session: in the lobby of %s since before the item acted (looked for %.2f s ago); knocking", steam::tag(a.host).c_str(),
             now() - a.since);
    tell_back_to_left(a.lobby);
    knock_at(a.host);
}
void watch_ahead() {
    if (!g_ahead.on || g_ahead.used || (g_role == Role::None && now() - g_ahead.since < kAheadFor)) return;
    LOG_INFO("[coop] Session: what was looked for ahead is not used");
    ahead_ends();
}

void search() {
    set_step(Step::Searching);
    ++g_knock.searches;
    g_knock.search_at = 0;
    const uint32_t ticket = g_ticket;
    const bool invade = g_role == Role::Invader;
    if (g_free.world && !free_key_now()) {  // (a load of ours: later)
        g_knock.search_at = now() + 1.0;
        --g_knock.searches;
        return;
    }
    const std::pair<std::string, std::string> which = invade ? std::make_pair(std::string(kLobbyKeyInvade), invaders_word())
                                                             : std::make_pair(std::string(kLobbyKeyPassword), g_free.world ? g_free.key : g_key);
    steam::find_lobbies({{kLobbyKeyWorld, "1"}, which}, 50, [ticket, invade](bool answered, std::vector<uint64_t> found) {
        if (ticket != g_ticket) return;
        if (answered) {
            LOG_INFO("[coop] Session: %zu world(s) found", found.size());
        } else {
            LOG_INFO("[coop] Session: Steam did not answer the search");
        }
        if (g_free.world) {
            for (const freeplan::World& w : free_worlds(found, 1, g_cfg.room)) {
                if (g_knock.worlds.size() < kMostWorlds) g_knock.worlds.push_back(w.lobby);
            }
            if (!g_knock.worlds.empty()) return next_world();
            if (g_knock.searches >= 2 || g_free.member) return free_none(answered);
            g_knock.search_at = now() + 2.0;
            return;
        }
        if (!found.empty()) {
            if (invade) {
                worlds_to_invade(found);
            } else {
                g_knock.worlds = worlds_to_join(found);
            }
            return next_world();
        }
        if (g_knock.searches >= 2) {
            if (!answered) return finish(kMsgJoinTimeout);
            finish(refusals::line(invade ? Why::kNoneToInvade : g_cfg.password.empty() ? Why::kNotFound : Why::kNotFoundPassword));
            if (!invade) tell_elsewhere();
            return;
        }
        g_knock.search_at = now() + 2.0;  // a lobby that was just made is not found at once
    });
}

// What a host has to know of our game. False: a load of ours, later.
bool our_game(HelloMsg* out) {
    HelloMsg& m = *out;
    m = message<HelloMsg>(kHello);
    uint32_t version = 0;
    uint8_t hash[32];
    int maps = 0;
    if (!game::regulation(&version, hash)) return false;
    std::memcpy(m.regulation_hash, hash, sizeof(hash));
    if (!game::map_list(hash, &maps)) return false;
    std::memcpy(m.maps_hash, hash, sizeof(hash));
    m.maps = static_cast<uint16_t>(maps);
    m.regulation = version;
    m.protocol = g_cfg.test_protocol ? static_cast<uint32_t>(g_cfg.test_protocol) : kProtocol;
    m.game = kGameER;
    strncpy_s(m.mod, g_mod.c_str(), _TRUNCATE);
    m.max_players = static_cast<uint8_t>(g_cfg.room);
    m.level = static_cast<uint16_t>(game::own_level());
    wcsncpy_s(m.name, game::own_name().c_str(), _TRUNCATE);
    return true;
}
void send_hello() {
    HelloMsg m;
    uint8_t hash[32];
    if (!our_game(&m)) return;
    m.as = g_role == Role::Invader ? kAsInvader : kAsCoop;
    if (!g_knock.by_friendship && g_role != Role::Invader) {  // (a friend who asks for none has no need to get something made of ours)
        joinproof::make(password_now(), g_host, steam::self(), hash);
        std::memcpy(m.proof, hash, sizeof(hash));
    }
    m.attempt = g_knock.attempt;
    steam::send(g_host, &m, sizeof(m));
    g_knock.sent_at = now();
}

// The game's join has come to its load: from here on it cannot be undone, only left. Asked before anything that would undo
// it, because the game goes on between two of our ticks.
void see_the_load() {
    if (g_step == Step::Joining && game::session_state() == game::kJoined && game::protocol_state() >= game::kProtocolArrival) {
        set_step(Step::Loading);
    }
}

// Our try at this host is undone; nothing of the game has loaded yet. `counts`: one of the two tries a host gets.
void knock_again(const char* why, bool counts) {
    LOG_INFO("[coop] Session: this try is over: %s", why);
    if (g_step == Step::Joining) game::undo_join();
    send_bye(g_host, kByeLeaves);  // it lets others in meanwhile
    parts_end();
    for (const Peer& p : g_peers) show_out(p.id);
    g_peers.clear();
    g_bye_heard = false;
    if (counts && ++g_knock.failures > 1) return next_world(refusals::line(Why::kNoConnection));
    ++g_knock.attempt;
    g_knock.first_at = g_knock.heard_at = now();
    g_knock.sent_at = -1000;
    set_step(Step::Knocking);
}

// An invader is turned away: the next world, and in the end what became of all of them.
void turned_away(uint8_t status, uint16_t value) {
    invasion::Refused& no = g_knock.refused;
    switch (status) {
        case kLevelTooHigh: no.add_level(value); break;
        case kCooldown: no.add_cooldown(value); break;
        case kBossFight: ++no.boss; break;
        case kFull:
        case kNoRoomForUs: ++no.full; break;
        case kWait: ++no.busy; break;
        default: ++no.closed; break;
    }
    LOG_INFO("[coop] Session: %s does not take us (status %u, value %u)", steam::tag(g_host).c_str(), status, value);
    next_world();
}

void on_welcome(const WelcomeMsg& m) {
    if (g_step != Step::Knocking) return;  // the same answer once more
    // To a knock of an earlier try.
    if (m.protocol == kProtocol && (m.attempt != g_knock.attempt || m.as != (g_role == Role::Invader ? kAsInvader : kAsCoop))) return;
    g_knock.heard_at = now();
    const std::string mod(m.mod, strnlen(m.mod, sizeof(m.mod)));
    const std::wstring name(m.name, wcsnlen(m.name, kNameLength));
    const bool invader = g_role == Role::Invader;
    if (invader && m.status == kWait) {
        if (m.value) {
            g_knock.busy_since = 0;  // a place for us is looked for
        } else if (!g_knock.busy_since) {
            g_knock.busy_since = now();
        }
    } else if (invader && m.status >= kNoRoomForUs) {
        return turned_away(m.status, m.value);
    } else if (invader && m.status == kFull) {
        return turned_away(m.status, 0);
    }
    switch (m.status) {
        case kCome: break;
        case kWait:
            if (m.value != kWaitBoss || invader) return;
            g_knock.first_at = now();  // (however long: no host that is to be given up)
            if (now() - g_knock.boss_said_at < kBossSaid) return;
            g_knock.boss_said_at = now();
            if (!name.empty()) text::show(name + tr(L" is in a boss fight"));
            say(kMsgAfterBoss);
            return;
        case kFull:
        case kNoRoomForUs: return next_world(refusals::line(Why::kFull));
        case kPassword:
            return next_world(refusals::line(g_knock.by_friendship ? Why::kNoPassword : Why::kWrongPassword, name));
        case kProtocolOther: return next_world(other_version(mod, m.protocol));
        case kRegulationOther: return next_world(refusals::line(Why::kGameVersion, name));
        case kMapsMissing: return next_world(refusals::line(Why::kWeLackDlc, name));
        case kMapsMore: return next_world(refusals::line(Why::kHostLacksDlc, name));
        default: return next_world(refusals::line(Why::kNoConnection));
    }
    LOG_INFO("[coop] Session: %s lets us in (Prepare to Co-op %s; to %s; %u other guest(s))", steam::tag(g_host).c_str(),
             mod.c_str(), game::map_name(m.at.map).c_str(), m.others);
    g_knock.welcome = m;
    g_knock.lobby = invader ? g_lobby : 0;
    g_world = m.world;
    g_bye_heard = false;
    {
        Peer& host = add_peer(g_host, Role::Host);
        host.arrived = true;  // it stands in its own world
        host.mod = mod;
        host.char_name = name;
    }
    for (int i = 0; i < m.others && i < kPlayers; ++i) {
        const uint64_t id = i < kListed ? m.other[i] : m.more[i - kListed].id;
        const uint8_t is = i < kListed ? m.other_is[i] : m.more[i - kListed].is;
        if (id && id != steam::self()) add_peer(id, is == kIsInvader ? Role::Invader : Role::Guest);
    }
    g_view = invasion::View{};
    if (g_free.world) free_begins();  // (before a word of this world: what is owed to us from now on is free play's)
    set_step(Step::Preparing);
    // (Once in a try. Whoever knocks at a friend's has read it: that world was known from the start.)
    if (!g_knock.told_in && !g_free.world) say(invader ? kMsgInvadeStart : kMsgGuestStart);
    g_knock.told_in = true;
    parts_begin(g_role);
    parts_about_all(&Part::joined, false);
}

// Whoever has fallen still stands for a second or two, by standing(); then the game loads the map anew, and leaves any session it is
// in. In the middle of a join that ended the game (two PCs, 2026-12-27: a blow while the Lantern was still searching). So nobody
// joins who lies dead, and a join is undone at once when we fall in it: we knock again when we have risen.
bool able_to_join() { return game::standing() && !game::down(); }
constexpr char kFellInJoin[] = "we have fallen";

void prepare() {
    if (game::down()) return knock_again(kFellInJoin, false);
    const char* waits = part_not_ready(&Part::ready);
    if (waits && in_step() > kReadyMax) {
        LOG_ERROR("[coop] Session: \"%s\" did not get what it needs of the host in %.0f s; our link to them: %s", waits, kReadyMax,
                  steam::link_queue(g_host).c_str());
        return knock_again("a part was not ready", true);
    }
    const int signed_in = cutoff::sign_in_state();
    if (signed_in == 0) sign_in();
    if (signed_in != 2 && in_step() > kSignInMax) {
        LOG_ERROR("[coop] Session: the game's session library is not signed in to Steam (%s)", cutoff::sign_in_text(signed_in));
        bye_to_all(kByeLeaves);
        return finish(refusals::line(Why::kNotReady));
    }
    const bool can = game::standing() && game::own_world();
    if (!can && in_step() > kStandMax) return knock_again("our own world did not load", true);
    if (g_free.world && !free_armed("we join a free play world")) {
        if (!free_arming_failed()) return;
        bye_to_all(kByeLeaves);
        return finish(kMsgFreeNoVault);
    }
    if (waits || signed_in != 2 || !can) return;
    if (game::session_state() != game::kNoSession) game::abort_session();
    const Place& to = g_knock.welcome.at;
    game::Place at;
    at.map = to.map;
    std::copy(to.pos, to.pos + 3, at.pos);
    at.angle = to.angle;
    set_step(Step::Joining);  // (the hooks of game.h ask for it)
    // Now, not with the next publish(): the join below shows the game's own "You are being summoned to another world..." at
    // once, three times running, and the load waits until it is gone (er-18 and before: five seconds at every first join).
    text::set_seamless_active(true, g_role == Role::Invader);
    // (The number sets this game's own stores: no more than it has room for.)
    if (!game::join_session(g_knock.welcome.invitation, at, std::min<int>(g_knock.welcome.max_players, g_cfg.room), g_role == Role::Invader)) {
        knock_again("the game refused the join", true);
    }
}

// The game's session is gone, or goes now (`leave_now`); the game loads our own world by itself. `tell`: the player has
// not asked for it and reads why.
void go_home(bool tell, bool leave_now) {
    g_home_line = tell;
    g_home_since = 0;
    g_home_asked = 0;
    g_home_late = kLoadMax;
    if (g_free.world) {
        std::vector<uint64_t> others;
        for (const Peer& p : g_peers) {
            if (p.role == Role::Guest) others.push_back(p.id);
        }
        g_free.rank = freeplan::rank(others, steam::self());
        if (g_bye_heard && g_bye_why == kByeOut && g_free.lobby) g_free.passed[g_free.lobby] = now() + freeplan::kPassOver;
    }
    g_left_game = true;
    set_step(Step::GoingHome);
    if (leave_now) leave_the_game();
}
// `left`: the game's session has ended.
void see_home(bool left) {
    if (!left && in_step() > kLeaveMost) {
        static double tried = 0;
        if (now() - tried < 1.0) return;
        tried = now();
        LOG_ERROR("[coop] Session: the game has not got out of its session in %.0f s (state %d): dropped", kLeaveMost, game::session_state());
        game::abort_session();
        return;
    }
    if (!left || !game::in_game() || game::own_world() || game::loading() || game::quit_asked() || game::scene_plays()) {
        g_home_since = 0;
        return;
    }
    if (!g_home_since) g_home_since = now();
    const double waited = now() - g_home_since;
    // (In the world of one of the story's people the game has other ways out, with timers of their own.)
    const bool nothing_comes = !g_home_asked && !game::persons_world() && !game::way_home_counted();
    if (waited < (game::fallen() ? kHomeAskFallen : nothing_comes ? kHomeAskUncounted : kHomeAsk)) return;
    const std::string state = game::way_home_state();
    const bool asked = game::ask_way_home();
    ++g_home_asked;
    g_home_since = now();
    LOG_ERROR("[coop] Session: the game has not begun our way home in %.1f s (%s). We ask for the load ourselves, time %d: %s", waited,
              state.c_str(), g_home_asked, asked ? "asked" : "NOT taken");
}
void tell_why_home() {
    const wchar_t* const said = g_bye_why == kByeJourney                         ? kMsgEndingHome
                                : g_bye_why == kByeBoss                          ? kMsgBossHome
                                : g_bye_why == kByeRest                          ? kMsgRestHome
                                : g_bye_why == kByeMemory                        ? kMsgMemoryHome
                                : g_bye_why == kByeOut && g_role == Role::Invader ? kMsgReturnHome
                                                                                 : kMsgHostClosed;
    if (g_home_line) say(g_free.world ? kMsgFreeClosed : g_bye_heard ? said : kMsgHostLost);
    g_home_line = false;
}

// As a guest: the Tome's page and the taunt of the world we are in, read when they are news.
void read_law(uint8_t world) {
    const uint8_t law = world & (kWorldRule | kWorldTaunt), was = std::exchange(g_told_law, law);
    if (g_free.world || law == was) return;
    if ((law ^ was) & kWorldRule) say(kMsgRule[(law & kWorldRule) / 16]);
    if ((law ^ was) & kWorldTaunt) say(law & kWorldTaunt ? kMsgTauntOn : kMsgTauntOff);
}
void arrive() {
    g_fellows = {};
    set_step(Step::InWorld);
    for (const Peer& p : g_peers) LOG_INFO("[coop] Session: our link to %s: %s", who(p.id).c_str(), steam::link_kind(p.id));
    // The lobby has done its part. Whoever stays in it becomes its owner when the host's game crashes, and searches would
    // then find a world that nobody opens.
    g_open_world = open_world(g_lobby);
    if (g_lobby) steam::leave_lobby(g_lobby);
    g_lobby = 0;
    if (g_role == Role::Invader) {
        say(kMsgInvadeMission);
        g_moves_left = invasion::kMostMoves;
        g_home_at = g_move_at = g_again_at = 0;
    } else {
        say(kMsgGuestMission);
        if (g_free.world) {
            say(kMsgFreeArrived);
            if (!g_free.been) say(kMsgFreeBonus);
            g_free.been = true;
            g_free.reminded_at = now();
        } else {
            // (A host of an earlier version, or one whose word is still on its way: what its welcome said.)
            const Peer* host = find(g_host);
            g_told_world = host ? static_cast<uint8_t>(host->world & kWorldRead) : 0;
            if (g_told_world) say(guest_reads(g_told_world));
            else if (g_knock.welcome.invaders) say(kMsgGuestInvaders);
            g_told_law = 0;
            if (host) read_law(host->world);
        }
    }
    const SimpleMsg m = message<SimpleMsg>(kArrived);
    steam::send(g_host, &m, sizeof(m));
    tell_parts(&Part::load_ended);
    parts_about_all(&Part::arrived, true);
    send_info();
}

// Home, with the parts' last messages. `tell`: the player has not asked for it and reads why.
void set_out_for_home(bool tell) {
    g_home_line = tell;
    set_step(Step::Leaving);
}

// An invader stands in the world.
// The other invaders here are told of once their number has held for two seconds: a group comes in one by one.
void fellows_tick() {
    const int n = static_cast<int>(std::count_if(g_peers.begin(), g_peers.end(), [](const Peer& p) { return p.invader && p.arrived; }));
    if (n != g_fellows.seen) {
        g_fellows.seen = n;
        g_fellows.since = now();
    }
    if (n < g_fellows.told) g_fellows.told = n;
    if (n <= g_fellows.told || now() - g_fellows.since < 2) return;
    g_fellows.told = n;
    say(n == 1 ? kMsgFellowInvader : kMsgFellowInvaders, std::to_wstring(n));
}

void invader_tick() {
    if (!g_home_at) fellows_tick();
    if (g_home_at && now() >= g_home_at) {
        LOG_INFO("[coop] Session: the invasion is decided: home");
        return set_out_for_home(false);
    }
    if (!g_move_at || !game::standing() || game::down() || game::on_trip()) {
        if (g_move_at && now() - g_move_at > kMoveWait) g_move_at = 0;
        return;
    }
    const bool goes = game::move_to(g_move_to);
    LOG_INFO("[coop] Session: to another place of this world, in %s: %s", game::map_name(g_move_to.map).c_str(),
             goes ? "the game loads it" : "the game did not begin it");
    g_move_at = 0;
}

void on_move(const MoveMsg& m) {
    if (g_step != Step::InWorld) return;
    g_moves_left = m.left;
    if (!m.go) {
        if (g_again_at) say(kMsgNobodyElse);
        g_again_at = 0;
        return;
    }
    g_again_at = 0;
    g_move_to.map = m.at.map;
    std::copy(m.at.pos, m.at.pos + 3, g_move_to.pos);
    g_move_to.angle = m.at.angle;
    g_move_at = now();
}

void guest_tick() {
    const int state = game::session_state();
    const bool in_it = state == game::kJoining || state == game::kJoined;
    // At the title there is nobody to join with. (Later steps see the game leave its session on the way there.)
    if (g_step < Step::Joining && !game::in_game() && !game::loading()) {
        if (!g_no_character_since) g_no_character_since = now();
        if (now() - g_no_character_since > kTitleAfter) {
            LOG_INFO("[coop] Session: no character: the join ends");
            bye_to_all(kByeLeaves);
            return finish();
        }
    } else {
        g_no_character_since = 0;
    }
    // The player has chosen Quit Game, or closes the game: the game ends its session on the way to the title, and nobody has lost anybody. The
    // parts' last messages go out for as long as the session is there.
    if (g_step >= Step::Joining && g_step < Step::GoingHome && game::quit_asked() &&
        (!in_it || !part_not_ready(&Part::may_leave))) {
        LOG_INFO("[coop] Session: the player quits (%s)", step_name(g_step));
        tell_parts(&Part::going_home);
        bye_to_all(kByeLeaves);
        return go_home(false, false);
    }
    switch (g_step) {
        case Step::Searching:
            if (g_knock.through) {
                if (in_step() > kDoorWait) {
                    g_links_to_close[g_knock.through] = now() + kLinkCloseAfter;
                    finish(refusals::line(Why::kNoConnection));
                } else if (now() - g_knock.sent_at >= kDoorEvery) {
                    ask_for_the_door();
                }
                break;
            }
            if (g_knock.search_at && now() >= g_knock.search_at) {
                search();
            } else if (in_step() > 30.0) {
                if (g_free.world) return free_none(false);
                finish(kMsgJoinTimeout);
            }
            break;
        case Step::Entering:
            if (in_step() > 20.0) next_world(refusals::line(Why::kNoConnection));  // (its answer comes too late: the ticket)
            break;
        case Step::Knocking:
            if (!able_to_join()) g_knock.heard_at = now();  // a load of our own, or we have fallen: we knock after it
            if (now() - g_knock.heard_at > kHelloWait) {
                next_world(refusals::line(Why::kNoConnection));
            } else if (g_knock.busy_since && g_group.phase != Group::Phase::Go && now() - g_knock.busy_since > (g_knock.worlds.empty() ? kInvadeBusy : kInvadeBusyMore)) {
                turned_away(kWait, 0);
            } else if (now() - g_knock.first_at > kBusyMax) {
                next_world(refusals::line(Why::kBusy));
            } else if (!able_to_join()) {
                break;
            } else if (now() - g_knock.sent_at >= kHelloEvery) {
                send_hello();
            }
            break;
        case Step::Preparing: prepare(); break;
        case Step::Joining:
            if (in_it && game::down()) {
                knock_again(kFellInJoin, false);
            } else if (!in_it) {
                // The game drops the join itself when a load of our own begins (a travel, a death): not the host's fault.
                const bool own_load = !game::standing();
                knock_again(own_load ? "a load of our own came between" : "the game's join failed", !own_load);
            } else if (in_step() > kJoinMax) {
                knock_again("the game's join did not end", true);
            }
            break;
        case Step::Loading:
            if (!in_it) {
                go_home(true, false);
            } else if (game::standing() && !game::own_world()) {
                arrive();
            } else if (in_step() > kLoadMax) {
                LOG_ERROR("[coop] Session: the host's world did not load in %.0f s", kLoadMax);
                bye_to_all(kByeLeaves);
                go_home(true, true);
            }
            break;
        case Step::InWorld: {
            const Peer* host = find(g_host);
            const invasion::Fighter* us = g_role == Role::Invader ? g_view.find(steam::self()) : nullptr;
            if (!in_it && (g_home_at || (us && us->fell) || (us && game::down()))) {
                bye_to_all(kByeLeaves);  // the game's own way home of an invader who has fallen
                if (!g_home_at) say(kMsgInvadeLost);  // (no word came of how it was decided)
                go_home(false, false);
            } else if (!in_it) {
                go_home(true, false);
            } else if (!host || silent(*host)) {
                LOG_INFO("[coop] Session: nothing was heard of the host for %.0f s", host ? now() - host->last_seen : 0.0);
                go_home(true, true);
            } else if (g_bye_heard && now() - g_bye_at > kByeUnheeded) {
                go_home(true, true);
            } else if (g_role == Role::Invader) {
                invader_tick();
            }
            break;
        }
        case Step::Leaving: {
            const char* waits = part_not_ready(&Part::may_leave);
            if (in_it && waits && in_step() < kMayLeaveMax) break;
            if (waits) LOG_INFO("[coop] Session: \"%s\" was not done in %.0f s; we leave all the same", waits, kMayLeaveMax);
            tell_parts(&Part::going_home);
            bye_to_all(kByeLeaves);
            go_home(g_home_line, in_it);
            break;
        }
        case Step::GoingHome: {
            if (g_bye_heard || in_step() > kByeLate) tell_why_home();
            const bool left = state == game::kNoSession || state == game::kJoinFailed || state == game::kCreateFailed;
            const bool home = game::own_world() && game::standing();
            const bool title = !game::in_game() && !game::loading() && in_step() > kAwayHide;
            if (left && (home || title)) {
                if (g_home_asked) LOG_INFO("[coop] Session: %s", home ? "our own world is back, by the load we asked for" : "at the title");
                finish();
                break;
            }
            // Not over before that: until then the player is a guest for all our parts, and nobody can join or be joined.
            see_home(left);
            if (in_step() > g_home_late) {
                LOG_ERROR("[coop] Session: our own world is not back after %.0f s (session state %d, protocol %d%s)", g_home_late, state,
                          game::protocol_state(), game::loading() ? ", a load runs" : "");
                g_home_late += kLoadMax;
            }
            break;
        }
        default: break;
    }
}

// ---------------------------------------------------------------- messages
// Free play brings many players and their travels; an ordinary world few.
bool too_many_travels() {
    static double told_at = -1000;
    const auto here = std::count_if(g_peers.begin(), g_peers.end(), [](const Peer& p) { return p.arrived && !p.invader; });
    if (static_cast<size_t>(here) <= kTravelsTold) return false;
    if (now() - told_at < kTravelToldEvery) return true;
    told_at = now();
    return false;
}
std::wstring name_of_grace(uint32_t grace) { return grace && g_grace_name ? g_grace_name(grace) : std::wstring(); }

// A sending gate, a trapped chest, a scene or the Death Knell has taken them far away: the others read where to. The fights
// in the world of one of the story's people have their own words (signfight.cpp).
void where_now(Peer& p, const InfoMsg& m) {
    if (p.elsewhere) p.taken = false;
    if (p.loading || p.elsewhere || m.at.map == 0xFFFFFFFF) return;
    const graceplaces::Spot at{m.at.map, {m.at.pos[0], m.at.pos[1], m.at.pos[2]}};
    const bool told = std::exchange(p.taken, false) && graceplaces::far_apart(p.stood, at) && in_session() && !p.invader && g_role != Role::Invader;
    game::Place own;  // (who has come to where we are, by the Death Knell or the same gate, needs no word)
    if (told && !(game::own_place(&own) && !graceplaces::far_apart({own.map, {own.pos[0], own.pos[1], own.pos[2]}}, at)) && !too_many_travels()) {
        const std::wstring place = name_of_grace(graceplaces::nearest(at));
        say_of(p, place.empty() ? kMsgNowElsewhere : kMsgNowNear, place);
    }
    p.stood = at;
}

// Somebody travels to a grace.
void say_travel(const Peer& p) {
    if (!in_session() || too_many_travels()) return;
    const std::wstring place = name_of_grace(p.trip_grace);
    if (place.empty()) return say_of(p, kMsgTravelsSomewhere);
    if (p.trip_grace == g_been_grace && now() - g_been_at < kBeenThere) return say_of(p, kMsgFollows, place);
    say_of(p, no_travel() ? kMsgTravels : kMsgTravelsFollow, place);
}

void on_info(Peer& p, const InfoMsg& m) {
    if (m.name[0] || p.char_name.empty()) {  // (none: they are on their way out, at the title; what we know of them stands)
        p.char_name.assign(m.name, wcsnlen(m.name, kNameLength));
        p.soul_level = m.level;
    }
    p.loading = (m.flags & kInfoLoading) != 0;
    p.down = (m.flags & kInfoDown) != 0;
    p.boss_fight = (m.flags & kInfoBoss) != 0;
    p.closed = (m.flags & kInfoClosed) != 0;
    p.fights = (m.flags & kInfoFights) != 0;
    p.elsewhere = (m.flags & kInfoElsewhere) != 0;
    p.travels = (m.flags & kInfoTravels) != 0;
    p.map = static_cast<int>(m.at.map);
    std::copy(m.at.pos, m.at.pos + 3, p.pos);
    if (m.region) p.region = m.region;
    p.last_grace = m.last_grace;
    p.ping_ms = m.ping_ms;
    p.net_rate = std::min<int>(m.net_rate, sendrate::kMost);
    p.world = m.world;
    if (g_free.world && p.arrived && !p.invader && g_role != Role::Invader && p.hand != ((m.flags & kInfoHand) != 0)) {
        p.hand = !p.hand;
        LOG_INFO("[coop] Duels: %s's hand is %s", steam::tag(p.id).c_str(), p.hand ? "up" : "down");
        say_of(p, !p.hand ? kMsgTheirHandDown : g_hand ? kMsgTheirHandUp : kMsgTheirHandAsks);
    }
    // The host has changed its mind.
    if (p.id == g_host && g_role == Role::Guest && g_step == Step::InWorld) read_law(m.world);
    if (p.id == g_host && g_role == Role::Guest && g_step == Step::InWorld && !g_free.world && m.world && (m.world & kWorldRead) != g_told_world) {
        g_told_world = m.world & kWorldRead;
        say(guest_reads(m.world));
    }
    where_now(p, m);
}

void on_state(const StateMsg& m) {
    if (m.world != g_world) return;
    std::vector<uint64_t> here{g_host}, gone;
    for (int i = 0; i < m.count && i < kPlayers; ++i) {
        const uint64_t id = m.guest[i].id;
        if (!id || id == steam::self()) continue;
        here.push_back(id);
        const Role role = m.guest[i].is == kIsInvader ? Role::Invader : Role::Guest;
        if (find(id) && id != g_host && find(id)->role != role) remove_peer(id, Gone::Quiet, "they are back as something else");
        if (!find(id)) {
            add_peer(id, role);
            tell_parts_about(id, role, &Part::joined);
        }
        Peer* p = find(id);
        if (!m.guest[i].arrived || p->arrived) continue;
        p->arrived = true;
        if (g_step == Step::InWorld) {
            say_of(*p, p->invader ? kMsgInvaded : kMsgJoined);
            tell_parts_about(id, p->role, &Part::arrived);
        }
    }
    for (const Peer& p : g_peers) {
        if (std::find(here.begin(), here.end(), p.id) == here.end()) gone.push_back(p.id);
    }
    // (Who leaves tells everybody. Of whom nothing was heard here either for a while, the host reads that the connection is lost.)
    for (uint64_t id : gone) remove_peer(id, now() - find(id)->last_seen > kLostSilence ? Gone::Lost : Gone::Left, "the host says so");
}

void on_trip_msg(Peer& p, const TripMsg& m) {
    p.loading = p.trip = m.begins != 0;
    if (g_role == Role::Host && m.begins && !m.grace && !p.down) carried_off(p.id);
    // (An invader has nobody to follow, and is not told where a player has escaped to.)
    if (m.begins && m.grace && !p.invader && g_role != Role::Invader) {
        p.trip_grace = m.grace;
        p.trip_at = now();
        LOG_INFO("[coop] Session: %s travels to the grace %u; the others may follow for %.0f s", who(p.id).c_str(), m.grace, kFollowFor);
        say_travel(p);
    }
    if (m.begins) p.taken = !m.grace && !p.down && p.arrived;
    // A host that loads takes nobody in. What we have begun with it cannot end well, so it begins again when it is back.
    const bool too_early = g_step == Step::Preparing || g_step == Step::Joining;
    if (m.begins && p.id == g_host && too_early) knock_again("the host sets out on a load of its own", false);
}

void on_bye(uint64_t from, const ByeMsg& m) {
    if (g_role == Role::Host) {
        remove_peer(from, Gone::Left, "they leave");  // (their game leaves by itself; close_ways_out sees to it)
        return send_state();
    }
    if (from != g_host) return;  // another guest: the host's list says it
    LOG_INFO("[coop] Session: the host says goodbye (reason %u)", m.reason);
    if (!g_bye_heard) {
        g_bye_at = now();
        g_bye_why = m.reason;
    }
    g_bye_heard = true;
    if (g_step == Step::Preparing || g_step == Step::Joining) return knock_again("the host's session ended", true);
    const bool sent_home = m.reason == kByeBoss || m.reason == kByeRest || m.reason == kByeMemory || m.reason == kByeOut;
    if (g_role == Role::Invader && g_step == Step::InWorld && sent_home) set_out_for_home(true);  // (the host's session goes on)
}

template <typename T>
bool take(const uint8_t* data, uint32_t size, T* out) {
    if (size < sizeof(T)) return false;
    std::memcpy(out, data, sizeof(T));
    return true;
}

void on_message(uint64_t from, const uint8_t* data, uint32_t size) {
    Header h;
    if (!take(data, size, &h) || h.magic != kMagic) return;
    if (h.type == kInvite) {
        InviteMsg m;
        if (!known_friend(from) || !take(data, size, &m)) return;
        if (g_invited_fn) g_invited_fn(from, m.protocol, std::string(m.mod, strnlen(m.mod, sizeof(m.mod))));
        if (!find(from) && from != g_host) g_links_to_close[from] = now() + kLinkCloseAfter;
        return;
    }
    if (h.type == kMeet) return on_meet(from, data, size);
    if (h.type == kGroup) {
        GroupMsg m;
        if (take(data, size, &m)) on_group(from, m);
        return;
    }
    if (h.type == kGroupAsk) {
        GroupAskMsg m;
        if (take(data, size, &m)) on_group_ask(from, m);
        return;
    }
    if (g_role == Role::None) return;
    if (h.type == kDoor) {
        DoorMsg m;
        if (take(data, size, &m)) on_door(from, m);
        return;
    }
    if (h.type == kHello) {
        HelloMsg m{};
        if (g_role != Role::Host || g_step != Step::Hosting) return;
        if (!take(data, size, &m)) {
            // Another protocol's hello may be shorter: its first field is all that is read then.
            if (size < sizeof(Header) + sizeof(m.protocol)) return;
            std::memcpy(&m.protocol, data + sizeof(Header), sizeof(m.protocol));
            if (m.protocol == kProtocol) return;
        }
        return on_hello(from, m);
    }
    if (h.type == kWelcome) {
        // Another protocol's may be shorter: then only its beginning is read.
        WelcomeMsg m{};
        if (!visiting() || from != g_host || size < kWelcomeLeast) return;
        std::memcpy(&m, data, std::min<size_t>(size, sizeof(m)));
        if (m.protocol != kProtocol && m.status != kProtocolOther) return;
        if (size >= welcome_size(0) || m.status == kProtocolOther) on_welcome(m);
        return;
    }
    Peer* p = find(from);
    if (!p) {
        // Somebody we have put out who does not know it (a link that was out for a minute): told every five seconds.
        if (g_role == Role::Host && h.type == kInfo && g_let_go.count(from) && now() - g_told_out[from] > 5.0) {
            g_told_out[from] = now();
            send_bye(from, kByeOut);
        }
        return;
    }
    p->last_seen = now();
    for (const Part& part : g_parts) {
        if (!part.first || h.type < part.first || h.type > part.last) continue;
        const bool heard = p->role != Role::Invader && (g_role != Role::Invader || part.invaders);
        if (g_begun && part.message && heard) part.message(from, h.type, data, size);
        return;
    }
    switch (h.type) {
        case kInfo: {
            InfoMsg m{};
            if (size < kInfoLeast) break;
            std::memcpy(&m, data, std::min<size_t>(size, sizeof(m)));
            on_info(*p, m);
            break;
        }
        case kState: {
            StateMsg m;
            if (visiting() && from == g_host && take_list(data, size, state_size(0), &m) && size >= state_size(m.count)) on_state(m);
            break;
        }
        case kPlaceAsk: {
            PlaceAskMsg m;
            if (g_role != Role::Guest || from != g_host || !take(data, size, &m)) break;
            PlaceMsg a = message<PlaceMsg>(kPlace);
            game::Place at, stands;
            a.number = m.number;
            a.how = static_cast<uint8_t>(g_step == Step::InWorld ? find_place(&at, &stands) : Found::Nothing);
            a.at = wire(at);
            a.stands = wire(stands);
            LOG_INFO("[coop] Invasion: an invader is to appear near us: %s", invasion::found_name(static_cast<Found>(a.how)));
            steam::send(from, &a, sizeof(a));
            break;
        }
        case kPlace: {
            PlaceMsg m;
            if (g_role == Role::Host && !p->invader && take(data, size, &m)) on_place(from, m);
            break;
        }
        case kInvasion: {
            InvasionMsg m;
            if (!visiting() || from != g_host || !take_list(data, size, invasion_size(0), &m) || m.outcome > static_cast<uint8_t>(Outcome::Repelled)) break;
            invasion::View v;
            v.on = m.on != 0;
            v.number = m.number;
            v.seconds = m.seconds;
            v.outcome = static_cast<Outcome>(m.outcome);
            v.units = std::min<int>(m.units, kPlayers);
            for (int i = 0; i < m.count && i < kPlayers; ++i) {
                const uint8_t what = m.who[i].what;
                if (!m.who[i].id) break;  // (behind the message's end)
                v.who.push_back({m.who[i].id, (what & kWhoInvader) != 0, (what & kWhoFights) != 0, (what & kWhoFell) != 0, (what & kWhoHunted) != 0});
            }
            take_view(v);
            break;
        }
        case kAgain:
            if (g_role == Role::Host && g_step == Step::Hosting) on_again(*p);
            break;
        case kMove: {
            MoveMsg m;
            if (g_role == Role::Invader && from == g_host && take(data, size, &m)) on_move(m);
            break;
        }
        case kMemory:
            if (g_role == Role::Host && !p->invader && p->arrived) memory_sends_home();
            if (g_role == Role::Guest && from == g_host) say(kMsgMemorySends);
            break;
        case kPing: {
            PingMsg m;
            if (!take(data, size, &m)) break;
            m.h.type = kPong;
            steam::send(from, &m, sizeof(m), false);
            break;
        }
        case kPong: {
            PingMsg m;
            const auto sent = take(data, size, &m) ? g_pings.find(m.number) : g_pings.end();
            if (sent != g_pings.end()) p->rtt_ms = static_cast<int>((now() - sent->second) * 1000.0 + 0.5);
            break;
        }
        case kArrived:
            if (g_role != Role::Host || p->arrived) break;
            p->arrived = true;
            LOG_INFO("[coop] Session: %s stands in our world (%.1f s after our welcome)", who(from).c_str(), now() - p->welcomed_at);
            p->arrived_at = now();
            say_of(*p, p->invader ? kMsgInvaded : kMsgJoined);
            send_state();
            tell_parts_about(from, p->role, &Part::arrived);
            break;
        case kTrip: {
            TripMsg m;
            if (take(data, size, &m)) on_trip_msg(*p, m);
            break;
        }
        case kBye: {
            ByeMsg m;
            if (take(data, size, &m)) on_bye(from, m);
            break;
        }
        default: break;
    }
}

// ---------------------------------------------------------------- what the game asks (game.h)
bool keep_the_session() {
    if (g_left_game) return false;
    if (g_role == Role::Host) return g_up;
    return visiting() && g_step >= Step::Joining && g_step <= Step::Leaving;
}

void trip_begins(uint32_t grace) {
    if (g_role == Role::Host && !grace && !game::down()) carried_off(steam::self());
    if (grace) {
        LOG_INFO("[coop] Session: a load of ours begins, a travel to the grace %u; the session stays", grace);
        g_been_grace = grace;
        g_been_at = now();
    } else {
        LOG_INFO("[coop] Session: a load of ours begins, not a travel to a grace; the session stays");
    }
    deaths::load_begins();
    tell_parts(&Part::before_trip);
    TripMsg m = message<TripMsg>(kTrip);
    m.begins = 1;
    m.grace = grace;
    to_all(m);
}

void trip_ends(game::TripEnd how, double) {
    switch (how) {
        case game::TripEnd::NotLoaded: deaths::no_load_came(); [[fallthrough]];
        case game::TripEnd::Arrived:
            to_all(message<TripMsg>(kTrip));
            tell_parts(&Part::load_ended);
            send_info();
            break;
        case game::TripEnd::Lost:
            if (game::quit_asked()) break;  // the game ends the session on its way to the title
            [[fallthrough]];
        case game::TripEnd::GaveUp:
            // Nothing more to wait for: the session ends in earnest, rather than hang in a load that does not end.
            LOG_ERROR("[coop] Session: the load did not end well; the session ends");
            if (visiting()) {
                bye_to_all(kByeLeaves);
                go_home(true, true);
            } else {
                game::leave_session();  // (keep_session tells the guests, and makes a new one when a world of ours stands)
            }
            break;
        case game::TripEnd::Gone: break;  // host_tick and guest_tick see it
    }
}

void publish() {
    g_public.assign(g_peers.begin(), g_peers.end());
    rules::State& s = rules::state();
    s.active = in_session();
    s.host = s.active && g_role == Role::Host;
    s.guest = s.active && g_role == Role::Guest;
    s.invader = s.active && g_role == Role::Invader;
    s.leaving = g_left_game;
    s.closing = g_step == Step::Closing;
    // (from the game's join on: whoever turns back before they have arrived hears of it from us too)
    text::set_seamless_active(s.active || (visiting() && g_step >= Step::Joining), g_role == Role::Invader);
}

void close_links() {
    for (auto it = g_links_to_close.begin(); it != g_links_to_close.end();) {
        if (now() < it->second) {
            ++it;
            continue;
        }
        if (!find(it->first) && it->first != g_host && !in_group(it->first)) steam::close(it->first);
        g_expected.erase(it->first);
        it = g_links_to_close.erase(it);
    }
}

void use_config(const Config& cfg) {
    if (g_key.empty() || cfg.password != g_cfg.password) g_key = key_of(cfg.password);
    g_cfg = cfg;
    g_cfg.room = std::min(std::max(players::kGamePlayers, cfg.room), kMaxSessionPlayers);
    g_cfg.max_players = std::min(std::max(2, cfg.max_players), g_cfg.room);
    g_mod = cfg.test_version.empty() ? PTC_ER_VERSION : cfg.test_version;
}

// The settings page during a session of our own rules: what is asked at the moment it counts is in use at once, as in the
// other editions (their live_settings). The password and who may join are part of the world as it was opened, and wait. Who is
// here already stays, also above a lower MaxPlayers and with the invaders shut out: only nobody more comes in.
void live_settings(const Config& cfg) {
    const Config was = g_cfg;
    g_cfg.allow_invaders = cfg.allow_invaders;
    if (cfg.friends_only == was.friends_only && cfg.password == was.password) g_cfg.friends_join = cfg.friends_join;
    g_cfg.invasion_rewards = cfg.invasion_rewards;
    g_cfg.invasion_bonus = cfg.invasion_bonus;
    g_cfg.invasion_cooldown_s = cfg.invasion_cooldown_s;
    g_cfg.invader_level_gap = cfg.invader_level_gap;
    g_cfg.extra_invaders = cfg.extra_invaders;
    g_cfg.net_rate = cfg.net_rate;
    g_cfg.max_players = std::min(std::max(2, cfg.max_players), g_cfg.room);
    // A cooldown turned off, or shortened, opens the world to invaders no later than the new one would.
    if (g_cfg.invasion_cooldown_s < was.invasion_cooldown_s && g_invade_open_at > now() + g_cfg.invasion_cooldown_s) {
        g_invade_open_at = now() + g_cfg.invasion_cooldown_s;
    }
    LOG_INFO("[coop] Settings page: in use at once in this session: at most %d players, invaders %s, friends %s, %d extra "
             "invader(s), level gap %s, cooldown %d s, rewards %s, discovery bonus %s, %d updates a second", g_cfg.max_players,
             g_cfg.allow_invaders ? "allowed" : "off", g_cfg.friends_join ? "without the password" : "with the password",
             g_cfg.extra_invaders, levelcap::gap_text(g_cfg.invader_level_gap).c_str(), g_cfg.invasion_cooldown_s,
             g_cfg.invasion_rewards ? "on" : "off", g_cfg.invasion_bonus ? "on" : "off", g_cfg.net_rate);
    if (g_role == Role::Host && g_up && (g_cfg.allow_invaders != was.allow_invaders || g_cfg.invasion_bonus != was.invasion_bonus)) {
        say(host_reads(world_told()));
    }
}

bool may_begin(const char* what) {
    const char* why = begin_refusal();
    if (why) LOG_INFO("[coop] Session: %s: not now: %s", what, why);
    if (!why && !g_group_starts) group_ends("the player begins something else");
    return why == nullptr;
}

void begin_as(Role role, const wchar_t* line) {
    ++g_ticket;
    g_role = role;
    g_random.seed(static_cast<uint64_t>(now() * 1000) ^ steam::self());
    g_no_character_since = 0;
    // A game that crashed on the way in and is back within a minute must not knock with the number of its last life: the host
    // would take it for the same knock, and its parts would not hear of us.
    static bool first = true;
    const uint8_t attempt = first ? static_cast<uint8_t>(now() * 1000) : g_knock.attempt;
    first = false;
    g_knock = Knock{};
    g_knock.attempt = attempt;
    if (line) say(line);
}
void begin_as_host() {
    ++g_ticket;
    g_role = Role::Host;
    g_random.seed(static_cast<uint64_t>(now() * 1000) ^ steam::self());
    g_create_at = -1000;
    g_no_session_since = g_no_character_since = 0;
    g_lobby_check_at = now();
}

// ---------------------------------------------------------------- free play
// A free play world takes us, or we open one. From here on nothing that the co-op owed our character is touched, and nothing
// new is given until the vault is armed.
void free_begins() {
    if (g_free.member) return;
    g_free.member = true;
    g_free.title = freeplay::title_entries();
    g_free.reminded_at = now();
    g_free.offer_until = 0;
    freeplay::lists_aside();
    g_own_cfg = g_cfg;
    g_cfg = freeplan::rules(g_cfg);
    if (g_free_rules) g_free_rules(true);
    LOG_INFO("[coop] Free play begins: what is owed to our character waits until it is over, and the world's fixed rules hold (room for %d)",
             g_cfg.max_players);
}
// The title screen; or the vault was never armed, so nothing of free play has happened.
void free_ends(const char* why) {
    if (!g_free.member) return;
    LOG_INFO("[coop] Free play is over (%s): what was owed to our character is back, and our own settings", why);
    freeplay::give_up();
    freeplay::lists_back();
    g_cfg = g_own_cfg;
    g_free = Free{};
    if (g_free_rules) g_free_rules(false);
}

// We look for the free play world.
void free_look(const wchar_t* line) {
    begin_as(Role::Guest, line);
    g_free.world = true;
    g_free.lobby = 0;
    search();
}

// ---------------------------------------------------------------- what is open to everyone (openworlds.h)
// The searches of both are "aside": a join, a look ahead for one and an invasion never wait for them, and end them.
FriendLines g_friend_lines;
constexpr double kStandsFirst = 3.0;  // on entering the game, before Steam is asked

struct WorldNotice {
    uint32_t number = 0;
    unsigned entry = ~0u;  // freeplay::title_entries() it was asked in: once for each time the game is entered
    double stands_since = 0;
    int waiting = 0;       // searches without an answer yet
    bool held = false;     // the answers are in, and wait until the player stands in their own world
    bool free_asked = false;
    openworlds::Count count;
} g_world_notice;
uint32_t g_elsewhere = 0;


openworlds::Mode who_can_join() {
    return free_play_on()              ? openworlds::Mode::Free
           : g_cfg.password.empty()    ? openworlds::Mode::Open
                                       : openworlds::Mode::Password;
}
// Where these lines are asked for and said: a character of ours standing in their own world, nothing begun.
bool alone_at_home() {
    return g_role == Role::None && !g_free.member && !g_ahead.on && game::standing() && !game::down() && game::own_world() &&
           !game::on_trip() && !game::scene_plays();
}
void say_lines(const std::vector<openworlds::Line>& lines) {
    for (const openworlds::Line& l : lines) {
        say(l.text, l.first >= 0 ? std::to_wstring(l.first) : std::wstring(), l.second >= 0 ? std::to_wstring(l.second) : std::wstring());
    }
}

// These lobbies, counted. `room`: only worlds with room for one more. A friend's world is among them: no lobby says whose it is.
void count_worlds(const std::vector<uint64_t>& found, bool room, openworlds::Count* c) {
    const uint32_t clock = steam::server_time();
    for (uint64_t l : found) {
        if (l == g_lobby || !our_protocol(l)) continue;
        const std::string key = steam::lobby_data(l, kLobbyKeyPassword);
        if (steam::lobby_data(l, kLobbyKeyFree) == "1") {
            freeplan::World w;
            if (g_free.key.empty() || key != g_free.key || !freeplan::read(steam::lobby_data(l, kLobbyKeyFreeWorld), &w)) continue;
            const freeplan::Fit fit = freeplan::fit(w, 1, kMaxSessionPlayers, clock);
            if (fit != freeplan::Fit::Dead && (!room || fit == freeplan::Fit::Yes)) c->add_free(w.players);
            continue;
        }
        int players = 0, most = 0;
        openworlds::read_fill(steam::lobby_data(l, kLobbyKeyPlayers), &players, &most);
        if (room && players >= most) continue;
        if (key == kOpenKey) {
            c->add_open(players);
        } else if (steam::lobby_data(l, kLobbyKeyFriendsOnly) != "1") {
            c->add_locked(players);
        }
    }
}

void world_notice_say() {
    WorldNotice& n = g_world_notice;
    n.held = false;
    if (n.entry != freeplay::title_entries() || g_role != Role::None || g_free.member) return;
    if (!alone_at_home() || (g_friend_lines.looked && !g_friend_lines.looked())) {
        n.held = true;
        return;
    }
    LOG_INFO("[coop] Open to everyone now: %d open world(s) with %d player(s)%s; free play: %s, %d player(s)", n.count.open,
             n.count.open_players, n.count.open_known ? "" : " (Steam did not answer)",
             !n.free_asked ? "not offered" : n.count.free_known ? "asked for" : "Steam did not answer", n.count.free_players);
    // With Steam friends playing, the friends are what is said.
    if (g_friend_lines.entering && g_friend_lines.entering()) return;
    say_lines(openworlds::on_entering(n.count, who_can_join(), n.free_asked));
}

// The open worlds, for the question before a world is opened (question()): counted anew every 45 s while it could be asked, by a
// search that stands behind every other one. What is older than that by far is not told.
struct OpenCount {
    worldwords::Count count;
    double at = -1000, asked = -1000;
} g_open_count;
constexpr double kOpenCountEvery = 45, kOpenCountKeeps = 150;
void take_open_count(const openworlds::Count& c) {
    g_open_count.count = {true, c.open, c.open_players};
    g_open_count.at = now();
}
void open_count_tick() {
    if (now() - g_open_count.asked < kOpenCountEvery || question(false).what == worldwords::Question::None || !alone_at_home()) return;
    g_open_count.asked = now();
    steam::find_lobbies({{kLobbyKeyWorld, "1"}, {kLobbyKeyPassword, kOpenKey}}, 50, [](bool answered, std::vector<uint64_t> found) {
        if (!answered) return;
        openworlds::Count c;
        count_worlds(found, false, &c);
        take_open_count(c);
    }, true);
}

// A player who has just come into the game reads what is open to everyone, whatever their own "Who can join" says, and the way
// there. Three seconds after the character stands; nothing waits for it.
void world_notice_tick() {
    WorldNotice& n = g_world_notice;
    const unsigned entry = freeplay::title_entries();
    if (n.held) world_notice_say();
    if (n.entry == entry) return;
    if (g_role != Role::None) {  // they have chosen already, and these lines would come at the end of it
        n.entry = entry;
        return;
    }
    if (!alone_at_home()) {
        n.stands_since = 0;
        return;
    }
    if (!n.stands_since) n.stands_since = now();
    if (now() - n.stands_since < kStandsFirst) return;
    const uint32_t number = n.number + 1;
    n = WorldNotice{};
    n.number = number;
    n.entry = entry;
    n.free_asked = freeplay::available() && free_key_now();
    n.waiting = n.free_asked ? 2 : 1;
    const auto ask = [number](const char* key, bool free_play) {
        steam::find_lobbies({{kLobbyKeyWorld, "1"}, {kLobbyKeyPassword, key}}, 50, [number, free_play](bool answered, std::vector<uint64_t> found) {
            WorldNotice& on = g_world_notice;
            if (number != on.number) return;
            if (!answered) (free_play ? on.count.free_known : on.count.open_known) = false;
            count_worlds(found, false, &on.count);
            if (answered && !free_play) take_open_count(on.count);
            if (--on.waiting == 0) world_notice_say();
        }, true);
    };
    g_open_count.asked = now();
    ask(kOpenKey, false);
    if (n.free_asked) ask(g_free.key.c_str(), true);
}

// A world of our own.
void free_open() {
    if (!sign_in()) {
        g_free.look_at = now() + freeplan::kLookEvery;
        return say(refusals::line(Why::kNotReady));
    }
    begin_as_host();
    free_begins();
    g_free.world = true;
    g_free.lobby_asked = g_free.yielded = false;
    g_free.opened_at = g_free.beat_at = 0;
    g_free.merge_at = now();
    g_free.older = 0;
    g_free.reminded_at = now();
    LOG_INFO("[coop] Free play: we open a world%s", g_free.been ? ": the last one closed, and it is our turn" : "");
    set_step(Step::Opening);
}

// finish(): the session is over, whatever it was. In free play the next world is looked for.
void free_session_ends() {
    if (!g_free.world) return;
    g_free.world = false;
    g_free.lobby = 0;
    ++g_free.merges;  // (an answer to a look from before is dropped)
    if (!g_free.member) return;
    // The join has failed, and the vault is armed: the player stands at home, and has to know that this is free play already.
    if (freeplay::armed() && !g_free.been) {
        g_free.reminded_at = now();
        say(kMsgFreeRemind);
    }
    if (g_role == Role::Host) {
        g_free.look_at = now() + freeplan::kFirstLook;
        g_free.turn_at = now() + (g_free.yielded ? freeplan::kYielded : freeplan::kReopen);
    } else if (g_step == Step::GoingHome) {
        g_free.look_at = now() + freeplan::kFirstLook;
        g_free.turn_at = now() + g_free.rank * freeplan::kTurn;
    } else {
        g_free.look_at = now() + freeplan::kLookEvery;
    }
}

// Host: is there an older world with room for all of us? Then we go there, so that everybody who plays free play meets. Seen
// twice, with its host's sign of life between.
void free_merge() {
    if (g_role != Role::Host || g_step != Step::Hosting || !g_up || now() - g_free.merge_at < freeplan::kMergeEvery) return;
    if (now() - g_free.opened_at < freeplan::kMergeAge || !game::standing() || game::on_trip() || g_boss_fight) return;
    int room = g_cfg.room;
    for (const Peer& p : g_peers) {
        if (!p.arrived || p.loading || p.boss_fight) return;
        room = (std::min)(room, p.room);
    }
    g_free.merge_at = now();
    const uint32_t number = ++g_free.merges;
    steam::find_lobbies({{kLobbyKeyWorld, "1"}, {kLobbyKeyPassword, g_free.key}}, 50, [number, room](bool, std::vector<uint64_t> found) {
        if (number != g_free.merges || g_role != Role::Host || g_step != Step::Hosting || g_boss_fight) return;
        found.erase(std::remove(found.begin(), found.end(), g_lobby), found.end());
        const std::vector<freeplan::World> all = free_worlds(found, coop_players(), room);
        const uint64_t before = g_free.older;
        const uint32_t beat = g_free.older_beat;
        g_free.older = 0;
        if (all.empty() || !freeplan::older(all[0], g_free.ours)) return;
        g_free.older = all[0].lobby;
        g_free.older_beat = all[0].beat;
        if (before != g_free.older || beat == g_free.older_beat) return;
        LOG_INFO("[coop] Free play: an older world has room for the %d of us: ours closes, and we all go there", coop_players());
        say(kMsgFreeOlder);
        g_free.yielded = true;
        free_close();
    });
}

// The player goes: by the game's own way to the title, as soon as it takes that.
void free_goes() {
    if (!game::quit_asked() && now() - g_free.asked_at >= freeplan::kAskAgain) {
        g_free.asked_at = now();
        if (freeplay::request_title()) LOG_INFO("[coop] Free play: the game is asked for the title screen");
    }
    if (g_free.quit_told || now() - g_free.leaving_at < freeplan::kTitleWithin) return;
    g_free.quit_told = true;
    LOG_ERROR("[coop] Free play: the title screen has not come in %.0f s", freeplan::kTitleWithin);
    say(kMsgFreeQuit);
}

void free_tick() {
    if (!g_free.member) return;
    if (freeplay::title_entries() != g_free.title) {
        if (freeplay::armed()) return;  // (put away as soon as the game writes nothing any more)
        if (g_role != Role::None) finish();
        return free_ends("the title screen");
    }
    if (g_role == Role::None && !freeplay::armed()) return free_ends("the vault was not armed: nothing of it has happened");
    if (g_free.leaving) return free_goes();
    if (freeplay::armed() && now() - g_free.reminded_at >= freeplan::kRemindEvery) {
        g_free.reminded_at = now();
        say(kMsgFreeRemind);
    }
    if (g_role != Role::None) return free_merge();
    // Between two worlds, at home.
    if (now() < g_free.look_at || begin_blocked() || game::quit_asked()) return;
    if (!sign_in()) {
        g_free.look_at = now() + freeplan::kLookEvery;
        return;
    }
    free_look(nullptr);
}

}  // namespace

// ---------------------------------------------------------------- the parts
void add_part(const Part& part) { g_parts.push_back(part); }

bool send(uint64_t to, const void* data, uint32_t size) {
    Header h{};
    if (size < sizeof(h)) return false;
    std::memcpy(&h, data, sizeof(h));
    if (g_role == Role::Invader) return false;  // (nobody would hear it)
    bool invaders = false, sent = false;
    for (const Part& p : g_parts) invaders = invaders || (p.invaders && p.first && h.type >= p.first && h.type <= p.last);
    for (const Peer& p : g_peers) {
        if ((to && p.id != to) || (p.role == Role::Invader && !invaders)) continue;
        sent = steam::send(p.id, data, size) || sent;
    }
    return sent;
}

uint64_t host_id() {
    if (!g_begun) return 0;
    return g_role == Role::Host ? steam::self() : g_host;
}

std::vector<Member> members() {
    std::vector<Member> out;
    if (!g_begun) return out;
    out.push_back({steam::self(), g_role});
    for (const Peer& p : g_peers) out.push_back({p.id, p.role});
    return out;
}

// ---------------------------------------------------------------- the player's requests
void configure(const Config& cfg) {
    use_config(cfg);
    static bool first = true;
    if (first) {
        freeplay::keep<g_owed>("Rune Arcs");
        freeplay::keep<g_invade_open_at>("the pause after an invasion of our world");
    }
    first = false;
    steam::set_accept_check([](uint64_t peer) {
        if (find(peer) || (g_host && peer == g_host)) return true;
        if (const auto e = g_expected.find(peer); e != g_expected.end() && now() < e->second) return true;
        if (in_group(peer) || (g_group.host && peer == g_group.host)) return true;
        // (a friend's game: it knocks, or it brings an invitation)
        return known_friend(peer) || (g_role == Role::Host && (in_our_lobby(peer) || vouched(peer)));
    });
    steam::on_lobby_word(&on_lobby_word);
    steam::on_p2p_failed([](uint64_t peer, int error) {
        LOG_INFO("[coop] Session: Steam lost the link to %s (error %d)", who(peer).c_str(), error);
    });
    game::set_rules({&keep_the_session, &trip_begins, &trip_ends});
}

void reconfigure(const Config& cfg) {
    std::lock_guard<std::mutex> lock(g_next_lock);
    g_next_cfg = cfg;
    g_next = g_next_new = true;
}

void host() {
    if (free_entry()) return;
    if (!may_begin("host")) return;
    if (g_cfg.friends_only && !g_cfg.friends_list) {
        LOG_ERROR("[coop] Session: a world for friends alone, and the friends list is off: not opened");
        return;
    }
    if (!sign_in()) return say(refusals::line(Why::kNotReady));
    begin_as_host();
    if (g_cfg.friends_only) {
        // They need no lobby, so the world does not wait for one, nor for Steam to open it.
        LOG_INFO("[coop] Session: only our Steam friends and who we invite can join our world%s",
                 has_lobby() ? "; it has a lobby for invaders" : ": no lobby");
        set_step(Step::Hosting);
        if (has_lobby()) open_lobby();
        return;
    }
    set_step(Step::Opening);
    open_lobby();
}

void join() {
    if (free_entry()) return;
    if (!may_begin("join")) return;
    if (!sign_in()) return say(refusals::line(Why::kNotReady));
    begin_as(Role::Guest, kMsgSearch);
    if (g_ahead.on && g_ahead.key != g_key) ahead_ends();
    if (!g_ahead.on) return search();
    g_ahead.used = true;
    set_step(Step::Searching);
    if (g_ahead.lobby) go_on_from_ahead();
}

void look_ahead() {
    if (g_ahead.on || free_play_on() || begin_refusal()) return;
    g_ahead = Ahead{};
    g_ahead.on = true;
    g_ahead.since = now();
    g_ahead.key = g_key;
    const uint32_t ticket = ++g_ahead_ticket;
    // What does not come about in this way is begun once more by the join itself.
    const auto nothing = [] {
        const bool used = g_ahead.used;
        ahead_ends();
        if (used) search();
    };
    steam::find_lobbies({{kLobbyKeyWorld, "1"}, {kLobbyKeyPassword, g_key}}, 50, [ticket, nothing](bool answered, std::vector<uint64_t> found) {
        if (ticket != g_ahead_ticket) return;
        if (answered && !found.empty()) found = worlds_to_join(found);
        if (!answered || found.empty() || !our_protocol(found.front())) return nothing();
        g_ahead.worlds.assign(found.begin() + 1, found.end());
        steam::join_lobby(found.front(), [ticket, nothing](bool ok, uint64_t entered) {
            if (ticket != g_ahead_ticket) {
                if (ok && entered != g_lobby) steam::leave_lobby(entered);
                return;
            }
            const uint64_t owner = ok ? steam::lobby_owner(entered) : 0;
            if (ok) g_ahead.lobby = entered;
            if (!owner || owner == steam::self()) return nothing();
            g_ahead.host = owner;
            meet_the_host(entered, owner);
            if (g_ahead.used) go_on_from_ahead();
        });
    });
}

void invade() {
    if (g_role == Role::Invader) {
        if (const char* why = hunt_refusal()) {
            LOG_INFO("[coop] Session: another player to hunt: not now: %s", why);
            return;
        }
        LOG_INFO("[coop] Session: the host is asked for another player to hunt");
        say(kMsgAgain);
        const SimpleMsg m = message<SimpleMsg>(kAgain);
        steam::send(g_host, &m, sizeof(m));
        g_again_at = now();
        return;
    }
    if (g_free.member) {
        LOG_INFO("[coop] Session: invade: not in free play");
        return say(kMsgFreeNot);
    }
    if (g_role == Role::Host && g_step == Step::Hosting) return group_invade();
    if (g_role != Role::None) {
        LOG_INFO("[coop] Session: invade: not from a session (%s)", step_name(g_step));
        return say(kMsgNotFromHere);
    }
    if (!may_begin("invade")) return;
    if (!sign_in()) return say(refusals::line(Why::kNotReady));
    begin_as(Role::Invader, kMsgInvadeSearch);
    search();
}

bool join_friend(uint64_t id, bool through) {
    if (g_free.member) {
        LOG_INFO("[coop] Session: join a friend: not in free play");
        say(kMsgFreeNot);
        return false;
    }
    if (!may_begin("join a friend")) return false;
    if (!known_friend(id)) {
        LOG_INFO("[coop] Session: %s is not on our Steam friends list, or the list is off", steam::tag(id).c_str());
        return false;
    }
    if (!sign_in()) {
        say(refusals::line(Why::kNotReady));
        return false;
    }
    begin_as(Role::Guest, kMsgGuestStart);
    g_knock.by_friendship = g_knock.told_in = true;
    if (through) {
        LOG_INFO("[coop] Session: our friend %s is in another player's world: asking them for the way in", steam::tag(id).c_str());
        g_knock.through = id;
        g_knock.sent_at = -1000;
        return set_step(Step::Searching), true;
    }
    LOG_INFO("[coop] Session: knocking at our friend %s", steam::tag(id).c_str());
    knock_at(id);
    return true;
}

bool invite_friend(uint64_t id) {
    if (!friend_world().hosting || !known_friend(id)) return false;
    g_invited.insert(id);
    InviteMsg m = message<InviteMsg>(kInvite);
    m.protocol = kProtocol;
    strncpy_s(m.mod, g_mod.c_str(), _TRUNCATE);
    LOG_INFO("[coop] Session: our friend %s is invited to our world", steam::tag(id).c_str());
    if (!find(id)) g_links_to_close[id] = now() + kInviteLink;
    return steam::send(id, &m, sizeof(m));
}

void on_invited(void (*fn)(uint64_t, uint32_t, const std::string&)) { g_invited_fn = fn; }

const char* begin_refusal() {
    return g_role != Role::None || g_free.member ? "a session is on already"
                                                 : begin_blocked();
}

static const char* begin_blocked() {
    return !steam::ready() || !steam::online() ? "Steam is not connected"
           : !game::standing()                   ? "no character stands in a world"
           : !game::own_world()                  ? "we are not in our own world"
                                                 : nullptr;
}

FriendWorld friend_world() {
    FriendWorld w;
    w.free = g_free.member;
    w.hosting = !w.free && g_role == Role::Host && g_step == Step::Hosting && g_up && !g_hidden;
    w.open = w.hosting && friends_come_in();
    w.guest = visiting() && g_step >= Step::Loading && g_step < Step::GoingHome;
    const Peer* host = g_role == Role::Guest && g_step == Step::InWorld && !w.free ? find(g_host) : nullptr;
    w.door = host && (host->world & kWorldFriends);
    w.players = 1 + static_cast<int>(g_peers.size());
    w.limit = holds();
    w.grace = game::last_grace();
    return w;
}

static void leave_as(ByeReason why) {
    if (g_role == Role::None || g_step == Step::Closing || g_step == Step::Leaving || g_step == Step::GoingHome) {
        LOG_INFO("[coop] Session: leave: nothing to leave (%s)", step_name(g_step));
        return;
    }
    see_the_load();
    LOG_INFO("[coop] Session: the player leaves (%s)", step_name(g_step));
    if (g_role == Role::Host) {
        if (g_step == Step::Opening) return finish(kMsgClosed);
        bye_to_all(why);
        return set_step(Step::Closing);
    }
    if (g_step >= Step::Loading) {
        open_world_left();
        if (g_role == Role::Invader && !g_home_at) say(kMsgReturnHome);
        return set_step(Step::Leaving);
    }
    // Nothing of the game has loaded yet.
    if (g_step == Step::Joining) game::undo_join();
    bye_to_all(kByeLeaves);
    finish();
}

// Free play ends at the title screen, wherever the player is in it. Before the vault is armed nothing of it has happened: then
// it is just given up.
static void free_leave() {
    if (freeplay::armed() && g_free.leaving) {
        LOG_INFO("[coop] Free play: leave: on the way to the title already");
        return;
    }
    LOG_INFO("[coop] Free play: the player leaves (%s)", step_name(g_step));
    see_the_load();
    if (visiting() && g_step < Step::Loading) {  // (nothing of the game has loaded yet)
        if (g_step == Step::Joining) game::undo_join();
        bye_to_all(kByeLeaves);
        finish();
    } else if (!freeplay::armed() && g_role == Role::Host) {
        finish(kMsgClosed);
    }
    if (!freeplay::armed()) return free_ends("the player leaves before it was armed");
    g_free.leaving = true;
    g_free.leaving_at = now();
    g_free.asked_at = -1000;
    say(kMsgFreeLeave);
}

void leave() {
    if (g_free.member) return free_leave();
    if (g_group.phase == Group::Phase::Back) group_ends("the player leaves");
    // A host does not close its world on an invader who has just come. (An ending of the story and the title are not held up.)
    if (g_role == Role::Host && g_view.undecided() && !g_view.rest_ends_it()) {
        LOG_INFO("[coop] Session: leave: not in the first three minutes of an invasion");
        return say(kMsgInvaderHere);
    }
    leave_as(kByeCloses);
}
void leave_for_journey() { leave_as(kByeJourney); }

const wchar_t* const kMsgInvitesYou = TR(L"{} invites you to their world");
void tell(const std::wstring& english, const std::wstring& name, const std::string& logged) {
    say(english, name, {}, text::widen(logged));
}

void game_closing() {
    if (g_role != Role::None) bye_to_all(g_role == Role::Host ? kByeCloses : kByeLeaves);
}

// ---------------------------------------------------------------- invasions
const invasion::View& invasion() { return g_view; }
// (In a free play world no invader holds a travel up: whoever travels goes alone, and invaders come and go there all the time.)
bool no_travel() { return !g_free.world && g_view.holds(steam::self()); }
bool no_rest() { return g_view.holds(steam::self()) && !g_view.rest_ends_it(); }
bool fallen_waits() { return in_session() && g_view.waits(steam::self()); }
void rest_begins() {
    if ((g_role != Role::Host && g_role != Role::Guest) || !g_view.rest_ends_it()) return;
    say(kMsgRestSends);
    if (g_role == Role::Host) send_all_home(kByeRest);
}
void memory_used() {
    if (g_role == Role::Host) return memory_sends_home();
    if (g_role != Role::Guest || g_step != Step::InWorld) return;
    const SimpleMsg m = message<SimpleMsg>(kMemory);
    steam::send(g_host, &m, sizeof(m));
}
void set_boss_fight(bool on) { g_boss_fight = on; }
bool boss_fight() { return g_boss_fight; }
bool can_taunt() { return g_role == Role::Host && g_step == Step::Hosting && !g_free.world && g_cfg.allow_invaders; }
void taunt() {
    if (!can_taunt()) return;
    g_fingers = !g_fingers;
    if (g_fingers) g_invade_open_at = 0;
    LOG_INFO("[coop] Invasion: our world %s", g_fingers ? "asks for invaders: no cooldown" : "does not ask for invaders any more");
    say(g_fingers ? kMsgTauntOn : kMsgTauntOff);
    say_in_lobby();
}

bool taunting() { return g_fingers; }

// ---------------------------------------------------------------- the Ominous Tome
tome::Law law() {
    tome::Law l;
    if (g_role == Role::Invader || !in_session()) return l;
    l.free = g_free.world;
    l.hand = l.free && g_hand;
    if (l.free) return l;
    const Peer* host = g_role == Role::Guest ? find(g_host) : nullptr;
    l.rule = g_role == Role::Host ? g_rule : host ? static_cast<tome::Rule>((host->world & kWorldRule) / 16) : tome::Rule::Peace;
    return l;
}
bool can_use_tome() {
    return g_free.world ? g_role != Role::Invader && in_session() : g_role == Role::Host && g_step == Step::Hosting;
}
void use_tome() {
    if (!can_use_tome()) return;
    if (g_free.world) {
        g_hand = !g_hand;
        LOG_INFO("[coop] Duels: our hand is %s", g_hand ? "up" : "down");
        return say(g_hand ? kMsgHandUp : kMsgHandDown);  // (the others hear of it with the next word on us, at once: info_changed)
    }
    g_rule = tome::next(g_rule);
    LOG_INFO("[coop] World rules: %d (0 peace, 1 allies can harm each other, 2 the host against the guests, 3 free for all)",
             static_cast<int>(g_rule));
    say(kMsgRule[static_cast<int>(g_rule)]);
}
bool can_group_invade() { return g_role == Role::Host && g_step == Step::Hosting && !g_free.world; }
const char* hunt_refusal() {
    return g_role != Role::Invader || g_step != Step::InWorld ? "we have not invaded a world"
           : g_home_at || !g_view.undecided()                 ? "the invasion is decided"
           : g_moves_left <= 0                                ? "three times is the most"
           : g_again_at || g_move_at                          ? "it was asked for already"
           : game::down() || game::on_trip() || !game::standing() ? "a load, or we are down"
           : game::in_combat()                                ? "combat"
                                                              : nullptr;
}

void log_state() {
    LOG_INFO("[coop] Session: %s for %.0f s; the game's session %s, our lobby %s, sign-in %s, %s", step_name(g_step),
             g_step_at ? in_step() : 0.0, in_session() ? "up" : "not up",
             g_lobby ? steam::in_lobby(g_lobby) ? "open" : "GONE" : "none", cutoff::sign_in_text(cutoff::sign_in_state()),
             g_begun ? "the parts take part" : "the parts rest");
    for (const Peer& p : g_peers) {
        LOG_INFO("[coop] Session: %s: %s, %s%s, in %s, last grace %u, heard %.1f s ago, round trip %d ms", who(p.id).c_str(),
                 p.role == Role::Host ? "the host" : p.invader ? "an invader" : "a guest", p.arrived ? "arrived" : "on the way in",
                 p.loading ? ", loading" : "",
                 p.map == -1 ? "no map" : game::map_name(static_cast<uint32_t>(p.map)).c_str(), p.last_grace, now() - p.last_seen, p.rtt_ms);
    }
    if (hosting() && g_up) {
        std::vector<uint64_t> all{steam::self()};
        for (const Peer& p : g_peers) all.push_back(p.id);
        for (uint64_t id : all) {
            std::string blocks;
            for (const invasion::Held& h : game::blocks_of(id)) {
                blocks += (blocks.empty() ? "" : ", ") + game::map_name(h.block);
                if (!h.loaded_by.empty()) blocks += " (+" + std::to_string(h.loaded_by.size()) + ")";
            }
            LOG_INFO("[coop] Session: blocks of %s, and how many others have them: %s", id == steam::self() ? "ours" : who(id).c_str(),
                     blocks.empty() ? "none" : blocks.c_str());
        }
    }
    if (g_free.member) {
        LOG_INFO("[coop] Free play: on; the vault %s, %s%s; the next look in %.0f s, our turn in %.0f s", freeplay::armed() ? "is armed" : "is NOT armed yet",
                 g_free.world ? "in a world or on the way" : "between two worlds", g_free.leaving ? ", leaving" : "",
                 (std::max)(0.0, g_free.look_at - now()), (std::max)(0.0, g_free.turn_at - now()));
    }
    if (g_invade_open_at > now()) LOG_INFO("[coop] Invasion: the next invader may come in %.0f s", g_invade_open_at - now());
    if (!g_view.number) return;
    LOG_INFO("[coop] Invasion %u: %s for %.0f s, %s", g_view.number, g_view.on ? "on" : "over", g_view.seconds,
             g_view.outcome == Outcome::None ? "undecided" : g_view.outcome == Outcome::Won ? "the invaders have won" : "the invaders are down");
    for (const invasion::Fighter& f : g_view.who) {
        LOG_INFO("[coop] Invasion %u: %s: %s%s%s%s", g_view.number, f.id == steam::self() ? "we" : who(f.id).c_str(),
                 f.invader ? "an invader" : "a co-op player", f.fights ? ", in the fight" : "", f.fell ? ", down" : "", f.hunted ? ", hunted" : "");
    }
}

// ---------------------------------------------------------------- questions
bool active() { return g_role != Role::None || g_free.member; }
bool in_session() {
    if (g_role == Role::Host) return g_up;
    return visiting() && (g_step == Step::InWorld || g_step == Step::Leaving);
}
bool with_others() { return in_session() && (g_role != Role::Host || !g_peers.empty()); }
bool hosting() { return g_role == Role::Host; }

bool world_words(std::string* out) {
    if (g_role != Role::Host || !g_up || !g_lobby || g_hidden) return false;
    std::string levels, roles = "h0", each = "h" + std::to_string(std::max(0, game::own_level()));
    if (game::own_level() > 0) levels = std::to_string(game::own_level());
    bool boss = g_boss_fight;
    for (const Peer& p : g_peers) {
        const std::string level = std::to_string(std::max(0, p.soul_level));
        if (!p.invader && p.soul_level > 0) levels += (levels.empty() ? "" : ",") + level;
        roles += p.invader ? ",i0" : ",c0";
        each += (p.invader ? ",i" : ",c") + level;
        boss = boss || (!p.invader && p.boss_fight);
    }
    char numbers[96];
    std::snprintf(numbers, sizeof(numbers), "%d %d %d 0 %d %d %d", 1 + static_cast<int>(g_peers.size()), coop_players(), invaders(),
                  g_cfg.max_players, holds(), g_cfg.extra_invaders);
    char fights[48];
    std::snprintf(fights, sizeof(fights), "%d %d %d", g_fought.arrived, g_fought.fallen, g_fought.lost);
    const bool locked = !g_free.world && (g_cfg.friends_only || !g_cfg.password.empty());
    *out = "mod=" + g_mod + "\nproto=" + std::to_string(kProtocol) + "\nlevels=" + levels + "\ncounts=" + numbers + "\nvows=" + roles +
           "\nplv=" + each + "\nfights=" + fights + "\nboss=" + (boss ? "1" : "0") + "\ninvade=" + (takes_invaders() ? "1" : "0") +
           "\nfull=" + (room_for_invader() ? "0" : "1") + "\nfree=" + (g_free.world ? "1" : "0") + "\npw=" + (locked ? "1" : "0") + "\n";
    return true;
}
bool guest() { return g_role == Role::Guest; }
bool invader() { return g_role == Role::Invader; }
bool coop_guest_in_world() { return g_role == Role::Guest && g_step == Step::InWorld; }
uint64_t world_owner() { return visiting() && !game::own_world() ? g_host : steam::self(); }
const std::vector<PeerInfo>& peers() { return g_public; }
bool on_the_way_out(uint64_t id) {
    return id && std::any_of(std::begin(g_ways_out), std::end(g_ways_out), [id](const WayOut& w) { return w.id == id; });
}
bool player_loading(uint64_t id) {
    const Peer* p = find(id);
    return p && (p->loading || !p->arrived);
}
bool anyone_loading() {
    return std::any_of(g_peers.begin(), g_peers.end(), [](const Peer& p) { return p.loading || !p.arrived; });
}

// ---------------------------------------------------------------- travel to the others
bool travel_offer(TravelOffer* out) {
    const Peer* best = nullptr;
    for (const Peer& p : g_peers) {
        if (!p.trip_grace || now() - p.trip_at >= kFollowFor) continue;
        if (p.trip_grace == g_been_grace && now() - g_been_at < kBeenThere) continue;  // who follows is not followed
        if (!best || p.trip_at > best->trip_at) best = &p;
    }
    if (!best || !in_session()) return false;
    out->who = best->id;
    out->grace = best->trip_grace;
    out->seconds_left = kFollowFor - (now() - best->trip_at);
    return true;
}

const char* travel_refusal() {
    if (!in_session()) return "no session";
    if (g_role == Role::Invader) return "an invader does not travel";
    if (no_travel()) return "an invader is near";
    if (g_step != Step::InWorld && g_step != Step::Hosting) return "we are leaving";
    if (game::on_trip() || !game::standing()) return "a load";
    if (game::persons_world()) return "a fight in the world of one of the story's people";
    return nullptr;
}

bool travel_to(uint32_t grace) {
    const char* why = grace ? travel_refusal() : "no grace";
    const bool went = !why && game::travel_to_grace(grace);
    LOG_INFO("[coop] Session: travel to the grace %u: %s", grace,
             went ? "the game loads it" : why ? why : "the game did not begin it");
    return went;
}

void comes_to_us(uint64_t id) {
    constexpr double kOnce = 20.0;  // (their game asks again while its player waits)
    Peer* p = find(id);
    if (!p || p->invader || now() - std::exchange(p->comes_at, now()) < kOnce) return;
    say_of(*p, kMsgComing);
}

void fights_elsewhere(uint64_t id, bool there) {
    const Peer* p = find(id);
    if (p && !p->invader) say_of(*p, there ? kMsgFightsElsewhere : kMsgFightOver);
}

void set_grace_name(std::wstring (*name)(uint32_t grace)) { g_grace_name = name; }
void set_in_fight(bool (*fn)()) { g_in_fight = fn; }
void set_last_place(int (*fn)()) { g_last_place = fn; }
void set_travels(bool (*fn)()) { g_travels = fn; }

void set_net_ready(bool ready) { g_net_ready = ready; }

int item_discovery() {
    uint8_t w = 0;
    if (g_role == Role::Host && g_step == Step::Hosting) w = world_told();
    if (g_role == Role::Guest && g_step == Step::InWorld) {
        const Peer* host = find(g_host);
        w = host ? host->world : 0;
    }
    if (g_free.world && w) return kDiscoveryFree;
    return (w & kWorldInvaders) && (w & kWorldBonus) ? kDiscoveryOpen : 0;
}

int net_rate() {
    if (!g_net_ready || g_role == Role::None || g_peers.empty()) return 0;
    // Who is not in the world yet does not count: one who knocked again and again and never got in held everybody at the game's own
    // twelve updates a second for minutes (log of 2026-12-31, 23:12 to 23:21).
    if (std::any_of(g_peers.begin(), g_peers.end(), [](const Peer& p) { return p.arrived && !p.net_rate; })) return 0;
    const Peer* const host = find(g_host);
    return g_role == Role::Host ? our_rate() : host ? host->net_rate : 0;
}
bool free_play_on() { return g_free.member || (g_cfg.free_play && g_cfg.password.empty() && !g_cfg.friends_only); }
bool free_in() { return g_free.member; }
worldwords::Question question(bool lantern) {
    worldwords::Question q;
    if (g_role != Role::None || g_free.member) return q;
    if (free_play_on()) {
        if (now() < g_free.offer_until) q.what = worldwords::Question::Free;
        q.full = g_free.full || g_free.big;
    } else if (!lantern && g_cfg.password.empty() && !g_cfg.friends_only) {
        q.what = worldwords::Question::Open;
    }
    q.count = g_open_count.count;
    q.count.known = q.count.known && now() - g_open_count.at < kOpenCountKeeps;
    return q;
}
bool free_world() { return g_free.world; }
void set_free_rules(void (*fn)(bool on)) { g_free_rules = fn; }
void set_friend_lines(const FriendLines& lines) { g_friend_lines = lines; }
// A join that found no world is followed by what is open under the other choices, a friend's world first. Only worlds with room.
void tell_elsewhere() {
    const uint32_t number = ++g_elsewhere;
    const unsigned entry = freeplay::title_entries();
    const bool free_offered = freeplay::available() && free_key_now();
    steam::find_lobbies({{kLobbyKeyWorld, "1"}}, 50, [number, entry, free_offered](bool answered, std::vector<uint64_t> found) {
        // (another join begun since, or a return to the title: nothing is said)
        if (number != g_elsewhere || entry != freeplay::title_entries() || !alone_at_home()) return;
        openworlds::Count c;
        count_worlds(found, true, &c);
        LOG_INFO("[coop] No world found; with room elsewhere%s: %d open world(s) with %d player(s), the free play world with %d, %d with "
                 "a password with %d", answered ? "" : " (Steam did not answer)", c.open, c.open_players, c.free_players, c.locked,
                 c.locked_players);
        if (g_friend_lines.elsewhere) g_friend_lines.elsewhere();
        say_lines(openworlds::elsewhere(c, who_can_join(), free_offered));
    }, true);
}
bool free_entry() {
    if (g_free.member) {
        if (g_role == Role::None && !g_free.leaving) {
            LOG_INFO("[coop] Free play: the player asks for a world: we look now, and open one if there is none");
            g_free.look_at = g_free.turn_at = now();
        } else {
            LOG_INFO("[coop] Free play: a world is asked for: %s", g_free.leaving ? "we are leaving" : step_name(g_step));
            say(g_free.leaving ? kMsgFreeQuit : kMsgFreeRemind);
        }
        return true;
    }
    if (!free_play_on() || g_role != Role::None) return false;
    if (!freeplay::available()) {
        LOG_INFO("[coop] Session: FreePlay is on and the save file cannot be protected: no world is opened or joined");
        say(kMsgFreeNoVault);
        return true;
    }
    if (g_cfg.test_machine && g_cfg.free_realm.empty()) {
        LOG_INFO("[coop] Free play: RemoteControl is on and FreePlayRealm is empty: a test's world must not meet real players");
        say(kMsgFreeRealm);
        return true;
    }
    if (!may_begin("free play")) return true;
    if (!sign_in()) {
        say(refusals::line(Why::kNotReady));
        return true;
    }
    if (now() < g_free.offer_until) {
        free_open();
    } else {
        free_look(kMsgFreeLook);
    }
    return true;
}
std::string game_tag() { return {}; }
void show_block_tick() {}
bool install_invader_bars() { return true; }
bool install_save_world() { return true; }

// ---------------------------------------------------------------- the tick
// ---------------------------------------------------------------- group invasions
// As in the other editions: a host with its world open, with guests or alone, uses the Baleful Eye Orb, and the whole party invades
// another world together. Our world stays open while one is looked for, to co-op players and to invaders alike, and an invasion of it
// comes first: it calls the search off.
//
// The search is an invader's (worlds_to_invade), for worlds whose lobby has room for all of us. Each is asked in turn: our game
// enters its lobby beside our own and asks its host, who checks what it checks for a knock, for the whole group, and keeps the
// places (kGroupHoldFor). With a yes our world closes and everybody knocks there from home, the guests after a load. Back home, the
// host opens its world again and tells the others, who come back as they came: the group is let in without the password.
namespace {

using Phase = Group::Phase;
const char* phase_name(Phase p) {
    static const char* const kNames[] = {"none", "looking for a world", "asking a world", "our world closes", "going there", "there", "on the way back"};
    return kNames[static_cast<int>(p)];
}
void group_phase(Phase p) {
    LOG_INFO("[coop] Group invasion: %s -> %s", phase_name(g_group.phase), phase_name(p));
    g_group.phase = p;
    g_group.since = now();
    g_group.sent_at = -1000;
}
void group_word(GroupWhat what, uint8_t status = 0, uint64_t lobby = 0, uint64_t only = 0) {
    GroupMsg m = message<GroupMsg>(kGroup);
    m.what = what;
    m.status = status;
    m.lobby = lobby;
    for (uint64_t id : g_group.members) {
        if (id != steam::self() && (!only || id == only)) steam::send(id, &m, sizeof(m));
    }
}
void group_leaves_lobby() {
    if (g_group.lead && g_group.host) {  // (it keeps places for us)
        GroupMsg m = message<GroupMsg>(kGroup);
        m.what = kGroupOff;
        steam::send(g_group.host, &m, sizeof(m));
    }
    if (g_group.lobby && g_group.lobby != g_lobby) steam::leave_lobby(g_group.lobby);
    if (g_group.host && g_group.host != g_host && !find(g_group.host)) g_links_to_close[g_group.host] = now() + kLinkCloseAfter;
    g_group.lobby = g_group.host = 0;
}
void group_ends(const char* why) {
    if (g_group.phase == Phase::None) return;
    LOG_INFO("[coop] Group invasion: over (%s): %s", phase_name(g_group.phase), why);
    if (g_group.lead && g_group.phase >= Phase::Close && !g_group.reopened) group_word(kGroupBack, 2);
    if (!g_group.lead && !(g_role == Role::Guest && g_host == g_group.leader)) {
        GroupMsg m = message<GroupMsg>(kGroup);
        m.what = kGroupOff;
        steam::send(g_group.leader, &m, sizeof(m));
    }
    ++g_group_ticket;
    group_leaves_lobby();
    for (uint64_t id : g_group.members) {
        if (id != steam::self() && !find(id)) g_links_to_close[id] = now() + kLinkCloseAfter;
    }
    g_group = Group{};
}
bool group_solo() { return g_group.members.size() <= 1; }

// Why our party cannot go now; the player reads it. `who`: all who would go.
std::wstring group_refusal(std::vector<uint64_t>* who, std::wstring* name) {
    if (!g_up || g_hidden || !game::standing() || !game::own_world() || game::sign_begins() || game::down() || game::on_trip()) return kMsgGroupNotNow;
    if (invaders() > 0 || g_view.undecided() || summoned::invaders() > 0) return kMsgGroupInvader;  // (or one of the story's)
    if (!g_wanted.empty() || kept_from(0) > 0) return kMsgGroupIncoming;
    if (boss_holds()) return kMsgGroupBoss;
    who->assign(1, steam::self());
    for (const Peer& p : g_peers) {
        if (g_group.phase != Phase::None && !in_group(p.id)) continue;  // (who came during the search stays out of it)
        if (!p.arrived || p.loading || p.down || p.elsewhere) return *name = label(p), kMsgGroupWait;
        if (p.boss_fight) return kMsgGroupBoss;
        who->push_back(p.id);
    }
    if (who->size() > kGroupMost) return *name = std::to_wstring(who->size()), kMsgGroupTooMany;
    return {};
}

void group_next_world();
void group_none() {
    if (!group_solo() || !g_group.refused.all()) say(group_solo() ? kMsgGroupNoneSolo : kMsgGroupNone);
    if (g_group.refused.all()) {
        for (const std::wstring& why : refusals::no_world(g_group.refused)) say(why);
    }
    group_word(kGroupLooks, 1);
    group_ends("no world for us");
}
void group_search() {
    ++g_group.searches;
    g_group.search_at = 0;
    const uint32_t ticket = ++g_group_ticket;
    steam::find_lobbies({{kLobbyKeyWorld, "1"}, {kLobbyKeyInvade, invaders_word()}}, 50, [ticket](bool answered, std::vector<uint64_t> found) {
        if (ticket != g_group_ticket || g_group.phase != Phase::Search) return;
        int level = game::own_level(), other = 0;
        for (const Peer& p : g_peers) {
            if (in_group(p.id)) level = std::max(level, p.soul_level);
        }
        const std::string ours = std::to_string(g_cfg.test_protocol ? static_cast<uint32_t>(g_cfg.test_protocol) : kProtocol);
        const uint32_t clock = steam::server_time();
        std::vector<invasion::World> open;
        invasion::Refused& no = g_group.refused = invasion::Refused{};
        for (uint64_t l : found) {
            invasion::World w;
            w.lobby = l;
            w.levels = invasion::read_levels(steam::lobby_data(l, kLobbyKeyLevels));
            w.gap = levelcap::gap_from_lobby(steam::lobby_data(l, kLobbyKeyGap));
            w.fingers = steam::lobby_data(l, kLobbyKeyFingers) == "1";
            w.free = steam::lobby_data(l, kLobbyKeyFree) == "1";
            const int room = std::atoi(steam::lobby_data(l, kLobbyKeyInvadeRoom).c_str());
            const uint32_t until = static_cast<uint32_t>(std::strtoul(steam::lobby_data(l, kLobbyKeyCooldown).c_str(), nullptr, 10));
            const std::string state = steam::lobby_data(l, kLobbyKeyInvadeNow);
            if (l == g_lobby) continue;
            if (steam::lobby_data(l, kLobbyKeyProtocol) != ours) {
                ++other;
            } else if (w.cap() && level > w.cap()) {
                no.add_level(w.cap());
            } else if (clock && until > clock) {
                no.add_cooldown(until - clock);
            } else if (state == "boss") {
                ++no.boss;
            } else if (state != "open" || room < static_cast<int>(g_group.members.size())) {
                ++no.full;
            } else {
                open.push_back(w);
            }
        }
        LOG_INFO("[coop] Group invasion: %s%zu world(s) with room for %zu of us, the highest at level %d; %d too low in level, %d invaded recently, %d in a boss fight, %d without the room, %d of another version", answered ? "" : "Steam did not answer; ",
                 open.size(), g_group.members.size(), level, no.level, no.cooldown, no.boss, no.full, other);
        g_group.worlds = invasion::in_order(open, level, g_random);
        if (g_group.worlds.size() > kMostWorlds) g_group.worlds.resize(kMostWorlds);
        if (!g_group.worlds.empty()) return group_next_world();
        if (g_group.searches >= 2) return group_none();
        g_group.search_at = now() + 2.0;  // a lobby that was just made is not found at once
    });
}
void group_next_world() {
    group_leaves_lobby();
    if (g_group.worlds.empty()) return group_none();
    const uint64_t lobby = g_group.worlds.front();
    g_group.worlds.erase(g_group.worlds.begin());
    group_phase(Phase::Ask);
    const uint32_t ticket = ++g_group_ticket;
    steam::join_lobby(lobby, [ticket](bool ok, uint64_t entered) {
        if (ticket != g_group_ticket || g_group.phase != Phase::Ask) {
            if (ok && entered != g_lobby) steam::leave_lobby(entered);
            return;
        }
        const uint64_t owner = ok ? steam::lobby_owner(entered) : 0;
        if (ok) g_group.lobby = entered;
        if (!owner || owner == steam::self() || find(owner) || steam::is_blocked(owner)) return group_next_world();
        g_group.host = owner;
        g_group.asked_at = now();
        g_links_to_close.erase(owner);
    });
}
void group_ask() {
    GroupAskMsg m = message<GroupAskMsg>(kGroupAsk);
    if (!our_game(&m.hello)) return;
    for (uint64_t id : g_group.members) m.who[m.count++] = id;
    for (const Peer& p : g_peers) {
        if (!in_group(p.id)) continue;
        m.hello.level = std::max(m.hello.level, static_cast<uint16_t>(p.soul_level));
        m.hello.max_players = std::min(m.hello.max_players, static_cast<uint8_t>(p.room));
    }
    g_group.sent_at = now();
    steam::send(g_group.host, &m, sizeof(m));
}

// The orb in a host's hand: the search begins, or ends.
void group_invade() {
    if (g_free.world) return say(kMsgFreeNot);
    if (g_group.phase == Phase::Search || g_group.phase == Phase::Ask) {
        say(kMsgGroupCalledOff);
        group_word(kGroupLooks, 1);
        return group_ends("the player calls it off");
    }
    group_ends("a new one");  // (some of the last one are still to come back: they come as anybody does)
    std::vector<uint64_t> who;
    std::wstring name;
    if (const std::wstring no = group_refusal(&who, &name); !no.empty()) {
        LOG_INFO("[coop] Group invasion: not now: %ls", no.c_str());
        return say(no, name);
    }
    g_group.lead = true;
    g_group.leader = steam::self();
    g_group.members = who;
    LOG_INFO("[coop] Group invasion: %zu of us look for a world", who.size());
    say(group_solo() ? kMsgGroupSearchSolo : kMsgGroupSearch, std::to_wstring(who.size()));
    group_word(kGroupLooks);
    group_phase(Phase::Search);
    group_search();
}

// The leader's: a world has places for us.
void group_goes() {
    std::vector<uint64_t> who;
    std::wstring name;
    if (const std::wstring no = group_refusal(&who, &name); !no.empty()) {
        LOG_INFO("[coop] Group invasion: a world would take us, and we cannot go any more");
        say(no, name);
        group_word(kGroupLooks, 1);
        return group_ends("not all can go");
    }
    g_group.members = who;  // (without who has left meanwhile)
    LOG_INFO("[coop] Group invasion: %s has places for all of us: our world closes", steam::tag(g_group.host).c_str());
    say(group_solo() ? kMsgGroupGoSolo : kMsgGroupGoLeader);
    group_word(kGroupGo, 0, g_group.lobby);
    g_group.rule = g_rule;
    g_group.taunt = g_fingers;
    group_phase(Phase::Close);
    leave_as(kByeCloses);
}

void on_group(uint64_t from, const GroupMsg& m) {
    if (m.what == kGroupAnswer) {
        if (g_group.phase != Phase::Ask || from != g_group.host || !g_group.lead) return;
        if (m.status == kWait) return;  // (asked again until the time is up)
        if (m.status == kCome) return group_goes();
        LOG_INFO("[coop] Group invasion: %s does not take us (%u)", steam::tag(from).c_str(), m.status);
        return group_next_world();
    }
    if (m.what == kGroupComes) {
        if (g_role == Role::Guest && g_step == Step::InWorld && from == g_host && m.value > 1) say(kMsgGroupComing, std::to_wstring(m.value));
        return;
    }
    if (m.what == kGroupLooks || m.what == kGroupGo) {
        if (g_role != Role::Guest || g_step != Step::InWorld || from != g_host || g_free.world) return;
        const Peer* host = find(from);
        if (m.what == kGroupLooks) return say(m.status ? kMsgGroupNoneMate : kMsgGroupSearchMate, host ? label(*host) : std::wstring());
        group_ends("another begins");
        g_group.leader = from;
        g_group.members = {from, steam::self()};
        g_group.worlds = {m.lobby};
        g_group.heard_at = now();
        say(kMsgGroupGoMember);
        group_phase(Phase::Go);
        return leave_as(kByeLeaves);
    }
    if (m.what == kGroupOff && !g_held.who.empty() && g_held.by == from) {
        LOG_INFO("[coop] Group invasion: %s does not come: the places are free again", steam::tag(from).c_str());
        g_held = Held{};
        return;
    }
    if (m.what == kGroupOff && g_group.lead && in_group(from) && from != steam::self()) {
        LOG_INFO("[coop] Group invasion: %s does not come back to us", steam::tag(from).c_str());
        g_group.members.erase(std::find(g_group.members.begin(), g_group.members.end(), from));
        if (!find(from)) g_links_to_close[from] = now() + kLinkCloseAfter;
        return;
    }
    if (g_group.phase == Phase::None || g_group.lead || from != g_group.leader) return;
    g_group.heard_at = now();
    // The leader did not get there, or is home again already: whoever is not in that world by now does not go any more.
    if ((m.what == kGroupOff || m.what == kGroupBack) && g_group.phase == Phase::Go && g_role != Role::Guest &&
        (g_role == Role::None || g_step < Step::Joining)) {
        LOG_INFO("[coop] Group invasion: the leader is not there: it is off");
        say(kMsgGroupOff);
        if (g_role == Role::Invader) {
            bye_to_all(kByeLeaves);
            finish();
        }
        g_group.told = false;
        group_phase(Phase::Back);
    }
    if (m.what == kGroupBack && m.status == 1) {
        g_group.reopened = true;
    } else if (m.what == kGroupBack && m.status == 2) {
        g_group.heard_at = -1000;
        g_group.reopened = false;
    }
}

// A group asks for places in our world.
void on_group_ask(uint64_t from, const GroupAskMsg& m) {
    if (g_role != Role::Host || g_step != Step::Hosting || !in_our_lobby(from) || find(from)) return;
    if (!m.count || m.count > kGroupMost || m.who[0] != from) return;
    GroupMsg a = message<GroupMsg>(kGroup);
    a.what = kGroupAnswer;
    a.status = kWait;
    const std::vector<uint64_t> who(m.who, m.who + m.count);
    const bool blocked = std::any_of(who.begin(), who.end(), [](uint64_t id) { return !id || id == steam::self() || find(id) || steam::is_blocked(id); });
    const std::vector<invasion::Prey> all = prey();
    const int cap = levelcap::cap(invasion::top_level(all), levelcap::clamp_gap(g_cfg.invader_level_gap)), n = static_cast<int>(who.size());
    const WelcomeStatus same = m.hello.protocol != kProtocol || m.hello.game != kGameER ? kProtocolOther : same_game(m.hello);
    const bool again = now() < g_held.until && !g_held.who.empty() && g_held.who == who;
    if (!takes_invaders() || blocked) {
        a.status = kNoInvaders;
    } else if (same != kCome) {
        a.status = same;
    } else if (cap && m.hello.level > cap) {
        a.status = kLevelTooHigh;
        a.value = static_cast<uint16_t>(cap);
    } else if (g_invade_open_at > now()) {
        a.status = kCooldown;
    } else if (!again && (places_for_invaders() < n || (now() < g_held.until && !g_held.who.empty()))) {
        a.status = kFull;
    } else if (static_cast<int>(g_peers.size()) + 1 + n > m.hello.max_players) {
        a.status = kNoRoomForUs;
    } else if (g_group.phase != Phase::None && g_group.phase != Phase::Back) {
        a.status = kNoInvaders;  // (we are about to leave ourselves)
    } else if (invasion::may_hunt(all, m.hello.level, g_cfg.invader_level_gap).empty()) {
        a.status = invasion::why_nobody(all) == invasion::Nobody::Boss ? kBossFight : kWait;
    } else if (!not_now(true) && !(g_view.on && !g_view.undecided())) {
        a.status = kCome;
        if (!again) {
            LOG_INFO("[coop] Group invasion: %s asks for %d places: kept for %.0f s", steam::tag(from).c_str(), n, kGroupHoldFor);
            g_held = Held{};
            g_held.who = who;
            g_held.by = from;
            g_held.since = now();
            g_held.until = now() + kGroupHoldFor;
            say_in_lobby();
        }
    }
    if (a.status != kCome && a.status != kWait) LOG_INFO("[coop] Group invasion: %s asks for %d places: no (%u)", steam::tag(from).c_str(), n, a.status);
    steam::send(from, &a, sizeof(a));
}

// From home to the world that keeps a place for us.
void group_knocks() {
    if (begin_refusal()) return;
    if (!sign_in()) return;
    if (!g_group.lead) say(kMsgGroupJoining);
    begin_as(Role::Invader, nullptr);
    g_knock.told_in = true;
    g_group.told = true;
    if (g_group.lead) {
        // (we have been in its lobby since we asked)
        g_lobby = g_group.lobby;
        g_group.lobby = 0;
        return knock_at(g_group.host);
    }
    g_knock.worlds = g_group.worlds;
    set_step(Step::Searching);
    next_world();
}
void group_leads_back() {
    if (!g_group.reopened && now() - g_group.sent_at >= kGroupBeat) {
        g_group.sent_at = now();
        group_word(kGroupBack, 0);
    }
    if (g_role == Role::None) {
        if (g_group.reopened) return group_ends("our world is closed again");
        if (now() - g_group.since > kGroupQuiet) return group_ends("our world did not open again");
        if (now() - g_group.asked_at >= kGroupTry && !begin_blocked() && !free_play_on()) {
            g_group.asked_at = now();
            g_group_starts = true;
            host();
            g_group_starts = false;
        }
        return;
    }
    if (g_role != Role::Host || g_step != Step::Hosting || !g_up) return;
    if (!g_group.reopened) {
        g_group.reopened = true;
        g_group.since = now();
        g_rule = g_group.rule;
        g_fingers = g_group.taunt;
        say(group_solo() ? kMsgGroupBackSolo : kMsgGroupBack);
    }
    bool all = true;
    const bool beat = now() - g_group.sent_at >= (now() - g_group.since < kGroupHoldFor ? 1.0 : kGroupBeat);
    for (uint64_t id : g_group.members) {
        if (id == steam::self()) continue;
        const Peer* p = find(id);
        all = all && p && p->arrived;
        if (!p && beat) group_word(kGroupBack, 1, 0, id);
    }
    if (beat) g_group.sent_at = now();
    if (all) return group_ends("everybody is back");
    if (now() - g_group.since > kGroupGather) group_ends("some have not come back");
}
void group_comes_back() {
    if (g_role == Role::Guest) {
        if (g_step == Step::InWorld) group_ends("back in the leader's world");
        return;
    }
    if (g_role != Role::None) return;
    if (g_group.told && g_group.reopened && g_group.joined) return group_ends("the way back failed");
    if (g_group.reopened) {
        if (begin_refusal() || !sign_in()) return;
        say(kMsgGroupReturning, text::widen(steam::persona(g_group.leader)), {}, text::widen(steam::tag(g_group.leader)));
        begin_as(Role::Guest, nullptr);
        g_knock.by_friendship = g_knock.told_in = true;
        g_group.told = g_group.joined = true;
        return knock_at(g_group.leader);
    }
    if (!g_group.told) {
        g_group.told = true;
        say(kMsgGroupWaiting, text::widen(steam::persona(g_group.leader)), {}, text::widen(steam::tag(g_group.leader)));
    }
    if (now() - std::max(g_group.heard_at, g_group.heard_at < 0 ? -1000.0 : g_group.since) > kGroupQuiet) {
        say(kMsgGroupNotBack, text::widen(steam::persona(g_group.leader)), {}, text::widen(steam::tag(g_group.leader)));
        group_ends("the leader's world did not open again");
    }
}

void group_tick() {
    if (now() >= g_held.until && !g_held.who.empty()) {
        LOG_INFO("[coop] Group invasion: %zu of the group did not come: their places are free again", g_held.who.size());
        g_held = Held{};
    }
    if (g_group.phase == Phase::None) return;
    if (game::quit_asked()) return group_ends("the player quits");
    if (g_group.lead && g_group.phase >= Phase::Close && g_group.phase <= Phase::There && now() - g_group.sent_at >= kGroupBeat) {
        g_group.sent_at = now();
        group_word(kGroupAway);  // (some of them may be home before us)
    }
    const bool ours = g_role == Role::Host && g_step == Step::Hosting;
    switch (g_group.phase) {
        case Phase::Search:
        case Phase::Ask:
            if (!ours) return group_ends("our world is closed");
            if (invaders() > 0 || g_view.undecided() || !g_wanted.empty() || kept_from(0) > 0) {
                say(invaders() > 0 ? kMsgGroupOffInvader : kMsgGroupOffIncoming);
                group_word(kGroupLooks, 1);
                return group_ends("an invasion of our own world comes first");
            }
            if (g_group.phase == Phase::Search) {
                if (g_group.search_at && now() >= g_group.search_at) return group_search();
                if (now() - g_group.since > 30) group_none();
            } else if (g_group.host && now() - g_group.sent_at >= kGroupAskEvery && now() - g_group.asked_at < kGroupAskWait) {
                group_ask();
            } else if (now() - (g_group.host ? g_group.asked_at : g_group.since) > kGroupAskWait) {
                group_next_world();
            }
            break;
        case Phase::Close:
            if (g_role == Role::None) group_phase(Phase::Go);
            break;
        case Phase::Go:
            if (g_role == Role::Invader && g_step == Step::InWorld) {
                group_phase(Phase::There);
            } else if (g_role == Role::None && g_group.told) {
                // Our try is over, and we have not got there.
                g_group.told = false;
                if (g_group.lead) group_word(kGroupOff);
                group_leaves_lobby();
                group_phase(Phase::Back);
            } else if (g_role == Role::None) {
                group_knocks();
                if (g_role == Role::None && now() - g_group.since > kGroupGoMost) g_group.told = true;
            }
            break;
        case Phase::There:
            if (g_role != Role::None) break;
            g_group.told = false;
            group_leaves_lobby();
            group_phase(Phase::Back);
            break;
        case Phase::Back:
            if (g_group.lead) {
                group_leads_back();
            } else {
                group_comes_back();
            }
            break;
        default: break;
    }
}

}  // namespace

void tick() {
    if (!g_free.member) {  // (free play has its own rules: ours wait for the title screen)
        std::lock_guard<std::mutex> lock(g_next_lock);
        if (g_next && g_role == Role::None) {
            use_config(g_next_cfg);
            g_next = false;
        } else if (g_next && g_next_new) {
            live_settings(g_next_cfg);
        }
        g_next_new = false;
    }
    game::tick();
    watch_ahead();
    close_links();
    close_ways_out();
    if (g_role != Role::None || g_group.phase != Group::Phase::None) {
        steam::accept_waiting();
        look_around();
    }
    see_the_load();
    steam::poll(&on_message);  // always: what comes for a session that is over must not wait for the next
    if (g_role == Role::Host) {
        host_tick();
    } else if (visiting()) {
        guest_tick();
    }
    free_tick();
    group_tick();
    world_notice_tick();
    open_count_tick();
    pay();
    if (g_begun && !g_peers.empty() && !parted()) {
        const bool second = now() - g_info_at >= kInfoEvery;
        if (second || info_changed()) send_info();
        if (second) {
            send_state();
            PingMsg m = message<PingMsg>(kPing);
            m.number = ++g_ping;
            g_pings[g_ping] = now();
            if (g_ping > 10) g_pings.erase(g_ping - 10);
            to_all(m, false);
        }
    }
    publish();
}

}  // namespace coop::session
