// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "jolly.h"

#include "behavior.h"
#include "fpsu_buildcfg.h"
#include "flagstore.h"
#include "game.h"
#include "handout.h"
#include "lang.h"
#include "log.h"
#include "ownership.h"
#include "peek.h"
#include "session.h"
#include "sessionpart.h"
#include "text.h"

#include <atomic>
#include <iterator>

namespace coop::jolly {
namespace {
constexpr int kWarmth = 1643000;  // Magic 6430, Blessing's Boon

std::atomic<bool> g_enabled{true};
Together g_together;
bool g_alone = false;  // the test

// Which gesture's first motion this frame has. A gesture made on the move plays beside the walk, so all of the frame's
// motions are looked through (behavior.h has the ring: from +C4h up to +C0h, the next free place). In a frame that has none the
// last noted one says nothing: it may be the walk's, and the gesture would begin once more in the next.
int gesture_of(uintptr_t chr, float* second) {
    const uintptr_t acts = behavior::module_of(chr, 0x18);
    int next = -1, first = -1;
    if (!acts || !coop::read(acts + 0xC0, &next) || !coop::read(acts + 0xC4, &first)) return kNoGesture;
    if (next < 0 || next >= behavior::kNoted || first < 0 || first >= behavior::kNoted) return kNoGesture;
    if (first == next) return kNotNoted;
    for (int i = first; i != next; i = (i + 1) % behavior::kNoted) {
        const int gesture = begins(peek::value<int>(acts + 0x20 + i * 0x10, -1));
        if (gesture == kNoGesture) continue;
        *second = peek::value<float>(acts + 0x28 + i * 0x10, 0);
        return gesture;
    }
    return kNoGesture;
}

// The character's effects ([chr+178h] CS::SpecialEffect) are a list from +8: {row*, ... +30h next, +44h seconds left}.
bool heals() {
    constexpr uintptr_t kEffects = 0x178, kNext = 0x30, kLeft = 0x44, kCategory = 0x13E;  // the last one: SpEffectParam's
    uintptr_t one = peek::ptr_at(peek::ptr_at(peek::player() + kEffects) + 8);
    for (int i = 0; one && i < 512; ++i, one = peek::ptr_at(one + kNext)) {
        const uintptr_t row = peek::ptr_at(one);
        if (row && peek::value<uint16_t>(row + kCategory, 0) == kHealings && peek::value<uint32_t>(one + kLeft, 0) != 0) return true;
    }
    return false;
}

void met(Together::Said said, uint64_t id, const std::wstring& name) {
    text::show(name.empty() ? tr(L"Jolly cooperation!") : tr(L"Jolly cooperation with ") + name + L"!");
    if (said == Together::Said::Warmth) {
        // As the incantation gives it to who casts it: the others see it on us.
        coop::at<void __fastcall(uintptr_t, int, bool)>(addr::kAddEffect)(peek::player(), kWarmth, false);
    }
    LOG_INFO("[coop] Jolly cooperation%s: %s", id ? "" : " (a test, alone)",
             said == Together::Said::Warmth ? "the warmth of Blessing's Boon"
             : heals()                      ? "no warmth, for something of its kind heals us already"
                                            : "no warmth, for the last was not long ago");
}
// Ring of Miquella is the add-on's: the game's mark for it is made in the add-on's lands only, so who does not have it goes without.
void hint() {
    constexpr uint32_t kAddOn = 2778580;
    static bool asked[std::size(kHints)] = {};
    static double next = 0;
    if (!game::in_game() || game::loading()) {
        for (bool& a : asked) a = false;
        next = game::now() + 3;
        return;
    }
    if (game::now() < next) return;
    next = game::now() + 2;
    if (flagstore::visiting() != 0 || !handout::can_take()) return;
    const auto on = [](uint32_t flag) { return flagstore::taken(flag); };
    for (size_t i = 0; i < std::size(kHints); ++i) {
        if (asked[i] || !lacks(kHints[i], on)) continue;
        asked[i] = true;
        if (i == 1 && !ownership::has_dlc(kAddOn)) continue;
        flagstore::mark_taken(kHints[i].won, nullptr);
        LOG_INFO("[coop] Jolly cooperation: %s is asked for from the game's own script", i ? "Ring of Miquella" : "The Ring");
        return;  // one window at a time
    }
}
}  // namespace

void set_enabled(bool on) { g_enabled = on; }

void tick() {
    const uintptr_t me = peek::player();
    if (peek::half_moved()) return;  // for one frame nobody stands where they are
    if (g_enabled) hint();
    if (!g_enabled || !me || !game::in_game() || game::loading() || game::down()) return g_together.rest();
    std::vector<Together::Seen> others;
    float second = 0;
    const int gesture = gesture_of(me, &second);
    if (g_alone) others.push_back({0, gesture, second, 0});
    static const std::vector<session::PeerInfo> kNobody;
    const auto& peers = session::in_session() && !session::invader() ? session::peers() : kNobody;
    for (const session::PeerInfo& p : peers) {
        const uintptr_t chr = p.invader || p.down || p.loading || !p.arrived ? 0 : game::player_of(p.id);
        if (!chr || chr == me) continue;
        float at = 0;
        const int theirs = gesture_of(chr, &at);
        others.push_back({p.id, theirs, at, theirs == kNoGesture && gesture == kNoGesture ? -1 : peek::metres_between(me, chr)});
    }
    if (others.empty()) return g_together.rest();
    uint64_t with = 0;
    const Together::Said said = g_together.tick(game::now(), gesture, second, others, &with, &heals);
    if (said == Together::Said::Nothing) return;
    std::wstring name;
    for (const session::PeerInfo& p : peers) {
        if (p.id == with) name = p.char_name;
    }
    met(said, with, name);
}

#if FPSU_DIAGNOSTICS
bool command(const std::vector<std::string>& w) {
    if (w.size() == 3 && w[1] == "alone") {
        g_alone = w[2] != "0";
    } else if (w.size() == 2 && w[1] == "again") {
        g_together = {};
    } else {
        return false;
    }
    return true;
}
#else
bool command(const std::vector<std::string>&) { return false; }
#endif

}  // namespace coop::jolly
