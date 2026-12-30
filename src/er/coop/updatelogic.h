// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what GitHub's list of releases says (updates.cpp asks, tests\er_update_test.h plays answers). The Dark Souls
// editions ask for the latest release alone. This edition shares the page with them, so the latest release may have no file for
// Elden Ring while an older one has a newer version of it: the newest releases are gone through, and what counts is the
// version in the name of this edition's file, whatever the release itself is called.

#include <cctype>
#include <cstring>
#include <string>
#include <vector>

namespace coop::updates {

// "v1.10.2" -> {1, 10, 2}; what comes after the numbers ("-beta") does not count.
inline std::vector<int> parse_version(const std::string& v) {
    std::vector<int> out;
    size_t i = !v.empty() && (v[0] == 'v' || v[0] == 'V') ? 1 : 0;
    const auto digit = [&v](size_t at) { return at < v.size() && v[at] >= '0' && v[at] <= '9'; };
    while (digit(i)) {
        int n = 0;
        for (; digit(i); ++i) n = n < 100000000 ? n * 10 + (v[i] - '0') : n;
        out.push_back(n);
        if (i >= v.size() || v[i] != '.') break;
        ++i;
    }
    return out;
}

inline bool newer(const std::vector<int>& a, const std::vector<int>& b) {
    for (size_t i = 0; i < a.size() || i < b.size(); ++i) {
        const int x = i < a.size() ? a[i] : 0, y = i < b.size() ? b[i] : 0;
        if (x != y) return x > y;
    }
    return false;
}

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Where the value behind `key` begins, from `at` on; npos: none. (Inside a text a quotation mark is escaped, so nothing in a
// release's notes looks like a key.)
inline size_t value_of(const std::string& body, const char* key, size_t at) {
    const std::string k = std::string("\"") + key + "\"";
    const char* const kSpace = " \t\r\n";
    while ((at = body.find(k, at)) != std::string::npos) {
        const size_t colon = body.find_first_not_of(kSpace, at += k.size());
        if (colon != std::string::npos && body[colon] == ':') return body.find_first_not_of(kSpace, colon + 1);
    }
    return at;
}

// The text behind `key` where the search begins; `*at` moves behind it. Empty: none, and *at is npos.
inline std::string next_text(const std::string& body, const char* key, size_t* at) {
    while ((*at = value_of(body, key, *at)) != std::string::npos) {
        if (body[*at] != '"') continue;
        const size_t begin = *at + 1, end = body.find('"', begin);
        *at = end;
        return end == std::string::npos ? std::string() : body.substr(begin, end - begin);
    }
    return {};
}

inline bool is_true(const std::string& body, const char* key) {
    const size_t at = value_of(body, key, 0);
    return at != std::string::npos && body.compare(at, 4, "true") == 0;
}

// The objects of the answer's list, each with its braces. One that was cut off is none.
inline std::vector<std::string> list_of(const std::string& body) {
    std::vector<std::string> out;
    bool text = false;
    int depth = 0;
    size_t begin = 0;
    for (size_t i = 0; i < body.size(); ++i) {
        const char c = body[i];
        if (text) {
            if (c == '\\') {
                ++i;
            } else if (c == '"') {
                text = false;
            }
        } else if (c == '"') {
            text = true;
        } else if (c == '{') {
            if (!depth++) begin = i;
        } else if (c == '}' && depth && !--depth) {
            out.push_back(body.substr(begin, i + 1 - begin));
        }
    }
    return out;
}

// The version in the name of the release's file prefix + version + suffix, by the address it is loaded from. Empty: the
// release has no such file. (Its notes may name one, so the whole text must not be searched.)
inline std::string file_version(const std::string& release, const std::string& prefix, const std::string& suffix) {
    for (size_t at = 0; at != std::string::npos;) {
        std::string file = next_text(release, "browser_download_url", &at);
        file = file.substr(file.rfind('/') + 1);  // (without a '/': all of it, npos + 1 is 0)
        if (file.size() <= prefix.size() + suffix.size()) continue;
        const std::string version = file.substr(prefix.size(), file.size() - prefix.size() - suffix.size());
        if (lower(file) == lower(prefix + version + suffix) && !parse_version(version).empty() &&
            version.find_first_not_of("0123456789.") == std::string::npos) {
            return version;
        }
    }
    return {};
}

struct Answer {
    int releases = 0;     // in the list; 0: the answer is no list of releases
    std::string version;  // the newest of this edition's files; empty: none of the releases has one
    bool newer = false;   // than ours
};
// Drafts and pre-releases do not count.
inline Answer read_answer(const std::string& body, const std::string& ours, const std::string& prefix, const std::string& suffix) {
    Answer a;
    for (const std::string& release : list_of(body)) {
        size_t at = 0;
        if (next_text(release, "tag_name", &at).empty()) continue;  // (an error is an object too)
        ++a.releases;
        if (is_true(release, "draft") || is_true(release, "prerelease")) continue;
        const std::string v = file_version(release, prefix, suffix);
        if (!v.empty() && (a.version.empty() || updates::newer(parse_version(v), parse_version(a.version)))) a.version = v;
    }
    a.newer = !a.version.empty() && updates::newer(parse_version(a.version), parse_version(ours));
    return a;
}

}  // namespace coop::updates
