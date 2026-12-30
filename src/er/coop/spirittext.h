// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the game's sentence "You cannot summon spirits during multiplayer" is untrue where SpiritAshes is on. It
// stands in three texts: the tutorial about spirits, its copy among the items ("About ..."), and the Spirit Calling
// Bell's description. In all 15 languages the first two end with it, on a line of its own, below "You can only summon one
// type of spirit at a time"; the bell's last paragraph says both. So the tutorial loses its last line, and the bell gets
// the tutorial's line for its last paragraph: every word is the game's own. In Japanese and Korean the line that stays is
// the first half of a sentence, and there its ending changes from "..., and" to a full stop.
//
// Without the game: tests/er/spirit_texts.h, also for the game's own texts where they are at hand.

#include <string>

namespace coop::spirittext {

inline std::wstring trimmed(const std::wstring& text) {
    const size_t last = text.find_last_not_of(L" \n");
    return last == std::wstring::npos ? std::wstring() : text.substr(0, last + 1);
}

inline void end_sentence(std::wstring& s, const std::wstring& half, const std::wstring& whole) {
    if (s.size() >= half.size() && s.compare(s.size() - half.size(), half.size(), half) == 0) {
        s.replace(s.size() - half.size(), half.size(), whole);
    }
}

// The tutorial without its last line. Empty: the text is not built as expected, and the game's own is to stay.
inline std::wstring tutorial(const std::wstring& game) {
    std::wstring s = trimmed(game);
    const size_t cut = s.rfind(L'\n');
    if (cut == std::wstring::npos) return {};
    s = trimmed(s.substr(0, cut));
    end_sentence(s, L"\u3067\u304D\u305A", L"\u3067\u304D\u306A\u3044");          // "cannot, and" -> "cannot"
    end_sentence(s, L"\uAC00\uB2A5\uD558\uBA70", L"\uAC00\uB2A5\uD558\uB2E4.");  // "is possible, and" -> "is possible."
    return s;
}

// The bell's description with the tutorial's last line for its last paragraph; `about`: the game's tutorial text.
inline std::wstring bell(const std::wstring& game, const std::wstring& about) {
    const std::wstring s = trimmed(game), t = tutorial(about);
    const size_t paragraph = s.rfind(L"\n\n"), line = t.rfind(L'\n');
    if (paragraph == std::wstring::npos || line == std::wstring::npos) return {};
    return s.substr(0, paragraph + 2) + t.substr(line + 1);
}

}  // namespace coop::spirittext
