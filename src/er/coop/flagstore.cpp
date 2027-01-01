// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "flagstore.h"

#include "../addr.h"
#include "counts.h"
#include "fightplace.h"
#include "flagtable.h"
#include "gurranq.h"
#include "homegraces.h"
#include "fpsu_buildcfg.h"
#include "hook.h"
#include "log.h"
#include "signway.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

namespace coop::flagstore {
namespace {

// CSEventFlagMan (5CC880, 5FA700, 5D5380, 5D60A0; er-port\map-events.md 2).
constexpr uintptr_t kDivisor = 0x1C;      // u32: 1000
constexpr uintptr_t kBlockSize = 0x20;    // u32: 125
constexpr uintptr_t kPool = 0x28;         // our own world's flags: block i at pool + i * size
constexpr uintptr_t kTree = 0x38;         // flag / 1000 -> where: {+28h type: 1 pool, 2 a buffer; +30h index or address}
constexpr uintptr_t kState = 0x78;        // whose flags are in use
constexpr uintptr_t kVisitedTree = 0x158; // the visited store: {+20h index, +28h buffer}
constexpr uintptr_t kFightTree = 0x170;   // the store of a person's world (state 2; 5D22C0 points the tree at it), of the same kind
constexpr uintptr_t kToSendCount = 0xD0;  // the flags that wait to be sent are a std::list, at +C0h
constexpr uintptr_t kFarTree = 0x188;     // our own world's blocks that have no place in the pool: {+20h index, +28h buffer}
constexpr size_t kManagerBytes = 0x270;   // 67AC26
constexpr uint32_t kPoolBlocks = 0x394B;
constexpr uint32_t kNoBlock = 999999999;
// CSSessionManager.
constexpr uintptr_t kSessionOn = 0x8, kSessionRole = 0xC;
constexpr int kGameHost = 3, kGameGuest = 6;

// void CSEventFlagMan: (this, const u32* flag, bool, caller's name, bool to everyone, ...): callers push up to two
// arguments more, which the function does not read; they are handed on as they are.
using SetFn = void(__fastcall*)(uintptr_t, const uint32_t*, uint8_t, const void*, uint8_t, uint64_t, uint64_t);
using ReceivedFn = void(__fastcall*)(uintptr_t, const uint32_t*, uint8_t);
// The game's function behind our hook. Used in two places, hk_set and Received::write: keep it so.
SetFn g_set = nullptr;
ReceivedFn g_received = nullptr;
OnChanged g_on_changed = nullptr;
LeaveOut g_leave_out = nullptr;
Refuse g_refuse = nullptr;
OnSetting g_on_setting = nullptr;
constexpr uint8_t kToAll = 0x1A, kOfTheMoment = 0x22;  // the game's packets that set single flags
thread_local uint8_t t_packet = 0;                     // the one that is being worked on, by hk_received
thread_local bool t_home = false;  // write_home calls the game's function
constexpr uintptr_t kCallBytes = 5;  // of the call that tells an object
// A talk's commands, one at a time (EA87F0): what sets a flag inside it is the talk.
using TalkDoesFn = uintptr_t(__fastcall*)(uintptr_t, uintptr_t);
TalkDoesFn g_talk_does = nullptr;
constexpr uintptr_t kTalkOwner = 8, kTalkNumber = 0x20;
thread_local bool t_talks = false;
thread_local uint32_t t_talk = 0;
// The game's other way to set flags: a number over several of them (5D3530), past kSetEventFlag. Only a talk's call of it is
// looked at: it runs in one player's game. A script that counts may run in every game, and a sum that travels would be
// counted twice.
using SetNumberFn = void(__fastcall*)(uintptr_t, const uint32_t*, uint32_t, uint32_t, const void*);
constexpr uint32_t kNumberBits = 32;

std::atomic<bool> g_alarm{false};
// The game's own writes while a Received lives (another thread's): not an alarm.
std::atomic<bool> g_window{false};
std::mutex g_window_lock;
std::vector<uint32_t> g_window_flags;

// ---------------------------------------------------------------- the store
template <typename T>
T raw(uintptr_t at) {
    return *reinterpret_cast<const T*>(at);
}
uintptr_t manager() {
    uintptr_t man = 0;
    return addr::kCSEventFlagMan && coop::read_ptr(coop::va(addr::kCSEventFlagMan), &man) ? man : 0;
}
int session_role() {
    uintptr_t man = 0;
    int on = 0, role = 0;
    if (!coop::read_ptr(coop::va(addr::kCSSessionManager), &man) || !man) return 0;
    return coop::read(man + kSessionOn, &on) && on && coop::read(man + kSessionRole, &role) ? role : 0;
}

struct Where {
    uint32_t type = 0;     // 1 the pool, 2 a buffer of its own, 0 nowhere
    uintptr_t bytes = 0;
};
// The node of a key in one of the manager's trees, as the game looks for it (5FA700). 0: none.
uintptr_t node_raw(uintptr_t tree, uint32_t key) {
    const uintptr_t head = raw<uintptr_t>(tree);
    uintptr_t node = raw<uintptr_t>(head + 8), best = head;
    while (!raw<uint8_t>(node + 0x19)) {
        if (raw<uint32_t>(node + 0x20) < key) {
            node = raw<uintptr_t>(node + 0x10);
        } else {
            best = node;
            node = raw<uintptr_t>(node);
        }
    }
    return best == head || key < raw<uint32_t>(best + 0x20) ? 0 : best;
}
// The game's own look-up (5FA700). No objects with destructors here: __try.
Where find_raw(uintptr_t man, uint32_t block) {
    Where w;
    const uintptr_t best = node_raw(man + kTree, block);
    if (!best) return w;
    w.type = raw<uint32_t>(best + 0x28);
    if (w.type == 1) {
        w.bytes = raw<uintptr_t>(man + kPool) + uintptr_t{raw<uint32_t>(best + 0x30)} * raw<uint32_t>(man + kBlockSize);
    } else if (w.type == 2) {
        w.bytes = raw<uintptr_t>(best + 0x30);
    } else {
        w.type = 0;
    }
    return w;
}
Where find(uintptr_t man, uint32_t block) {
    __try {
        return find_raw(man, block);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}
int bit_at(uintptr_t man, uint32_t flag) {
    __try {
        const Where w = find_raw(man, flag / flagtable::kFlagsPerBlock);
        if (!w.bytes) return -1;
        return (raw<uint8_t>(w.bytes + flagtable::byte_of(flag)) & flagtable::bit_of(flag)) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
bool shape_is_known(uintptr_t man) {
    uint32_t divisor = 0, size = 0;
    return coop::read(man + kDivisor, &divisor) && coop::read(man + kBlockSize, &size) &&
           divisor == flagtable::kFlagsPerBlock && size == flagtable::kBlockBytes;
}
bool block_is_own(uintptr_t man, uint32_t block) {
    using Fn = bool(__fastcall*)(uintptr_t, const uint32_t*);
    const uint32_t flag = block * flagtable::kFlagsPerBlock;
    return coop::at<std::remove_pointer_t<Fn>>(addr::kFlagBlockIsOwn)(man, &flag);
}
Place place_of(uintptr_t man, uint32_t block, const Where& w) {
    if (!w.bytes) return Place::None;
    return block_is_own(man, block) ? Place::Own : Place::Visited;
}

// Where our own world keeps the block of a flag, whatever the tree says at the moment (5D5690, which writes that into the tree).
// Nowhere: the block has one place alone, the tree's.
Where home_raw(uintptr_t man, uint32_t flag) {
    using IndexFn = uint32_t(__fastcall*)(uintptr_t, uint32_t, uint32_t, uint32_t);
    using TileFn = uint32_t(__fastcall*)(uintptr_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    const uint32_t a = flag / 1000000 % 100, b = flag / 10000 % 100, c = flag / 1000 % 10;
    const uint32_t index =
        flag < 1000000000 ? coop::at<std::remove_pointer_t<IndexFn>>(addr::kFlagIndex)(man, a, b, c)
                          : coop::at<std::remove_pointer_t<TileFn>>(addr::kFlagIndexOfTile)(man, flag / 1000000000,
                                                                                            flag / 100000000 % 10, a, b, c);
    if (index < kPoolBlocks) return {1, raw<uintptr_t>(man + kPool) + uintptr_t{index} * raw<uint32_t>(man + kBlockSize)};
    const uintptr_t node = node_raw(man + kFarTree, index);
    return node ? Where{2, raw<uintptr_t>(node + 0x28)} : Where{};
}
Where home_of(uintptr_t man, uint32_t flag) {
    __try {
        return home_raw(man, flag);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

// All of a tree of the manager's, in no order. Empty when anything about it is odd.
struct Node {
    uintptr_t left, parent, right;
    uint8_t color, nil, pad[6];
    uint32_t key, pad2;
    uint64_t value;   // the visited store: the buffer. The flags in use (kTree): the type, in its lower half
    uintptr_t where;  // the flags in use
};
std::vector<Node> all_nodes(uintptr_t man, uintptr_t tree) {
    std::vector<Node> out;
    uintptr_t head = 0, count = 0, root = 0;
    if (!coop::read_ptr(man + tree, &head) || !coop::read_ptr(man + tree + 8, &count) || !head || !count ||
        count > 0x10000 || !coop::read_ptr(head + 8, &root)) {
        return {};
    }
    const size_t size = tree == kTree ? sizeof(Node) : offsetof(Node, where);
    std::vector<uintptr_t> open{root};
    while (!open.empty()) {
        Node n{};
        if (!coop::read(open.back(), &n, size)) return {};
        open.pop_back();
        if (n.nil) continue;
        if (out.size() >= count) return {};
        out.push_back(n);
        open.push_back(n.left);
        open.push_back(n.right);
    }
    if (out.size() != count) return {};
    return out;
}
// The visited store's buffers, in order of their addresses.
std::vector<uintptr_t> visited_buffers(uintptr_t man, uintptr_t tree) {
    std::vector<uintptr_t> out;
    for (const Node& n : all_nodes(man, tree)) out.push_back(static_cast<uintptr_t>(n.value));
    std::sort(out.begin(), out.end());
    return out;
}
// Puts off all flags of a block. How many were on.
int empty_block(uintptr_t bytes) {
    int on = 0;
    __try {
        for (uint32_t i = 0; i < flagtable::kBlockBytes; ++i) {
            uint8_t& b = *reinterpret_cast<uint8_t*>(bytes + i);
            for (uint8_t left = b; left; left &= left - 1) ++on;
            if (b) b = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return on;
}

// ---------------------------------------------------------------- our own world from inside a visit
// The game reads and writes it (5D2660, 5D3600) by putting the block back to our own world in the tree and then to the visited
// one again: each time a node is taken out and freed, and a new one put in. No lock is anywhere on that way, and the tree is
// what every script, every talk and every packet looks a flag up in. The scripts' conditions (frame group 23) run on six threads
// at once. One that looks a flag up in that moment finds a freed node and the game crashes (5FA741), or it gets our own
// world's value, or none, for that flag or another. The game does it for the lots of a map as they are laid out and taken; we
// did it in every frame, in a condition too. So neither of the two changes the tree any more, whoever calls them.
using OwnGetFn = bool(__fastcall*)(uintptr_t, const uint32_t*);
using OwnSetFn = void(__fastcall*)(uintptr_t, const uint32_t*, uint8_t, const void*);
OwnGetFn g_own_get = nullptr;  // the game's. Only the diagnostics' `flagstress old` still calls it
OwnSetFn g_own_set = nullptr;

bool __fastcall hk_own_get(uintptr_t man, const uint32_t* flag) {
    const uint32_t id = *flag;
    if (!id) return false;
    const Where w = raw<int>(man + kState) ? home_of(man, id) : Where{};
    if (!w.bytes) return bit_at(man, id) == 1;
    return (raw<uint8_t>(w.bytes + flagtable::byte_of(id)) & flagtable::bit_of(id)) != 0;
}

// The manager for the game's code while that writes one flag into our own world: all of it as it is, but with a tree of its own
// that has nothing but this block, where our own world keeps it. The game finds the block own there and leaves the tree alone, and
// all else that it does with a flag is done: the list of what is to be sent is the manager's own.
class OwnView {
public:
    OwnView(uintptr_t man, uint32_t block, const Where& w) : real_(man) {
        std::memcpy(copy_, reinterpret_cast<const void*>(man), sizeof(copy_));
        const uintptr_t head = reinterpret_cast<uintptr_t>(&head_), node = reinterpret_cast<uintptr_t>(&node_);
        head_.left = head_.parent = head_.right = node;
        node_.left = node_.parent = node_.right = head;
        head_.color = node_.color = head_.nil = 1;
        node_.key = block;
        node_.value = w.type;
        node_.where = w.type == 1 ? (w.bytes - raw<uintptr_t>(man + kPool)) / raw<uint32_t>(man + kBlockSize) : w.bytes;
        at(kTree) = head;
        at(kTree + 8) = 1;
        to_send_ = at(kToSendCount);
    }
    ~OwnView() { *reinterpret_cast<uint64_t*>(real_ + kToSendCount) += at(kToSendCount) - to_send_; }
    OwnView(const OwnView&) = delete;
    OwnView& operator=(const OwnView&) = delete;
    uintptr_t manager() const { return reinterpret_cast<uintptr_t>(copy_); }

private:
    uint64_t& at(uintptr_t offset) { return *reinterpret_cast<uint64_t*>(copy_ + offset); }
    uintptr_t real_;
    uint64_t to_send_ = 0;
    alignas(16) uint8_t copy_[kManagerBytes];
    Node head_{}, node_{};
};

void __fastcall hk_own_set(uintptr_t man, const uint32_t* flag, uint8_t on, const void* name) {
    const OwnSetFn game = g_own_set ? g_own_set : coop::at<std::remove_pointer_t<OwnSetFn>>(addr::kOwnWorldSetFlag);
    const uint32_t block = *flag / flagtable::kFlagsPerBlock;
    const Where w = *flag && raw<int>(man + kState) && !block_is_own(man, block) ? home_of(man, *flag) : Where{};
    if (!w.bytes) return game(man, flag, on, name);
    const OwnView view(man, block, w);
    game(view.manager(), flag, on, name);
}

// ---------------------------------------------------------------- the hooks
uintptr_t __fastcall hk_talk_does(uintptr_t talk, uintptr_t command) {
    const bool before = t_talks;
    const uint32_t number = t_talk;
    uintptr_t owner = 0;
    t_talks = true;
    if (!coop::read_ptr(talk + kTalkOwner, &owner) || !owner || !coop::read32(owner + kTalkNumber, &t_talk)) t_talk = 0;
    const uintptr_t out = g_talk_does(talk, command);
    t_talks = before;
    t_talk = number;
    return out;
}

void __fastcall hk_set(uintptr_t man, const uint32_t* flag, uint8_t on, const void* name, uint8_t everyone, uint64_t a6,
                       uint64_t a7) {
    const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const uint32_t id = flag ? *flag : 0;
    const By by = t_talks ? By::Talk : from == coop::va(addr::kObjectSetsFlag) + kCallBytes ? By::Object : By::Other;
    if (t_home) {
        // Into our own world: nobody else's business. The game's function (5D3600) asks for a packet, and a guest's 22
        // would set the flag in the host's world.
        g_set(man, flag, on, name, 0, a6, a7);
        return;
    }
    // Packet 22 has no function of its own for a flag: the game's receiver calls this one, from two places.
    const bool moment = from == coop::va(addr::kPacket22On) + kCallBytes || from == coop::va(addr::kPacket22Off) + kCallBytes;
    const uint8_t packet = moment ? kOfTheMoment : t_packet;
    if (moment && id && g_leave_out(id, on != 0, packet)) return;
    if (id && !packet && g_refuse(id, on != 0)) return;
    const int before = id ? bit_at(man, id) : -1;
    if (g_on_setting && before >= 0 && !packet && raw<int>(man + kState) > 0 &&
        !block_is_own(man, id / flagtable::kFlagsPerBlock)) {
        g_on_setting({id, on != 0, before == 1, by});
    }
    g_set(man, flag, on, name, everyone, a6, a7);
    if (before < 0) return;
    const int after = bit_at(man, id);
    if (after < 0 || after == before) return;
    if (g_window) {
        const std::lock_guard<std::mutex> hold(g_window_lock);
        g_window_flags.push_back(id);
    }
    const uint32_t block = id / flagtable::kFlagsPerBlock;
    g_on_changed({id, after != 0, packet, everyone != 0, place_of(man, block, find(man, block)), by, t_talk});
}

void __fastcall talk_sets_number(uintptr_t man, const uint32_t* flag, uint32_t bits, uint32_t value, const void* name) {
    const uint32_t first = flag ? *flag : 0, n = std::min(bits, kNumberBits);
    int before[kNumberBits] = {};
    for (uint32_t i = 0; first && i < n; ++i) {
        before[i] = bit_at(man, first + i);
        if (g_refuse(first + i, true)) return;  // the number whole or not at all
    }
    // The first flag is the lowest bit (5FB550, with the 0 that 5D3530 passes on).
    for (uint32_t i = 0; first && i < n && g_on_setting && raw<int>(man + kState) > 0; ++i) {
        const bool on = value >> i & 1;
        if (before[i] >= 0 && on != (before[i] == 1) && !block_is_own(man, (first + i) / flagtable::kFlagsPerBlock)) {
            g_on_setting({first + i, on, before[i] == 1, By::Talk});
        }
    }
    coop::at<std::remove_pointer_t<SetNumberFn>>(addr::kSetFlagNumber)(man, flag, bits, value, name);
    for (uint32_t i = 0; first && i < n; ++i) {
        const int after = bit_at(man, first + i);
        if (before[i] < 0 || after < 0 || after == before[i]) continue;
        const uint32_t block = (first + i) / flagtable::kFlagsPerBlock;
        g_on_changed({first + i, after != 0, 0, false, place_of(man, block, find(man, block)), By::Talk, t_talk});
    }
}

void __fastcall hk_received(uintptr_t man, const uint32_t* flag, uint8_t on) {
    if (flag && g_leave_out(*flag, on != 0, kToAll)) return;
    t_packet = kToAll;
    g_received(man, flag, on);
    t_packet = 0;
}

#if FPSU_DIAGNOSTICS
// ---------------------------------------------------------------- our own world's flags before and after
struct Copy {
    uintptr_t at = 0;
    std::vector<uint8_t> bytes;
};
std::vector<Copy> g_before;

std::vector<Copy> own_flags(uintptr_t man) {
    std::vector<Copy> out;
    Copy pool;
    if (!coop::read_ptr(man + kPool, &pool.at) || !pool.at) return out;
    // The pool's size as the game made it was not read: as far as it is readable, page by page.
    const size_t whole = size_t{kPoolBlocks} * flagtable::kBlockBytes;
    pool.bytes.resize(whole);
    size_t have = 0;
    while (have < whole) {
        const size_t n = std::min(whole - have, size_t{0x1000} - ((pool.at + have) & 0xFFF));
        if (!coop::read(pool.at + have, pool.bytes.data() + have, n)) break;
        have += n;
    }
    pool.bytes.resize(have);
    out.push_back(std::move(pool));
    return out;
}
void compare_own(uintptr_t man) {
    const std::vector<Copy> now = own_flags(man);
    std::vector<uint32_t> theirs;
    {
        const std::lock_guard<std::mutex> hold(g_window_lock);
        theirs = g_window_flags;
    }
    int changed = 0;
    size_t first = 0;
    if (now.size() == g_before.size() && !now.empty() && now[0].at == g_before[0].at &&
        now[0].bytes.size() == g_before[0].bytes.size()) {
        const std::vector<uint8_t>&a = g_before[0].bytes, &b = now[0].bytes;
        for (size_t i = 0; i < a.size(); ++i) {
            if (a[i] == b[i]) continue;
            // The game's own write from another thread in the same moment is none of ours.
            const bool known = std::any_of(theirs.begin(), theirs.end(), [&](uint32_t flag) {
                const Where w = find(man, flag / flagtable::kFlagsPerBlock);
                return w.bytes + flagtable::byte_of(flag) == now[0].at + i;
            });
            if (known) continue;
            if (!changed++) first = i;
        }
    }
    g_before.clear();
    if (!changed) return;
    g_alarm = true;
    LOG_ERROR("[flags] ALARM: %d byte(s) of OUR OWN WORLD'S flags changed while the host's were written, first in block "
              "%zu of the pool, byte %zu. No flag of another game is written any more in this run. Do not keep this save.",
              changed, first / flagtable::kBlockBytes, first % flagtable::kBlockBytes);
}

// ---------------------------------------------------------------- flagstress (flagstore.h)
struct Stress {
    std::atomic<int> way{0}, threads{0};  // 1 the game's, 2 ours, 0 stop
    std::atomic<uint64_t> asked{0}, looked{0}, elsewhere{0}, none{0}, faults{0};
    uint32_t flag = 0;
    uint32_t blocks[3] = {};  // the flag's, the one before it and the one behind it in the tree
    Where where[3];           // ... where they are, as long as nothing touches them
    ULONGLONG since = 0;
} g_stress;
constexpr int kAsksAMillisecond = 5;

// Looks a block up as a script does. False: it met a node that is gone, or went round in circles.
bool look(uintptr_t man, uint32_t block, Where* out) {
    __try {
        const uintptr_t head = raw<uintptr_t>(man + kTree);
        uintptr_t node = raw<uintptr_t>(head + 8), best = head;
        for (int steps = 0; !raw<uint8_t>(node + 0x19); ++steps) {
            if (steps > 100) return false;
            const bool right = raw<uint32_t>(node + 0x20) < block;
            if (!right) best = node;
            node = raw<uintptr_t>(node + (right ? 0x10 : 0));
        }
        *out = {};
        if (best == head || block < raw<uint32_t>(best + 0x20)) return true;
        const uint32_t type = raw<uint32_t>(best + 0x28);
        const uint64_t at = raw<uint64_t>(best + 0x30);
        *out = {type, type == 1 ? static_cast<uintptr_t>(raw<uintptr_t>(man + kPool) + at * raw<uint32_t>(man + kBlockSize))
                                : static_cast<uintptr_t>(at)};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// Until told to stop, or until the visit is over.
bool stress_goes_on(uintptr_t man) {
    if (g_stress.way && manager() == man && raw<int>(man + kState) > 0) return true;
    g_stress.way = 0;
    return false;
}
DWORD WINAPI stress_asks(void* arg) {
    const uintptr_t man = reinterpret_cast<uintptr_t>(arg);
    LARGE_INTEGER a_second, now, next;
    QueryPerformanceFrequency(&a_second);
    QueryPerformanceCounter(&next);
    while (stress_goes_on(man)) {
        for (int i = 0; i < kAsksAMillisecond; ++i) (g_stress.way == 1 ? g_own_get : &hk_own_get)(man, &g_stress.flag);
        g_stress.asked += kAsksAMillisecond;
        next.QuadPart += a_second.QuadPart / 1000;
        do {
            SwitchToThread();
            QueryPerformanceCounter(&now);
        } while (now.QuadPart < next.QuadPart);
    }
    --g_stress.threads;
    return 0;
}
DWORD WINAPI stress_looks(void* arg) {
    const uintptr_t man = reinterpret_cast<uintptr_t>(arg);
    while (stress_goes_on(man)) {
        for (int turn = 0; turn < 300; ++turn) {
            Where w;
            const int i = turn % 3;
            if (!look(man, g_stress.blocks[i], &w)) {
                ++g_stress.faults;
            } else if (!w.bytes) {
                ++g_stress.none;
            } else if (w.bytes != g_stress.where[i].bytes) {
                ++g_stress.elsewhere;
            }
        }
        g_stress.looked += 300;
    }
    --g_stress.threads;
    return 0;
}
#endif

}  // namespace

bool install(OnChanged on_changed, LeaveOut leave_out, Refuse refuse, OnSetting on_setting) {
    if (g_set) return true;
    g_on_setting = on_setting;
    g_on_changed = on_changed;
    g_leave_out = leave_out;
    g_refuse = refuse;
    g_set = reinterpret_cast<SetFn>(addr::detour(addr::kSetEventFlag, reinterpret_cast<void*>(&hk_set)));
    if (!g_set) {
        LOG_ERROR("[flags] HOOK NOT IN: %s (%s): the game's flags are not watched", addr::kSetEventFlag.name, coop::last_error());
        return false;
    }
    g_received = reinterpret_cast<ReceivedFn>(addr::detour(addr::kFlagReceived, reinterpret_cast<void*>(&hk_received)));
    if (!g_received) {
        LOG_ERROR("[flags] HOOK NOT IN: %s (%s): the game's own flag packets are not told apart", addr::kFlagReceived.name,
                  coop::last_error());
    }
    g_talk_does = reinterpret_cast<TalkDoesFn>(addr::detour(addr::kTalkDoes, reinterpret_cast<void*>(&hk_talk_does)));
    if (!g_talk_does) {
        LOG_ERROR("[flags] HOOK NOT IN: %s (%s): a talk's flags are not told apart", addr::kTalkDoes.name, coop::last_error());
    }
    const bool numbers = addr::matches(addr::kTalkSetsNumber) &&
                         coop::redirect_call(addr::kTalkSetsNumber, addr::kSetFlagNumber,
                                             reinterpret_cast<const void*>(&talk_sets_number));
    if (!numbers) {
        LOG_ERROR("[flags] HOOK NOT IN: %s (%s): what a talk counts stays in this game", addr::kTalkSetsNumber.name,
                  coop::last_error());
    }
    g_own_get = reinterpret_cast<OwnGetFn>(addr::detour(addr::kOwnWorldGetFlag, reinterpret_cast<void*>(&hk_own_get)));
    g_own_set = g_own_get ? reinterpret_cast<OwnSetFn>(addr::detour(addr::kOwnWorldSetFlag, reinterpret_cast<void*>(&hk_own_set))) : nullptr;
    if (!g_own_set) {
        LOG_ERROR("[flags] HOOK NOT IN: %s (%s): a look at our own world from a visit would change the tree of the flags",
                  (g_own_get ? addr::kOwnWorldSetFlag : addr::kOwnWorldGetFlag).name, coop::last_error());
    }
    return g_received && g_talk_does && numbers && g_own_set;
}

uint32_t talk_at_work() { return t_talks ? t_talk : 0; }

bool there() {
    const uintptr_t man = manager();
    return man && shape_is_known(man);
}

int visiting() {
    const uintptr_t man = manager();
    int state = -1;
    return man && coop::read(man + kState, &state) ? state : -1;
}

bool persons() { return visiting() == 2; }
bool a_guest() { return session_role() == kGameGuest; }
bool a_host() { return session_role() == kGameHost; }

bool get_block(uint32_t block, uint8_t* bytes, Place* place) {
    const uintptr_t man = manager();
    if (!man || !shape_is_known(man)) return false;
    const Where w = find(man, block);
    if (place) *place = place_of(man, block, w);
    return w.bytes && coop::read(w.bytes, bytes, flagtable::kBlockBytes);
}

bool get(uint32_t flag, bool* on) {
    const uintptr_t man = manager();
    const int bit = man ? bit_at(man, flag) : -1;
    *on = bit == 1;
    return bit >= 0;
}

bool get_visited(uint32_t flag, bool* on) {
    const uintptr_t man = manager();
    *on = false;
    return man && visiting() > 0 && !persons() && !block_is_own(man, flag / flagtable::kFlagsPerBlock) && get(flag, on);
}

bool get_home(uint32_t flag, bool* on) {
    const uintptr_t man = manager();
    *on = false;
    if (!man || !find(man, flag / flagtable::kFlagsPerBlock).bytes) return false;
    *on = taken(flag);
    return true;
}

std::vector<uint32_t> blocks_of_packet(const void* data, uint32_t size) {
    // 'INFE', u16 version 2, u16 kind, count, block size; then count times {index, bits} (5D60A0).
    std::vector<uint32_t> out;
    const uintptr_t man = manager(), p = reinterpret_cast<uintptr_t>(data);
    uint32_t head[4];
    if (!man || !data || size < sizeof(head) || !coop::read(p, &head)) return out;
    if (head[0] != 0x45464E49 || (head[1] & 0xFFFF) != 2 || head[2] >= kPoolBlocks + 1 ||
        head[3] != flagtable::kBlockBytes || size != sizeof(head) + size_t{head[2]} * (head[3] + 4)) {
        return out;
    }
    using Fn = uint32_t(__fastcall*)(uintptr_t, uint32_t);
    const Fn block_of = coop::at<std::remove_pointer_t<Fn>>(addr::kFlagBlockOfIndex);
    for (uint32_t i = 0; i < head[2]; ++i) {
        uint32_t index = 0;
        if (!coop::read32(p + sizeof(head) + size_t{i} * (head[3] + 4), &index)) break;
        const uint32_t block = block_of(man, index);
        if (block != kNoBlock) out.push_back(block);
    }
    return out;
}

int make_own(const uint32_t* blocks, size_t count) {
    const uintptr_t man = manager();
    if (!man || !shape_is_known(man)) return 0;
    using Fn = void(__fastcall*)(uintptr_t, const uint32_t*);
    int changed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!find(man, blocks[i]).bytes || block_is_own(man, blocks[i])) continue;
        const uint32_t flag = blocks[i] * flagtable::kFlagsPerBlock;
        coop::at<std::remove_pointer_t<Fn>>(addr::kFlagBlockToOwn)(man, &flag);
        ++changed;
    }
    return changed;
}

bool taken(uint32_t flag) {
    const uintptr_t man = manager();
    return man && hk_own_get(man, &flag);
}

void mark_taken(uint32_t flag, const void* name, bool on) {
    const uintptr_t man = manager();
    if (!man || !flag) return;
    hk_own_set(man, &flag, on, name);
    if (flagtable::lasting_world(flag) || block_is_own(man, flag / flagtable::kFlagsPerBlock)) return;
    coop::at<std::remove_pointer_t<SetFn>>(addr::kSetEventFlag)(man, &flag, on ? 1 : 0, name, 0, 0, 0);
}

bool ask_for_ending(uint32_t flag) {
    const uintptr_t man = manager();
    if (!man || !((flag >= 20 && flag <= 24) || flag == 30) || visiting() != 0 ||
        !block_is_own(man, flag / flagtable::kFlagsPerBlock)) {
        return false;
    }
    coop::at<std::remove_pointer_t<SetFn>>(addr::kSetEventFlag)(man, &flag, 1, nullptr, 0, 0, 0);
    bool on = false;
    return get(flag, &on) && on;
}

bool take_back_yes() {
    constexpr uint32_t kYes = 3001;
    const uintptr_t man = manager();
    bool on = false;
    if (!man || visiting() != 0 || !block_is_own(man, kYes / flagtable::kFlagsPerBlock) || !get(kYes, &on) || !on) return false;
    coop::at<std::remove_pointer_t<SetFn>>(addr::kSetEventFlag)(man, &kYes, 0, nullptr, 0, 0, 0);
    return get(kYes, &on) && !on;
}

// ---------------------------------------------------------------- the one way home
bool write_home(uint32_t flag, bool on, const char** why) {
    const uint32_t block = flag / flagtable::kFlagsPerBlock;
    const bool ours = flagtable::of(flag).group == flagtable::kOwn && manager() && block_is_own(manager(), block);
    const auto refused = [&]() -> const char* {
        if (!g_set) return "the hook is not in";
        if (g_alarm) return "after an alarm nothing is written";
        switch (flagtable::of(flag).group) {
            case flagtable::kWorldDeed:
            case flagtable::kWorldWitnessed:
            case flagtable::kWorldNpcStep:
            case flagtable::kOwn:
            case flagtable::kTalk:
                break;
            default:
                if (!flagtable::goes_along(flag)) return "not a flag that goes home";
        }
        const uintptr_t man = manager();
        if (!man || !shape_is_known(man)) return "the game's flag manager is not there, or not as it was read";
        const int state = visiting();
        if (state != 1 && state != 3) return "the flags in use are our own world's";
        if (session_role() != kGameGuest) return "the game is no guest";
        if (g_window) return "the host's flags are being written";
        const Where w = find(man, block);
        if (!w.bytes) return "the game has no such block";
        if (!ours && (w.type != 2 || block_is_own(man, block))) return "the block is our own world's in this visit";
        return nullptr;
    };
    if (const char* no = refused()) {
        *why = no;
        return false;
    }
    const uintptr_t man = manager();
    const int there_before = bit_at(man, flag);
    t_home = true;
    hk_own_set(man, &flag, on, nullptr);
    t_home = false;
    const bool there_now_own = block_is_own(man, block);
    if (taken(flag) == on && (ours || (!there_now_own && bit_at(man, flag) == there_before))) return true;
    g_alarm = true;
    *why = "it is not as it should be after the write";
    LOG_ERROR("[flags] ALARM: %u was to go into our own world as %d. It is %d there, and %d in the host's world (before: %d)%s. "
              "Nothing is written for another world any more in this run", flag, on ? 1 : 0, taken(flag) ? 1 : 0,
              bit_at(man, flag), there_before, there_now_own ? "; the block stayed our own" : "");
    return false;
}

bool set_grace(uint32_t flag, bool on, const char** why) {
    const uintptr_t man = manager();
    const uint32_t block = flag / flagtable::kFlagsPerBlock;
    *why = !g_set                         ? "the hook is not in"
           : g_alarm                      ? "after an alarm nothing is written"
           : !homegraces::is_grace(flag)  ? "not the mark of a grace"
           : !man || !shape_is_known(man) ? "the game's flag manager is not there, or not as it was read"
           : g_window                     ? "the host's flags are being written"
           : !find(man, block).bytes      ? "the game has no such block"
           : !block_is_own(man, block)    ? "the block is not our own world's"
                                          : "";
    if (**why) return false;
    t_home = true;
    hk_own_set(man, &flag, on, nullptr);
    t_home = false;
    if (taken(flag) == on && bit_at(man, flag) == (on ? 1 : 0) && block_is_own(man, block)) return true;
    g_alarm = true;
    *why = "it is not as it should be after the write";
    LOG_ERROR("[flags] ALARM: the mark of grace %u was to go %s in our own world, and is %d there. Nothing is written for another "
              "world any more in this run", flag, on ? "on" : "off", taken(flag) ? 1 : 0);
    return false;
}

bool set_in_save(uint32_t flag, bool on) {
    const uintptr_t man = manager();
    if (!g_set || g_alarm || !flag || !man || !shape_is_known(man) || g_window || persons()) return false;
    if (!find(man, flag / flagtable::kFlagsPerBlock).bytes) return false;
    t_home = true;
    hk_own_set(man, &flag, on, nullptr);
    t_home = false;
    return taken(flag) == on;
}

bool set_alone(uint32_t flag, bool on) {
    const uintptr_t man = manager();
    if (!g_set || flagtable::of(flag).group != flagtable::kMachine || !man || !shape_is_known(man) || bit_at(man, flag) < 0) return false;
    g_set(man, &flag, on ? 1 : 0, nullptr, 0, 0, 0);
    return bit_at(man, flag) == (on ? 1 : 0);
}

int forget_own_place() {
    const uintptr_t man = manager();
    const int state = visiting();
    if (!man || session_role() != kGameGuest || (state != 1 && state != 3)) return 0;
    size_t n = 0;
    const uint32_t* const menu = flagtable::of_own_place(&n);
    int off = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t block = menu[i] / flagtable::kFlagsPerBlock;
        off += bit_at(man, menu[i]) == 1 && !block_is_own(man, block) && set_alone(menu[i], false);
    }
    return off;
}

static int forget_moments(bool (*takes)(uint32_t flag, uint32_t map), uint32_t map) {
    const uintptr_t man = manager();
    const int state = visiting();
    if (g_alarm || !man || !shape_is_known(man) || session_role() != kGameGuest || (state != 1 && state != 3)) return 0;
    const std::vector<uintptr_t> visited = visited_buffers(man, kVisitedTree);
    int off = 0;
    for (const Node& n : all_nodes(man, kTree)) {
        const uint32_t first = n.key * flagtable::kFlagsPerBlock;
        if (static_cast<uint32_t>(n.value) != 2 || flagtable::saved(first) || (takes && !takes(first, map))) continue;
        if (std::binary_search(visited.begin(), visited.end(), n.where)) off += empty_block(n.where);
    }
    return off;
}
int forget_the_moment() { return forget_moments(nullptr, 0); }
int forget_the_moment_of(uint32_t map) { return forget_moments(&flagtable::of_map, map); }

bool set_counted(uint32_t flag, bool on) {
    const uintptr_t man = manager();
    if (!g_set || !counts::of_a_count(flag) || !man || !shape_is_known(man) || persons() || bit_at(man, flag) < 0) return false;
    if (visiting() > 0 && block_is_own(man, flag / flagtable::kFlagsPerBlock)) return false;
    g_set(man, &flag, on ? 1 : 0, nullptr, 0, 0, 0);
    return bit_at(man, flag) == (on ? 1 : 0);
}

bool set_healed(uint32_t flag, bool on) {
    const uintptr_t man = manager();
    if (!g_set || !gurranq::healed_flag(flag) || !man || !shape_is_known(man) || visiting() != 0 || persons() || bit_at(man, flag) < 0) return false;
    g_set(man, &flag, on ? 1 : 0, nullptr, 0, 0, 0);
    return bit_at(man, flag) == (on ? 1 : 0);
}

bool set_owners(uint32_t flag, bool on) {
    const uintptr_t man = manager();
    const int state = visiting(), role = session_role();
    if (!g_set || g_alarm || flagtable::of(flag).group != flagtable::kOwner || flagtable::saved(flag) || !man || !shape_is_known(man)) return false;
    const bool host = role == kGameHost && state == 0;
    if (!host && (role != kGameGuest || (state != 1 && state != 3) || block_is_own(man, flag / flagtable::kFlagsPerBlock))) return false;
    if (bit_at(man, flag) < 0) return false;
    g_set(man, &flag, on ? 1 : 0, nullptr, 0, 0, 0);
    return bit_at(man, flag) == (on ? 1 : 0);
}

bool say_fight_is_on(uint32_t flag) {
    const uintptr_t man = manager();
    const bool known = std::any_of(std::begin(fightplace::kGoes), std::end(fightplace::kGoes), [flag](const fightplace::Goes& g) { return g.fight == flag; });
    if (!g_set || !known || flagtable::saved(flag) || !man || !shape_is_known(man) || persons() || bit_at(man, flag) < 0) return false;
    g_set(man, &flag, 1, nullptr, 0, 0, 0);
    return bit_at(man, flag) == 1;
}

bool say_foe_fell(uint32_t flag) {
    const uintptr_t man = manager();
    const bool known = std::any_of(std::begin(signway::kPlaces), std::end(signway::kPlaces),
                                   [flag](const signway::Place& p) { return flag && p.foe_fell == flag; });
    if (!g_set || !known || !man || !shape_is_known(man) || !persons() || bit_at(man, flag) < 0) return false;
    g_set(man, &flag, 1, nullptr, 0, 0, 0);
    return bit_at(man, flag) == 1;
}

// ---------------------------------------------------------------- the one way in for another game's flags
Received::Received(As as) : as_(as) {
    const uintptr_t man = manager();
    if (as_ == As::Host || !man) return;
    visited_ = visited_buffers(man, as_ == As::Fight ? kFightTree : kVisitedTree);
#if FPSU_DIAGNOSTICS
    {
        const std::lock_guard<std::mutex> hold(g_window_lock);
        g_window_flags.clear();
    }
    g_window = true;
    g_before = own_flags(man);
#endif
}

Received::~Received() {
#if FPSU_DIAGNOSTICS
    const uintptr_t man = manager();
    if (as_ != As::Host && man && !g_before.empty()) compare_own(man);
    g_window = false;
#endif
}

const char* Received::check(uint32_t flag) const {
    if (g_alarm) return "after an alarm nothing is written";
    if (as_ == As::Fight) {
        if (!signway::says_who_fights(flag)) return "not a flag of the fight";
    } else if (!flagtable::shared(flag) && flagtable::of(flag).group != flagtable::kPulse && !flagtable::told_moment(flag)) {
        return "not a lasting flag of the world";
    }
    const uintptr_t man = manager();
    if (!man || !shape_is_known(man)) return "the game's flag manager is not there, or not as it was read";
    const int state = visiting(), role = session_role();
    const uint32_t block = flag / flagtable::kFlagsPerBlock;
    const Where w = find(man, block);
    if (!w.bytes) return "the game has no such block";
    if (as_ == As::Host) {
        if (role != kGameHost) return "the game does not host";
        if (state != 0) return "the flags in use are not our own world's";
        return nullptr;
    }
    if (role != kGameGuest) return "the game is no guest";
    if (as_ == As::Fight && state != 2) return "we are not in the fight";
    if (as_ == As::Guest && state != 1 && state != 3) return "the flags in use are our own world's";
    if (block_is_own(man, block)) return "the block is our own world's";
    if (w.type != 2) return "the block lies in our own world's pool";
    uintptr_t pool = 0;
    if (!coop::read_ptr(man + kPool, &pool)) return "the pool is not readable";
    if (w.bytes + flagtable::kBlockBytes > pool && w.bytes < pool + size_t{kPoolBlocks} * flagtable::kBlockBytes) {
        return "the block's place is inside our own world's pool";
    }
    if (!std::binary_search(visited_.begin(), visited_.end(), w.bytes)) return "the block is not in the visited store";
    return nullptr;
}

bool Received::write(uint32_t flag, bool on) {
    const char* no = g_set ? check(flag) : "the hook is not in";
    why_ = no ? no : "";
    if (no) return false;
    // To everyone: 0. The co-op tells the others itself; with 1 a guest would send packet 22.
    g_set(manager(), &flag, on ? 1 : 0, nullptr, 0, 0, 0);
    return true;
}

bool alarm() { return g_alarm; }

#if FPSU_DIAGNOSTICS
void stress_report() {
    LOG_INFO("[flags] flagstress %s, %.1f s: %llu times asked for %u in our own world; %llu look-ups of its block and the two "
             "beside it: %llu met a node that is gone, %llu found no such block, %llu found another world's",
             g_stress.way == 1 ? "old" : g_stress.way == 2 ? "new" : "(over)",
             static_cast<double>(GetTickCount64() - g_stress.since) / 1000, static_cast<unsigned long long>(g_stress.asked),
             g_stress.flag, static_cast<unsigned long long>(g_stress.looked), static_cast<unsigned long long>(g_stress.faults),
             static_cast<unsigned long long>(g_stress.none), static_cast<unsigned long long>(g_stress.elsewhere));
}

bool stress(int way, uint32_t flag, const char** why) {
    if (g_stress.threads) {
        stress_report();
        g_stress.way = 0;
        for (int i = 0; i < 1000 && g_stress.threads; ++i) Sleep(1);
    }
    *why = "";
    if (!way) return true;
    const uintptr_t man = manager();
    const uint32_t block = flag / flagtable::kFlagsPerBlock;
    if (g_stress.threads) return *why = "the last one still runs", false;
    if (!man || !shape_is_known(man) || !g_own_get) return *why = "the game's flag manager is not there, or a hook is not in", false;
    if (visiting() <= 0) return *why = "no visit: at home nothing changes the tree", false;
    if (!find(man, block).bytes) return *why = "no such block", false;
    if (block_is_own(man, block)) return *why = "that block is our own world's in this visit: nothing changes the tree for it", false;
    std::vector<uint32_t> keys;
    for (const Node& n : all_nodes(man, kTree)) keys.push_back(n.key);
    std::sort(keys.begin(), keys.end());
    const size_t at = static_cast<size_t>(std::lower_bound(keys.begin(), keys.end(), block) - keys.begin());
    if (at == keys.size() || keys[at] != block) return *why = "the tree could not be read", false;
    g_stress.blocks[0] = block;
    g_stress.blocks[1] = keys[at ? at - 1 : 0];
    g_stress.blocks[2] = keys[std::min(at + 1, keys.size() - 1)];
    for (int i = 0; i < 3; ++i) g_stress.where[i] = find(man, g_stress.blocks[i]);
    g_stress.asked = g_stress.looked = g_stress.elsewhere = g_stress.none = g_stress.faults = 0;
    g_stress.flag = flag;
    g_stress.since = GetTickCount64();
    g_stress.way = way;
    for (const LPTHREAD_START_ROUTINE fn : {&stress_asks, &stress_looks}) {
        ++g_stress.threads;
        const HANDLE thread = CreateThread(nullptr, 0, fn, reinterpret_cast<void*>(man), 0, nullptr);
        if (thread) CloseHandle(thread); else --g_stress.threads;
    }
    return g_stress.threads == 2;
}

int homes_not_as_the_tree(int* blocks) {
    const uintptr_t man = manager();
    *blocks = 0;
    if (!man || visiting() != 0) return -1;
    int wrong = 0;
    for (const Node& n : all_nodes(man, kTree)) {
        const Where home = home_of(man, n.key * flagtable::kFlagsPerBlock), now = find(man, n.key);
        ++*blocks;
        if (home.bytes == now.bytes && home.type == now.type) continue;
        if (++wrong <= 10) {
            LOG_ERROR("[flags] Block %u: our own world keeps it at %u:%llX, and we would look at %u:%llX", n.key, now.type,
                      static_cast<unsigned long long>(now.bytes), home.type, static_cast<unsigned long long>(home.bytes));
        }
    }
    return wrong;
}
#endif

}  // namespace coop::flagstore
