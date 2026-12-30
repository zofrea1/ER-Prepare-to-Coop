// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of items_test.cpp: the game's sentence about spirits in multiplayer (src/er/coop/spirittext.h). The texts checked
// here are made up; `items_test.exe spirits DIR` prints what becomes of the game's own in every language (DIR: the folder
// er-data/msg that er-port/tools/data/fmg.py makes; no text of the game's is in this repository).

#include "coop/spirittext.h"

#include <cstdio>
#include <fstream>
#include <string>

namespace spirit_texts {

// The number of failed checks, of 10.
inline int run() {
    using namespace coop::spirittext;
    const std::wstring ring = L"Ring the bell.\n\nOne at a time.";
    int failed = 0;
    failed += tutorial(L"Ring the bell.\n\nOne at a time.\nNot with others.") != ring;
    failed += tutorial(L"Ring the bell.\n\nOne at a time. \nNot with others.\n") != ring;
    failed += !tutorial(L"Not with others.").empty();
    failed += !tutorial(L"\n\n").empty();
    failed += !tutorial(L"").empty();
    failed += tutorial(L"a\nb\u3067\u304D\u305A\nc\n") != L"a\nb\u3067\u304D\u306A\u3044";
    failed += tutorial(L"a\nb \uAC00\uB2A5\uD558\uBA70 \nc") != L"a\nb \uAC00\uB2A5\uD558\uB2E4.";
    failed += bell(L"A bell.\n\nNear a stone.\n\nOne, and not with others.", ring + L"\nNo.") !=
              L"A bell.\n\nNear a stone.\n\nOne at a time.";
    failed += !bell(L"A bell.", ring + L"\nNo.").empty();
    failed += !bell(L"A bell.\n\nOne.", L"No.").empty();
    return failed;
}

// The text of a line "id, source, text" of a table, a line break in it written as backslash and n.
inline std::wstring from_table(const std::string& file, const std::string& id) {
    std::ifstream in(file, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (line.compare(0, id.size() + 1, id + "\t") != 0) continue;
        const std::string text = line.substr(line.rfind('\t') + 1);
        std::wstring out;
        for (size_t i = 0; i < text.size();) {
            const unsigned char c = static_cast<unsigned char>(text[i]);
            if (c == '\\' && i + 1 < text.size() && text[i + 1] == 'n') {
                out += L'\n';
                i += 2;
                continue;
            }
            const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : 3;
            unsigned code = n == 1 ? c : n == 2 ? c & 0x1F : c & 0x0F;
            for (size_t k = 1; k < n && i + k < text.size(); ++k) code = code << 6 | (static_cast<unsigned char>(text[i + k]) & 0x3F);
            if (c != '\r') out += static_cast<wchar_t>(code);
            i += n;
        }
        return out;
    }
    return {};
}

inline void print(const char* what, const std::wstring& s) {
    std::printf("  %s: ", what);
    for (const wchar_t c : s.substr(s.size() > 170 ? s.size() - 170 : 0)) {
        const unsigned u = c;
        if (c == L'\n') std::printf(" / ");
        else if (u < 0x80) std::printf("%c", static_cast<char>(u));
        else if (u < 0x800) std::printf("%c%c", static_cast<char>(0xC0 | u >> 6), static_cast<char>(0x80 | (u & 0x3F)));
        else std::printf("%c%c%c", static_cast<char>(0xE0 | u >> 12), static_cast<char>(0x80 | (u >> 6 & 0x3F)), static_cast<char>(0x80 | (u & 0x3F)));
    }
    std::printf("%s\n", s.empty() ? "NOTHING: the game's own stays" : "");
}

inline int show(const std::string& dir) {
    for (const char* l : {"engus", "deude", "frafr", "itait", "spaes", "spaar", "porbr", "polpl", "rusru", "jpnjp", "korkr",
                          "zhocn", "zhotw", "thath", "araae"}) {
        const std::string at = dir + "/" + l + "/";
        const std::wstring about = from_table(at + "GoodsCaption.tsv", "9111");
        std::printf("%s\n", l);
        print("tutorial", coop::spirittext::tutorial(from_table(at + "TutorialBody.tsv", "301550")));
        print("about", coop::spirittext::tutorial(about));
        print("bell", coop::spirittext::bell(from_table(at + "GoodsCaption.tsv", "8158"), about));
    }
    return 0;
}

}  // namespace spirit_texts
