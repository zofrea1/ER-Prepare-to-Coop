// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Lines of text for Elden Ring's own boxes, whose rows are not the ones Dark Souls 1's boxes have. No game or Windows code in
// here, so that a test can build it alone.
#pragma once

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

namespace coop::rows {

// A letter of the scripts that are written without spaces (kana, Chinese), and their full-width marks.
inline bool full_width(wchar_t c) {
    return (c >= 0x3000 && c <= 0x30FF) || (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xFF00 && c <= 0xFFEF);
}
inline bool hangul(wchar_t c) { return (c >= 0x1100 && c <= 0x11FF) || (c >= 0xAC00 && c <= 0xD7A3); }

// ---------------------------------------------------------------- the notice line (text.cpp show)
// CS::FeSummonMessageView (01_090_summonmessage.gfx), as in Dark Souls III: a layout for one, two and three rows, chosen by
// the line feeds alone (761610, 8C56F0). Its fields are 964 px wide in the 1920-wide layout, at size 24. A row wider than
// that wraps, and the last row then has no room and is lost: a line too wide for a row needs line feeds of its own.
constexpr double kNoticeRow = 950.0;
constexpr int kNoticeRows = 3;

// A row's width in those pixels, roughly: the letters of the Japanese font (Matisse), the widest. Against the fonts' own
// widths, over all our texts (2026-12-23): 0.83 to 0.98 of this in Japanese, Chinese and Korean, 0.62 to 0.84 in the
// languages of the Latin and Cyrillic font (Agmena): there `letters` below is 0.85.
inline double notice_px(const std::wstring& s) {
    double w = 0;
    for (const wchar_t c : s) {
        if (c >= 0x1100 || c == L'W' || c == L'@' || c == L'%') {
            w += 24.5;
        } else if (c && std::wcschr(L"Mmw", c)) {
            w += 20.5;
        } else if (c && std::wcschr(L"iljIftr.,:;!'|()[] ", c)) {
            w += 9.2;
        } else if (c >= L'A' && c <= L'Z') {
            w += 18.0;
        } else {
            w += 15.0;
        }
    }
    return w;
}

// Where a row may end before text[i]: at a space, or between two letters of which one is full-width, not before a
// closing mark or small kana, nor after an opening mark, nor inside a word in katakana.
inline bool may_break(const std::wstring& t, size_t i) {
    if (i == 0 || i >= t.size()) return false;
    if (t[i] == L' ') return true;
    if (t[i - 1] == L' ' || (!full_width(t[i]) && !full_width(t[i - 1]))) return false;
    auto katakana = [](wchar_t c) { return c >= 0x30A1 && c <= 0x30FC && c != 0x30FB; };
    if (katakana(t[i]) && katakana(t[i - 1])) return false;
    // 、。，．！？：；）」』】・ー々 and small kana ; ( ) . , ! ? : ; %
    static const wchar_t kNotFirst[] =
        L"\x3001\x3002\xFF0C\xFF0E\xFF01\xFF1F\xFF1A\xFF1B\xFF09\x300D\x300F\x3011\x30FB\x30FC\x3005\x3041\x3043\x3045"
        L"\x3047\x3049\x3063\x3083\x3085\x3087\x30A1\x30A3\x30A5\x30A7\x30A9\x30C3\x30E3\x30E5\x30E7\x2026)].,!?:;%";
    static const wchar_t kNotLast[] = L"\xFF08\x300C\x300E\x3010([";
    return !std::wcschr(kNotFirst, t[i]) && !std::wcschr(kNotLast, t[i - 1]);
}

// `line` with the line feeds the notice needs: as it is when its rows fit, else broken anew into as few rows as hold it
// (three at most), as even as they come, rather after a mark than inside a phrase. Nothing is cut here, but the box
// loses the end of a text that three rows do not hold. No notice is that long in any language, also with 16 wide
// letters or a Steam name of 32 in each hole.
inline std::wstring notice_rows(const std::wstring& line, double letters = 1.0) {
    size_t from = 0;
    int have = 0;
    bool fits = true;
    while (true) {
        const size_t end = line.find(L'\n', from);
        ++have;
        fits = fits && letters * notice_px(line.substr(from, end == std::wstring::npos ? end : end - from)) <= kNoticeRow;
        if (end == std::wstring::npos) break;
        from = end + 1;
    }
    if (fits && have <= kNoticeRows) return line;

    std::wstring t;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] != L'\n') {
            t += line[i];
        } else if (!t.empty() && i + 1 < line.size() && !full_width(t.back()) && !full_width(line[i + 1])) {
            t += L' ';
        }
    }
    struct Break {
        size_t at, next;  // the row ends before `at`, the next one starts at `next`
        double cost;
    };
    std::vector<Break> breaks;
    for (size_t i = 1; i < t.size(); ++i) {
        if (!may_break(t, i)) continue;
        const wchar_t before = t[i - 1];
        const bool mark = std::wcschr(L".,:;!?\x3001\x3002\xFF0C\xFF1A\xFF1B\xFF01\xFF1F\x2026", before) != nullptr;
        breaks.push_back(Break{i, i + (t[i] == L' ' ? 1 : 0), mark ? 0.0 : 80.0});
    }
    auto px = [&](size_t a, size_t b) { return letters * notice_px(t.substr(a, b - a)); };
    std::wstring best = t;
    for (int n = 2; n <= kNoticeRows; ++n) {
        double least = 0;
        bool any = false, inside = false;  // (a break whose rows all fit goes before any whose rows do not)
        auto better = [&](double wide, double cost) {
            const bool in = wide <= kNoticeRow;
            if (any && (in != inside ? inside : wide + cost >= least)) return false;
            any = true;
            inside = in;
            least = wide + cost;
            return true;
        };
        for (size_t i = 0; i < breaks.size(); ++i) {
            const Break& x = breaks[i];
            const double first = px(0, x.at);
            if (n == 2) {
                if (better((std::max)(first, px(x.next, t.size())), x.cost)) {
                    best = t.substr(0, x.at) + L"\n" + t.substr(x.next);
                }
                continue;
            }
            for (size_t k = i + 1; k < breaks.size(); ++k) {
                const Break& y = breaks[k];
                if (y.at < x.next) continue;
                const double wide = (std::max)((std::max)(first, px(x.next, y.at)), px(y.next, t.size()));
                if (better(wide, x.cost + y.cost)) {
                    best = t.substr(0, x.at) + L"\n" + t.substr(x.next, y.at - x.next) + L"\n" + t.substr(y.next);
                }
            }
        }
        if (inside) break;
    }
    return best;
}

// ---------------------------------------------------------------- the item's description (items.cpp)
// Dark Souls III's caption box wraps its lines itself (Elden Ring's is not looked at yet), and the captions keep Dark Souls
// 1's hard breaks (their translations are keyed by the texts as they are): a single break inside a paragraph becomes a
// space, a blank line stays, and a word broken after its hyphen ("Koop-\nSpielsitzung") closes up. Japanese, Korean and
// Chinese captions keep their breaks, which end a clause, as the game's own do.
inline std::wstring reflow(const std::wstring& t) {
    for (const wchar_t c : t) {
        if (full_width(c) || hangul(c)) return t;
    }
    std::wstring s;
    for (size_t i = 0; i < t.size(); ++i) {
        const bool single = t[i] == L'\n' && (i == 0 || t[i - 1] != L'\n') && (i + 1 >= t.size() || t[i + 1] != L'\n');
        if (!single) {
            s += t[i];
        } else if (!(i >= 2 && t[i - 1] == L'-' && t[i - 2] != L' ')) {
            s += L' ';
        }
    }
    return s;
}

}  // namespace coop::rows
