// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring (as Dark Souls III): the INI's values as the mod takes them. A value that cannot stand (out of range, no number, neither
// true nor false, empty, too long) never turns the co-op off: it is put right, to the nearest value its key takes or to
// its default, and noted for one line in the log (extension.cpp). The settings page hands its rows' values through the
// same functions (coop.cpp), as it shows an INI value that is none of its choices as it stands in the file. Plain C++ and
// nothing of Windows (DllMain reads the INI; a test program tries every key).
// PrepareToCoop is not read here: a value of it that is neither true nor false is a refusal (settings.h, IniSwitch).
// How a number and a yes or no are read: the FPS Unlock's (inivalue_base.h).

#include "../../fps-unlock-er/src/er/inivalue_base.h"
#include "../shared/levelcap.h"
#include "coop/sendrate.h"
#include "coop/session.h"

namespace inivalue {

constexpr Range kPlayers{2, coop::session::kMaxSessionPlayers};                    // MaxPlayers
constexpr Range kExtraInvaders{1, 64};                                             // (MaxPlayers holds besides)
constexpr Range kCooldown{0, 10};                                                  // minutes
// The six scalings, in percent; no row on the page. The least is no scaling: below 0 an enemy's health would sink with
// every player, down to nothing. The most is the other editions'.
constexpr Range kScaling{0, 1000};
constexpr Range kOverhead{0, 5};                                                   // OverheadPlayerDisplay
constexpr Range kTickRate{coop::sendrate::kGames, coop::sendrate::kMost};          // updates a second
constexpr Range kSmoothing{0, 200};                                                // ms

// InvasionCooldown: minutes with a fraction, kCooldown; in seconds. Off (the page's word for 0): none.
inline int cooldown_s(const char* key, const std::string& value, int now_s, Notes* notes) {
    double minutes = 0;
    if (off(value)) return 0;
    if (!number(value, &minutes)) {
        note(notes, key, value, "is no number", std::to_string(now_s / 60));
        return now_s;
    }
    if (minutes < kCooldown.low || minutes > kCooldown.high) {
        minutes = minutes < kCooldown.low ? kCooldown.low : kCooldown.high;
        note(notes, key, value, within(kCooldown), std::to_string(static_cast<int>(minutes)));
    }
    return static_cast<int>(minutes * 60 + 0.5);
}

// InvaderLevelGap: levelcap's reading (a number of soul levels, or off).
inline int level_gap(const char* key, const std::string& value, Notes* notes) {
    const int gap = levelcap::parse_gap(value);
    if (gap == levelcap::kGapOff) return gap;
    double d = 0;
    if (!number(value, &d)) {
        note(notes, key, value, "is neither a number nor off", levelcap::gap_text(gap));
    } else if (d < levelcap::kGapLeast || d >= levelcap::kGapMost + 1) {
        note(notes, key, value, within({levelcap::kGapLeast, levelcap::kGapMost}), levelcap::gap_text(gap));
    }
    return gap;
}

// Text a player makes up (a password), into `out` of `size` bytes. The log never says what it is.
inline void text(const char* key, const std::string& value, char* out, size_t size, Notes* notes) {
    const size_t n = value.size() < size ? value.size() : size - 1;
    for (size_t i = 0; i < size; ++i) out[i] = i < n ? value[i] : '\0';
    if (notes && n < value.size()) {
        notes->push_back(std::string(key) + " is " + std::to_string(value.size()) + " bytes long: the first " +
                         std::to_string(n) + " count");
    }
}

// SaveFileExtension: letters and digits, 15 at the most; what follows the last dot ("ER0000.ptc", ".ptc"). (savefile.cpp
// then takes ptc in the place of an extension that belongs to another save.)
inline std::string extension(const char* key, const std::string& value, const std::string& now, Notes* notes) {
    std::string last = value.substr(value.rfind('.') + 1), clean;  // (npos + 1: all of it)
    for (char c : last) {
        if (std::isalnum(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 0x80 && clean.size() < 15) clean += c;
    }
    const std::string put = clean.empty() ? now : clean;
    if (put != value && "." + put != value) note(notes, key, value, "is no extension of up to 15 letters and digits", put);
    return put;
}

}  // namespace inivalue
