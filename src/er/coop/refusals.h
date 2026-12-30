// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Why a world cannot be joined, as the player reads it. Texts only: the session finds the reason and shows the line with
// session::tell, which puts it into the player's language (lang.h, tr_line).
//
// The lines without a mark are Dark Souls III's (src/ds3/coop/session.cpp), whose translations exist. "New" ones are Elden
// Ring's own and English until they are translated. A version of the mod that does not fit keeps Dark Souls III's line,
// which session.cpp puts together itself.

#include "invasion.h"
#include "lang.h"

#include <cmath>
#include <string>
#include <vector>

namespace coop::refusals {

enum class Why {
    kNotFound,      // no world answers the search (open world, friends)
    kNotFoundPassword,  // the same with a password set. New
    kNoConnection,  // a world was found, its host did not answer
    kFull,
    kBusy,          // the host loads, or takes in another player
    kBossFight,
    kNoPassword,    // a friend's world that asks its friends for the password
    kDoorShut,      // a friend is in a world that takes none of its guests' friends. New
    kWrongPassword, // the host knows us (a friend, an invitation) and our password is another one. New
    kGameVersion,   // the two games' regulations differ: another game version, or mods that change the game's data. New
    kWeLackDlc,     // the worlds' maps differ and the host's has more. New
    kHostLacksDlc,  // ... and ours has more. New
    kNotReady,      // the game's own session manager is not signed in yet (session-design.md 2). New
    kNoneToInvade,  // no world with invaders answers the search
};

// The English line; `host` is the host's name, for the lines that say it.
inline std::wstring line(Why why, const std::wstring& host = std::wstring()) {
    const wchar_t* text = L"";
    switch (why) {
        case Why::kNotFound: text = TR(L"No sessions found"); break;
        case Why::kNotFoundPassword:
            text = TR(L"No sessions found with your password. It must be the same in both games, letter for letter");
            break;
        case Why::kNoConnection: text = TR(L"Failed to connect"); break;
        case Why::kFull: text = TR(L"That world is full"); break;
        case Why::kBusy: text = TR(L"The host is busy, try again in a moment"); break;
        case Why::kBossFight: text = TR(L"That world is in a boss fight. Try again when it is over"); break;
        case Why::kNoPassword: text = TR(L"{} did not let you in: their world asks friends for its password"); break;
        case Why::kDoorShut: text = TR(L"The world {} is in lets in only its host's own friends and players with its password"); break;
        case Why::kWrongPassword: text = TR(L"{}'s world has another password than yours"); break;
        case Why::kGameVersion:
            text = TR(L"{}'s game has another version or other mods. To play together, both games need the same");
            break;
        case Why::kWeLackDlc:
            text = TR(L"{} has Shadow of the Erdtree and you do not. To play together, both games need the same");
            break;
        case Why::kHostLacksDlc:
            text = TR(L"You have Shadow of the Erdtree and {} does not. To play together, both games need the same");
            break;
        case Why::kNotReady: text = TR(L"The game is not ready to play together yet. Try again in a moment"); break;
        case Why::kNoneToInvade: text = TR(L"Failed to find session to invade"); break;
    }
    std::wstring s(text);
    const size_t at = s.find(L"{}");
    if (at != std::wstring::npos) s.replace(at, 2, host);
    return s;
}

// Why none of the worlds that were found can be invaded, one line or two. Those about levels are new: Elden Ring says
// "level", not "soul level". The others are Dark Souls III's.
inline std::vector<std::wstring> no_world(const invasion::Refused& r) {
    const auto with = [](const wchar_t* text, const std::wstring& what) {
        std::wstring s(text);
        return s.replace(s.find(L"{}"), 2, what);
    };
    const auto clock = [](double seconds) {
        const int s = static_cast<int>(std::ceil(seconds < 1 ? 1 : seconds));
        return std::to_wstring(s / 60) + (s % 60 < 10 ? L":0" : L":") + std::to_wstring(s % 60);
    };
    const std::wstring cap = std::to_wstring(r.cap);
    if (r.level == r.all() && r.level) {
        return r.level == 1 ? std::vector<std::wstring>{with(TR(L"Your level is too high for that world: it takes invaders up to level {}"), cap),
                                                        TR(L"Use a lower-level character to invade that world")}
                            : std::vector<std::wstring>{with(TR(L"Your level is too high for the worlds open now: they take invaders up to level {}"), cap),
                                                        TR(L"Use a lower-level character to invade these worlds")};
    }
    if (r.all() == 1) {
        return {r.cooldown ? with(TR(L"That world was invaded recently. Invaders can enter again in {}"), clock(r.open_in))
                : r.boss   ? line(Why::kBossFight)
                : r.full   ? line(Why::kFull)
                : r.busy   ? line(Why::kBusy)
                           : std::wstring(TR(L"That world takes no invaders right now"))};
    }
    std::wstring parts;
    const auto add = [&parts](int n, const wchar_t* what) {
        if (n > 0) parts += (parts.empty() ? L"" : L", ") + std::to_wstring(n) + L" " + what;
    };
    add(r.cooldown, tr(L"invaded recently"));
    add(r.boss, tr(L"in a boss fight"));
    add(r.full, tr(L"full"));
    add(r.busy, tr(L"busy"));
    add(r.closed, tr(L"closed to invaders"));
    add(r.level, tr(L"too low in level for you"));
    std::vector<std::wstring> lines{with(TR(L"No world can take an invader right now: {}"), parts)};
    if (r.cooldown) lines.push_back(with(TR(L"The next one takes invaders again in {}"), clock(r.open_in)));
    return lines;
}

}  // namespace coop::refusals
