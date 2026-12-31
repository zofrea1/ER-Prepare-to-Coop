// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: steam.h. From src/ds3/coop/steam.cpp come the network thread, the callback classes, the queue of lobby
// searches and the rule that a message leaves the queue before its handler runs. What is different here:
// - steam_api64.dll is a 2021 SDK with a flat API: every call goes through its exports by name, not by a place in a table.
// - The game's session library (NRManager_steam) reaches ISteamNetworking006 through a context of its own
//   (addr::kNetContext: {init function, counter, interface}), which Steam's SteamInternal_ContextInit fills by calling the
//   init function whenever the counter is behind. Our init function calls the game's and puts our object in its place.
//   The six places that use the context are the library's only way to Steam's network.
#include "steam.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../../shared/joinproof.h"  // sha256, for tag()
#include "../addr.h"
#include "../protocol.h"
#include "hook.h"
#include "fpsu_buildcfg.h"
#include "log.h"
#include "once.h"
#include "startlog.h"
#include "steam_abi.h"
#include "steamguard.h"
#include "steamup.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <set>

namespace coop::steam {

namespace {

// ---------------------------------------------------------------- the flat API
// X(interface, method, result, arguments)
#define ER_STEAM_FLAT(X)                                                                                       \
    X(Matchmaking, RequestLobbyList, uint64_t, (void*))                                                        \
    X(Matchmaking, AddRequestLobbyListStringFilter, void, (void*, const char*, const char*, int))              \
    X(Matchmaking, AddRequestLobbyListDistanceFilter, void, (void*, int))                                      \
    X(Matchmaking, AddRequestLobbyListResultCountFilter, void, (void*, int))                                   \
    X(Matchmaking, GetLobbyByIndex, uint64_t, (void*, int))                                                    \
    X(Matchmaking, CreateLobby, uint64_t, (void*, int, int))                                                   \
    X(Matchmaking, JoinLobby, uint64_t, (void*, uint64_t))                                                     \
    X(Matchmaking, LeaveLobby, void, (void*, uint64_t))                                                        \
    X(Matchmaking, InviteUserToLobby, bool, (void*, uint64_t, uint64_t))                                       \
    X(Matchmaking, GetNumLobbyMembers, int, (void*, uint64_t))                                                 \
    X(Matchmaking, GetLobbyMemberByIndex, uint64_t, (void*, uint64_t, int))                                    \
    X(Matchmaking, GetLobbyData, const char*, (void*, uint64_t, const char*))                                  \
    X(Matchmaking, SetLobbyData, bool, (void*, uint64_t, const char*, const char*))                            \
    X(Matchmaking, RequestLobbyData, bool, (void*, uint64_t))                                                  \
    X(Matchmaking, GetLobbyOwner, uint64_t, (void*, uint64_t))                                                 \
    X(Matchmaking, SendLobbyChatMsg, bool, (void*, uint64_t, const void*, int))                                \
    X(Matchmaking, GetLobbyChatEntry, int, (void*, uint64_t, int, uint64_t*, void*, int, int*))                \
    X(Networking, SendP2PPacket, bool, (void*, uint64_t, const void*, uint32_t, int, int))                     \
    X(Networking, IsP2PPacketAvailable, bool, (void*, uint32_t*, int))                                         \
    X(Networking, ReadP2PPacket, bool, (void*, void*, uint32_t, uint32_t*, uint64_t*, int))                    \
    X(Networking, AcceptP2PSessionWithUser, bool, (void*, uint64_t))                                           \
    X(Networking, CloseP2PChannelWithUser, bool, (void*, uint64_t, int))                                       \
    X(Networking, GetP2PSessionState, bool, (void*, uint64_t, P2PSessionState_t*))                             \
    X(Friends, GetPersonaName, const char*, (void*))                                                           \
    X(Friends, GetFriendPersonaName, const char*, (void*, uint64_t))                                           \
    X(Friends, GetFriendCount, int, (void*, int))                                                              \
    X(Friends, GetFriendByIndex, uint64_t, (void*, int, int))                                                  \
    X(Friends, GetFriendRelationship, int, (void*, uint64_t))                                                  \
    X(Friends, GetFriendGamePlayed, bool, (void*, uint64_t, FriendGameInfo_t*))                                \
    X(Friends, SetRichPresence, bool, (void*, const char*, const char*))                                       \
    X(Friends, ClearRichPresence, void, (void*))                                                               \
    X(Friends, GetFriendRichPresence, const char*, (void*, uint64_t, const char*))                             \
    X(Friends, ActivateGameOverlayToWebPage, void, (void*, const char*, int))                                  \
    X(User, GetSteamID, uint64_t, (void*))                                                                     \
    X(Utils, GetAppID, uint32_t, (void*))                                                                      \
    X(Utils, GetServerRealTime, uint32_t, (void*))

struct Flat {
#define ER_DECLARE_FLAT(face, name, result, args) result(*name) args = nullptr;
    ER_STEAM_FLAT(ER_DECLARE_FLAT)
#undef ER_DECLARE_FLAT
} g_flat;

using Accessor = void* (*)();
using RegisterCallbackFn = void (*)(CCallbackBase*, int);
using CallResultFn = void (*)(CCallbackBase*, SteamAPICall_t);
using VoidFn = void (*)();
struct Api {
    HMODULE dll = nullptr;
    Accessor matchmaking = nullptr, networking = nullptr, user = nullptr, friends = nullptr, utils = nullptr;
    RegisterCallbackFn register_callback = nullptr;
    CallResultFn register_result = nullptr, unregister_result = nullptr;
    VoidFn run_callbacks = nullptr, shutdown = nullptr;  // what the game's import slots held
} g_api;
std::string g_missing;  // the exports that are not there

void *g_mm = nullptr, *g_net = nullptr, *g_user = nullptr, *g_friends = nullptr, *g_utils = nullptr;
uint32_t g_app_id = 0;
uint64_t g_self = 0;
void (*g_tick)() = nullptr;
void (*g_goodbye)() = nullptr;
std::atomic<bool> g_active{false};
bool g_ready = false, g_in_tick = false, g_close_hooked = false, g_offline = false;

LONGLONG qpc() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
double ms_since(LONGLONG from, LONGLONG to) {
    static const double per_ms = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart) / 1000.0;
    }();
    return static_cast<double>(to - from) / per_ms;
}

template <typename Fn>
bool get(const char* name, Fn* out) {
    *out = reinterpret_cast<Fn>(GetProcAddress(g_api.dll, name));
    if (!*out) g_missing += (g_missing.empty() ? "" : ", ") + std::string(name);
    return *out != nullptr;
}

void find_exports() {
    get("SteamAPI_SteamMatchmaking_v009", &g_api.matchmaking);
    get("SteamAPI_SteamNetworking_v006", &g_api.networking);
    get("SteamAPI_SteamUser_v021", &g_api.user);
    get("SteamAPI_SteamFriends_v017", &g_api.friends);
    get("SteamAPI_SteamUtils_v010", &g_api.utils);
    get("SteamAPI_RegisterCallback", &g_api.register_callback);
    get("SteamAPI_RegisterCallResult", &g_api.register_result);
    get("SteamAPI_UnregisterCallResult", &g_api.unregister_result);
#define ER_GET_FLAT(face, name, result, args) get("SteamAPI_ISteam" #face "_" #name, &g_flat.name);
    ER_STEAM_FLAT(ER_GET_FLAT)
#undef ER_GET_FLAT
}

// ---------------------------------------------------------------- our network thread
struct NetCommand {
    enum Kind : uint8_t { Send, Accept, Close } kind;
    bool reliable;
    uint64_t peer;
    std::vector<uint8_t> data;
    LONGLONG queued = 0;
};
struct NetIn {
    uint64_t from = 0;
    std::vector<uint8_t> data;
    LONGLONG read = 0;
};
struct NetStats {
    int sent = 0, received = 0, refused = 0;
    double send_sum = 0, send_max = 0, receive_sum = 0, receive_max = 0;
} g_stats;
SRWLOCK g_net_lock = SRWLOCK_INIT;  // the two queues and g_stats
std::vector<NetCommand> g_out;
std::vector<NetIn> g_in;
HANDLE g_net_wake = nullptr, g_net_thread = nullptr;
std::atomic<bool> g_down{false};         // the game shuts Steam down: the thread sends what is queued and ends
constexpr DWORD kNetStopMs = 2000;       // the game's shutdown waits this long for it at most
constexpr DWORD kNetLastMs = 500;        // ... of it for the last messages, and as long again for Steam to send them
constexpr size_t kOutMax = 20000;        // a stuck Steam would otherwise grow the queue
constexpr size_t kInHold = 4000;         // more than this waits in Steam (a long load), nothing is dropped

void queue(NetCommand&& c) {
    c.queued = qpc();
    AcquireSRWLockExclusive(&g_net_lock);
    if (g_out.size() < kOutMax) g_out.push_back(std::move(c));
    ReleaseSRWLockExclusive(&g_net_lock);
    if (g_net_wake) SetEvent(g_net_wake);
}

// Until Steam has sent what it holds for these players, kNetLastMs at most.
void drain(const std::set<uint64_t>& peers) {
    const ULONGLONG from = GetTickCount64();
    bool waiting = !peers.empty();
    while (waiting && GetTickCount64() - from < kNetLastMs) {
        waiting = false;
        for (uint64_t p : peers) {
            P2PSessionState_t s{};
            if (g_flat.GetP2PSessionState(g_net, p, &s) && s.m_nPacketsQueuedForSend > 0) waiting = true;
        }
        if (waiting) Sleep(5);
    }
    LOG_INFO("[coop] Network thread: ends; Steam %s", waiting ? "still had messages to send" : "had nothing left to send");
}

DWORD WINAPI net_thread(void*) {
    std::vector<NetCommand> commands;
    std::vector<NetIn> got;
    std::vector<uint8_t> buffer(64 * 1024);
    std::set<uint64_t> peers;  // sent to and not closed since
    LONGLONG line_at = qpc();
    for (;;) {
        WaitForSingleObject(g_net_wake, 4);
        const bool last = g_down.load();
        const ULONGLONG last_until = GetTickCount64() + kNetLastMs;
        NetStats round;
        AcquireSRWLockExclusive(&g_net_lock);
        commands.swap(g_out);
        const bool room = g_in.size() < kInHold;
        ReleaseSRWLockExclusive(&g_net_lock);
        for (const NetCommand& c : commands) {
            if (last && GetTickCount64() > last_until) break;
            if (c.kind == NetCommand::Send) {
                peers.insert(c.peer);
                const int how = c.reliable ? k_EP2PSendReliable : k_EP2PSendUnreliableNoDelay;
                if (!g_flat.SendP2PPacket(g_net, c.peer, c.data.data(), static_cast<uint32_t>(c.data.size()), how, kChannel)) {
                    ++round.refused;
                }
                const double d = ms_since(c.queued, qpc());
                ++round.sent;
                round.send_sum += d;
                round.send_max = std::max(round.send_max, d);
            } else if (c.kind == NetCommand::Accept) {
                g_flat.AcceptP2PSessionWithUser(g_net, c.peer);
            } else {
                g_flat.CloseP2PChannelWithUser(g_net, c.peer, kChannel);
                peers.erase(c.peer);
            }
        }
        commands.clear();
        if (last) {
            drain(peers);
            return 0;
        }
        uint32_t size = 0;
        for (int n = 0; room && n < 256 && !g_down.load() && g_flat.IsP2PPacketAvailable(g_net, &size, kChannel); ++n) {
            if (size > buffer.size()) buffer.resize(size);
            uint64_t from = 0;
            uint32_t read = 0;
            if (!g_flat.ReadP2PPacket(g_net, buffer.data(), static_cast<uint32_t>(buffer.size()), &read, &from, kChannel)) break;
            got.push_back({from, std::vector<uint8_t>(buffer.begin(), buffer.begin() + read), qpc()});
        }
        NetStats minute;
        AcquireSRWLockExclusive(&g_net_lock);
        for (NetIn& p : got) g_in.push_back(std::move(p));
        g_stats.sent += round.sent;
        g_stats.refused += round.refused;
        g_stats.send_sum += round.send_sum;
        g_stats.send_max = std::max(g_stats.send_max, round.send_max);
        if (ms_since(line_at, qpc()) >= 60000.0) {
            line_at = qpc();
            minute = g_stats;
            g_stats = NetStats{};
        }
        ReleaseSRWLockExclusive(&g_net_lock);
        got.clear();
        if (minute.sent + minute.received > 0) {
            LOG_INFO("[coop] Our messages, last minute: %d sent (queued to sent: average %.1f ms, longest %.1f ms; Steam "
                     "refused %d), %d received (arrived to handled: average %.1f ms, longest %.1f ms)", minute.sent,
                     minute.sent ? minute.send_sum / minute.sent : 0.0, minute.send_max, minute.refused, minute.received,
                     minute.received ? minute.receive_sum / minute.received : 0.0, minute.receive_max);
        }
    }
}

// ---------------------------------------------------------------- callbacks
template <typename T>
class Callback final : public CCallbackBase {
public:
    explicit Callback(std::function<void(const T&)> fn) : fn_(std::move(fn)) { m_iCallback = T::k_iCallback; }
    void Run(void* p) override { fn_(*static_cast<const T*>(p)); }
    void Run(void* p, bool, SteamAPICall_t) override { fn_(*static_cast<const T*>(p)); }
    int GetCallbackSizeBytes() override { return sizeof(T); }

private:
    std::function<void(const T&)> fn_;
};

// The answer to one call; deletes itself once it is delivered.
template <typename T>
class CallResult final : public CCallbackBase {
public:
    explicit CallResult(std::function<void(const T*)> fn) : fn_(std::move(fn)) { m_iCallback = T::k_iCallback; }
    void Run(void* p) override { finish(static_cast<const T*>(p)); }
    void Run(void* p, bool failed, SteamAPICall_t) override { finish(failed ? nullptr : static_cast<const T*>(p)); }
    int GetCallbackSizeBytes() override { return sizeof(T); }
    void drop() { delete this; }  // unregistered with Steam before: nobody is called

private:
    void finish(const T* p) {
        auto fn = std::move(fn_);
        delete this;
        fn(p);
    }
    std::function<void(const T*)> fn_;
};

template <typename T>
void await(uint64_t call, std::function<void(const T*)> fn) {
    if (call == k_uAPICallInvalid) return fn(nullptr);
    g_api.register_result(new CallResult<T>(std::move(fn)), call);
}

template <typename T>
void listen(std::function<void(const T&)> fn) {
    g_api.register_callback(new Callback<T>(std::move(fn)), T::k_iCallback);  // for the whole run
}

std::function<void(uint64_t, uint64_t, bool)> g_member_fn;
std::function<void(uint64_t, uint64_t, const uint8_t*, uint32_t)> g_word_fn;
std::function<void(uint64_t, int)> g_failed_fn;
std::function<void(uint64_t, uint64_t)> g_invite_fn, g_join_request_fn;
std::function<bool(uint64_t)> g_accept_check;
std::map<uint64_t, ULONGLONG> g_waiting;  // link requests of players who may not come in (yet), and since when
constexpr ULONGLONG kRequestWaits = 30000;

bool accept_now(uint64_t peer) {
    if (!g_accept_check || !g_accept_check(peer)) return false;
    queue({NetCommand::Accept, false, peer, {}});
    return true;
}

void register_callbacks() {
    listen<SteamServersDisconnected_t>([](const SteamServersDisconnected_t& d) {
        if (!g_offline) LOG_INFO("[coop] Steam: the connection to Steam was lost (EResult %d)", d.m_eResult);
        g_offline = true;
    });
    listen<SteamServersConnected_t>([](const SteamServersConnected_t&) {
        if (g_offline) LOG_INFO("[coop] Steam: connected again");
        g_offline = false;
    });
    listen<LobbyChatUpdate_t>([](const LobbyChatUpdate_t& u) {
        const bool entered = (u.m_rgfChatMemberStateChange & 1) != 0;  // 2 left, 4 disconnected, 8 kicked, 16 banned
        if (g_member_fn) g_member_fn(u.m_ulSteamIDLobby, u.m_ulSteamIDUserChanged, entered);
        if (entered) accept_waiting();
    });
    listen<LobbyChatMsg_t>([](const LobbyChatMsg_t& c) {
        uint8_t data[4096];
        uint64_t from = 0;
        int kind = 0;
        const int n = g_flat.GetLobbyChatEntry(g_mm, c.m_ulSteamIDLobby, static_cast<int>(c.m_iChatID), &from, data, sizeof(data), &kind);
        if (n > 0 && from && g_word_fn) g_word_fn(c.m_ulSteamIDLobby, from, data, static_cast<uint32_t>(n));
    });
    // The first message of a player we have not written to. Their request can come before Steam's word that they entered
    // our lobby: then it waits for that word, instead of for Steam to ask again seconds later.
    listen<P2PSessionRequest_t>([](const P2PSessionRequest_t& r) {
        const uint64_t peer = r.m_steamIDRemote.ConvertToUint64();
        if (accept_now(peer)) return;
        if (g_waiting.size() > 64) g_waiting.clear();
        g_waiting[peer] = GetTickCount64();
    });
    listen<P2PSessionConnectFail_t>([](const P2PSessionConnectFail_t& f) {
        if (g_failed_fn) g_failed_fn(f.m_steamIDRemote.ConvertToUint64(), f.m_eP2PSessionError);
    });
    listen<LobbyInvite_t>([](const LobbyInvite_t& i) {
        LOG_INFO("[coop] Steam: %s invites us to a lobby", tag(i.m_ulSteamIDUser).c_str());
        if (g_invite_fn) g_invite_fn(i.m_ulSteamIDUser, i.m_ulSteamIDLobby);
    });
    listen<GameLobbyJoinRequested_t>([](const GameLobbyJoinRequested_t& j) {
        LOG_INFO("[coop] Steam: the player asks to join the lobby of %s", tag(j.m_steamIDFriend.ConvertToUint64()).c_str());
        if (g_join_request_fn) g_join_request_fn(j.m_steamIDFriend.ConvertToUint64(), j.m_steamIDLobby.ConvertToUint64());
    });
    // "Join game" on a friend, whose "connect" word of ours names the lobby: "+ptc_lobby <id>".
    listen<GameRichPresenceJoinRequested_t>([](const GameRichPresenceJoinRequested_t& j) {
        char word[256];
        std::memcpy(word, j.m_rgchConnect, sizeof(word));
        word[sizeof(word) - 1] = 0;
        const char* at = std::strstr(word, "+ptc_lobby ");
        const uint64_t lobby = at ? std::strtoull(at + 11, nullptr, 10) : 0;
        LOG_INFO("[coop] Steam: the player asks to join %s%s", tag(j.m_steamIDFriend.ConvertToUint64()).c_str(),
                 lobby ? "" : " (no lobby named)");
        if (lobby && g_join_request_fn) g_join_request_fn(j.m_steamIDFriend.ConvertToUint64(), lobby);
    });
}

// ---------------------------------------------------------------- lobby searches, one at a time
// Steam keeps one search: asking for another cancels the first, which is then never answered.
struct Search {
    KeyValues equal;
    int max_results = 0;
    std::function<void(bool, std::vector<uint64_t>)> done;
    ULONGLONG sent_at = 0;  // 0: not out
    CallResult<LobbyMatchList_t>* result = nullptr;
    uint64_t call = 0;
    bool aside = false;
};
std::deque<Search> g_searches;  // the first is out, or goes next
constexpr ULONGLONG kSearchLost = 6000;

void end_search(bool answered, std::vector<uint64_t> lobbies) {
    auto done = std::move(g_searches.front().done);
    g_searches.pop_front();
    done(answered, std::move(lobbies));  // it may ask for the next search
}

// (Steam drops the one that is out by itself when the next is asked for; its answer must find nobody here.)
void drop_asides() {
    for (auto s = g_searches.begin(); s != g_searches.end();) {
        if (!s->aside) {
            ++s;
            continue;
        }
        if (s->result) {
            g_api.unregister_result(s->result, s->call);
            s->result->drop();
        }
        s = g_searches.erase(s);
    }
}

void pump_searches() {
    if (g_searches.empty() || !g_mm) return;
    Search& s = g_searches.front();
    if (s.sent_at) {
        if (GetTickCount64() - s.sent_at < kSearchLost) return;
        LOG_INFO("[coop] Lobby search: no answer from Steam in %llu s", kSearchLost / 1000);
        g_api.unregister_result(s.result, s.call);
        s.result->drop();
        return end_search(false, {});
    }
    s.sent_at = GetTickCount64();
    for (const auto& kv : s.equal) {
        g_flat.AddRequestLobbyListStringFilter(g_mm, kv.first.c_str(), kv.second.c_str(), k_ELobbyComparisonEqual);
    }
    g_flat.AddRequestLobbyListDistanceFilter(g_mm, k_ELobbyDistanceFilterWorldwide);
    g_flat.AddRequestLobbyListResultCountFilter(g_mm, s.max_results);
    s.call = g_flat.RequestLobbyList(g_mm);
    if (s.call == k_uAPICallInvalid) return end_search(false, {});
    s.result = new CallResult<LobbyMatchList_t>([](const LobbyMatchList_t* r) {
        std::vector<uint64_t> found;
        for (uint32_t i = 0; r && i < r->m_nLobbiesMatching; ++i) found.push_back(g_flat.GetLobbyByIndex(g_mm, static_cast<int>(i)));
        end_search(r != nullptr, std::move(found));
    });
    g_api.register_result(s.result, s.call);
}

// ---------------------------------------------------------------- the filter
// The game's session library calls these from a thread of its own, many times a second: no lock, no allocation, no line in
// the log. The main thread writes the list and tells the counts (filter_line).
constexpr int kAdmitted = 96;  // a full session, and as many on their way out as session.cpp keeps
std::atomic<uint64_t> g_admitted[kAdmitted];
std::atomic<uint64_t> g_game_sent{0}, g_game_received{0}, g_send_dropped{0}, g_receive_dropped{0}, g_accept_refused{0},
    g_closes_skipped{0};
std::atomic<void*> g_real_net{nullptr};  // Steam's object
using NetInit = void (*)(void** out);
NetInit g_game_init = nullptr;
constexpr int kNetSlots = 22;  // ISteamNetworking006

bool admitted(uint64_t id) {
    for (const auto& a : g_admitted) {
        if (a.load(std::memory_order_relaxed) == id) return id != 0;
    }
    return false;
}

void** real_table() { return *static_cast<void***>(g_real_net.load(std::memory_order_relaxed)); }

bool filter_send(void*, uint64_t to, const void* data, uint32_t size, int how, int channel) {
    if (channel == kGameChannel) {
        if (!admitted(to)) {
            g_send_dropped.fetch_add(1, std::memory_order_relaxed);
            return true;  // as a frame lost on the way: the library sends again what matters
        }
        g_game_sent.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST("[coop] Steam: the game's first packet to another player goes through our filter");
    }
    void* net = g_real_net.load(std::memory_order_relaxed);
    return reinterpret_cast<bool (*)(void*, uint64_t, const void*, uint32_t, int, int)>(real_table()[0])(net, to, data, size, how, channel);
}

bool filter_read(void*, void* data, uint32_t room, uint32_t* size, uint64_t* from, int channel) {
    void* net = g_real_net.load(std::memory_order_relaxed);
    const auto read = reinterpret_cast<bool (*)(void*, void*, uint32_t, uint32_t*, uint64_t*, int)>(real_table()[2]);
    for (int n = 0; n < 1024; ++n) {
        if (!read(net, data, room, size, from, channel)) return false;
        if (channel != kGameChannel) return true;
        if (admitted(*from)) {
            g_game_received.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        g_receive_dropped.fetch_add(1, std::memory_order_relaxed);
    }
    return false;
}

bool filter_accept(void*, uint64_t peer) {
    if (!admitted(peer)) {
        g_accept_refused.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return reinterpret_cast<bool (*)(void*, uint64_t)>(real_table()[3])(g_real_net.load(std::memory_order_relaxed), peer);
}

// The whole link with a player, our channel included: left alone. (Read: the library closes its channel only, slot 5.)
bool filter_close_session(void*, uint64_t) {
    g_closes_skipped.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// Every other method, for Steam's object in place of ours. They take integers and pointers only, six at most.
template <int Slot>
uint64_t pass_on(void*, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    using Fn = uint64_t (*)(void*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    return reinterpret_cast<Fn>(real_table()[Slot])(g_real_net.load(std::memory_order_relaxed), a, b, c, d, e, f);
}
template <int... Slot>
void fill_table(void** table, std::integer_sequence<int, Slot...>) {
    ((table[Slot] = reinterpret_cast<void*>(&pass_on<Slot>)), ...);
}
void* g_filter_table[kNetSlots];
struct {
    void** table = g_filter_table;
} g_filter;

// The context's init function, called by Steam's SteamInternal_ContextInit under its lock.
void filter_init(void** out) {
    g_game_init(out);
    if (!*out) return;
    g_real_net.store(*out);
    *out = &g_filter;
}

// Once a minute at most, and only when something was dropped since the last line.
void filter_line() {
    static ULONGLONG at = 0;
    static uint64_t told = 0;
    const uint64_t dropped = g_send_dropped + g_receive_dropped + g_accept_refused + g_closes_skipped;
    if (dropped == told || GetTickCount64() - at < 60000) return;
    LOG_INFO("[coop] The game's frames: %llu sent, %llu received; dropped for players who are not in the session: %llu to "
             "them, %llu from them, %llu links refused; %llu closes of a whole link skipped",
             static_cast<unsigned long long>(g_game_sent), static_cast<unsigned long long>(g_game_received),
             static_cast<unsigned long long>(g_send_dropped), static_cast<unsigned long long>(g_receive_dropped),
             static_cast<unsigned long long>(g_accept_refused), static_cast<unsigned long long>(g_closes_skipped));
    told = dropped;
    at = GetTickCount64();
}

// ---------------------------------------------------------------- the game's imports
uintptr_t import_slot(const char* name) {
    const uintptr_t base = coop::image();
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return 0;
    const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; desc->Name; ++desc) {
        if (_stricmp(reinterpret_cast<const char*>(base + desc->Name), "steam_api64.dll") != 0) continue;
        if (!desc->OriginalFirstThunk) continue;
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + desc->OriginalFirstThunk);
        const auto* slots = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const auto* by_name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(by_name->Name, name) == 0) return reinterpret_cast<uintptr_t>(slots);
        }
    }
    return 0;
}

bool hook_import(const char* name, void* hook, VoidFn* original) {
    const auto real = reinterpret_cast<uintptr_t>(GetProcAddress(g_api.dll, name));
    const uintptr_t slot = import_slot(name);
    uintptr_t old = 0;
    if (!slot || !real) {
        coop::startlog::error("[coop] steam: the game's import of %s was not found", name);
        return false;
    }
    if (!coop::swap_pointer_abs(slot, real, hook, &old)) {
        coop::startlog::error("[coop] steam: the game's import of %s could not be hooked (%s)", name, coop::last_error());
        return false;
    }
    *original = reinterpret_cast<VoidFn>(old);
    return true;
}

// Whether the import is the game's per-frame tick on one thread: the rate over the first five seconds, once.
void note_tick() {
    static DWORD thread = 0;
    static ULONGLONG first = 0;
    static int ticks = 0;
    static bool told = false;
    if (told) return;
    if (ticks++ == 0) {
        thread = GetCurrentThreadId();
        first = GetTickCount64();
    }
    if (GetCurrentThreadId() != thread) {
        told = true;
        LOG_ERROR("[coop] Steam tick: the game calls SteamAPI_RunCallbacks from more than one thread (%lu and %lu)", thread,
                  GetCurrentThreadId());
    } else if (GetTickCount64() - first >= 5000) {
        told = true;
        LOG_INFO("[coop] Steam tick: the game called SteamAPI_RunCallbacks %d times in %.1f s, all on thread %lu", ticks,
                 (GetTickCount64() - first) / 1000.0, thread);
    }
}

void hk_run_callbacks() {
    if (steamguard::may_call()) g_api.run_callbacks();  // else Steam keeps its callbacks for a later frame
    if (!g_active.load(std::memory_order_acquire)) return;  // the co-op is not installed (yet): Steam's own alone
    if (!g_ready) ready();
    note_tick();
    if (g_in_tick) return;
    g_in_tick = true;
    pump_searches();
    filter_line();
    if (g_tick) g_tick();
    g_in_tick = false;
}

// The game shuts Steam down as it closes; Steam may then unload its client while the process still runs. Our thread asks
// Steam every few milliseconds, so it ends first (Dark Souls Remastered crashed there); so does the one that looks for its
// pauses.
void hk_shutdown() {
    if (!steamguard::stop(kNetStopMs)) {
        LOG_ERROR("[coop] Steam: the game shuts Steam down; the thread that looks for its pauses did not stop within %lu ms", kNetStopMs);
    }
    if (g_net_thread) {
        if (g_goodbye) g_goodbye();
        g_down = true;
        SetEvent(g_net_wake);
        if (WaitForSingleObject(g_net_thread, kNetStopMs) != WAIT_OBJECT_0) {
            LOG_ERROR("[coop] Steam: the game shuts Steam down; our network thread did not stop within %lu ms", kNetStopMs);
        }
    }
    g_api.shutdown();
}

}  // namespace

void shut_down() {
    if (g_close_hooked) hk_shutdown();
}

// ---------------------------------------------------------------- install
bool install_early(uint32_t app_id, void (*tick)(), const std::string&, bool) {
    g_app_id = app_id ? app_id : 1245620;
    g_tick = tick;
    g_api.dll = GetModuleHandleW(L"steam_api64.dll");
    if (!g_api.dll) {
        coop::startlog::error("[coop] steam: steam_api64.dll is not loaded");
        return false;
    }
    find_exports();
    if (!g_missing.empty()) {
        coop::startlog::error("[coop] steam: steam_api64.dll does not have all the co-op needs (another version of it?): %s",
                              g_missing.c_str());
        return false;
    }
    if (!hook_import("SteamAPI_RunCallbacks", reinterpret_cast<void*>(&hk_run_callbacks), &g_api.run_callbacks)) return false;
    g_close_hooked = hook_import("SteamAPI_Shutdown", reinterpret_cast<void*>(&hk_shutdown), &g_api.shutdown);
    coop::startlog::info("[coop] steam: the game's SteamAPI_RunCallbacks import is hooked: the co-op's tick");
    return true;
}

// The context holds the init function that asks Steam for the interface by its version's name: `lea rdx, [name]` at +11h.
bool init_is_known(uintptr_t init) {
    static const char kName[] = "SteamNetworking006";
    uint8_t lea[7] = {};
    int32_t to = 0;
    char name[sizeof(kName)] = {};
    if (init < coop::image() || !coop::read(init + 0x11, lea, sizeof(lea)) || lea[0] != 0x48 || lea[1] != 0x8D || lea[2] != 0x15) return false;
    std::memcpy(&to, lea + 3, sizeof(to));
    return coop::read(init + 0x11 + sizeof(lea) + to, name, sizeof(name)) && std::memcmp(name, kName, sizeof(kName)) == 0;
}

bool install_filter() {
    const uintptr_t context = coop::va(addr::kNetContext);
    uintptr_t init = 0, counter = 0;
    if (!coop::read_ptr(context, &init) || !coop::read_ptr(context + 8, &counter) || !init_is_known(init)) {
        LOG_ERROR("[coop] Steam: the session library's Steam context is not what the co-op expects; no session is possible");
        return false;
    }
    fill_table(g_filter_table, std::make_integer_sequence<int, kNetSlots>());
    g_filter_table[0] = reinterpret_cast<void*>(&filter_send);
    g_filter_table[2] = reinterpret_cast<void*>(&filter_read);
    g_filter_table[3] = reinterpret_cast<void*>(&filter_accept);
    g_filter_table[4] = reinterpret_cast<void*>(&filter_close_session);
    g_game_init = reinterpret_cast<NetInit>(init);
    if (!coop::swap_pointer_abs(context, init, reinterpret_cast<const void*>(&filter_init))) {
        LOG_ERROR("[coop] Steam: the filter did not go in front of the session library (%s); no session is possible",
                  coop::last_error());
        return false;
    }
    // Used before: Steam's counter of it goes back to 0, so that the next use asks for the interface again.
    const uintptr_t again = 0;
    if (counter) coop::write(context + 8, &again, sizeof(again));
    LOG_INFO("[coop] Steam: the filter is in front of the game's session library (%s)",
             counter ? "which had asked for its interface before" : "which has not used Steam's network yet");
    return true;
}

void activate() { g_active.store(true, std::memory_order_release); }

bool install_close(void (*goodbye)()) {
    g_goodbye = goodbye;
    return g_close_hooked;
}

bool ready() {
    if (g_ready) return true;
    if (!g_missing.empty() || !steam_is_up(g_api.dll)) return false;
    g_mm = g_api.matchmaking();
    g_net = g_api.networking();
    g_user = g_api.user();
    g_friends = g_api.friends();
    g_utils = g_api.utils();
    if (!g_mm || !g_net || !g_user || !g_friends || !g_utils) return false;
    g_self = g_flat.GetSteamID(g_user);
    if (!g_net_wake) g_net_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (g_net_wake && !g_net_thread) g_net_thread = CreateThread(nullptr, 0, net_thread, nullptr, 0, nullptr);
    if (!g_net_thread) {
        LOG_ERROR("[coop] Steam: our network thread could not be started");
        return false;
    }
    SetThreadPriority(g_net_thread, THREAD_PRIORITY_ABOVE_NORMAL);
    register_callbacks();
    g_ready = true;
    steamguard::start([] { g_flat.GetServerRealTime(g_utils); });
    LOG_INFO("[coop] Steam ready: app %u, user %s", app_id(), g_self ? tag(g_self).c_str() : "NOT signed in");
    return true;
}

uint32_t app_id() {
    static uint32_t seen = 0;
    if (!seen && g_utils) seen = g_flat.GetAppID(g_utils);
    return seen ? seen : g_app_id;
}
uint64_t self() { return g_self; }
bool online() { return g_ready && !g_offline; }
uint32_t server_time() { return g_utils ? g_flat.GetServerRealTime(g_utils) : 0; }

std::string tag(uint64_t id) {
    uint8_t hash[32];
    joinproof::sha256(&id, sizeof(id), hash);
    char s[8];
    std::snprintf(s, sizeof(s), "#%02x%02x", hash[0], hash[1]);
    return s;
}

// ---------------------------------------------------------------- the filter's list
void admit(uint64_t id) {
    if (!id || admitted(id)) return;
    for (auto& a : g_admitted) {
        if (a.load() != 0) continue;
        a.store(id);
        return;
    }
    LOG_ERROR("[coop] Steam: no room for another player in the filter");
}
void dismiss(uint64_t id) {
    for (auto& a : g_admitted) {
        if (id && a.load() == id) a.store(0);
    }
}
FilterCounts filter_counts() {
    FilterCounts c;
    c.used = g_real_net.load() != nullptr;
    c.sent = g_game_sent;
    c.received = g_game_received;
    c.send_dropped = g_send_dropped;
    c.receive_dropped = g_receive_dropped;
    c.refused = g_accept_refused;
    return c;
}

// ---------------------------------------------------------------- lobbies
void create_lobby(int max_members, LobbyResult done) {
    if (!g_mm) return done(false, 0);
    await<LobbyCreated_t>(g_flat.CreateLobby(g_mm, k_ELobbyTypeInvisible, max_members), [done](const LobbyCreated_t* r) {
        const bool ok = r && r->m_eResult == 1 && r->m_ulSteamIDLobby;
        if (!ok) LOG_ERROR("[coop] Steam: the lobby was not made (EResult %d)", r ? r->m_eResult : 0);
        done(ok, ok ? r->m_ulSteamIDLobby : 0);
    });
}

void find_lobbies(const KeyValues& equal, int max_results, std::function<void(bool, std::vector<uint64_t>)> done, bool aside) {
    if (!g_mm) return done(false, {});
    if (!aside) drop_asides();
    Search s;
    s.aside = aside;
    s.equal = equal;
    s.max_results = max_results;
    s.done = std::move(done);
    g_searches.push_back(std::move(s));  // sent on the next tick at the latest
}

void join_lobby(uint64_t lobby, LobbyResult done) {
    if (!g_mm) return done(false, 0);
    await<LobbyEnter_t>(g_flat.JoinLobby(g_mm, lobby), [done, lobby](const LobbyEnter_t* r) {
        const bool ok = r && r->m_EChatRoomEnterResponse == 1;
        if (!ok) LOG_ERROR("[coop] Steam: the lobby was not entered (response %u)", r ? r->m_EChatRoomEnterResponse : 0);
        done(ok, lobby);
    });
}

void leave_lobby(uint64_t lobby) {
    if (g_mm && lobby) g_flat.LeaveLobby(g_mm, lobby);
}
bool set_lobby_data(uint64_t lobby, const char* key, const char* value) {
    return g_mm && lobby && g_flat.SetLobbyData(g_mm, lobby, key, value);
}
std::string lobby_data(uint64_t lobby, const char* key) {
    const char* v = g_mm && lobby ? g_flat.GetLobbyData(g_mm, lobby, key) : nullptr;
    return v ? v : "";
}
uint64_t lobby_owner(uint64_t lobby) { return g_mm && lobby ? g_flat.GetLobbyOwner(g_mm, lobby) : 0; }
std::vector<uint64_t> lobby_members(uint64_t lobby) {
    std::vector<uint64_t> out;
    const int n = g_mm && lobby ? g_flat.GetNumLobbyMembers(g_mm, lobby) : 0;
    for (int i = 0; i < n; ++i) out.push_back(g_flat.GetLobbyMemberByIndex(g_mm, lobby, i));
    return out;
}
bool in_lobby(uint64_t lobby) {
    const std::vector<uint64_t> all = lobby_members(lobby);
    return std::find(all.begin(), all.end(), g_self) != all.end();
}
void on_lobby_member(std::function<void(uint64_t, uint64_t, bool)> fn) { g_member_fn = std::move(fn); }
bool say_in_lobby(uint64_t lobby, const void* data, uint32_t size) {
    return g_mm && lobby && size && g_flat.SendLobbyChatMsg(g_mm, lobby, data, static_cast<int>(size));
}
void on_lobby_word(std::function<void(uint64_t, uint64_t, const uint8_t*, uint32_t)> fn) { g_word_fn = std::move(fn); }

// ---------------------------------------------------------------- our messages
bool send(uint64_t to, const void* data, uint32_t size, bool reliable) {
    if (!g_ready || !to || to == g_self || !size) return false;
    const auto* bytes = static_cast<const uint8_t*>(data);
    queue({NetCommand::Send, reliable, to, std::vector<uint8_t>(bytes, bytes + size)});
    return true;
}

// A handler that faults unwinds to the co-op tick's __except, past poll() and with no destructor run. So a message leaves
// the queue before its handler gets it: the fault loses that one message, and those behind it go on at the next poll.
void poll(const std::function<void(uint64_t, const uint8_t*, uint32_t)>& fn) {
    static std::deque<NetIn> waiting;
    static NetIn at_hand;
    static bool in_handler = false;
    if (in_handler) {
        in_handler = false;
        static int faults = 0;
        if (++faults <= 5 || faults % 100 == 0) {
            LOG_ERROR("[coop] A message's handler faulted (%d so far): type %d, %zu bytes, from %s; it is dropped, the %zu "
                      "behind it go on", faults, at_hand.data.size() > 4 ? at_hand.data[4] : -1, at_hand.data.size(),
                      tag(at_hand.from).c_str(), waiting.size());
        }
    }
    static std::vector<NetIn> got;
    got.clear();
    const LONGLONG now = qpc();
    AcquireSRWLockExclusive(&g_net_lock);
    got.swap(g_in);
    for (const NetIn& p : got) {
        const double d = ms_since(p.read, now);
        ++g_stats.received;
        g_stats.receive_sum += d;
        g_stats.receive_max = std::max(g_stats.receive_max, d);
    }
    ReleaseSRWLockExclusive(&g_net_lock);
    for (NetIn& p : got) waiting.push_back(std::move(p));
    while (!waiting.empty()) {
        at_hand = std::move(waiting.front());
        waiting.pop_front();
        in_handler = true;
        fn(at_hand.from, at_hand.data.data(), static_cast<uint32_t>(at_hand.data.size()));
        in_handler = false;
    }
}

void set_accept_check(std::function<bool(uint64_t)> fn) { g_accept_check = std::move(fn); }

void accept_waiting() {
    const ULONGLONG now = GetTickCount64();
    for (auto it = g_waiting.begin(); it != g_waiting.end();) {
        if (now - it->second >= kRequestWaits || accept_now(it->first)) {
            it = g_waiting.erase(it);
        } else {
            ++it;
        }
    }
}

void close(uint64_t peer) {
    if (g_ready && peer) queue({NetCommand::Close, false, peer, {}});
}
const char* link_kind(uint64_t peer) {
    P2PSessionState_t s{};
    if (!g_net || !g_flat.GetP2PSessionState(g_net, peer, &s)) return "no link";
    return !s.m_bConnectionActive ? s.m_bConnecting ? "not up yet" : "down" : s.m_bUsingRelay ? "over Steam's relay" : "direct";
}
std::string link_queue(uint64_t peer) {
    P2PSessionState_t s{};
    if (!g_net || !g_flat.GetP2PSessionState(g_net, peer, &s)) return "no link";
    char text[160];
    std::snprintf(text, sizeof(text), "%s, %d piece(s) with %d bytes not delivered yet, Steam's last error %u", link_kind(peer), s.m_nPacketsQueuedForSend,
                  s.m_nBytesQueuedForSend, s.m_eP2PSessionError);
    return text;
}
void on_p2p_failed(std::function<void(uint64_t, int)> fn) { g_failed_fn = std::move(fn); }

// ---------------------------------------------------------------- friends
std::string persona(uint64_t id) {
    if (!g_friends) return "";
    const char* n = id == g_self ? g_flat.GetPersonaName(g_friends) : g_flat.GetFriendPersonaName(g_friends, id);
    return n ? n : "";
}
std::string g_stranger;
void test_stranger(const std::string& mark) { g_stranger = mark; }
bool is_friend(uint64_t id) {
    if (FPSU_DIAGNOSTICS && !g_stranger.empty() && tag(id) == g_stranger) return false;
    return g_friends && id && g_flat.GetFriendRelationship(g_friends, id) == 3;
}
bool is_blocked(uint64_t id) {
    const int r = g_friends && id ? g_flat.GetFriendRelationship(g_friends, id) : 0;
    return r == 1 || r == 5 || r == 6;  // Blocked, Ignored, IgnoredFriend
}
std::vector<uint64_t> friends() {
    constexpr int kImmediate = 0x04;  // the friends list proper
    std::vector<uint64_t> out;
    const int n = g_friends ? g_flat.GetFriendCount(g_friends, kImmediate) : 0;
    for (int i = 0; i < n; ++i) out.push_back(g_flat.GetFriendByIndex(g_friends, i, kImmediate));
    if (FPSU_DIAGNOSTICS && !g_stranger.empty()) {
        out.erase(std::remove_if(out.begin(), out.end(), [](uint64_t id) { return tag(id) == g_stranger; }), out.end());
    }
    return out;
}
uint32_t friend_app(uint64_t id) {
    FriendGameInfo_t info{};
    if (!g_friends || !id || !g_flat.GetFriendGamePlayed(g_friends, id, &info)) return 0;
    return static_cast<uint32_t>(info.m_gameID & 0xFFFFFF);
}
void set_presence(const char* key, const char* value) {
    if (g_friends && key) g_flat.SetRichPresence(g_friends, key, value ? value : "");
}
void clear_presence() {
    if (g_friends) g_flat.ClearRichPresence(g_friends);
}
std::string friend_presence(uint64_t id, const char* key) {
    const char* v = g_friends && key ? g_flat.GetFriendRichPresence(g_friends, id, key) : nullptr;
    return v ? v : "";
}
bool invite_to_lobby(uint64_t lobby, uint64_t id) { return g_mm && lobby && id && g_flat.InviteUserToLobby(g_mm, lobby, id); }
void request_lobby_data(uint64_t lobby) {
    if (g_mm && lobby) g_flat.RequestLobbyData(g_mm, lobby);
}
void on_lobby_invite(std::function<void(uint64_t, uint64_t)> fn) { g_invite_fn = std::move(fn); }
void on_join_request(std::function<void(uint64_t, uint64_t)> fn) { g_join_request_fn = std::move(fn); }
bool open_web(const char* url, bool modal) {
    if (!g_friends || !url) return false;
    g_flat.ActivateGameOverlayToWebPage(g_friends, url, modal ? 1 : 0);
    return true;
}

}  // namespace coop::steam
